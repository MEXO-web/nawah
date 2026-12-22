# The interface document against what Nawah has — first pass

The document (21 sections, Arabic) is a specification for the editor and the
runtime UI. This is the honest map: what the engine already shows, what it does
not, and where the missing piece belongs. "Editor" is the web build in
`engine/platform/web/`; "runtime" is the same engine on Android
(`app/src/main/java/com/nawah/engine/EngineActivity.java` and the same `Nawah.h`).

| § | What it asks for | Nawah today | Where the gap closes |
|---|---|---|---|
| 0 | Editor on desktop first, runtime portable | One page for both; the page had no desktop face | `shell.html` now mounts the editor on a fine pointer ≥900 px, keeps the hub/bar on a phone |
| 1 | Splash, launcher, new-project dialog, tour, screen states | A boot spinner and a hub with one scene card | `editor/editor.mjs`: splash with real checks, launcher, New Project (name/template/units/renderer/folders), tour, error/upgrade states |
| 2 | Workspace regions, dockable panels, saved layout | No panels at all; one canvas and a bar | `editor/layout.mjs` + `chrome.mjs`: split/tab/float tree, drag to dock, splitters, layout in its own storage key, Reset Layout |
| 3 | Menus with every command, each with icon, shortcut, enabled state + reason | None | `editor/commands.mjs`: 97 commands, sections 3.1–3.5, built into the bar |
| 4 | Toolbar: tools, space, pivot, snap steps, play/pause/step/build | A piece bar (place/nudge/turn/snap/modes) | `editor/commands.mjs` toolbar group + `chrome.mjs` toolbar; Q/W/E/R/T, snap, angle snap, play/pause/step wired |
| 5 | Hierarchy: tree, search, drag-reparent, multi-select | The scene's node list exists in C++ but nothing shows it | Panel reads `NawahPieceCount`/`NawahNodeName`; search done; drag-reparent and multi-select **not done** |
| 6 | Inspector: transform, component cards, units, validation | Nothing | Panel edits position/rotation/scale and mode through `NawahSetPieceTransform`; collider/script cards show their reason |
| 7 | Project browser: folders, assets, drag into scene | Only the page's own project list | Panel lists scenes, catalogue pieces, imported .glb; drag-into-viewport **not done** |
| 8 | Console + profiler | Console lines only in the browser's console | Panel captures engine stderr; profiler shows mean/P95/P99/1% low from sampled frame rate |
| 9 | Runtime UI tree, widgets, button states, game menus | Nothing | Runtime work: Android and the page share the engine, so the widget tree belongs in `engine/` and both faces draw it. **Not started** |
| 10 | Quest/mission data model and events | Nothing | Runtime, engine-side data (`engine/quest/`), shown by the HUD on both platforms. **Not started** |
| 11 | Input actions, devices, dead zones, composites | Direct key handling in the page and the platform layers | Runtime + editor: `engine/input/` with an action map; the editor's Input Debugger panel (§3.5) reads it. **Not started** |
| 12 | Rebinding and conflict resolution | Nothing | Follows §11; the editor's Preferences already rebinds **editor** shortcuts with swap/replace/cancel |
| 13 | Editor shortcuts | Q/W/E/R, F, Delete, Ctrl+S do nothing or are hardcoded | All bound through the registry; the table in Preferences rebinds them |
| 14 | Icon set, fixed names, accessible labels | Emoji and text buttons | `editor/icons.mjs`: named SVG set on a 24 grid, labels on every button |
| 15 | UI element tree, layout/paint/hit-test inside the engine | None: the UI is HTML in the page | Runtime UI (§9) is the place for it; the editor keeps HTML for now |
| 16 | Input → game binding API | `NawahInputMove/Look/Recenter` are called straight from JS | Belongs with §11 |
| 17 | Settings persistence with schema and migration | Projects in localStorage, no schema | Project store has `schemaVersion` and an upgrade path with a backup; keymap/layout/prefs are separate keys |
| 18 | Accessibility, RTL, localisation | The page is Arabic and RTL; the editor is LTR | Editor is LTR with English labels; RTL and translation keys **not done** |
| 19 | UI tests | Page tests exist (`tests/project_roundtrip.mjs`) | `tests/editor_core.test.mjs` (21 checks, node) + `tests/editor_page.mjs` (real build in Chrome) |
| 20 | Definition of done | — | See "what is still a stub" in the report; every disabled command carries its reason |
| 21 | Order of work | — | 1 (window/docking/theme) and 2 (menus/registry/shortcuts) are this increment; 3 is partly here (hierarchy/inspector) |
