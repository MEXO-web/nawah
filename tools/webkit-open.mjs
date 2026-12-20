// Open the scene in WebKit and look at the frame. The hub loading is one thing;
// this is the question that matters, which is whether the engine draws.
import { webkit, devices } from 'playwright';
import { mkdirSync } from 'node:fs';

const url = process.argv[2];
const out = process.argv[3] || '/tmp/webkit-open';
mkdirSync(out, { recursive: true });

const browser = await webkit.launch({ headless: true });
const context = await browser.newContext({ ...devices['iPhone 13'] });
const page = await context.newPage();
const logs = [];
page.on('console', (m) => logs.push(`${m.type()}: ${m.text()}`));
page.on('pageerror', (e) => logs.push(`pageerror: ${String(e)}`));

await page.goto(url, { waitUntil: 'load', timeout: 60000 });

let ready = 0;
for (let i = 0; i < 90; i++) {
  // Read the page's own signal, not NawahReady(): in WebKit that wasm call
  // returns zero while the engine is running, which is the whole bug.
  ready = await page.evaluate(() => {
    const boot = document.getElementById('boot');
    return boot && boot.className.indexOf('done') >= 0 ? 1 : 0;
  });
  if (ready) break;
  await page.waitForTimeout(500);
}

if (!ready) {
  await page.screenshot({ path: `${out}/not-ready.png` });
  console.log(JSON.stringify({ ready: false, logs: logs.slice(-10) }, null, 1));
  await browser.close();
  process.exit(0);
}

await page.click('#openBtn');
await page.waitForTimeout(6000);
const stats = await page.evaluate(() => {
  if (!window.Module || typeof Module._NawahStatsBuffer !== 'function') {
    return { stats: null, note: 'stats exports not visible to this evaluation' };
  }
  const ptr = Module._NawahStatsBuffer();
  const n = Module._NawahStats(ptr, 12);
  const s = []; for (let i = 0; i < n; i++) s.push(Module.HEAPF64[(ptr >> 3) + i]);
  return { stats: s, hudOn: document.getElementById('hud').className,
           hudText: { tris: document.getElementById('hudTris').textContent,
                      draws: document.getElementById('hudDraws').textContent,
                      cam: document.getElementById('hudCam').textContent,
                      fps: document.getElementById('hudFps').textContent,
                      name: document.getElementById('hudName').textContent },
           canvas: (() => { const c = document.getElementById('canvas'); return { w: c.clientWidth, h: c.clientHeight, bw: c.width, bh: c.height }; })() };
});
// The push must be authoritative: once the engine has said it is ready and sent
// numbers, no poll may take either back. DOM reads only, so this cannot be
// confused by the module being unreachable.
const samples = [];
for (let i = 0; i < 12; i++) {
  samples.push(await page.evaluate(() => ({
    boot: document.getElementById('boot').className,
    tris: document.getElementById('hudTris').textContent,
    draws: document.getElementById('hudDraws').textContent,
  })));
  await page.waitForTimeout(500);
}
await page.screenshot({ path: `${out}/scene.png` });
console.log(JSON.stringify({ ready: true, ...stats, samples, logs: logs.slice(-3) }, null, 1));
await browser.close();
