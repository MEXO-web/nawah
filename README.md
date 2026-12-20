# نواة (Nawah)

محرك ألعاب بنتبناه من الأول، خطوة بخطوة، مشروع منفصل تمامًا عن لعبة Sarabium. الاسم
**نواة**، والـ namespace في الكود `nawah`.

الفكرة إن المحرك يتكتب بإيدينا من الصفر، ناخد اللي يعجبنا من Unity ومن RAGE، ونفهم كل
سطر بنكتبه. مش بنستعمل raylib ولا أي مكتبة محرك جاهزة، ومفيش مكتبة رياضيات برضه:
المصفوفات والمتجهات مكتوبة هنا في `engine/math/Math.h`.

المنصة المستهدفة **OpenGL ES 3**: المتصفح (WebGL2) والأندرويد، ومعاهم هدف ثالث
بينتج صور على الجهاز نفسه من غير متصفح، عشان الكود يتفحص قبل ما يتبني للويب.

---

# Nawah

A game engine written by hand: OpenGL ES 3, no engine library, no maths library.
The maths, the glTF reader, the renderer and the frame loop are all in this repo.

It started as a spinning cube. It now loads a real city.

## What works today (phase 2)

* **glTF 2.0 loading** — `.glb` files: nodes and their transforms, meshes with
  indexed triangles, metallic-roughness materials with a base-colour texture,
  images embedded in the binary chunk. Accessors that are interleaved are
  repacked once; identical vertex arrays shared by several material parts are
  uploaded once. The reader refuses what it does not implement (Draco, sparse
  accessors, external buffers) by name instead of drawing garbage.
* **A camera you can fly** — WASD/QE, mouse drag or pointer lock, shift to
  sprint, R to go back to where the scene started, two-finger drag on a phone.
* **Lighting that reads** — one directional sun with a GGX specular term, a
  hemisphere ambient, an sRGB pipeline, ACES tone mapping, a sky gradient with a
  sun disc, and distance haze tinted by the sky so the horizon has no seam.
* **A Hub that does something** — the first screen reports the real scene, the
  real triangle count, the real load time, the real frame rate, and the camera
  position; it opens the scene, recenters the camera and reloads. The numbers
  come from the engine through `NawahStats`, not from the page.
* **Two builds that are checked** — WebAssembly in a browser, and an offscreen
  EGL renderer that writes PPM frames so the C++ can be looked at on its own.

The proof model is Dallas City: 356,776 triangles and six 2048px textures in one
51 MB `.glb`. It loads in about 2.3 s in the browser and draws in six calls.

## Build

**Web** (needs the [Emscripten SDK](https://emscripten.org) on `PATH`):

```sh
./tools/build-web.sh          # builds build-web/, assembles dist/
./tools/build-web.sh --serve  # ... and serves dist/ on http://localhost:8080
```

`dist/` is a plain folder: `index.html`, `index.js`, `index.wasm`, `scenes/`,
and `models/` only if you copied a `.glb` in yourself. Serve it over HTTP (a `file://` page cannot fetch the model) and open
it on a phone or a desktop browser.

Status, honestly: the page boots, fetches the scene, every model and every
texture with 200s, and then never reports itself ready; the engine also logs
"could not load the scene over HTTP" for a file the server did serve. The
offscreen renderer draws the same scene correctly, so the defect is in the web
file loading, not in the scene. It is the next thing to fix; until it is, the
browser build is a build, not a viewer.

**Offscreen** (needs EGL and GLESv2, works on Mesa's software rasteriser):

```sh
cmake -S . -B build-native && cmake --build build-native -j
NAWAH_OUT=/tmp/frame NAWAH_FRAMES=60 ./build-native/nawah_native
```

It writes `frame-000.ppm` … and exits. `NAWAH_WIDTH`, `NAWAH_HEIGHT`,
`NAWAH_STATIC=1` and `NAWAH_SCENE` are also read.

**Android**: `build.gradle` and `engine/platform/android/` are unchanged from
phase 1 and have not been built since the platform interface grew two methods
(`LoadFile`, `GetInput`); the base class gives them no-op defaults, so it should
still compile, but it has not been run.

## What a fresh clone opens

The default scene is `scenes/packed/corner.nawah`: a corner of the real street
with the junction at its far end, built from the same kit as the full street and
carrying its own copy of the textures it uses. Clone, build, run, nothing else:

```sh
cmake -S . -B build-native && cmake --build build-native -j
NAWAH_OUT=/tmp/frame NAWAH_STATIC=1 NAWAH_FRAMES=1 ./build-native/nawah_native
```

`NAWAH_SCENE=scenes/street-real.nawah` opens the full street. The page reads the
same choice from its query string (`index.html?scene=...`); that path is written
but not yet exercised, because the page does not finish loading (see below).

The packed corner is 8.9 MB: 23 kit models (2.1 MB) and 28 textures resampled to
512 px (7.0 MB). It is generated, not hand-edited:

```sh
./tools/pack-scene.py --scene scenes/street-real.nawah --out scenes/packed \
    --name corner --z-min 80 --z-max 152 --camera "2.45 1.72 85.0 1.60 2.20 142.0"
```

## When a file is missing

The street scenes take their textures from `Assets/Library`, which is part of
this repository (33 files, 274 MB for the whole street). A model or a texture
that is not there does not stop the engine, and it does not pass quietly either:
the load finishes, then one block names every missing file with the path it was
expected at and what to do about it, the page shows the same block, and the
process exits **2**. Exit **1** means the engine could not start at all.

## Scenes

A scene is a text file (`scenes/street-real.nawah`), one setting per line, `#`
for comments. Unknown keys are an error, so a typo cannot silently do nothing.

```
name Street Real
model scenes/lib/ground.glb
material.detail asphalt 6.0 0.45
texture.maxSize 512
model scenes/street/kerb-pavement-20.glb at 5.5 0 10
camera.position 2.45 1.72 31.0
camera.target 1.20 2.30 110.0
camera.fov 58
light.direction 0.494 -0.42 -0.761
light.color 1.0 0.94 0.85
light.intensity 11.0
sky.zenith 0.10 0.24 0.60
sky.horizon 0.62 0.68 0.76
sky.ground 0.10 0.10 0.10
sky.fog 0.0011
```

Leave out the camera and the engine frames the models' bounds instead. `models/`
is not committed: the old city demo's `.glb` lives with the project that
produces it, so a scene that names `models/` needs that file copied in.

## Files

```
engine/main.cpp                 the frame loop, and the C entry points the page reads
engine/asset/Json.*             a small JSON reader
engine/asset/Gltf.*             the glTF 2.0 / GLB reader
engine/render/Renderer.*        programs, sky, the draw loop, the shading model
engine/render/Model.*           the GPU side of a loaded file
engine/render/{Mesh,VertexBuffer,Texture,Shader}.*
engine/render/Camera.*          a free camera
engine/scene/Scene.*            camera, light and sky; no GPU knowledge
engine/scene/SceneFile.*        the scene text format
engine/platform/web/            Emscripten: canvas, WebGL2 context, HTTP file loading
engine/platform/native/         EGL offscreen: renders frames to PPM
engine/platform/android/        EGL window surface (phase 1, not rebuilt since)
engine/platform/web/shell.html  the Project Hub page
engine/third_party/             stb_image (public domain), Khronos GLES/EGL headers
tools/pack-scene.py             pack a scene so it opens with no asset library
tools/build-web.sh              build + assemble dist/
tools/check-web.mjs             headless check: loads the page, drives it, reports
```

## Choices worth knowing about

* **Own GLB reader + stb_image** instead of tinygltf. The subset a static world
  needs is small, and the reader is where a real engine learns what it wants.
  `tinygltf` would have brought `json.hpp` (25k lines) and its own conventions
  for the same job. stb_image is one public-domain header and writes the JPEG and
  PNG decoding that would be silly to hand-roll.
* **The platform interface grew instead of being restructured.** Reading a file
  and knowing what the player wants are OS jobs, so they became two more virtual
  methods with defaults; the renderer, the scene and the loop stayed as they were,
  and the offscreen renderer was added as a third implementation.
* **The Hub is a panel, not an editor yet.** It shows real state and opens the
  scene. Editing objects, a hierarchy that changes things and a save button are
  the next step, not something to fake now.

## Not there yet

Shadows, image-based lighting from an HDRI, physics, world streaming, animation
and skinning, audio, an editor that edits. In that order.
