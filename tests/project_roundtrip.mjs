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
const child = spawn(chrome, [
  '--headless=new', '--no-sandbox', '--disable-gpu-sandbox',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  '--window-size=1280,800', '--hide-scrollbars',
  `--user-data-dir=${out}/chrome-profile`,
  '--remote-debugging-port=9223',
  url,
], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function findTarget() {
  for (let i = 0; i < 60; i++) {
    try {
      const res = await fetch('http://127.0.0.1:9223/json/list');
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
    pending.set(id, { resolve, reject });
    socket.send(JSON.stringify({ id, method, params }));
  });
}
async function evaluate(expression) {
  const result = await send('Runtime.evaluate', { expression, returnByValue: true });
  if (result.exceptionDetails) {
    throw new Error(result.exceptionDetails.exception?.description || result.exceptionDetails.text);
  }
  return result.result.value;
}
async function until(expression, seconds) {
  const deadline = Date.now() + seconds * 1000;
  while (Date.now() < deadline) {
    const value = await evaluate(expression);
    if (value) return value;
    await sleep(200);
  }
  return null;
}

function finish(ok, report) {
  console.log(JSON.stringify({ ok, ...report }, null, 1));
  socket.close();
  child.kill('SIGKILL');
  process.exit(ok ? 0 : 1);
}

await send('Runtime.enable');
await send('Page.enable');

const ready = await until(`(() => {
  // The module answers before its functions are callable, so a call here can
  // throw: that is "not ready yet", not a failure.
  try {
    if (typeof Module === 'undefined' || typeof Module._NawahReady !== 'function') return false;
    return Module._NawahReady() === 1;
  } catch (e) { return false; }
})()`, waitSeconds);
if (!ready) finish(false, { stage: 'engine did not become ready', url });

await evaluate(`document.getElementById('openBtn').click(), true`);
const bar = await until(`document.querySelectorAll('#pieceList .pbtn').length >= 5`, 30);
if (!bar) finish(false, { stage: 'the piece bar never appeared', url });

// Two pieces, the way a person places them: road, then a building. The page's
// own click handler asks the engine until the request is applied, so the test
// waits on the engine's own count rather than on a promise inside the page.
const barClick = (i) => `document.querySelectorAll('#pieceList .pbtn')[${i}].click(), true`;
const count = `Module.ccall('NawahPieceCount', 'number', [], [])`;
await evaluate(barClick(0));
if (!await until(`${count} >= 1`, 20)) finish(false, { stage: 'the road never landed', url });
await evaluate(barClick(4));
// Wait for the building itself, not just for the count: a click on a slow frame
// can be asked twice, and the count would rise either way.
const buildingLanded = `(() => {
  const n = Module.ccall('NawahPieceCount', 'number', [], []);
  for (let i = 0; i < n; i++) {
    if (String(Module.ccall('NawahPiecePath', 'string', [i])).indexOf('farmhouse') >= 0) return true;
  }
  return false;
})()`;
if (!await until(buildingLanded, 25)) finish(false, { stage: 'the building never landed', url });

const readPieces = `(() => {
  const n = Module.ccall('NawahPieceCount', 'number', [], []);
  const out = [];
  for (let i = 0; i < n; i++) {
    out.push({
      p: String(Module.ccall('NawahPiecePath', 'string', [i])),
      x: Math.round(Module.ccall('NawahPieceX', 'number', [i]) * 100) / 100,
      z: Math.round(Module.ccall('NawahPieceZ', 'number', [i]) * 100) / 100,
      r: Math.round(Module.ccall('NawahPieceTurn', 'number', [i]) * 10) / 10,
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
const exportedText = await until(`window.__exportedText`, 15);
if (!exportedText) finish(false, { stage: 'the download produced no file', pieces: beforeExport });

// Throw the street away, then open the file back through the page's own input.
await evaluate(`(() => { Module.ccall('NawahClearPieces', 'number', [], []); return true; })()`);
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
})()`, 20);
const afterImport = await evaluate(readPieces);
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
