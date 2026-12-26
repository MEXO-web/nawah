#!/usr/bin/env bash
# Publish the engine to the public site the phone opens.
#
# The page opens the kit scene, packed: pack-scene.py copies the textures the kit
# models reach for in Assets/Library, at 512 px, next to the scene. That is what
# turns a scene that needs a 1.8 GB library into 11 MB of files, which is what a
# phone will actually download. The full street stays off the site on purpose:
# it is 205 MB.
#
#   ./tools/publish-web.sh
#
# Prints the URL at the end. Pages takes a minute or so to serve the new build.
set -euo pipefail

cd "$(dirname "$0")/.."
repo=$(pwd)
# Where inside gh-pages this build lands. A review build goes to nawah-test so it
# can be measured in a real browser without the live page changing under anyone.
dest="${NAWAH_PUBLISH_DIR:-nawah}"

. ~/emsdk/emsdk_env.sh >/dev/null 2>&1
cmake --build build-web -j4

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/scenes/street/tex" \
         "$work/Assets/Library/Textures/Asphalt/Asphalt022" \
         "$work/Assets/Library/Textures/Concrete/Concrete040" \
         "$work/Assets/Library/HDRIs"
# Which source this deploy came from, so a build can be tied to a commit without
# asking anyone. A reviewer with the published page can read this file and know
# exactly what they are looking at.
git -C "$repo" rev-parse --short HEAD > "$work/VERSION"
git -C "$repo" log -1 --format='%H %ci %s' >> "$work/VERSION"
cp build-web/index.html build-web/index.js build-web/index.wasm "$work/"
cp -r engine/platform/web/editor "$work/editor"
# The on-screen pad: one file, no build step. It hides itself in editor mode.
cp -r touch "$work/touch"
cp scenes/street-kit.nawah "$work/scenes/"
# The floor a new street stands on, and the scene that is only that floor.
cp scenes/floor.glb scenes/floor-grid.png "$work/scenes/"
# The walker's body: the scene names it, so the site has to carry it or the
# street loads with a node whose model is missing.
mkdir -p "$work/scenes/player"
cp scenes/player/*.glb "$work/scenes/player/"
# The people are the Quaternius characters with the animation library's clips
# merged in (tools/merge-clips.py); each body names its maps beside it, so the
# whole folder travels or the person loads as a white shape.
cp -r scenes/player/real "$work/scenes/player/"
cp scenes/empty.nawah "$work/scenes/"
# The manifest the store writes and the engine reads. One file, on the page, so
# Add-to-project fetches from the same list the store edits.
mkdir -p "$work/assets"
cp assets/manifest.json "$work/assets/"
# The scenes the people and traffic work ships: a scene that names a file the
# site does not carry opens on a 404 and looks like an engine fault.
cp scenes/street-life.nawah scenes/street-varied.nawah scenes/street-avenue.nawah scenes/GTA-V.nawah "$work/scenes/"
# The avenue scene names strips and textures under scenes/materials; a scene
# that names a file the site does not carry opens on a 404.
mkdir -p "$work/scenes/materials"
cp -r scenes/materials/. "$work/scenes/materials/"
cp scenes/street-life.lua scenes/street-varied.lua "$work/scenes/"
cp scenes/probe-car.nawah scenes/probe-person.nawah scenes/probe-facade.nawah scenes/probe-cars.nawah "$work/scenes/"
cp scenes/street/*.glb "$work/scenes/street/"
# The shop row names scenes/shop/*.glb; without this the street loads and the
# row is a set of nodes whose models 404.
mkdir -p "$work/scenes/shop"
cp scenes/shop/*.glb "$work/scenes/shop/"
cp Assets/Library/Textures/Asphalt/Asphalt022/*.png "$work/Assets/Library/Textures/Asphalt/Asphalt022/"
cp Assets/Library/Textures/Concrete/Concrete040/*.png "$work/Assets/Library/Textures/Concrete/Concrete040/"
# Every texture the street pieces reach for: a model whose map 404s does not
# draw at all, so a half-copied tex folder is a missing building.
cp -r scenes/street/tex/. "$work/scenes/street/tex/"
mkdir -p "$work/Assets/Library/Textures/Brick/Bricks101" \
         "$work/Assets/Library/Textures/Plaster/Plaster001" \
         "$work/Assets/Library/Textures/Stone/PolyHaven/stone_pavers" \
         "$work/Assets/Library/Textures/Metal/SheetMetal002"
cp Assets/Library/Textures/Brick/Bricks101/*.png "$work/Assets/Library/Textures/Brick/Bricks101/"
cp Assets/Library/Textures/Plaster/Plaster001/*.png "$work/Assets/Library/Textures/Plaster/Plaster001/"
cp Assets/Library/Textures/Stone/PolyHaven/stone_pavers/*.jpg Assets/Library/Textures/Stone/PolyHaven/stone_pavers/*.png "$work/Assets/Library/Textures/Stone/PolyHaven/stone_pavers/"
cp Assets/Library/Textures/Metal/SheetMetal002/*.png "$work/Assets/Library/Textures/Metal/SheetMetal002/"
# The pieces the placement bar offers, and the car it can place: a list that
# names a file the site does not carry is a button that does nothing.
mkdir -p "$work/scenes/city/tex" "$work/Assets/Library/Models/Vehicles/CarKit/Textures"
cp scenes/city/*.glb "$work/scenes/city/"
# The ground tiles name their maps beside them: road, pavement, dirt and sand
# each carry a colour, a normal and a roughness map. A tile that ships without
# them loads as a flat colour, which is exactly what this replaced.
cp scenes/city/tex/*.jpg "$work/scenes/city/tex/"
cp Assets/Library/Models/Vehicles/CarKit/*.glb "$work/Assets/Library/Models/Vehicles/CarKit/"
cp Assets/Library/Models/Vehicles/CarKit/Textures/colormap.png "$work/Assets/Library/Models/Vehicles/CarKit/Textures/"
# The piece bar offers a building, and a button that names a file the site does
# not carry is a button that does nothing. The packed set is small.
mkdir -p "$work/scenes/packed"
cp -r scenes/packed/models "$work/scenes/packed/"
[ -d scenes/packed/textures ] && cp -r scenes/packed/textures "$work/scenes/packed/"
cp Assets/Library/HDRIs/urban_street_01_2k.hdr "$work/Assets/Library/HDRIs/"

# A phone downloads the source pixels even though the engine samples them at
# 512: stone_pavers_nor_gl_4k.png is 80 MB of a map that is drawn at a fifth
# of that. Shrink the published copy, never the repository's originals.
python3 tools/shrink-textures.py --root "$work" --max-px 1024

# pack-scene.py writes the packed model paths relative to the directory it runs
# in, so it runs at the top of the published tree, not at the top of the repo.
(cd "$work" && python3 "$repo/tools/pack-scene.py" \
    --scene scenes/street-kit.nawah --out scenes/packed --name street-kit --max-size 512)

# The page's default scene is scenes/street-kit.nawah (see NAWAH_DEFAULT_SCENE in
# CMakeLists.txt); the packed copy goes there and the library copy comes out.
mv "$work/scenes/packed/street-kit.nawah" "$work/scenes/street-kit.nawah"
# The packed kit carries its own textures, but every other scene names the
# library maps by path. Deleting them here left shop-a..d, junction-4way and
# contact-shadow loading and then failing to draw: a model whose map 404s is
# a building missing from the street.
# Keep every model that any shipped scene or the piece catalogue names. The
# street-kit scene alone is not the whole story: the piece bar offers pieces the
# kit scene never mentions, and a piece the site does not carry is a button that
# does nothing and a model that silently fails to appear on the phone.
refs=$(mktemp)
cat "$work"/scenes/*.nawah "$work"/scenes/packed/*.nawah > "$refs" 2>/dev/null || true
grep -o 'scenes/[A-Za-z0-9_./-]*\.glb' engine/place/PieceCatalogue.cpp >> "$refs" || true
for model in $(ls "$work/scenes/street"); do
    [ -f "$work/scenes/street/$model" ] || continue
    grep -q "scenes/street/$model" "$refs" || rm -f "$work/scenes/street/$model"
done
rm -f "$refs"
du -sh "$work"

site=$(mktemp -d)
trap 'rm -rf "$work" "$site"' EXIT
git clone -q --depth 1 -b gh-pages https://github.com/MEXO-web/isla-web.git "$site"
rm -rf "${site:?}/$dest"
mkdir -p "$site/$dest"
cp -r "$work/." "$site/$dest/"
cd "$site"
git add -A "$dest"
git -c user.email=agent@instinct.com -c user.name="Instinct Agent" \
    commit -q -m "nawah web build: $(date +%Y-%m-%d\ %H:%M)"
git push -q origin gh-pages

echo "published: https://mexo-web.github.io/isla-web/$dest/"
