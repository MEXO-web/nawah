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

## What works today

Nawah is a street builder now, not a viewer. It opens on a plain light floor -
no photograph, no city from a file - and you put a street on it.

* **A street from clicks.** The bar offers six pieces: road, pavement, lane
  markings, car, building, lamp post. A click places one in front of the camera
  and the next lands beside it. Anything wide and deep is a building, and a
  building goes on the building line facing the road, alternating sides, so two
  clicks make a street rather than two sheds in a field. A road tile stays in
  the lane.
* **The piece you are about to move is the one with a ring on it.** Click a
  piece to select it, drag it along the ground, nudge it half a metre with the
  arrows, turn it 45 degrees either way, and snap it to the grid with محاذاة.
  Click the sky and nothing is selected.
* **Named streets, saved and portable.** A project has a name, is written to the
  browser on every change, and can be downloaded as one `.nawah.json` file and
  opened on another machine - the file carries the pieces and the name, nothing
  that belongs to one browser.
* **People who walk.** A glTF file with a skeleton and clips is posed on the
  GPU: the joint palette is rebuilt on the CPU every frame and uploaded per
  draw, and the colour pass, the shadow pass and the occlusion prepass all pose
  the same mesh. A scene script puts people on the pavement with
  `people.spawn`, `people.route` and `people.pause`; they walk a loop, face the
  way they are going, stand at the stops, and two of them standing close turn to
  each other and talk. `tools/make-person-glb.py` builds the body and its three
  clips, so the engine has something rigged to draw without a downloaded asset.
* **Light that reads.** A sun with a shadow map that is rebuilt when the scene
  changes, a sky whose ambient share is a scene setting (`sky.ambient`), and
  haze tinted with the sky so a floor fades into the distance instead of ending
  on a line like the edge of a table.
* **glTF 2.0 loading** - nodes and transforms, meshes with indexed triangles,
  metallic-roughness materials with a base-colour texture, images in the binary
  chunk. The reader refuses what it does not implement (Draco, sparse accessors,
  external buffers) by name instead of drawing garbage.
* **Two builds that are checked** - WebAssembly in a browser, and an offscreen
  EGL renderer that writes PPM frames so the C++ can be looked at on its own.

The interface is in Arabic, right to left, because the person this is built for
works in Arabic. The page is `engine/platform/web/shell.html`.

The engine's front door is `engine/api/Nawah.h`: the page calls it, and so does
the phone build. Placement is a request the frame loop applies, not something a
click handler does inline, because loading a piece is a file to read and
textures to upload.

The proof model for the renderer is still Dallas City: 356,776 triangles and six
2048px textures in one 51 MB `.glb`. It loads in about 2.3 s in the browser and
draws in six calls. `NAWAH_SCENE=scenes/dallas.nawah` opens it.

## Build

**Web** (needs the [Emscripten SDK](https://emscripten.org) on `PATH`):

```sh
./tools/build-web.sh          # builds build-web/, assembles dist/
./tools/build-web.sh --serve  # ... and serves dist/ on http://localhost:8080
```

`dist/` is a plain folder: `index.html`, `index.js`, `index.wasm`, `scenes/`,
and `models/` only if you copied a `.glb` in yourself. Serve it over HTTP (a `file://` page cannot fetch the model) and open
it on a phone or a desktop browser.

Measured in headless Chrome on a software rasteriser: the page loads the packed
corner in about 7 s, reports 23 models and 1,342 draw calls, and draws it at a
fraction of a frame per second because there is no GPU. With a GPU it is a
viewer. The engine also logs "could not load the scene over HTTP" once, early,
before the runtime settles; the scene loads anyway, so that message is a lie
worth fixing.

**Offscreen** (needs EGL and GLESv2, works on Mesa's software rasteriser):

```sh
cmake -S . -B build-native && cmake --build build-native -j
NAWAH_OUT=/tmp/frame NAWAH_FRAMES=60 ./build-native/nawah_native
```

It writes `frame-000.ppm` … and exits. `NAWAH_WIDTH`, `NAWAH_HEIGHT`,
`NAWAH_STATIC=1` and `NAWAH_SCENE` are also read.

**Android is not usable yet.** The platform layer is a window and nothing else:
it creates an EGL surface and a GL ES 3 context and implements no asset loading
and no input, so the APK installs, cannot read a scene file out of its own
assets, and stops. Do not read this as "unbuilt since the interface grew"; read
it as "no scene loads on a phone today". The fix is an asset-manager LoadFile and
key and motion event handling in the platform layer, and it has not been written.

## What a fresh clone opens

The default scene is `scenes/empty.nawah`: a plain light floor, the camera at
eye height, and the sun where it makes a building cast a shadow you can see. It
is what the editor opens on, so a fresh clone opens on an empty street rather
than somebody else's city. Clone, build, run, nothing else:

```sh
cmake -S . -B build-native && cmake --build build-native -j
NAWAH_OUT=/tmp/frame NAWAH_STATIC=1 NAWAH_FRAMES=1 ./build-native/nawah_native
```

`NAWAH_SCENE=scenes/packed/corner.nawah` opens the packed corner of the real
street, and `NAWAH_SCENE=scenes/street-real.nawah` the full one. The page reads
the same choice from its query string (`index.html?scene=...`).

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

## Scene scripts are sandboxed

A scene file can carry a Lua script (`script scenes/x.lua`), and a scene file is
data that a person may have been handed by someone else. So the script gets
`base`, `table`, `string`, `math` and `utf8`, plus the engine's own tables
(`time`, `camera`, `input`, `scene`, `model`, `print`), and nothing else:

* `io`, `os`, `package` and `debug` are not opened. Before this was closed, a
  script could read any file the process could read, run a shell command and
  delete files; the same script now fails at the line that reaches for `io` with
  "attempt to index a nil value".
* `dofile`, `loadfile`, `load` and `require` are removed from `base`.
* One call may run for two million VM instructions before it is stopped, so a
  `while true do end` in `onUpdate` reports "the script ran past its budget"
  instead of hanging the engine.
* The Lua state allocates through a limiter with a 64 MB cap, because a single
  `string.rep("x", 200 MB)` happens inside one instruction where no hook can
  interrupt it. It reports "not enough memory".

## What an outside audit found

A collaborator built the engine and audited it. Each finding was checked against
the code before anything changed; the ones below are the ones that were real.

Fixed, with how each was proved:

* **A scene root node index was not checked against the node list.** The children
  loop checked its indices; the roots were taken on trust. Proved with a copy of a
  real `.glb` whose scene names root node 999 in a file with one node: it used to
  load, it now refuses with "the scene names root node 999 but the file has 1
  node(s)".
* **bufferViews were not checked against the binary chunk**, so an accessor or an
  image could start outside the buffer. Checked once for every view; a view of
  100 MB declared in a 124 KB chunk is refused by name.
* **byteStride was read from the accessor**, where glTF does not put it. It comes
  from the bufferView now, with the accessor's value kept as a fallback, and the
  accessor range check divides instead of multiplying so a hostile count and
  stride cannot wrap. Not demonstrated on a real interleaved file: this
  repository has none.
* **Two samplers shared a texture unit.** The guard for exactly that problem
  pointed the unused probe sampler at unit 7, which is the ambient occlusion map.
  A cube sampler and a 2D sampler on one unit is an invalid draw that writes
  nothing. Moved to unit 8.
* **Ambient occlusion was rebuilt every frame**, including a full readback. It is
  cached now against the camera, the viewport and a geometry generation counter
  that the runtime transform setter bumps. Proved by log: a still camera reuses,
  a moved node rebuilds, a moving camera rebuilds.
* **The web input deltas were never drained**, so the camera kept turning after
  the mouse stopped and one recentre pinned it for the session.
* **VertexBuffer and Mesh were copyable** while owning GL handles. Copying is
  deleted, moving transfers.
* **extensionsRequired refused everything**, including `KHR_materials_unlit`,
  which this loader implements. It is checked against a list now.
* **The JSON reader accepted C's number grammar and lone surrogates**: `+5`,
  `01`, `1.`, a bare `1e`, raw control characters in strings, and half a
  surrogate pair. Strict now, with the byte offset in the error.
* **Renderer::Shutdown leaked, and it leaked more every cycle.** The occlusion
  depth texture was never freed, the probe's colour attachment is a *texture* and
  was being deleted as a renderbuffer (a no-op), and the environment's cube
  texture had no owner at all. A create/load/frame/destroy loop counted 5, 7, 9,
  11, 13, 15 live textures across six cycles before this; it now reports the same
  count every cycle, which is the seven textures the process-wide cache holds for
  one textured model.
* **An accessor could start at a byte offset its type cannot be read from.** A
  POSITION accessor at byteOffset 1 loaded, drew, and said nothing; it is now
  refused by name: "accessor 1 starts at byte 37, which is not aligned for a
  2-byte component".
* **The probe pass left `glDepthFunc(GL_LESS)` behind.** The engine draws with
  `GL_LEQUAL` because the road markings sit exactly on the road, so after the
  first probe the markings were being lost for the rest of the session. This one
  changed the picture: 534 pixels of the corner frame.

Deliberately not changed:

* **Transparent draws are not sorted.** Blending is per draw in file order. A
  correct fix is a sorting pass, not a guard, and half of one is worse than the
  current behaviour.
* **Android has not been built.** There is no NDK on the machine it was audited
  on, and the platform code has not been compiled since the platform interface
  grew two methods.

After the loader hardening, the same reviewer ran 250 malformed assets through
it and recorded no crash.

## What the runtime check covers

`tools/smoke-test.sh` runs on every push in CI, and covers four things a compile
cannot: the packed corner draws a frame with more than fifty distinct colours in
it; a scene naming a file that is not there exits non-zero and names the file; the
crafted misaligned accessor in `tests/assets/` is refused with the misalignment
named; and `nawah_leakloop`, built from `tools/leakloop.cpp`, creates and destroys
a renderer four times and reports the same live texture count every cycle.

Checked and not a problem: **index alignment on ARM.** The loader assembles
32-bit indices byte by byte, so there is no unaligned load to fix.

## Known, and deliberately not fixed yet

These are real and measured; none of them is a crash, and each wants its own pass.

* **The shadow pass is two thirds of the frame** (2768 ms of 4205 at 1280x720 on a
  software rasteriser). It re-renders every model every frame with no
  light-frustum culling and no caching when neither the sun nor the geometry
  moved. The shares are real; the absolute numbers are llvmpipe.
* **Ambient occlusion reads its buffer back** with a full `glReadPixels` stall and
  then runs an 8-tap loop over the pixels on the CPU whenever it does rebuild.
* **The runtime transform recomputes the whole scene's bounds per call**, which is
  O(n) a call and O(n^2) a frame during a drag. It should stay dirty until the
  gesture ends.
* **A texture is decoded before it is capped**, so one 8192-square image allocates
  268 MB before anything can shrink it. The cap itself is enforced on either side
  and on odd sizes, but the decode is not budgeted.
* **Transparent draws are not sorted.** Blending happens in file order.
* **The picture has known artefacts**: blown-out cornices, a washed-out patch on
  the left pavement, stair-stepped shadow edges, and speckle at silhouettes where
  ambient occlusion takes sky pixels as neighbours.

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

Delete, undo, a placement preview, a visible scale control and a piece count in
the stats; physics, world streaming, audio, and a cross-fade between clips (a
pose switches hard today, and the palette holds 32 joints). In that order.
