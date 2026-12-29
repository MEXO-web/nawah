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
status=0
NAWAH_SCENE=scenes/packed/corner.nawah NAWAH_WIDTH=320 NAWAH_HEIGHT=180 NAWAH_FRAMES=1 \
    NAWAH_STATIC=1 NAWAH_OUT="$out/frame" ./build-native/nawah_native 2> "$out/log" || status=$?
if [ "$status" != "0" ]; then
    echo "the engine could not draw the packed corner (exit $status). Its log:"
    sed 's/^/    /' "$out/log"
    # A scene whose models name files this repository does not carry fails here.
    # Say so in words; the check still fails - this only replaces silence with a
    # sentence, and a dependency gap gets its own exit code so the run can be read.
    if sh tools/explain-missing.sh "$out/log"; then exit 3; fi
    exit 1
fi
grep -q "70 model(s) loaded" "$out/log" || {
    echo "expected 70 models, got:"
    cat "$out/log"
    if sh tools/explain-missing.sh "$out/log"; then exit 3; fi
    exit 1
}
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

echo "--- a misaligned accessor is refused by name ---"
status=0
NAWAH_SCENE=tests/assets/misaligned.nawah NAWAH_WIDTH=64 NAWAH_HEIGHT=36 NAWAH_FRAMES=1 NAWAH_STATIC=1 \
    NAWAH_OUT="$out/align" ./build-native/nawah_native 2> "$out/align.log" || status=$?
[ "$status" = "1" ] || { echo "a misaligned accessor exited $status, expected 1"; exit 1; }
grep -q "not aligned for" "$out/align.log" || { echo "the misalignment was not named:"; cat "$out/align.log"; exit 1; }

echo "--- a renderer created and destroyed four times leaks nothing ---"
cmake --build build-native -j"$(nproc 2>/dev/null || echo 4)" --target nawah_leakloop > /dev/null
./build-native/nawah_leakloop scenes/packed/models/b00-brick-far.glb 4 > "$out/leak.log" 2>&1
# The census prints a header then one row per cycle. Every cycle has to report
# the same live texture count: a cache holds a fixed set, a leak grows.
counts=$(awk '/^cycle/{next} NF==6{print $2}' "$out/leak.log" | sort -u | tr '\n' ' ')
distinct=$(awk '/^cycle/{next} NF==6{print $2}' "$out/leak.log" | sort -u | wc -l)
[ "$distinct" = "1" ] || { echo "live texture count changed between cycles: $counts"; cat "$out/leak.log"; exit 1; }
echo "live textures across every cycle: $counts"

echo "runtime check passed"
