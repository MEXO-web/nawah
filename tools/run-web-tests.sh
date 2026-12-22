#!/usr/bin/env bash
# Run the page's own tests against a local copy of the build, not the live site:
# the network makes a test slow and its failures somebody else's problem.
#
#   ./tools/run-web-tests.sh
#
# Needs build-web/ (./tools/build-web.sh), node, and Chrome on PATH. The store's
# building is fetched once if it is not already in the tree; without it the test
# says which piece it could not place rather than pretending it passed.
set -euo pipefail

cd "$(dirname "$0")/.."
repo=$(pwd)

if [ ! -f build-web/index.wasm ]; then
    echo "no build-web/index.wasm: run ./tools/build-web.sh first" >&2
    exit 1
fi

tree=$(mktemp -d)
server=""
cleanup() {
    if [ -n "$server" ]; then kill "$server" 2>/dev/null || true; fi
    rm -rf "$tree"
}
trap cleanup EXIT

# The published layout, so a path in the catalogue resolves the way it does on
# the site: the page inside a folder of its own, the store beside it.
mkdir -p "$tree/nawah/scenes/city" "$tree/nawah/scenes/street" \
         "$tree/nawah/Assets/Library/Models/Vehicles/CarKit/Textures" \
         "$tree/nawah-store/models"
cp build-web/index.html build-web/index.js build-web/index.wasm "$tree/nawah/"
# The editor's own modules and stylesheet: the page imports them, and a layout
# without them is a page that 404s its modules and dies at "engine did not
# become ready", which reads as a page failure and is a test failure.
cp -r engine/platform/web/editor "$tree/nawah/editor"
# The whole scene folder: the page opens on a scene by default, and a layout
# missing that one file is a page that never becomes ready - which reads as a
# test failure and is a harness failure.
# `cp -r scenes "$tree/nawah/scenes"` copies INTO the directory that mkdir just
# made, so the scene files landed at nawah/scenes/scenes/ and the page 404ed its
# own default scene: "engine did not become ready" over a page whose only fault
# was the harness. Copy the contents, not the directory.
cp -r scenes/. "$tree/nawah/scenes/"
cp Assets/Library/Models/Vehicles/CarKit/*.glb "$tree/nawah/Assets/Library/Models/Vehicles/CarKit/"
if compgen -G "Assets/Library/Models/Vehicles/CarKit/Textures/*.png" > /dev/null; then
    cp Assets/Library/Models/Vehicles/CarKit/Textures/*.png \
       "$tree/nawah/Assets/Library/Models/Vehicles/CarKit/Textures/"
fi
if [ ! -f "$tree/nawah-store/models/poly-farmhouse.glb" ]; then
    # Bounded: a machine with no network must fail in seconds, not hang the run.
    if ! curl -sfL --max-time 8 -o "$tree/nawah-store/models/poly-farmhouse.glb" \
        https://mexo-web.github.io/isla-web/nawah-store/models/poly-farmhouse.glb; then
        # The round trip is about pieces coming back, not about which mesh they
        # are: a second catalogue piece stands in, and the run says so.
        cp scenes/city/road-20.glb "$tree/nawah-store/models/poly-farmhouse.glb"
        echo "no network: the store's building is a stand-in, the round trip still runs" >&2
    fi
fi

port=$((8400 + RANDOM % 400))
(cd "$tree" && python3 -m http.server "$port" --bind 127.0.0.1 > /dev/null 2>&1) &
server=$!
sleep 2

url="http://127.0.0.1:$port/nawah/"
if ! curl -sf -o /dev/null "$url/index.html"; then
    echo "the local server did not come up on $url" >&2
    exit 1
fi

node "$repo/tests/project_roundtrip.mjs" --url "$url" --out /tmp/nawah-web-tests
