#!/bin/sh
# Run the engine's tests.
#
#   bash tests/run_tests.sh --unit    the parts that need no GPU: JSON, glTF,
#                                     the scene format, the camera, the path
#   bash tests/run_tests.sh           the same, then the renderer end to end
#                                     through the offscreen EGL build
#
# Everything is generated into a temporary directory; nothing is committed but
# the sources of the tests themselves.
set -e

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

tmp=${TMPDIR:-/tmp}/nawah-tests
rm -rf "$tmp"
mkdir -p "$tmp"

echo "--- fixtures"
python3 tests/fixtures.py "$tmp"

echo "--- unit tests"
c++ -std=c++17 -O1 -g -Wall -Wextra -Iengine -Iengine/third_party/khronos \
    tests/test_nawah.cpp engine/asset/Json.cpp engine/asset/Gltf.cpp \
    engine/scene/SceneFile.cpp engine/scene/CameraPath.cpp engine/render/Camera.cpp \
    -o "$tmp/test_nawah"
NAWAH_FIXTURES="$tmp" "$tmp/test_nawah"

if [ "$1" = "--unit" ]; then
    exit 0
fi

echo "--- renderer (offscreen EGL)"
if ! cmake -S . -B "$tmp/build" -DCMAKE_BUILD_TYPE=Release >/dev/null 2>&1 ||
   ! cmake --build "$tmp/build" -j >/dev/null 2>&1; then
    echo "the offscreen build is not available here; unit tests only"
    exit 0
fi

cat > "$tmp/scene.nawah" <<EOF
name Test Scene
model $tmp/cube.glb
camera.position 2 1.5 3
camera.target 0 0 0
EOF
cat > "$tmp/bad.nawah" <<EOF
name Bad Scene
model $tmp/bad-view.glb
camera.position 2 1.5 3
camera.target 0 0 0
EOF

NAWAH_STATIC=1 NAWAH_FRAMES=2 NAWAH_WIDTH=160 NAWAH_HEIGHT=120 NAWAH_SCENE="$tmp/scene.nawah" \
    NAWAH_OUT="$tmp/frame" "$tmp/build/nawah_native" 2> "$tmp/good.log"
grep -q "2 triangles" "$tmp/good.log" || { echo "FAIL: the cube did not draw 2 triangles"; exit 1; }
test -s "$tmp/frame-0000.ppm" || { echo "FAIL: no frame was written"; exit 1; }
grep -q "ambient occlusion rebuilt" "$tmp/good.log" || { echo "FAIL: the occlusion pass did not run"; exit 1; }
echo "  ok    a valid scene draws and writes a frame"

NAWAH_STATIC=1 NAWAH_FRAMES=1 NAWAH_WIDTH=64 NAWAH_HEIGHT=48 NAWAH_SCENE="$tmp/bad.nawah" \
    NAWAH_OUT="$tmp/bad" "$tmp/build/nawah_native" 2> "$tmp/bad.log" || true
grep -q "runs past the end of the binary chunk" "$tmp/bad.log" || { echo "FAIL: a bad bufferView was not refused"; exit 1; }
echo "  ok    a malformed scene is refused instead of read"

echo
echo "all tests passed"
