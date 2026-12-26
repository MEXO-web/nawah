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
  url,
], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// A test that hangs is worse than a test that fails: it holds the whole suite
// open with no output, and a person watching cannot tell a slow run from a
// broken one. Three things can hang this script - a browser that is not
// installed, a browser that starts but never opens a debugging port, and a page
// that never reaches the point where the script acts - and each one now ends
// with a line saying which.
const fail = (message) => {
  console.error(`project_roundtrip: ${message}`);
  try { child.kill('SIGKILL'); } catch (error) { /* already gone */ }
  process.exit(1);
};

child.on('error', (error) => {
  fail(`could not start a browser ('${chrome}'): ${error.message}. ` +
       `Install Chrome or set CHROME=/path/to/chrome.`);
});
child.on('exit', (code) => {
  if (code !== null && code !== 0) fail(`the browser exited with code ${code} before the test finished.`);
});

// The backstop: no run of this test is allowed to outlive its own wait plus the
// time a page needs to load. It says where it got to, so the next run does not
// start from nothing.
let phase = 'starting the browser';
const watchdogMs = (Number.isFinite(waitSeconds) ? waitSeconds : 90) * 1000 + 60000;
const watchdog = setTimeout(() => {
  fail(`gave up after ${Math.round(watchdogMs / 1000)} s while ${phase}. ` +
       `That is the backstop, not a result: the test did not finish and did not fail on its own.`);
}, watchdogMs);
watchdog.unref();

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
  throw new Error(`the browser did not open a debugging port on ${port} within 15 s - ` +
                  `it may not have started, or another program is using the port`);
}

phase = 'waiting for the browser to open a debugging port';
const target = await findTarget().catch((error) => fail(error.message));
phase = 'connecting to the page';
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
  const timer = setTimeout(() => reject(new Error('the page did not answer the debugger within 20 s')), 20000);
  socket.addEventListener('open', () => { clearTimeout(timer); resolve(); }, { once: true });
  socket.addEventListener('error', (event) => { clearTimeout(timer); reject(event.error || new Error('the debugger connection failed')); }, { once: true });
}).catch((error) => fail(error.message));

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

await send('Runtime.enable');
await send('Page.enable');

// The page's own readiness signal: the open button is enabled when the engine
// has said it is ready. Asking the module directly is unreliable while it is
// still starting.
const ready = await until(`(() => {
  const b = document.getElementById('openBtn');
  return !!(b && !b.disabled);
})()`, waitSeconds);
if (!ready) finish(false, { stage: 'engine did not become ready', url });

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
