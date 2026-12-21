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
cmake --build build-native -j"$(nproc)" --target nawah_tests
cd build-native
ctest --output-on-failure
