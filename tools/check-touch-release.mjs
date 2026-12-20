#!/usr/bin/env node
// Does lifting the fingers stop the camera? Drives with two fingers, reads the
// camera, waits, and reads it again with no touch in between. No screenshots:
// they take seconds under software GL, and the question is only whether the
// input is still engaged after the release.
import { spawn } from 'node:child_process';

const url = process.argv[2] || 'http://127.0.0.1:8099/';
const out = '/tmp/touch-release';
const chrome = process.env.CHROME || 'google-chrome';
const child = spawn(chrome, ['--headless=new', '--no-sandbox', '--disable-gpu-sandbox',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--window-size=390,844',
  '--hide-scrollbars', `--user-data-dir=${out}/profile`, '--remote-debugging-port=9224',
  'about:blank'], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

let target = null;
for (let i = 0; i < 60 && !target; i++) {
  try {
    const list = await (await fetch('http://127.0.0.1:9224/json/list')).json();
    target = list.find((t) => t.type === 'page' && t.webSocketDebuggerUrl);
  } catch (e) { /* not up yet */ }
  if (!target) await sleep(250);
}
const socket = new WebSocket(target.webSocketDebuggerUrl);
await new Promise((r) => socket.addEventListener('open', r, { once: true }));
let id = 1;
const pending = new Map();
socket.addEventListener('message', (event) => {
  const m = JSON.parse(event.data);
  if (m.id && pending.has(m.id)) {
    const p = pending.get(m.id); pending.delete(m.id);
    if (m.error) p.reject(new Error(m.error.message)); else p.resolve(m.result);
  }
});
const send = (method, params = {}) => new Promise((resolve, reject) => {
  const i = id++; pending.set(i, { resolve, reject });
  socket.send(JSON.stringify({ id: i, method, params }));
});
const evaluate = async (expression) => (await send('Runtime.evaluate', { expression, returnByValue: true })).result.value;

await send('Runtime.enable');
await send('Page.enable');
await send('Emulation.setDeviceMetricsOverride', { width: 390, height: 844, deviceScaleFactor: 1, mobile: true });
await send('Emulation.setTouchEmulationEnabled', { enabled: true, maxTouchPoints: 5 });
await send('Page.navigate', { url });

for (let i = 0; i < 120; i++) {
  const ready = await evaluate(`(() => { try { return typeof Module !== 'undefined' && typeof Module._NawahReady === 'function' && Module._NawahReady() === 1; } catch (e) { return false; } })()`);
  if (ready) break;
  await sleep(250);
}
await evaluate(`(() => { const b = document.getElementById('openBtn'); if (b && !b.disabled) b.click(); return true; })()`);
await sleep(600);

const camera = async () => evaluate(`(() => {
  const ptr = Module.__checkPtr || (Module.__checkPtr = Module._NawahStatsBuffer());
  Module._NawahStats(ptr, 12);
  return [Module.HEAPF64[(ptr >> 3) + 6], Module.HEAPF64[(ptr >> 3) + 7], Module.HEAPF64[(ptr >> 3) + 8]];
})()`);
const touch = (type, points) => send('Input.dispatchTouchEvent', {
  type, touchPoints: points.map((p) => ({ x: p[0], y: p[1], radiusX: 8, radiusY: 8, force: 1 })),
});

const start = await camera();
await touch('touchStart', [[140, 620], [250, 620]]);
for (let i = 1; i <= 10; i++) { await touch('touchMove', [[140, 620 - i * 10], [250, 620 - i * 10]]); await sleep(30); }
await touch('touchEnd', []);
const releasedAt = await camera();
await sleep(3000);
const threeSecondsLater = await camera();

const dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]).toFixed(2);
console.log(JSON.stringify({
  start: start.map((v) => +v.toFixed(2)),
  atRelease: releasedAt.map((v) => +v.toFixed(2)),
  after3s: threeSecondsLater.map((v) => +v.toFixed(2)),
  droveDuringDragMetres: dist(start, releasedAt),
  driftedAfterReleaseMetres: dist(releasedAt, threeSecondsLater),
}, null, 1));
socket.close();
child.kill('SIGKILL');
