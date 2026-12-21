#!/usr/bin/env node
// The command table as data, for a UI that is not this page.
//
//   node tools/export-commands.mjs > engine/platform/web/editor/commands.json
//
// The table in commands.mjs carries functions (the enabled rule and the run
// function). A phone's native UI cannot import a JavaScript function, so this
// writes what it can act on: the identity of every command, where it sits, its
// icon and chord, and what its enabled rule depends on, found by asking the rule
// itself in four situations rather than by reading the source.
import { writeFileSync } from 'node:fs';
import { buildCommands, SECTION_13 } from '../engine/platform/web/editor/commands.mjs';

// Four editors, each true only about one thing, so a rule that changes its
// answer between them is a rule about that thing.
const base = {
  hasProject: () => true, projects: () => [], recentProjects: () => [], scenes: () => [],
  dirty: () => false, canUndo: () => false, canRedo: () => false, clipboard: () => null,
  selection: () => ({ has: false, index: -1, count: 0, indices: [] }),
  pieceCount: () => 0, engineReady: () => true, assets: () => [],
};
const probes = {
  empty: { ...base },
  selection: { ...base, selection: () => ({ has: true, index: 0, count: 1, indices: [0] }), pieceCount: () => 1 },
  noProject: { ...base, hasProject: () => false },
  engineDown: { ...base, engineReady: () => false },
};
const ctxFor = (over) => new Proxy({ ...over }, {
  get: (target, key) => (key in target ? target[key] : () => true),
});

function ask(command, probe) {
  try {
    const verdict = command.enabled(ctxFor(probe));
    return verdict === true ? { enabled: true } : { enabled: false, reason: String(verdict) };
  } catch (error) {
    return { enabled: false, reason: `rule threw: ${error.message}` };
  }
}

const rows = buildCommands().map((command) => {
  const inEmpty = ask(command, probes.empty);
  const withSelection = ask(command, probes.selection);
  const noProject = ask(command, probes.noProject);
  const engineDown = ask(command, probes.engineDown);
  const dependsOn = [];
  if (inEmpty.enabled !== withSelection.enabled) dependsOn.push('selection');
  if (inEmpty.enabled !== noProject.enabled) dependsOn.push('project');
  if (inEmpty.enabled !== engineDown.enabled) dependsOn.push('engine');
  if (dependsOn.length === 0) dependsOn.push(inEmpty.enabled ? 'always' : 'never');
  return {
    id: command.id,
    label: command.label,
    menu: command.menu || null,
    section: command.section,
    icon: command.icon,
    shortcut: command.shortcut || null,
    group: command.group || null,
    toolbar: !!command.toolbar,
    submenu: command.submenu || null,
    enabled: inEmpty.enabled,
    reasonWhenDisabled: inEmpty.enabled ? null : inEmpty.reason,
    dependsOn,
    reasonWithSelection: !withSelection.enabled ? withSelection.reason : null,
  };
});

const document13 = SECTION_13.map(([chord, id, where]) => ({ chord, command: id, context: where }));
const out = {
  schema: 'nawah.commands/1',
  generatedFrom: 'engine/platform/web/editor/commands.mjs',
  note: 'The enabled rule is a function in the page. Here it is described by what it depends on and by the words it says when it says no, which is what a native UI needs to draw a disabled control honestly.',
  count: rows.length,
  commands: rows,
  section13: document13,
};
process.stdout.write(`${JSON.stringify(out, null, 2)}\n`);
