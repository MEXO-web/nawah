// What does WebKit actually think is going on?
import { webkit, devices } from 'playwright';
import { mkdirSync } from 'node:fs';

const url = process.argv[2];
const out = process.argv[3] || '/tmp/webkit-diag';
mkdirSync(out, { recursive: true });

const browser = await webkit.launch({ headless: true });
const context = await browser.newContext({ ...devices['iPhone 13'] });
const page = await context.newPage();
const logs = [];
page.on('console', (m) => logs.push(`${m.type()}: ${m.text()}`));
page.on('pageerror', (e) => logs.push(`pageerror: ${String(e)}`));

await page.goto(url, { waitUntil: 'load', timeout: 60000 });
await page.waitForTimeout(20000);

const diag = await page.evaluate(() => {
  const M = window.Module;
  const utf8 = M && (M.UTF8ToString || M.utf8ToString);
  const call = (name) => {
    try { return M && typeof M[name] === 'function' ? (name.indexOf('_Nawah') === 0 && name !== '_NawahReady' && name !== '_NawahSceneName' && name !== '_NawahLastError' && name !== '_NawahMissingReport' ? 'fn' : utf8 ? utf8(M[name]()) : 'fn') : ('not a function: ' + typeof (M && M[name])); }
    catch (e) { return 'threw: ' + String(e); }
  };
  return {
    moduleKeys: M ? Object.keys(M).slice(0, 40) : null,
    typeofReady: M ? typeof M._NawahReady : 'no module',
    readyValue: call('_NawahReady'),
    sceneName: call('_NawahSceneName'),
    lastError: call('_NawahLastError'),
    missing: call('_NawahMissingReport'),
    hubClass: document.getElementById('hub')?.className,
    bootClass: document.getElementById('boot')?.className,
    errorClass: document.getElementById('error')?.className,
    bootLabel: document.getElementById('bootLabel')?.textContent,
    openDisabled: document.getElementById('openBtn')?.disabled,
    canvas: (() => { const c = document.getElementById('canvas'); const r = c.getBoundingClientRect(); return { w: r.width, h: r.height, bw: c.width, bh: c.height }; })(),
    statsRead: (() => {
      try {
        const ptr = M._NawahStatsBuffer();
        const n = M._NawahStats(ptr, 12);
        const s = []; for (let i = 0; i < n; i++) s.push(M.HEAPF64[(ptr >> 3) + i]);
        return s;
      } catch (e) { return 'threw: ' + String(e); }
    })(),
  };
});

await page.screenshot({ path: `${out}/full.png` });
await page.evaluate(() => { document.getElementById('error').style.display = 'none'; });
await page.waitForTimeout(2500);
await page.screenshot({ path: `${out}/canvas.png` });

console.log(JSON.stringify({ diag, logs: logs.slice(-8) }, null, 1));
await browser.close();
