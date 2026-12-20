#!/bin/sh
# A runtime check, not a build check: make the engine draw a frame and look at
# what it drew. A workflow that only compiles cannot tell a working engine from
# one that renders nothing.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
out=$(mktemp -d)

cmake -S . -B build-native -DCMAKE_BUILD_TYPE=Release > /dev/null
cmake --build build-native -j"$(nproc 2>/dev/null || echo 4)" > /dev/null

echo "--- drawing the packed corner ---"
NAWAH_SCENE=scenes/packed/corner.nawah NAWAH_WIDTH=320 NAWAH_HEIGHT=180 NAWAH_FRAMES=1 \
    NAWAH_STATIC=1 NAWAH_OUT="$out/frame" ./build-native/nawah_native 2> "$out/log"
grep -q "70 model(s) loaded" "$out/log" || { echo "expected 70 models, got:"; cat "$out/log"; exit 1; }
test -s "$out/frame-0000.ppm" || { echo "no frame was written"; exit 1; }

python3 - "$out/frame-0000.ppm" <<'PY'
import sys
data = open(sys.argv[1], 'rb').read()
start = data.index(b'255\n') + 4
pixels = data[start:]
colours = {pixels[i:i + 3] for i in range(0, len(pixels), 3)}
print('distinct colours in the frame:', len(colours))
if len(colours) < 50:
    print('the frame is nearly one flat colour: nothing was drawn')
    sys.exit(1)
PY

echo "--- a scene that names a file that is not there ---"
printf 'name missing\nmodel scenes/does-not-exist.glb\n' > "$out/missing.nawah"
status=0
NAWAH_SCENE="$out/missing.nawah" NAWAH_WIDTH=64 NAWAH_HEIGHT=36 NAWAH_FRAMES=1 NAWAH_STATIC=1 \
    NAWAH_OUT="$out/m" ./build-native/nawah_native 2> "$out/m.log" || status=$?
[ "$status" = "1" ] || { echo "a scene with no loadable models exited $status, expected 1"; exit 1; }
grep -q "does-not-exist.glb" "$out/m.log" || { echo "the missing file was not named in the output"; exit 1; }

echo "runtime check passed"
