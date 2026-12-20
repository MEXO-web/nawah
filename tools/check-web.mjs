#!/usr/bin/env node
// Headless check of the WebAssembly build: load the page in Chrome, wait for the
// engine to report itself ready, take a screenshot, drive the camera with real
// key events, take another, and print what changed.
//
//   node tools/check-web.mjs --url http://localhost:8080 --out /tmp/web
//
// It talks to Chrome over the DevTools protocol with nothing installed: node's
// own WebSocket is enough. Chrome must be on PATH as google-chrome or chromium.
import { spawn } from 'node:child_process';
import { writeFileSync, mkdirSync } from 'node:fs';

const args = Object.fromEntries(process.argv.slice(2).reduce((acc, cur, i, all) => {
  if (cur.startsWith('--')) acc.push([cur.slice(2), all[i + 1]]);
  return acc;
}, []));

const url = args.url || 'http://localhost:8080';
const out = args.out || '/tmp/web-check';
const holdSeconds = Number(args.hold || 2.5);
const waitSeconds = Number(args.wait || 90);

mkdirSync(out, { recursive: true });

const chrome = process.env.CHROME || 'google-chrome';
const profile = `${out}/chrome-profile`;
const child = spawn(chrome, [
  '--headless=new',
  '--no-sandbox',
  '--disable-gpu-sandbox',
  '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader',
  '--window-size=' + (process.env.WINDOW || '1280,800'),
  '--hide-scrollbars',
  `--user-data-dir=${profile}`,
  '--remote-debugging-port=9222',
  url,
], { stdio: ['ignore', 'pipe', 'pipe'] });

child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function findTarget() {
  for (let attempt = 0; attempt < 60; attempt++) {
    try {
      const response = await fetch('http://127.0.0.1:9222/json/list');
      const targets = await response.json();
      const page = targets.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
      if (page) return page;
    } catch (e) { /* chrome not listening yet */ }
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
const consoleLines = [];
const pageErrors = [];

socket.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.id && pending.has(message.id)) {
    const { resolve, reject } = pending.get(message.id);
    pending.delete(message.id);
    if (message.error) reject(new Error(message.error.message));
    else resolve(message.result);
    return;
  }
  if (message.method === 'Runtime.consoleAPICalled') {
    const text = message.params.args.map((a) => a.value ?? a.description ?? '').join(' ');
    consoleLines.push(`${message.params.type}: ${text}`);
  }
  if (message.method === 'Runtime.exceptionThrown') {
    pageErrors.push(message.params.exceptionDetails.text + ' ' +
      (message.params.exceptionDetails.exception?.description || ''));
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
  // No awaitPromise: the engine's frame loop keeps the page busy, and an awaited
  // evaluation can sit behind it for the whole timeout. A plain evaluate runs.
  const result = await send('Runtime.evaluate', { expression, returnByValue: true });
  if (result.exceptionDetails) {
    const d = result.exceptionDetails;
    throw new Error(d.exception?.description || d.text || 'evaluate failed');
  }
  return result.result.value;
}

async function screenshot(name) {
  const shot = await send('Page.captureScreenshot', { format: 'png' });
  const path = `${out}/${name}.png`;
  writeFileSync(path, Buffer.from(shot.data, 'base64'));
  return path;
}

async function key(type, keyName, code, keyCode) {
  await send('Input.dispatchKeyEvent', {
    type,
    key: keyName,
    code,
    windowsVirtualKeyCode: keyCode,
    nativeVirtualKeyCode: keyCode,
  });
}

await send('Runtime.enable');
await send('Page.enable');
await send('Log.enable');

// Wait for the engine to finish loading the model.
const deadline = Date.now() + waitSeconds * 1000;
let state = null;
while (Date.now() < deadline) {
  state = await evaluate(`(() => { try {
    if (typeof Module === 'undefined' || typeof Module._NawahReady !== 'function') return { phase: 'boot' };
    if (typeof Module._NawahStats !== 'function' || typeof Module._NawahStatsBuffer !== 'function') return { phase: 'boot' };
    const err = typeof Module._NawahLastError === 'function'
      ? (Module.UTF8ToString || Module.utf8ToString)(Module._NawahLastError()) : '';
    const ready = Module._NawahReady() === 1;
    const ptr = Module.__checkPtr || (Module.__checkPtr = Module._NawahStatsBuffer());
    const count = Module._NawahStats(ptr, 12);
    const s = [];
    for (let i = 0; i < count; i++) s.push(Module.HEAPF64[(ptr >> 3) + i]);
    return { phase: ready ? 'ready' : 'loading', error: err, stats: s,
             name: Module._NawahSceneName ? (Module.UTF8ToString || Module.utf8ToString)(Module._NawahSceneName()) : '' };
  } catch (e) { return { phase: 'boot', thrown: String(e) }; } })()`);
  if (state && state.error) break;
  if (state && state.phase === 'ready') break;
  await sleep(500);
}

if (!state || state.phase !== 'ready') {
  console.log(JSON.stringify({ ok: false, state, console: consoleLines.slice(-30), errors: pageErrors }, null, 1));
  await screenshot('failed');
  socket.close();
  child.kill('SIGKILL');
  process.exit(1);
}

// The Hub is the first screen; open the scene so the viewport is what we see.
const opened = await evaluate(`(() => {
  const hub = document.getElementById('hub');
  const btn = document.getElementById('openBtn');
  if (!btn || btn.disabled) return false;
  btn.click();
  return hub.classList.contains('hidden');
})()`);

await sleep(700);
const before = await evaluate(`(() => {
  const ptr = Module.__checkPtr;
  Module._NawahStats(ptr, 12);
  return [Module.HEAPF64[(ptr >> 3) + 6], Module.HEAPF64[(ptr >> 3) + 7], Module.HEAPF64[(ptr >> 3) + 8]];
})()`);
const shotBefore = await screenshot('before');

// Hold W: the camera must move forward in the direction it is looking.
await key('keyDown', 'w', 'KeyW', 87);
await sleep(holdSeconds * 1000);
await key('keyUp', 'w', 'KeyW', 87);
await sleep(300);

const after = await evaluate(`(() => {
  const ptr = Module.__checkPtr;
  Module._NawahStats(ptr, 12);
  return [Module.HEAPF64[(ptr >> 3) + 6], Module.HEAPF64[(ptr >> 3) + 7], Module.HEAPF64[(ptr >> 3) + 8]];
})()`);
const shotAfter = await screenshot('after');

// Turn with the mouse (drag, which works with or without pointer lock).
await send('Input.dispatchMouseEvent', { type: 'mousePressed', x: 640, y: 400, button: 'left', clickCount: 1 });
for (let i = 1; i <= 10; i++) {
  await send('Input.dispatchMouseEvent', { type: 'mouseMoved', x: 640 + i * 12, y: 400, button: 'left' });
  await sleep(30);
}
await send('Input.dispatchMouseEvent', { type: 'mouseReleased', x: 760, y: 400, button: 'left', clickCount: 1 });
await sleep(500);
const shotTurned = await screenshot('turned');

const finalStats = await evaluate(`(() => {
  const ptr = Module.__checkPtr;
  Module._NawahStats(ptr, 12);
  return { fps: Module.HEAPF64[ptr >> 3], loadMs: Module.HEAPF64[(ptr >> 3) + 1],
           triangles: Module.HEAPF64[(ptr >> 3) + 2], draws: Module.HEAPF64[(ptr >> 3) + 3],
           vertices: Module.HEAPF64[(ptr >> 3) + 4], textures: Module.HEAPF64[(ptr >> 3) + 5] };
})()`);

const moved = Math.hypot(after[0] - before[0], after[1] - before[1], after[2] - before[2]);

console.log(JSON.stringify({
  ok: true,
  scene: state.name,
  openedEditor: opened,
  stats: finalStats,
  cameraBefore: before.map((v) => Number(v.toFixed(2))),
  cameraAfter: after.map((v) => Number(v.toFixed(2))),
  cameraMovedMetres: Number(moved.toFixed(2)),
  screenshots: { before: shotBefore, after: shotAfter, turned: shotTurned },
  console: consoleLines.slice(-15),
  pageErrors,
}, null, 1));

socket.close();
child.kill('SIGKILL');
