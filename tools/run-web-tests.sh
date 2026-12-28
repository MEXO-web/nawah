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

# Which build to serve: the one just compiled, or an artifact unpacked somewhere
# else, through --from. The bytes that ship have to be the bytes that are
# tested, and that only happens if the test can be pointed at the packed copy
# instead of at the tree it was built from.
src=build-web
while [ $# -gt 0 ]; do
    case "$1" in
        --from) src="${2:-}"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
if [ ! -f "$src/index.wasm" ]; then
    echo "no $src/index.wasm: run ./tools/build-web.sh first, or pass --from <unpacked artifact>" >&2
    exit 1
fi

tree=$(mktemp -d)
server=""
cleanup() {
    if [ -n "$server" ]; then kill "$server" 2>/dev/null || true; fi
    rm -rf "$tree"
}
trap cleanup EXIT

# The published layout, to the path: the site serves the page at
# /isla-web/nawah/ and the store at /isla-web/nawah-store/, and the page asks
# for the store with an absolute path. Serving the page from the server's root
# instead put the store at /nawah-store/ and every store request went to
# /isla-web/nawah-store/ - a 404 in a preview that looked like a broken page and
# was a broken harness. Two folders under one root, and the paths are the same
# as production.
site="$tree/isla-web"
page="$site/nawah"
store="$site/nawah-store"
mkdir -p "$page/scenes/city" "$page/scenes/street" \
         "$page/Assets/Library/Models/Vehicles/CarKit/Textures" \
         "$store/models"
cp "$src/index.html" "$src/index.js" "$src/index.wasm" "$page/"
# The editor's own modules and stylesheet: the page imports them, and a layout
# without them is a page that 404s its modules and dies at "engine did not
# become ready", which reads as a page failure and is a test failure.
cp -r engine/platform/web/editor "$page/editor"
# The whole scene folder: the page opens on a scene by default, and a layout
# missing that one file is a page that never becomes ready - which reads as a
# test failure and is a harness failure.
# `cp -r scenes "$page/scenes"` copies INTO the directory that mkdir just made,
# so the scene files landed at nawah/scenes/scenes/ and the page 404ed its own
# default scene: "engine did not become ready" over a page whose only fault was
# the harness. Copy the contents, not the directory.
cp -r scenes/. "$page/scenes/"
cp Assets/Library/Models/Vehicles/CarKit/*.glb "$page/Assets/Library/Models/Vehicles/CarKit/"
if compgen -G "Assets/Library/Models/Vehicles/CarKit/Textures/*.png" > /dev/null; then
    cp Assets/Library/Models/Vehicles/CarKit/Textures/*.png \
       "$page/Assets/Library/Models/Vehicles/CarKit/Textures/"
fi
# The store's catalogue and the one model the test places. Bounded, so a machine
# with no network fails in seconds rather than hanging the run.
have_store=1
if ! curl -sfL --max-time 8 -o "$store/manifest.json" \
    https://mexo-web.github.io/isla-web/nawah-store/manifest.json; then
    have_store=0
fi
if ! curl -sfL --max-time 8 -o "$store/models/poly-farmhouse.glb" \
    https://mexo-web.github.io/isla-web/nawah-store/models/poly-farmhouse.glb; then
    have_store=0
    # The round trip is about pieces coming back, not about which mesh they are:
    # a second catalogue piece stands in, and the run says so.
    cp scenes/city/road-20.glb "$store/models/poly-farmhouse.glb"
fi
if [ "$have_store" = "0" ]; then
    # A catalogue that names the file that is actually here, so the store opens
    # against this tree instead of 404ing its manifest.
    cat > "$store/manifest.json" <<'STANDIN'
{"schema": 1, "base": "", "count": 1,
 "note": "stand-in catalogue: this machine had no network",
 "models": [{"id": "StandIn", "name": "Stand-in building", "author": "-",
             "licence": "same as the engine", "file": "models/poly-farmhouse.glb",
             "thumbnail": ""}]}
STANDIN
    echo "no network: the store's catalogue and building are stand-ins, the round trip still runs" >&2
fi

port=$((8400 + RANDOM % 400))
(cd "$tree" && python3 -m http.server "$port" --bind 127.0.0.1 > /dev/null 2>&1) &
server=$!
sleep 2

url="http://127.0.0.1:$port/isla-web/nawah/"
if ! curl -sf -o /dev/null "$url/index.html"; then
    echo "the local server did not come up on $url" >&2
    exit 1
fi

# The preview is only a preview if the paths the page asks for answer here. Each
# of these is a URL the page itself requests; a 404 in this list is the harness
# lying about the build, so the run says which one and stops.
missing=0
for path in "/isla-web/nawah/" "/isla-web/nawah/index.js" "/isla-web/nawah/index.wasm" \
            "/isla-web/nawah-store/manifest.json" "/isla-web/nawah-store/models/poly-farmhouse.glb"; do
    code=$(curl -s -o /dev/null -w '%{http_code}' "http://127.0.0.1:$port$path")
    if [ "$code" != "200" ]; then
        echo "the preview 404s $path (HTTP $code): the tree does not match the published layout" >&2
        missing=1
    fi
done
if [ "$missing" = "1" ]; then
    exit 1
fi

node "$repo/tests/project_roundtrip.mjs" --url "$url" --out /tmp/nawah-web-tests
