// Does the page come up in WebKit, which is what iOS Safari is?
//
//   node webkit-check.mjs <url> [outdir]
//
// Prints every console line, every page error, and what the engine reports. No
// awaitPromise inside the page: the frame loop keeps the main thread busy, so
// evaluation is plain.
import { webkit, devices } from 'playwright';
import { mkdirSync } from 'node:fs';

const url = process.argv[2];
const out = process.argv[3] || '/tmp/webkit';
mkdirSync(out, { recursive: true });

const browser = await webkit.launch({ headless: true });
const context = await browser.newContext({ ...devices['iPhone 13'] });
const page = await context.newPage();

const consoleLines = [];
const pageErrors = [];
page.on('console', (m) => consoleLines.push(`${m.type()}: ${m.text()}`));
page.on('pageerror', (e) => pageErrors.push(String(e)));
page.on('requestfailed', (r) => consoleLines.push(`requestfailed: ${r.url()} ${r.failure()?.errorText}`));

const started = Date.now();
await page.goto(url, { waitUntil: 'load', timeout: 60000 });

let state = { phase: 'boot' };
const deadline = Date.now() + 45000;
while (Date.now() < deadline) {
  state = await page.evaluate(() => {
    try {
      if (typeof Module === 'undefined') return { phase: 'boot' };
      if (typeof Module._NawahReady !== 'function') return { phase: 'boot', keys: Object.keys(Module).slice(0, 12) };
      const utf8 = Module.UTF8ToString || Module.utf8ToString;
      return {
        phase: Module._NawahReady() === 1 ? 'ready' : 'loading',
        error: typeof Module._NawahLastError === 'function' ? utf8(Module._NawahLastError()) : '',
        missing: typeof Module._NawahMissingReport === 'function' ? utf8(Module._NawahMissingReport()) : '',
        scene: typeof Module._NawahSceneName === 'function' ? utf8(Module._NawahSceneName()) : '',
        bootLabel: document.getElementById('bootLabel')?.textContent,
        bootSub: document.getElementById('bootSub')?.textContent,
        errorText: document.getElementById('errorText')?.textContent,
        errorOn: document.getElementById('error')?.className,
      };
    } catch (e) { return { phase: 'boot', thrown: String(e) }; }
  });
  if (state.phase === 'ready' || (state.error && state.error.length)) break;
  await page.waitForTimeout(500);
}

const elapsed = Date.now() - started;
const gl = await page.evaluate(() => {
  try {
    const c = document.createElement('canvas');
    const g = c.getContext('webgl2');
    return g ? { webgl2: true, renderer: g.getParameter(g.RENDERER), version: g.getParameter(g.VERSION) } : { webgl2: false };
  } catch (e) { return { webgl2: false, thrown: String(e) }; }
});

await page.screenshot({ path: `${out}/webkit.png` });
console.log(JSON.stringify({ url, elapsedMs: elapsed, state, gl, console: consoleLines.slice(-25), pageErrors }, null, 1));
await browser.close();
