#!/usr/bin/env bash
# Run the engine's tests on this machine, the same way CI does.
#
#   ./tools/run-tests.sh
#
# The tests call the engine's own placement code - the queue, the cursor step,
# the building rule - so they need no window, no GL driver and no assets. A
# change that brings a fault back fails here, which is the point of them.
set -euo pipefail

cd "$(dirname "$0")/.."

cmake -B build-native -DCMAKE_BUILD_TYPE=Release
# Every test target is named here. A target that exists but is never built is a
# test that never runs, and ctest would call it missing rather than failing.
cmake --build build-native -j"$(nproc)" --target nawah_tests nawah_editor_tests nawah_paths_tests nawah_scene_tests
(cd build-native && ctest --output-on-failure)

# The editor's own decisions, without a browser: the command table, the registry,
# the key chords and the layout. They run anywhere node does.
# Every editor module has to parse before anything can use it. A missing comma in
# a module object is a syntax error that only shows up when the page imports it,
# and the page shows it as "the editor did not start", which is how a one-character
# slip took the whole editor off the live site for a few minutes.
for module in engine/platform/web/editor/*.mjs; do
    node --check "$module" || { echo "syntax error in $module"; exit 1; }
done

node --test tests/editor_core.test.mjs

# The page's own tests, against a local copy of the build. They need a web build
# to exist; without one they say so rather than passing quietly.
if [ -f build-web/index.wasm ]; then
    ./tools/run-web-tests.sh
else
    echo "web tests skipped: no build-web/index.wasm (run ./tools/build-web.sh)"
fi
