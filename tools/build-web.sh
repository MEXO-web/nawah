#!/bin/sh
# Build the WebAssembly page and assemble a folder you can serve as it is.
#
#   ./tools/build-web.sh            # build into build-web/, assemble dist/
#   ./tools/build-web.sh --serve    # ... and serve dist/ on http://localhost:8080
#
# Needs the Emscripten SDK on PATH (emcc). The model is not in the repo: copy the
# .glb you want into models/ first, or the page will load and report that it
# could not read it.
set -e

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

if ! command -v emcc >/dev/null 2>&1; then
    echo "emcc not found. Install the Emscripten SDK and source emsdk_env.sh first." >&2
    exit 1
fi

emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web -j

rm -rf dist
mkdir -p dist
cp build-web/index.html build-web/index.js build-web/index.wasm dist/
cp -r scenes dist/scenes
# Image-based lighting comes from the asset library; ship what it has.
if [ -d Assets/Library/HDRIs ]; then
    mkdir -p dist/Assets/Library
    cp -r Assets/Library/HDRIs dist/Assets/Library/
fi
mkdir -p dist/models
if ls models/*.glb >/dev/null 2>&1; then
    cp models/*.glb dist/models/
else
    echo "warning: no models/*.glb found; the page will report a load error" >&2
fi

echo "dist/ is ready: $(du -sh dist | cut -f1)"

if [ "$1" = "--serve" ]; then
    echo "serving http://localhost:8080"
    cd dist && exec python3 -m http.server 8080
fi
