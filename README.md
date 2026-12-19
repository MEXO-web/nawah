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
`models/`. Serve it over HTTP (a `file://` page cannot fetch the model) and open
it on a phone or a desktop browser.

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

## Models are not in the repo

`models/*.glb` is ignored: the city is 51 MB and belongs with the project that
produces it. Copy `Assets/StreamingAssets/dallas_city_original_2048.glb` from
`MEXO-web/isla-city` into `models/`, or point a scene at any other `.glb`.

## Scenes

A scene is a text file (`scenes/dallas.nawah`), one setting per line, `#` for
comments. Unknown keys are an error, so a typo cannot silently do nothing.

```
name Dallas City
model models/dallas_city_original_2048.glb
camera.position 1200 380 1500
camera.target 0 60 0
camera.fov 55
light.direction -0.42 -0.70 -0.58
light.color 1.0 0.95 0.86
light.intensity 3.2
sky.zenith 0.16 0.30 0.58
sky.horizon 0.66 0.74 0.84
sky.ground 0.20 0.19 0.16
sky.fog 0.00005
```

Leave out the camera and the engine frames the model's bounds instead.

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
