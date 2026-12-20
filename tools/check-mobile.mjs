#!/usr/bin/env node
// Phone check of the WebAssembly build: load the page in Chrome with a phone's
// viewport and a touchscreen, wait for the engine, open the scene, then drive it
// with real touch events and screenshot what happened.
//
//   node tools/check-mobile.mjs --url http://localhost:8080 --out /tmp/web-phone
//
// The point is not that the page loads on a desktop: it is that the canvas fills
// a phone screen, that one finger turns the view, that two fingers move, and
// that nothing hangs while the files arrive. Chrome must be on PATH as
// google-chrome or chromium.
import { spawn } from 'node:child_process';
import { writeFileSync, mkdirSync } from 'node:fs';

const args = Object.fromEntries(process.argv.slice(2).reduce((acc, cur, i, all) => {
  if (cur.startsWith('--')) acc.push([cur.slice(2), all[i + 1]]);
  return acc;
}, []));

const url = args.url || 'http://localhost:8080';
const out = args.out || '/tmp/web-phone';
const width = Number(args.width || 390);
const height = Number(args.height || 844);
const waitSeconds = Number(args.wait || 90);
const dpr = Number(args.dpr || 1);
const log = (step) => console.error(`[${((Date.now() - t0) / 1000).toFixed(1)}s] ${step}`);
const t0 = Date.now();

mkdirSync(out, { recursive: true });

const chrome = process.env.CHROME || 'google-chrome';
const profile = `${out}/chrome-profile`;
const child = spawn(chrome, [
  '--headless=new',
  '--no-sandbox',
  '--disable-gpu-sandbox',
  '--use-angle=swiftshader',
  '--enable-unsafe-swiftshader',
  `--window-size=${width},${height}`,
  '--hide-scrollbars',
  `--user-data-dir=${profile}`,
  '--remote-debugging-port=9223',
  'about:blank',
], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function findTarget() {
  for (let attempt = 0; attempt < 60; attempt++) {
    try {
      const response = await fetch('http://127.0.0.1:9223/json/list');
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

async function touch(type, points) {
  await send('Input.dispatchTouchEvent', {
    type,
    touchPoints: points.map((p) => ({ x: p[0], y: p[1], radiusX: 8, radiusY: 8, force: 1 })),
  });
}

await send('Runtime.enable');
await send('Page.enable');
await send('Log.enable');
await send('Emulation.setDeviceMetricsOverride', {
  width, height, deviceScaleFactor: dpr, mobile: true,
});
await send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 5 });

// A phone on a phone network: the files arrive over HTTP, and the page has to
// stay responsive while they do. Timed from navigation to the engine saying it
// is ready, which is the number that decides whether this is usable.
const navigationStart = Date.now();
log('navigate');
await send('Page.navigate', { url });

const deadline = Date.now() + waitSeconds * 1000;
let state = null;
while (Date.now() < deadline) {
  state = await evaluate(`(() => { try {
    if (typeof Module === 'undefined' || typeof Module._NawahReady !== 'function') return { phase: 'boot' };
    const err = typeof Module._NawahLastError === 'function'
      ? (Module.UTF8ToString || Module.utf8ToString)(Module._NawahLastError()) : '';
    const missing = typeof Module._NawahMissingReport === 'function'
      ? (Module.UTF8ToString || Module.utf8ToString)(Module._NawahMissingReport()) : '';
    const ready = Module._NawahReady() === 1;
    return { phase: ready ? 'ready' : 'loading', error: err, missing };
  } catch (e) { return { phase: 'boot', thrown: String(e) }; } })()`);
  if (state && (state.error || state.phase === 'ready')) break;
  await sleep(250);
}
const readyMs = Date.now() - navigationStart;
log(`engine ready=${state && state.phase === 'ready'} in ${readyMs} ms`);

if (!state || state.phase !== 'ready') {
  console.log(JSON.stringify({ ok: false, readyMs, state, console: consoleLines.slice(-30), errors: pageErrors }, null, 1));
  await screenshot('failed');
  socket.close();
  child.kill('SIGKILL');
  process.exit(1);
}

// Does the canvas actually cover the phone screen, or does it sit in a box?
const layout = await evaluate(`(() => {
  const c = document.getElementById('canvas');
  const r = c.getBoundingClientRect();
  return { innerWidth: window.innerWidth, innerHeight: window.innerHeight,
           canvas: { x: r.x, y: r.y, w: r.width, h: r.height },
           buffer: { w: c.width, h: c.height },
           dpr: window.devicePixelRatio,
           touchPoints: navigator.maxTouchPoints };
})()`);

// Open the scene the way a thumb would.
await evaluate(`(() => { const b = document.getElementById('openBtn'); if (b && !b.disabled) b.click(); return true; })()`);
await sleep(900);

const readStats = () => evaluate(`(() => {
  const ptr = Module.__checkPtr || (Module.__checkPtr = Module._NawahStatsBuffer());
  const n = Module._NawahStats(ptr, 12);
  const s = []; for (let i = 0; i < n; i++) s.push(Module.HEAPF64[(ptr >> 3) + i]);
  return s;
})()`);

const before = await readStats();
const shotBefore = await screenshot('phone-before');
log('shot before');

// One finger drag: the view must turn.
await touch('touchStart', [[195, 500]]);
for (let i = 1; i <= 12; i++) {
  await touch('touchMove', [[195 + i * 10, 500]]);
  await sleep(25);
}
await touch('touchEnd', []);
await sleep(600);
const shotLooked = await screenshot('phone-looked');
log('shot looked');

// Two fingers drag up: the camera must drive forward.
const positionNow = await readStats();
await touch('touchStart', [[140, 620], [250, 620]]);
for (let i = 1; i <= 15; i++) {
  await touch('touchMove', [[140, 620 - i * 12], [250, 620 - i * 12]]);
  await sleep(30);
}
await touch('touchEnd', []);
await sleep(800);
const shotDrove = await screenshot('phone-drove');
log('shot drove');
const after = await readStats();

const finalStats = await evaluate(`(() => {
  const ptr = Module.__checkPtr;
  Module._NawahStats(ptr, 12);
  return { fps: Module.HEAPF64[ptr >> 3], loadMs: Module.HEAPF64[(ptr >> 3) + 1],
           triangles: Module.HEAPF64[(ptr >> 3) + 2], draws: Module.HEAPF64[(ptr >> 3) + 3],
           vertices: Module.HEAPF64[(ptr >> 3) + 4], textures: Module.HEAPF64[(ptr >> 3) + 5],
           scene: Module._NawahSceneName ? (Module.UTF8ToString || Module.utf8ToString)(Module._NawahSceneName()) : '' };
})()`);

const moved = Math.hypot(after[6] - positionNow[6], after[7] - positionNow[7], after[8] - positionNow[8]);

console.log(JSON.stringify({
  ok: true,
  readyMs,
  layout,
  stats: finalStats,
  cameraAtStart: before.slice(6, 9).map((v) => Number(v.toFixed(2))),
  cameraAfterDrive: after.slice(6, 9).map((v) => Number(v.toFixed(2))),
  droveMetres: Number(moved.toFixed(2)),
  screenshots: { before: shotBefore, looked: shotLooked, drove: shotDrove },
  console: consoleLines.slice(-15),
  pageErrors,
}, null, 1));

socket.close();
child.kill('SIGKILL');
