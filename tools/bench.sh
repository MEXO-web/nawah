#!/bin/sh
# Build the engine and measure one scene, the same way every time.
#
#   ./tools/bench.sh                       # desktop build + the packed corner
#   NAWAH_SCENE=scenes/empty.nawah ./tools/bench.sh
#
# A number is only worth comparing to another number taken the same way: the
# same scene, the same resolution, the same camera step, the same frame count.
# So all of that lives here, in one file, and the output is one block a person
# can paste beside the previous run's block.
#
# What it prints, per frame and as a mean: frame time, draw calls, triangles,
# and whether the two expensive passes - the shadow map and the ambient
# occlusion - were rebuilt or reused. A frame that reuses them is the point of
# the caching work; a summary that only says "60 fps" cannot show it.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

scene=${NAWAH_SCENE:-scenes/packed/corner.nawah}
width=${NAWAH_WIDTH:-320}
height=${NAWAH_HEIGHT:-180}
frames=${NAWAH_FRAMES:-5}
fps=${NAWAH_FPS:-600}
build=${NAWAH_BUILD:-build-native}

if [ ! -x "$build/nawah_native" ]; then
    cmake -S . -B "$build" -DCMAKE_BUILD_TYPE=Release > /dev/null
    cmake --build "$build" -j"$(nproc 2>/dev/null || echo 1)" --target nawah_native > /dev/null
fi

out=$(mktemp -d)
echo "scene      $scene"
echo "size       ${width}x${height}, $frames frame(s), camera $fps steps/s"
NAWAH_SCENE="$scene" NAWAH_WIDTH="$width" NAWAH_HEIGHT="$height" NAWAH_FRAMES="$frames" \
    NAWAH_FPS="$fps" NAWAH_OUT="$out/f" "$build/nawah_native" 2> "$out/log" || true

grep -E "ready in|texture cache|uploaded .* draw" "$out/log" | tail -3 || true
echo "--- frames ---"
grep -E "^bench: frame|^nawah: passes:" "$out/log" | paste - - 2>/dev/null || grep -E "^bench: frame|^nawah: passes:" "$out/log"
echo "--- passes ---"
echo "shadow rebuilds: $(grep -c 'shadow map rebuilt' "$out/log" || true)"
echo "occlusion rebuilds: $(grep -c 'ambient occlusion rebuilt' "$out/log" || true)"
echo "occlusion reuses: $(grep -c 'ambient occlusion reused' "$out/log" || true)"
awk '/^bench: frame/ && $5 ~ /^[0-9.]+$/ { s += $5; n++; if (n == 1 || $5 < lo) lo = $5; if ($5 > hi) hi = $5 }
     END { if (n > 0) printf "frame time: mean %.1f ms, min %.1f ms, max %.1f ms over %d frames\n", s/n, lo, hi, n; else print "frame time: no frames measured" }' "$out/log"
rm -rf "$out"
