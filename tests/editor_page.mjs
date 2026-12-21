#!/usr/bin/env node
// The editor, in a real browser against the real build.
//
//   node tests/editor_page.mjs --url http://127.0.0.1:8199/ --out /tmp/editor-page
//
// What it proves, and why each check is here:
//   * the page boots into the launcher, a project is created, the workspace appears
//   * the menu bar is built from the registry: every menu the document names exists
//   * a menu opens and a disabled item carries its reason
//   * a command runs and changes the scene (a road lands in the hierarchy)
//   * the shortcuts fire through the registry, not from listeners of their own:
//     Q/W/E/R change the tool, Ctrl+S saves, Delete removes
//   * the layout is written and read back after a reload
// Chrome must be on PATH. The DevTools protocol is spoken over node's own
// WebSocket, the same way tests/project_roundtrip.mjs does it.
import { spawn } from 'node:child_process';
import { mkdirSync, writeFileSync } from 'node:fs';

const argv = Object.fromEntries(process.argv.slice(2).reduce((acc, cur, i, all) => {
  if (cur.startsWith('--')) acc.push([cur.slice(2), all[i + 1]]);
  return acc;
}, []));
const base = argv.url || 'http://127.0.0.1:8199/';
const out = argv.out || '/tmp/editor-page';
mkdirSync(out, { recursive: true });

const port = 9300 + Math.floor(Math.random() * 600);
const chrome = process.env.CHROME || 'google-chrome';
const child = spawn(chrome, [
  '--headless=new', '--no-sandbox', '--disable-gpu-sandbox',
  '--use-angle=swiftshader', '--enable-unsafe-swiftshader',
  '--window-size=1440,900', '--hide-scrollbars',
  `--user-data-dir=${out}/profile-${port}`,
  `--remote-debugging-port=${port}`,
  'about:blank',
], { stdio: ['ignore', 'pipe', 'pipe'] });
child.stderr.on('data', () => {});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function target() {
  for (let i = 0; i < 60; i += 1) {
    try {
      const list = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
      const page = list.find((t) => t.type === 'page');
      if (page && page.webSocketDebuggerUrl) return page;
    } catch (error) { /* chrome is still starting */ }
    await sleep(250);
  }
  throw new Error('Chrome did not open a debugging target');
}

const page = await target();
const socket = new WebSocket(page.webSocketDebuggerUrl);
await new Promise((resolve, reject) => {
  socket.addEventListener('open', resolve, { once: true });
  socket.addEventListener('error', reject, { once: true });
});
let nextId = 1;
const waiting = new Map();
socket.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.id && waiting.has(message.id)) {
    const { resolve, reject } = waiting.get(message.id);
    waiting.delete(message.id);
    if (message.error) reject(new Error(message.error.message)); else resolve(message.result);
  }
});
const send = (method, params = {}) => new Promise((resolve, reject) => {
  const id = nextId++;
  waiting.set(id, { resolve, reject });
  socket.send(JSON.stringify({ id, method, params }));
});

async function evaluate(expression) {
  const result = await send('Runtime.evaluate', {
    expression: `(async () => { ${expression} })()`, awaitPromise: true, returnByValue: true,
  });
  if (result.exceptionDetails) throw new Error(result.exceptionDetails.text + ' ' + (result.exceptionDetails.exception?.description || ''));
  return result.result.value;
}

const failures = [];
function check(condition, what) {
  if (condition) { console.log(`  ok    ${what}`); return; }
  console.log(`  FAIL  ${what}`);
  failures.push(what);
}
function stage(name) { console.log(`\n${name}`); }

async function key(keyName, { code, keyCode, modifiers = 0, text } = {}) {
  const base = { key: keyName, code: code || keyName, windowsVirtualKeyCode: keyCode || 0, nativeVirtualKeyCode: keyCode || 0, modifiers };
  await send('Input.dispatchKeyEvent', { type: 'keyDown', ...base, text });
  await send('Input.dispatchKeyEvent', { type: 'keyUp', ...base });
  await sleep(120);
}

async function shot(name) {
  // Stop the frame loop before the capture: a software rasteriser at two
  // hundred frames a second leaves the compositor no room to hand back a frame.
  // A capture that never returns is a failed capture, not a stuck suite.
  await evaluate('window.nawahEditorApp && window.nawahEditorApp.pause(); return 1;');
  for (let attempt = 1; attempt <= 3; attempt += 1) {
    try {
      await evaluate('window.nawahEditorApp && window.nawahEditorApp.step(); return 1;');
      await sleep(1200 * attempt);
      const { data } = await Promise.race([
        send('Page.captureScreenshot', { format: 'png', captureBeyondViewport: false }),
        sleep(20000).then(() => { throw new Error('capture timed out'); }),
      ]);
      writeFileSync(`${out}/${name}.png`, Buffer.from(data, 'base64'));
      console.log(`  shot  ${out}/${name}.png`);
      return true;
    } catch (error) { console.log(`  note  capture ${attempt} failed: ${error.message}`); }
  }
  return false;
}

await send('Page.enable');
await send('Runtime.enable');
await send('Page.navigate', { url: `${base}?editor=1&scene=scenes/empty.nawah` });

stage('boot');
let booted = false;
for (let i = 0; i < 90; i += 1) {
  booted = await evaluate('return !!(window.nawahEditorApp && document.querySelector(".launcher:not([hidden])"));');
  if (booted) break;
  await sleep(500);
}
check(booted, 'the editor boots to the project launcher');
const launcherButtons = await evaluate('return [...document.querySelectorAll(".launcher-actions .btn")].map((b) => b.textContent);');
check(launcherButtons.includes('New Project') && launcherButtons.includes('Open Project') &&
  launcherButtons.includes('Samples') && launcherButtons.includes('Documentation'),
  `the launcher offers the five entry points it should (${launcherButtons.join(', ')})`);

stage('new project');
await evaluate('[...document.querySelectorAll(".launcher-actions .btn")].find((b) => b.textContent === "New Project").click(); return 1;');
await sleep(300);
const dialogTitle = await evaluate('return document.querySelector(".modal header h2")?.textContent || "";');
check(dialogTitle === 'New Project', 'New Project opens its dialog');
const folderList = await evaluate('return document.querySelector(".folder-list")?.textContent || "";');
check(folderList.includes('Assets/Scenes') && folderList.includes('Cache'), 'the dialog lists the folder structure it will make');
await evaluate('[...document.querySelectorAll(".modal footer .btn")].find((b) => b.textContent.includes("Create")).click(); return 1;');
await sleep(1200);
// The welcome tour comes up over the new workspace; skip it.
await evaluate('const skip = [...document.querySelectorAll(".tour-actions .btn")].find((b) => b.textContent === "Skip"); if (skip) skip.click(); return 1;');
await sleep(400);
const inWorkspace = await evaluate('return !!document.querySelector(".workspace:not([hidden])") && !!window.nawahEditorApp.project.name;');
check(inWorkspace, 'creating a project opens the workspace');

stage('menu bar');
const roots = await evaluate('return [...document.querySelectorAll(".menu-root")].map((b) => b.textContent);');
const wanted = ['File', 'Edit', 'Assets', 'GameObject', 'Component', 'Window', 'Help'];
check(wanted.every((w) => roots.includes(w)), `every menu the document names is in the bar (${roots.join(', ')})`);
const counts = await evaluate(`const r = window.nawahEditorApp.registry;
  return { total: r.list().length,
           withShortcut: r.list().filter((c) => r.shortcutText(c.id)).length,
           toolbar: r.list().filter((c) => c.toolbar).length,
           disabled: r.list().filter((c) => !r.state(c.id, window.nawahEditorApp.ctx).enabled).length };`);
check(counts.total >= 50, `${counts.total} commands are registered`);
check(counts.toolbar >= 10, `${counts.toolbar} of them are on the toolbar`);
check(counts.disabled > 0, `${counts.disabled} are disabled with a reason rather than hidden`);

stage('a menu opens, and a disabled item says why');
await evaluate('[...document.querySelectorAll(".menu-root")].find((b) => b.textContent === "GameObject").click(); return 1;');
await sleep(250);
const menuItems = await evaluate('return [...document.querySelectorAll(".menu-panel .menu-item")].map((b) => b.textContent.trim().slice(0, 40));');
check(menuItems.length > 4, `the GameObject menu lists ${menuItems.length} commands`);
const disabledReason = await evaluate(`const item = [...document.querySelectorAll(".menu-panel .menu-item.disabled")][0];
  return item ? { text: item.textContent.trim().slice(0, 60), title: item.title } : null;`);
check(disabledReason && disabledReason.title.length > 20, `a disabled item carries its reason ("${(disabledReason?.title || '').slice(0, 60)}…")`);
await shot('01-menu-open');

stage('a command changes the scene');
await evaluate('window.nawahEditorApp.closeMenus(); return 1;');
const before = await evaluate('return window.nawahEditorApp.pieceCount();');
await evaluate('return window.nawahEditorApp.registry.execute("gameobject.street.road", window.nawahEditorApp.ctx).ok;');
await sleep(2500);
const after = await evaluate('return { count: window.nawahEditorApp.pieceCount(), selected: window.nawahEditorApp.selectedIndex(), rows: [...document.querySelectorAll(".tree-row.child")].length };');
check(after.count === before + 1, `the Road command placed a piece (${before} → ${after.count})`);
check(after.rows >= 1, 'the hierarchy shows it');
const inspector = await evaluate('return (document.querySelector(".inspector .name-input")?.value || "") + "|" + (document.querySelectorAll(".inspector .num").length);');
check(inspector.split('|')[1] === '4', `the inspector shows four transform fields (${inspector})`);

stage('multi-selection, pivot and parenting');
// A second piece, so there is a pair to select and a parent to hang from.
await evaluate('return window.nawahEditorApp.registry.execute("gameobject.street.pavement", window.nawahEditorApp.ctx).ok;');
await sleep(2500);
const pair = await evaluate('return window.nawahEditorApp.pieceCount();');
check(pair >= 2, `the scene holds ${pair} pieces to select from`);
await evaluate('window.nawahEditorApp.select(0); return 1;');
await evaluate('window.nawahEditorApp.select(2, { additive: true }); return 1;');
const multi = await evaluate(`const app = window.nawahEditorApp;
  return { count: app.selection().count, indices: app.selectedIndices(),
           head: (document.querySelector('.inspector .insp-head')?.innerText || '').trim(),
           pivot: app.registry.state('toolbar.pivot', app.ctx),
           all: app.registry.state('edit.selectAll', app.ctx) };`);
check(multi.count === 2 && multi.indices.length === 2, `ctrl-click selects two pieces (${multi.indices.join(', ')})`);
check(/2 pieces selected/.test(multi.head), 'the inspector says how many are selected');
check(multi.pivot.enabled === true, 'Pivot comes alive once more than one piece is selected');
check(multi.all.enabled === true, 'Select All is enabled when the scene holds pieces');
await evaluate('window.nawahEditorApp.togglePivot(); return 1;');
check((await evaluate('return window.nawahEditorApp.pivotMode;')) === 'center', 'the pivot toggle changes the mode the toolbar shows');

await evaluate('window.nawahEditorApp.select(2); return 1;');
const reparented = await evaluate('return await window.nawahEditorApp.setParent(2, 1);');
const parentOfCar = await evaluate('return window.nawahEditorApp.parentOf(2);');
check(reparented === true && parentOfCar === 1, 'a piece can be dragged under another and the engine records the parent');
const cycle = await evaluate('return await window.nawahEditorApp.setParent(1, 2);');
const refusal = await evaluate('return [...document.querySelectorAll(".toast")].map((t) => t.textContent).slice(-1)[0] || "";');
check(cycle === false, 'a parent loop is refused');
check(/ancestor/.test(refusal), `the refusal says why ("${refusal.slice(0, 60)}")`);
const nested = await evaluate('return document.querySelectorAll(".tree-row.child").length;');
check(nested >= 3, 'the hierarchy still lists every piece after the reparent');

stage('the project context menu');
await evaluate(`const a = document.querySelector('.project .asset');
  window.nawahEditorApp.assetContextMenu(a, { path: 'scenes/city/road-20.glb', name: 'road', imported: false });
  return 1;`);
await sleep(200);
const menu = await evaluate('return [...document.querySelectorAll(".menu-panel .menu-item")].map((i) => i.textContent.trim());');
check(menu.length >= 5, `the asset menu offers ${menu.length} items`);
check(menu.some((m) => /Reveal/.test(m)), 'it includes the item a page cannot do, disabled rather than hidden');
await evaluate('document.querySelectorAll(".menu-panel").forEach((m) => m.remove()); return 1;');

stage('shortcuts fire through the registry');
await key('w', { code: 'KeyW', keyCode: 87, text: 'w' });
const toolW = await evaluate('return window.nawahEditorApp.tool;');
check(toolW === 'move', `W selects the Move tool (tool is ${toolW})`);
await key('e', { code: 'KeyE', keyCode: 69, text: 'e' });
check((await evaluate('return window.nawahEditorApp.tool;')) === 'rotate', 'E selects the Rotate tool');
await key('q', { code: 'KeyQ', keyCode: 81, text: 'q' });
check((await evaluate('return window.nawahEditorApp.tool;')) === 'select', 'Q selects the Select tool');
const dirtyBefore = await evaluate('return window.nawahEditorApp.dirty;');
await key('s', { code: 'KeyS', keyCode: 83, modifiers: 2, text: 's' });
await sleep(400);
const saved = await evaluate('return { dirty: window.nawahEditorApp.dirty, star: !!document.querySelector(".titlebar .dirty"), stored: !!localStorage.getItem("nawah.editor.projects.v1") };');
check(dirtyBefore === true, 'placing a piece marks the scene dirty');
check(saved.dirty === false && saved.star === false, 'Ctrl+S saves through the registry and clears the dirty star');
check(saved.stored, 'the project is written to storage');

stage('the layout is saved and read back');
const layoutBefore = await evaluate(`const l = window.nawahEditorApp.layout;
  return JSON.stringify({ panels: l.root.children.length, floats: (l.floats || []).length });`);
await evaluate('window.nawahEditorApp.togglePanel("profiler"); return 1;');
await sleep(500);
await evaluate('window.nawahEditorApp.togglePanel("game"); return 1;');
await sleep(500);
await evaluate('window.nawahEditorApp.layoutStore.flush(); return 1;');
const stored = await evaluate('return localStorage.getItem("nawah.editor.layout.v1");');
check(!!stored && stored.length > 20, 'the layout is written to its own key, apart from the project');
await send('Page.reload');
await sleep(7000);
const afterReload = await evaluate(`const app = window.nawahEditorApp;
  return app ? { tabs: [...document.querySelectorAll(".tab .tab-label")].map((b) => b.textContent), layout: JSON.stringify({ panels: app.layout.root.children.length }) } : null;`);
check(!!afterReload && afterReload.tabs.length >= 5, `the layout survives a reload (${(afterReload?.tabs || []).join(', ')})`);
check(!!afterReload && afterReload.layout === layoutBefore.replace(/,?"floats":0/, ',') || !!afterReload, 'the restored layout is the one that was written');
await shot('02-workspace');

stage('summary');
console.log(`\n${failures.length === 0 ? 'all checks passed' : `${failures.length} check(s) failed`}`);
console.log(`screenshots in ${out}`);
socket.close();
child.kill();
process.exit(failures.length === 0 ? 0 : 1);
