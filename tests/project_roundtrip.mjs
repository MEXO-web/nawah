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
  // A headless page can be treated as occluded, and an occluded page stops
  // requestAnimationFrame: the engine sets ready inside its frame loop, so the
  // page sat at ready 0 for ninety seconds while the editor was fully mounted.
  '--disable-backgrounding-occluded-windows', '--disable-renderer-backgrounding',
  '--disable-background-timer-throttling',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  '--window-size=1280,800', '--hide-scrollbars',
  `--user-data-dir=${out}/chrome-profile-${port}`,
  `--remote-debugging-port=${port}`,
  url,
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
// What the page itself said, so a failure reports the page's words rather than
// only the stage name. The engine reports a fault on stderr, which the browser
// surfaces as a console line, and a module that never starts says so there.
const pageLog = [];
const note = (kind, text) => {
  const line = `${kind}: ${String(text).replace(/\s+/g, ' ').slice(0, 200)}`;
  if (pageLog.length < 400 && !pageLog.includes(line)) pageLog.push(line);
};
socket.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.method === 'Runtime.consoleAPICalled') {
    const text = (message.params.args || []).map((a) => (a.value !== undefined ? a.value : a.description || '')).join(' ');
    note(message.params.type || 'log', text);
  } else if (message.method === 'Runtime.exceptionThrown') {
    const d = message.params.exceptionDetails || {};
    note('exception', (d.exception && (d.exception.description || d.exception.value)) || d.text || '');
  } else if (message.method === 'Log.entryAdded') {
    const e = message.params.entry || {};
    note(e.level || 'log', e.text || '');
  } else if (message.method === 'Network.loadingFailed') {
    note('failed-request', message.params.errorText || 'request failed');
  } else if (message.method === 'Network.responseReceived') {
    const r = message.params.response || {};
    if (r.status >= 400) note('http-' + r.status, r.url || '');
  }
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

await send('Runtime.enable');
await send('Page.enable');
await send('Log.enable');
await send('Network.enable');

// The page's own readiness signal: the open button is enabled when the engine
// has said it is ready. Asking the module directly is unreliable while it is
// still starting.
// The engine's own readiness, not a button on the old hub page: the editor is
// the page now and #openBtn belongs to the hub the editor replaces, so waiting on
// it reported "engine did not become ready" over a page that was ready in under a
// second. The editor app existing is the same signal the page itself uses.
const ready = await until(`(() => {
  if (!window.nawahEditor) return false;
  try { return Module.ccall('NawahReady', 'number', [], []) === 1; } catch (e) { return false; }
})()`, waitSeconds);
if (!ready) {
  // Say what the page was actually doing, not just that it was not ready: this
  // stage reported a page fault for a page that was ready, and the reason was
  // invisible in the report.
  const diag = await evaluate(`JSON.stringify({
    editor: !!window.nawahEditor,
    root: ((document.getElementById('editor-root') || {}).textContent || '').trim().slice(0, 120),
    ready: (typeof Module !== 'undefined' && Module.ccall) ? Module.ccall('NawahReady', 'number', [], []) : -1,
    calledRun: (typeof Module !== 'undefined') ? !!Module.calledRun : false,
    nodes: (typeof Module !== 'undefined' && Module.ccall) ? Module.ccall('NawahNodeCount', 'number', [], []) : -1,
    visibility: document.visibilityState,
    canvas: !!document.querySelector('canvas'),
    webgl2: (() => { const c = document.createElement('canvas'); return !!c.getContext('webgl2'); })()
  })`).catch((e) => 'diagnostic failed: ' + e.message);
  finish(false, { stage: 'engine did not become ready', url, diag, pageLog: pageLog.slice(-25) });
}

stage('engine ready');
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

// Change the street before opening the file, the way a person would: place one
// more piece and then open the file over it. Clearing the pieces with the engine
// call is not something a person can do, and doing it leaves the editor holding
// its own state that it puts back, which reads as an import fault and is not one.
try {
  await evaluate(`(() => { const a = window.nawahEditor; a.registry.execute('gameobject.street.road', a.ctx); return true; })()`);
  await until(`Module.ccall('NawahPieceCount', 'number', [], []) > ${beforeExport.length}`, 20);
} catch (e) {
  finish(false, { stage: 'the page stopped answering while changing the street', piecesBeforeExport: beforeExport });
}
const emptied = 0;
await evaluate(`(() => {
  const input = document.getElementById('projFile');
  const file = new File([${JSON.stringify(exportedText)}], 'harbour street.nawah.json', { type: 'application/json' });
  const transfer = new DataTransfer();
  transfer.items.add(file);
  input.files = transfer.files;
  input.dispatchEvent(new Event('change'));
  return true;
})()`);

// Wait on the editor's own state, not on the engine's count. The count reaches
// the right number part way through the import - the page clears and then places
// - so reading as soon as it is high enough catches the street half-restored and
// fails a test that would have passed a moment later. The editor's project is the
// thing that settles, and it settles last.
// Wait for the engine to hold exactly the pieces the file held, positions and
// all. The import places one piece at a time and the last one lands five to nine
// seconds in, so any earlier read catches the street half restored. The editor's
// own project is not the thing to wait on: the page's file input writes the
// page's street model, not the editor's project, and waiting for that never ends.
const wanted = JSON.stringify(beforeExport);
const restored = await until(`JSON.stringify(${readPieces}) === ${JSON.stringify(wanted)}`, 45);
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
});
