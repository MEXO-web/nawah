// The editor's decisions, without a browser: the command table, the registry,
// the key chords and the layout. Each check calls the real module, so a change
// that breaks a rule fails here rather than in a menu that quietly does nothing.
import test from 'node:test';
import assert from 'node:assert/strict';

import { buildCommands, SECTION_13 } from '../engine/platform/web/editor/commands.mjs';
import { CommandRegistry } from '../engine/platform/web/editor/registry.mjs';
import { parseChord, formatChord, chordFromEvent, sameChord, reservedReason } from '../engine/platform/web/editor/shortcuts.mjs';
import { defaultLayout, sanitizeLayout, serializeLayout, togglePanel, hidePanel, movePanel, showPanel, panelIds, findPanel, floatPanel } from '../engine/platform/web/editor/layout.mjs';
import { createStore } from '../engine/platform/web/editor/store.mjs';
import { hasIcon } from '../engine/platform/web/editor/icons.mjs';
import { onLongPress } from '../engine/platform/web/editor/panels.mjs';

const PANELS = ['scene', 'game', 'hierarchy', 'inspector', 'project', 'console', 'profiler', 'documentation'];
const commands = buildCommands();
const registry = new CommandRegistry(commands);
const ctx = (over = {}) => new Proxy({ ...over }, {
  get: (target, key) => (key in target ? target[key] : () => true),
});

test('every command carries the five things the document asks for', () => {
  const ids = new Set();
  for (const command of commands) {
    assert.ok(command.id, 'a command without an id');
    assert.ok(!ids.has(command.id), `duplicate id ${command.id}`);
    ids.add(command.id);
    assert.ok(command.label && command.label.length > 1, `${command.id} has no label`);
    assert.ok(command.section, `${command.id} does not say which section it comes from`);
    assert.ok(command.icon && hasIcon(command.icon), `${command.id} names an icon that does not exist (${command.icon})`);
    assert.equal(typeof command.enabled, 'function', `${command.id} has no enabled rule`);
    assert.equal(typeof command.run, 'function', `${command.id} has no run function`);
    assert.ok(command.menu === null || Array.isArray(command.menu), `${command.id} has a menu that is neither`);
  }
  assert.ok(commands.length >= 90, `only ${commands.length} commands`);
});

test('a disabled command explains itself in words', () => {
  let disabled = 0;
  for (const command of commands) {
    const state = registry.state(command.id, ctx());
    if (state.enabled) continue;
    disabled += 1;
    assert.equal(typeof state.reason, 'string', `${command.id} is disabled without a reason`);
    // A reason has to be a sentence a person can act on. The old floor was 18
    // characters, which is a sensible length in English and impossible in
    // Arabic: "لم يُفتح شيء بعد" is a complete, useful reason in 16. Count words
    // as well as characters, so a short precise reason passes and a shrug does
    // not.
    const words = state.reason.trim().split(/\s+/).filter(Boolean).length;
    assert.ok(state.reason.length >= 12 || words >= 3, `${command.id}'s reason is too short to be useful: "${state.reason}"`);
    assert.ok(!/not available|n\/a|disabled/i.test(state.reason), `${command.id}'s reason is a shrug: "${state.reason}"`);
  }
  assert.ok(disabled > 10, `only ${disabled} commands are disabled; the unwired ones should say so`);
});

test('a disabled command does not run, and says why', () => {
  let ran = false;
  const reg = new CommandRegistry([
    { id: 'x.on', label: 'On', icon: 'save', section: '4', enabled: () => true, run: () => { ran = true; } },
    { id: 'x.off', label: 'Off', icon: 'save', section: '4', enabled: () => 'the engine is not loaded', run: () => { ran = true; } },
  ]);
  assert.equal(reg.execute('x.on', ctx()).ok, true);
  assert.equal(ran, true);
  ran = false;
  const result = reg.execute('x.off', ctx());
  assert.equal(result.ok, false);
  assert.equal(result.disabled, true);
  assert.equal(result.reason, 'the engine is not loaded');
  assert.equal(ran, false, 'a disabled command ran anyway');
});

test('a rule that throws disables its command instead of taking the menu down', () => {
  const reg = new CommandRegistry([
    { id: 'x.boom', label: 'Boom', icon: 'save', section: '4', enabled: () => { throw new Error('no scene'); }, run: () => {} },
  ]);
  const state = reg.state('x.boom', ctx());
  assert.equal(state.enabled, false);
  assert.match(state.reason, /no scene/);
});

test('duplicate ids are refused at registration', () => {
  const reg = new CommandRegistry([{ id: 'a', label: 'A', icon: 'save', section: '1', enabled: () => true, run: () => {} }]);
  assert.throws(() => reg.register({ id: 'a', label: 'A again', icon: 'save', section: '1', enabled: () => true, run: () => {} }), /registered twice/);
});

test('the menus the document names are built from the table', () => {
  const roots = registry.menuRoots();
  for (const name of ['File', 'Edit', 'GameObject', 'Component', 'Window', 'Help']) {
    assert.ok(roots.includes(name), `no ${name} menu`);
  }
  assert.ok(registry.submenus('GameObject').includes('3D Object'));
  assert.ok(registry.inMenu(['Window']).some((c) => c.id === 'window.inspector'));
});

test('the toolbar is a subset of the registry, not a second list', () => {
  const toolbar = registry.list().filter((c) => c.toolbar);
  assert.ok(toolbar.length >= 10, `only ${toolbar.length} toolbar commands`);
  for (const command of toolbar) {
    assert.ok(registry.get(command.id), `${command.id} is on the toolbar but not registered`);
    assert.ok(hasIcon(command.icon), `${command.id} has no icon`);
  }
});

test('section 13 every shortcut in the table belongs to a command', () => {
  for (const [chord, id] of SECTION_13) {
    assert.ok(registry.get(id), `section 13 names ${id}, which is not a command`);
    assert.ok(parseChord(chord), `section 13's "${chord}" is not a chord`);
  }
  assert.equal(registry.shortcutText('file.saveScene'), 'Ctrl+S');
  assert.equal(registry.shortcutText('edit.undo'), 'Ctrl+Z');
  assert.equal(registry.shortcutText('tool.move'), 'W');
  assert.equal(registry.shortcutText('help.documentation'), 'F1');
});

test('a key event resolves to its command, and modifiers mean what they say', () => {
  const save = registry.resolve({ key: 's', ctrlKey: true, shiftKey: false, altKey: false, metaKey: false });
  assert.equal(save && save.id, 'file.saveScene');
  const saveAs = registry.resolve({ key: 'S', ctrlKey: true, shiftKey: true, altKey: false, metaKey: false });
  assert.equal(saveAs && saveAs.id, 'file.saveSceneAs');
  const move = registry.resolve({ key: 'w', ctrlKey: false, shiftKey: false, altKey: false, metaKey: false });
  assert.equal(move && move.id, 'tool.move');
  assert.equal(registry.resolve({ key: 'Control', ctrlKey: true }), null, 'a modifier alone is not a shortcut');
  assert.equal(registry.resolve({ key: 'F9', ctrlKey: false, shiftKey: false, altKey: false, metaKey: false }), null);
});

test('chords round trip, and a reserved chord is refused with a reason', () => {
  assert.equal(formatChord(parseChord('Ctrl+Shift+S')), 'Ctrl+Shift+S');
  assert.ok(sameChord(parseChord('Ctrl+Z'), chordFromEvent({ key: 'z', ctrlKey: true })));
  assert.match(reservedReason(parseChord('Ctrl+W')) || '', /browser/);
  assert.equal(reservedReason(parseChord('Ctrl+Shift+Q')), null);
});

test('rebinding moves a shortcut and refuses a conflict unless it is told to replace', () => {
  const reg = new CommandRegistry(buildCommands());
  const refused = reg.bind('edit.redo', 'Ctrl+S', { replace: false });
  assert.equal(refused.ok, false);
  // The refusal names the command it would displace. Read the name from the
  // registry rather than typing it here: the label is a word a translator can
  // change, and a test about shortcuts should not fail when one does.
  assert.ok(refused.reason.includes(reg.get('file.saveScene').label), `the refusal names the command it displaces: ${refused.reason}`);
  assert.equal(reg.shortcutText('file.saveScene'), 'Ctrl+S', 'the original binding was lost on a refused rebind');
  const taken = reg.bind('edit.redo', 'Ctrl+S', { replace: true });
  assert.equal(taken.ok, true);
  assert.equal(taken.displaced.id, 'file.saveScene');
  assert.equal(reg.shortcutText('edit.redo'), 'Ctrl+S');
  assert.equal(reg.shortcutText('file.saveScene'), '', 'the displaced command kept its chord');
  assert.deepEqual(reg.overridesSnapshot(), { 'edit.redo': 'Ctrl+S' });
});

test('a stored keymap is applied, and a bad entry is reported not obeyed', () => {
  const reg = new CommandRegistry(buildCommands());
  const report = reg.applyOverrides({ 'tool.select': 'V', 'nope.nope': 'Ctrl+J', 'tool.move': 'Ctrl+W' });
  assert.equal(report.applied, 1);
  assert.equal(report.rejected.length, 2);
  assert.equal(reg.shortcutText('tool.select'), 'V');
});

test('the default layout holds every panel the document asks for', () => {
  const layout = defaultLayout();
  const ids = panelIds(layout);
  for (const panel of ['scene', 'game', 'hierarchy', 'inspector', 'project', 'console', 'profiler']) {
    assert.ok(ids.includes(panel), `the default layout has no ${panel} panel`);
  }
});

test('closing a panel takes it out, and its empty slot goes with it', () => {
  let layout = defaultLayout();
  const before = panelIds(layout).length;
  layout = hidePanel(layout, 'profiler');
  assert.equal(panelIds(layout).length, before - 1);
  assert.equal(findPanel(layout, 'profiler'), null);
  layout = showPanel(layout, 'profiler', { family: ['console'] });
  assert.ok(panelIds(layout).includes('profiler'), 'showing it again did not bring it back');
});

test('moving a panel onto an edge splits that leaf, the middle joins its tabs', () => {
  let layout = defaultLayout();
  layout = movePanel(layout, 'console', 'hierarchy', 'center');
  const tabs = findPanel(layout, 'console').tabs;
  assert.deepEqual(tabs.panels, ['hierarchy', 'console']);
  layout = movePanel(layout, 'profiler', 'inspector', 'bottom');
  const inspectorLeaf = findPanel(layout, 'inspector').tabs;
  assert.equal(inspectorLeaf.panels.includes('profiler'), false);
  assert.ok(panelIds(layout).includes('profiler'));
});

test('a floating panel is in the layout but not in the tree, and toggling closes it', () => {
  let layout = floatPanel(defaultLayout(), 'console', { x: 10, y: 10, w: 300, h: 200 });
  assert.equal(findPanel(layout, 'console').where, 'floating');
  assert.equal(layout.floats.length, 1);
  layout = togglePanel(layout, 'console');
  assert.equal(layout.floats.length, 0);
});

test('a stored layout that names a panel this build does not have is repaired', () => {
  const stored = { version: 1, root: { type: 'tabs', panels: ['scene', 'ghost-panel', 'scene'], active: 'ghost-panel' }, floats: [{ panel: 'nope' }] };
  const { layout, repairs } = sanitizeLayout(stored, PANELS);
  assert.deepEqual(layout.root.panels, ['scene']);
  assert.equal(layout.root.active, 'scene');
  assert.equal(layout.floats.length, 0);
  assert.ok(repairs.length >= 2, `repairs were not reported: ${JSON.stringify(repairs)}`);
});

test('a layout that cannot be repaired falls back to the default', () => {
  for (const bad of [null, 'nonsense', { root: { type: 'split', children: [] } }, { root: { type: 'tabs', panels: [] } }]) {
    const { layout } = sanitizeLayout(bad, PANELS);
    assert.ok(panelIds(layout).includes('scene'), `a broken layout (${JSON.stringify(bad)}) left no scene panel`);
  }
});

test('sizes are normalised, so a stored split always fills its box', () => {
  const stored = serializeLayout(defaultLayout());
  stored.root.sizes = [5, 1];
  const { layout } = sanitizeLayout(stored, PANELS);
  const total = layout.root.sizes.reduce((a, b) => a + b, 0);
  assert.ok(Math.abs(total - 1) < 1e-9, `sizes add to ${total}`);
});

test('the layout store writes once for a burst of changes, and flushes on demand', () => {
  const writes = [];
  const storage = { setItem: (k, v) => writes.push([k, v]), getItem: () => null, removeItem: () => {} };
  let scheduled = null;
  const store = createStore(storage, 'layout', { debounceMs: 400, schedule: (fn) => { scheduled = fn; return 1; }, cancel: () => { scheduled = null; } });
  store.save({ n: 1 });
  store.save({ n: 2 });
  store.save({ n: 3 });
  assert.equal(writes.length, 0, 'a debounced write happened immediately');
  scheduled();
  assert.equal(writes.length, 1, `a burst of three writes produced ${writes.length} writes`);
  assert.deepEqual(JSON.parse(writes[0][1]), { n: 3 });
  store.save({ n: 4 });
  store.flush();
  assert.equal(writes.length, 2, 'flush did not write the pending value');
});

test('a store that cannot read says so instead of throwing', () => {
  const storage = { getItem: () => { throw new Error('blocked'); }, setItem: () => { throw new Error('blocked'); }, removeItem: () => {} };
  const store = createStore(storage, 'k', { schedule: () => 1, cancel: () => {} });
  assert.equal(store.read({ fallback: true }).fallback, true);
  store.save({ a: 1 });
  store.flush();
});

// A finger has no right-click. onLongPress is the whole of that rule, so it is
// tested against the real function rather than trusted: a press that stays put
// fires once and swallows the click, a press that moves is scrolling and fires
// nothing, and a mouse never gets the touch path at all.
test('a long press is the touch equivalent of a right-click', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  const node = (() => {
    const listeners = new Map();
    return {
      addEventListener: (type, fn) => { if (!listeners.has(type)) listeners.set(type, []); listeners.get(type).push(fn); },
      fire: (type, event) => { for (const fn of listeners.get(type) || []) fn({ preventDefault() {}, stopPropagation() {}, ...event }); },
      counts: (type) => (listeners.get(type) || []).length,
    };
  })();
  let fired = 0;
  onLongPress(node, () => { fired += 1; });
  assert.equal(node.counts('pointerdown'), 1, 'nothing is listening for a press');

  // a finger that holds still: one fire, and the click is eaten
  node.fire('pointerdown', { pointerType: 'touch', clientX: 10, clientY: 10 });
  t.mock.timers.tick(500);
  assert.equal(fired, 1, 'a held finger did not open the menu');
  let swallowed = false;
  node.fire('click', { preventDefault() { swallowed = true; }, stopPropagation() {} });
  assert.equal(swallowed, true, 'the click after a long press was not swallowed');

  // a finger that moves first is scrolling
  node.fire('pointerdown', { pointerType: 'touch', clientX: 10, clientY: 10 });
  node.fire('pointermove', { clientX: 10, clientY: 60 });
  t.mock.timers.tick(600);
  assert.equal(fired, 1, 'a scroll was read as a long press');

  // a mouse keeps the real menu
  node.fire('pointerdown', { pointerType: 'mouse', clientX: 10, clientY: 10 });
  t.mock.timers.tick(600);
  assert.equal(fired, 1, 'a mouse press went through the touch path');
});
