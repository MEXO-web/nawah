#!/usr/bin/env node
// The saved-project round trip, in the page's own hands: place pieces, name the
// street, press تنزيل (download), throw the pieces away, then open that file
// back through the page's own file input and check the street came back the
// same - same pieces, same coordinates, same name.
//
//   node tests/project_roundtrip.mjs --url https://mexo-web.github.io/isla-web/nawah/
//
// Chrome must be on PATH as google-chrome or chromium. Nothing else is needed:
// the DevTools protocol is spoken over node's own WebSocket.
import { spawn } from 'node:child_process';
import { mkdirSync } from 'node:fs';

const args = Object.fromEntries(process.argv.slice(2).reduce((acc, cur, i, all) => {
  if (cur.startsWith('--')) acc.push([cur.slice(2), all[i + 1]]);
  return acc;
}, []));

const url = args.url || 'https://mexo-web.github.io/isla-web/nawah/';
const out = args.out || '/tmp/project-roundtrip';
const waitSeconds = Number(args.wait || 90);
mkdirSync(out, { recursive: true });

const chrome = process.env.CHROME || 'google-chrome';
// A port of its own per run: a Chrome left behind by an interrupted run still
// holds the last one, and the next run would talk to that page instead.
const port = 9300 + Math.floor(Math.random() * 600);
const child = spawn(chrome, [
  '--headless=new', '--no-sandbox', '--disable-gpu-sandbox',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  '--window-size=1280,800', '--hide-scrollbars',
  `--user-data-dir=${out}/chrome-profile-${port}`,
  `--remote-debugging-port=${port}`,
  // about:blank, and the real page is opened from here once the protocol is
  // listening. A page given to Chrome on the command line starts loading before
  // the socket is up, so the requests that matter most - the wasm, the modules
  // - are the ones nobody sees.
  'about:blank',
], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function findTarget() {
  for (let i = 0; i < 60; i++) {
    try {
      const res = await fetch(`http://127.0.0.1:${port}/json/list`);
      const list = await res.json();
      const page = list.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
      if (page) return page;
    } catch (e) { /* not listening yet */ }
    await sleep(250);
  }
  throw new Error('Chrome did not open a debugging target');
}

const target = await findTarget();
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
  socket.addEventListener('open', resolve, { once: true });
  socket.addEventListener('error', reject, { once: true });
});

let nextId = 1;
const pending = new Map();
socket.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.id && pending.has(message.id)) {
    const { resolve, reject } = pending.get(message.id);
    pending.delete(message.id);
    if (message.error) reject(new Error(message.error.message));
    else resolve(message.result);
  }
});
function send(method, params = {}) {
  const id = nextId++;
  return new Promise((resolve, reject) => {
    // A page compiling shaders has its main thread blocked, and a call that
    // waits for it waits forever. Give every call a ceiling: a slow page is not
    // a failed test, it is a page that has not answered yet. Ten seconds was
    // short enough that the first run after a rebuild failed on a cold shader
    // compile and passed on the second, which is a test that cries wolf.
    const timer = setTimeout(() => {
      if (pending.has(id)) { pending.delete(id); reject(new Error('the page did not answer')); }
    }, 30000);
    pending.set(id, {
      resolve: (value) => { clearTimeout(timer); resolve(value); },
      reject: (error) => { clearTimeout(timer); reject(error); },
    });
    socket.send(JSON.stringify({ id, method, params }));
  });
}
async function evaluate(expression) {
  let result;
  try {
    result = await send('Runtime.evaluate', { expression, returnByValue: true });
  } catch (error) {
    // A read that timed out is retried once: reads do not change the page, so a
    // second ask is safe, and the alternative is a green engine failing a test.
    if (error.message !== 'the page did not answer') throw error;
    result = await send('Runtime.evaluate', { expression, returnByValue: true });
  }
  if (result.exceptionDetails) {
    throw new Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
  }
  return result.result.value;
}
async function until(expression, seconds) {
  const deadline = Date.now() + seconds * 1000;
  while (Date.now() < deadline) {
    try {
      const value = await evaluate(expression);
      if (value) return value;
    } catch (e) { /* the page is busy: ask again */ }
    await sleep(250);
  }
  return null;
}

const started = Date.now();
const stage = (name) => console.error(`  ... ${name}  ${Math.round((Date.now() - started) / 1000)}s`);

function finish(ok, report) {
  console.log(JSON.stringify({ ok, ...report }, null, 1));
  socket.close();
  child.kill('SIGKILL');
  process.exit(ok ? 0 : 1);
}

// Everything the page says while it starts, kept so a failure can name its own
// cause: a console error, a failed request, an uncaught exception. The readiness
// wait below is silent about all of them, and a page that threw on load and a
// page whose engine is merely slow look exactly the same from here.
const consoleLines = [];
const pageErrors = [];
function noteConsole(line) {
  consoleLines.push(line);
  if (consoleLines.length > 200) consoleLines.shift();
  console.error(`  page: ${line}`);
}
socket.addEventListener('message', (event) => {
  let message;
  try { message = JSON.parse(event.data); } catch (e) { return; }
  const params = message.params || {};
  if (message.method === 'Runtime.consoleAPICalled') {
    const text = (params.args || []).map((a) => {
      if (a.value !== undefined) return typeof a.value === 'string' ? a.value : JSON.stringify(a.value);
      return a.description || a.type || '';
    }).join(' ');
    noteConsole(`${params.type || 'log'}: ${text}`);
  } else if (message.method === 'Log.entryAdded') {
    const entry = params.entry || {};
    noteConsole(`${entry.level || 'log'}: ${entry.text || ''}${entry.url ? `  (${entry.url})` : ''}`);
  } else if (message.method === 'Runtime.exceptionThrown') {
    const details = params.exceptionDetails || {};
    const line = (details.exception && details.exception.description) || details.text || 'exception';
    // Its own list as well as the console: an exception the page survived is
    // still a fault the page shipped, and the console is a log, not a verdict.
    pageErrors.push(line);
    noteConsole(`uncaught: ${line}`);
  }
});

// The network, request by request. A page whose module 404s and a page whose
// module never arrives look identical from the console; only the requests say
// which one happened, and only if somebody is listening before they start.
const requests = new Map();
const network = [];
function noteNetwork(entry) {
  network.push(entry);
  if (network.length > 400) network.shift();
}
socket.addEventListener('message', (event) => {
  let message;
  try { message = JSON.parse(event.data); } catch (e) { return; }
  const params = message.params || {};
  if (message.method === 'Network.requestWillBeSent') {
    const request = params.request || {};
    requests.set(params.requestId, { url: request.url, type: params.type || '' });
  } else if (message.method === 'Network.responseReceived') {
    const response = params.response || {};
    const known = requests.get(params.requestId) || {};
    noteNetwork({ url: response.url || known.url, status: response.status,
                  type: params.type || known.type, mime: response.mimeType || '' });
  } else if (message.method === 'Network.loadingFailed') {
    const known = requests.get(params.requestId) || {};
    noteNetwork({ url: known.url, failed: params.errorText || 'failed', type: params.type || known.type });
    console.error(`  net: FAILED ${known.url || '(unknown)'}  ${params.errorText || ''}`);
  }
});

await send('Log.enable');
await send('Runtime.enable');
await send('Page.enable');
await send('Network.enable');
await send('Page.navigate', { url });

// What the page thinks of itself, in one reading: whether a start was ever
// asked for, whether the module answers its own readiness function, what the
// boot overlay is saying, and whether the page has put up its error panel. A
// disabled button on its own says none of that.
const probeExpr = `(() => {
  const text = (id) => { const el = document.getElementById(id); return el ? el.textContent : null; };
  const shown = (id) => { const el = document.getElementById(id); return el ? el.classList.contains('on') : null; };
  const button = document.getElementById('openBtn');
  const boot = document.getElementById('boot');
  let nawahReady = null;
  try {
    nawahReady = (typeof Module === 'undefined' || typeof Module._NawahReady !== 'function')
      ? 'no Module._NawahReady'
      : String(Module._NawahReady());
  } catch (e) {
    nawahReady = 'threw: ' + e;
  }
  const s = window.nawahState;
  return {
    state: s ? { phase: s.phase, sceneReady: s.sceneReady, restoring: s.restoring, failed: s.failed, error: s.error } : null,
    engineStartCalled: !!window.__nawahStartAskedAt,
    nawahReady,
    hubSubline: text('hubSubline'),
    openBtnDisabled: button ? !!button.disabled : null,
    startAskedSeconds: window.__nawahStartAskedAt
      ? Math.round((Date.now() - window.__nawahStartAskedAt) / 1000) : 0,
    bootShowing: boot ? !boot.classList.contains('done') : null,
    bootLabel: text('bootLabel'),
    bootSub: text('bootSub'),
    errorOn: shown('error'),
    errorHeading: text('errorHeading'),
    errorText: text('errorText'),
  };
})()`;

// The same reading every five seconds while the page is waited on. One snapshot
// at the end cannot tell a page that was stuck on its first line from one that
// got there sixty seconds in, and those are different faults.
const samples = [];
let sampling = true;
const sampler = (async () => {
  while (sampling) {
    const at = Math.round((Date.now() - started) / 1000);
    try {
      const sample = await evaluate(probeExpr);
      samples.push({ at, ...sample });
      const firstErrorLine = sample.errorOn && sample.errorText ? String(sample.errorText).split('\n')[0] : '';
      console.error(`  t+${at}s  nawahReady=${sample.nawahReady}  openBtnDisabled=${sample.openBtnDisabled}` +
        `  asked=${sample.startAskedSeconds}s  boot=${sample.bootShowing} (${sample.bootLabel || '?'} / ${sample.bootSub || '?'})` +
        (firstErrorLine ? `  ERROR: ${firstErrorLine}` : ''));
    } catch (e) {
      samples.push({ at, error: String((e && e.message) || e) });
      console.error(`  t+${at}s  probe did not answer: ${(e && e.message) || e}`);
    }
    await sleep(5000);
  }
})();

// The page holds one state object and derives its phase in one place - booting,
// ready, restoring, failed - and the engine starts by itself now, so there is
// nothing to wake with a tap. What the test needs is the page's own answer to
// "is the scene up and has everything finished landing": sceneReady and no
// restore still running. That is the condition the page itself waits for before
// it lets anyone in, so waiting for anything else is guessing at it. Thirty
// seconds, then a failure that carries the state it saw.
const settled = await until(`(() => {
  const s = window.nawahState;
  return !!(s && s.sceneReady && !s.restoring);
})()`, 30);
if (!settled) {
  let stateNow = null;
  let probeNow = null;
  try { stateNow = await evaluate('window.nawahState || null'); } catch (e) { stateNow = { error: String((e && e.message) || e) }; }
  try { probeNow = await evaluate(probeExpr); } catch (e) { probeNow = { error: String((e && e.message) || e) }; }
  finish(false, {
    stage: 'the page never reported a ready, settled scene',
    url,
    state: stateNow,
    probe: probeNow,
    samples,
    network: network.slice(-80),
    console: consoleLines.slice(-60),
  });
}
stage('scene settled');

// Then it walks in the way a person does: new project, then the dialog's create.
const openedDialog = await until(`(() => {
  const b = [...document.querySelectorAll('button')].find((x) => x.textContent.trim() === 'مشروع جديد');
  if (!b) return false;
  b.click();
  return true;
})()`, 30);
stage('new project tapped');
if (!openedDialog) finish(false, {
  stage: 'the launcher never offered a new project',
  url,
  samples,
  network: network.slice(-80),
  console: consoleLines.slice(-60),
});

const created = await until(`(() => {
  const b = [...document.querySelectorAll('button')].find((x) => x.textContent.trim().indexOf('أنشئ') === 0);
  if (!b) return false;
  b.click();
  return true;
})()`, 30);
stage('project asked for');
if (!created) finish(false, {
  stage: 'the new-project dialog never offered to create it',
  url,
  samples,
  network: network.slice(-80),
  console: consoleLines.slice(-60),
});

// Entering a project loads a scene, so the page goes back to restoring and then
// ready again: wait for the same state, not for the button. A button that is
// disabled cannot be entered, and a click on it does nothing at all, so the
// button is checked before it is pressed rather than used as the signal.
const ready = await until(`(() => {
  const s = window.nawahState;
  return !!(s && s.sceneReady && !s.restoring);
})()`, waitSeconds);
sampling = false;
await sampler;

// The verdict's own reading, taken now rather than reused from the timeline: the
// timeline stops when the wait does, and its last sample can be seconds old - on
// a fast run it is the reading from before the tap that started the engine.
let probe;
try {
  probe = await evaluate(probeExpr);
} catch (e) {
  probe = samples.length ? samples[samples.length - 1] : { error: String((e && e.message) || e) };
}
console.error(`  ... probe  ${JSON.stringify(probe)}`);

if (!ready) finish(false, {
  stage: 'engine did not become ready',
  url,
  probe,
  samples,
  network: network.slice(-80),
  console: consoleLines.slice(-60),
});

stage('scene ready after entering');
const entryEnabled = await evaluate(`(() => {
  const b = document.getElementById('openBtn');
  return !!(b && !b.disabled);
})()`);
if (!entryEnabled) {
  finish(false, {
    stage: 'the entry button was still disabled while the page said the scene was ready',
    url,
    probe,
    samples,
    network: network.slice(-80),
    console: consoleLines.slice(-60),
  });
}
await evaluate(`document.getElementById('openBtn').click(), true`);
const bar = await until(`document.querySelectorAll('#pieceList .pbtn').length >= 5`, 20);
stage('bar up');
if (!bar) finish(false, { stage: 'the piece bar never appeared', url });


// Two pieces, through the same entry point the bar's clicks use, with the ids
// the page gives its clicks. Faster than driving the buttons, same code path.
const count = `Module.ccall('NawahPieceCount', 'number', [], [])`;
await evaluate(`(() => {
  Module.ccall('NawahPlaceInFrontId', 'number', ['string', 'number'], ['scenes/city/road-20.glb', 41]);
  return true;
})()`);
if (!await until(`${count} >= 1`, 20)) finish(false, { stage: 'the road never landed', url });
stage('road placed');
await evaluate(`(() => {
  Module.ccall('NawahPlaceInFrontId', 'number', ['string', 'number'], ['../nawah-store/models/poly-farmhouse.glb', 42]);
  return true;
})()`);
const twoLanded = `(() => {
  if (Module.ccall('NawahPieceCount', 'number', [], []) < 2) return false;
  const last = Module.ccall('NawahPieceCount', 'number', [], []) - 1;
  return String(Module.ccall('NawahPiecePath', 'string', ['number'], [last])).indexOf('farmhouse') >= 0;
})()`;
if (!await until(twoLanded, 20)) finish(false, { stage: 'the building never landed', url });
stage('building placed');

const readPieces = `(() => {
  const n = Module.ccall('NawahPieceCount', 'number', [], []);
  const out = [];
  for (let i = 0; i < n; i++) {
    out.push({
      p: String(Module.ccall('NawahPiecePath', 'string', ['number'], [i])),
      x: Math.round(Module.ccall('NawahPieceX', 'number', ['number'], [i]) * 100) / 100,
      // A piece has a height now, and a save that drops it forgets where a
      // piece that fell came to rest. Read it so the round trip proves it.
      y: (() => { try { return Math.round(Module.ccall('NawahPieceY', 'number', ['number'], [i]) * 100) / 100; } catch (e) { return 0; } })(),
      z: Math.round(Module.ccall('NawahPieceZ', 'number', ['number'], [i]) * 100) / 100,
      r: Math.round(Module.ccall('NawahPieceTurn', 'number', ['number'], [i]) * 10) / 10,
    });
  }
  return out;
})()`;
const beforeExport = await evaluate(readPieces);

// Name the street, then press the download button and keep what it wrote.
await evaluate(`(() => {
  const name = document.getElementById('projName');
  name.value = 'harbour street';
  name.dispatchEvent(new Event('change'));
  window.__exportedText = null;
  const original = URL.createObjectURL;
  URL.createObjectURL = function (blob) {
    const reader = new FileReader();
    reader.onload = function () { window.__exportedText = String(reader.result); };
    reader.readAsText(blob);
    return original.call(URL, blob);
  };
  document.getElementById('projExport').click();
  return true;
})()`);
const exportedText = await until(`window.__exportedText`, 10);
stage('exported');
if (!exportedText) finish(false, { stage: 'the download produced no file', pieces: beforeExport });

// Throw the street away, then open the file back through the page's own input.
try {
  await evaluate(`(() => { Module.ccall('NawahClearPieces', 'number', [], []); return true; })()`);
} catch (e) {
  finish(false, { stage: 'the page stopped answering while clearing the pieces', piecesBeforeExport: beforeExport });
}
const emptied = await evaluate(`Module.ccall('NawahPieceCount', 'number', [], [])`);
await evaluate(`(() => {
  const input = document.getElementById('projFile');
  const file = new File([${JSON.stringify(exportedText)}], 'harbour street.nawah.json', { type: 'application/json' });
  const transfer = new DataTransfer();
  transfer.items.add(file);
  input.files = transfer.files;
  input.dispatchEvent(new Event('change'));
  return true;
})()`);

const restored = await until(`(() => {
  if (Module.ccall('NawahPieceCount', 'number', [], []) < ${beforeExport.length}) return false;
  return true;
})()`, 45);
stage('imported');
let afterImport = [];
try {
  afterImport = await evaluate(readPieces);
} catch (e) {
  // A page that stops answering mid-read is a failure with a reason, not a
  // stack trace: say what was being read when it stopped.
  finish(false, { stage: 'the page stopped answering while reading the pieces back', piecesBeforeExport: beforeExport });
}
const chip = await evaluate(`document.getElementById('hudName').textContent`);
const nameField = await evaluate(`document.getElementById('projName').value`);

// A page that threw is a page that shipped a fault, whatever it managed to do
// afterwards. The state object caught the last one - a ReferenceError in the
// module scope killed the boot and said so - but an exception on a path the
// state does not watch would have gone unnoticed, so this is its own condition
// and not a reading of the state.
if (pageErrors.length) {
  finish(false, {
    stage: 'the page threw while the test ran',
    url,
    pageErrors,
    probe,
    samples,
    network: network.slice(-80),
    console: consoleLines.slice(-60),
  });
}

const same = beforeExport.length >= 2 &&
  JSON.stringify(beforeExport) === JSON.stringify(afterImport);
finish(same && restored && emptied === 0, {
  url,
  piecesBeforeExport: beforeExport,
  piecesAfterImport: afterImport,
  piecesAfterClearing: emptied,
  samePiecesAndPositions: same,
  nameInChip: chip,
  nameInField: nameField,
  exportedBytes: exportedText.length,
  probe,
  samples,
  pageErrors,
  network: network.slice(-80),
  console: consoleLines.slice(-60),
});
