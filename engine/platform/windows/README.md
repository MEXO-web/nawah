# The Windows platform layer

A Win32 window, a keyboard and a mouse, and an OpenGL ES 3 context from
[ANGLE](https://chromium.googlesource.com/angle/angle).

The engine draws with GL ES 3: `#version 300 es` shaders, `gl3.h` calls. Windows
has no GL ES driver, so ANGLE sits between the renderer and Direct3D 11 and
translates. Nothing above `engine/platform/` knows the target is Windows, and no
file outside this folder had to change for it.

## What is here

| File | What it does |
| --- | --- |
| `WindowsPlatform.h` / `.cpp` | The whole layer: window, EGL display and context, the frame clock, key and mouse state, file reads. It also defines `CreatePlatform()`, which is why the Windows target leaves `engine/platform/PlatformFactory.cpp` out of its source list instead of adding a branch to it. |
| `mingw-toolchain.cmake` | Cross-compiling from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), for a machine with no Visual Studio. |
| `get-angle.sh` | Downloads an ANGLE build for x64 Windows and turns its DLLs into import libraries the toolchain can link. |

## Getting ANGLE

ANGLE is not vendored: it is a Chromium-sized dependency, and building it is
hours of work. Two sources give you a ready x64 build with `libEGL.dll` and
`libGLESv2.dll`:

* **`get-angle.sh`** in this folder, which fetches a pinned
  [mmozeiko/build-angle](https://github.com/mmozeiko/build-angle) release: a
  weekly automated build of ANGLE for Windows, D3D11 backend, both DLLs plus
  `d3dcompiler_47.dll`.
* Your own ANGLE build, if you would rather ship a binary you produced.

Microsoft's `ANGLE.WindowsStore` package on NuGet is **not** a substitute: it is
the UWP build, and its `EGLNativeWindowType` is a `CoreWindow`, not an `HWND`.

The result is a directory like this:

```
angle/
  bin/  libEGL.dll  libGLESv2.dll  d3dcompiler_47.dll
  lib/  libEGL.a    libGLESv2.a          # mingw
  include/EGL/...   include/GLES3/...    # not used: the engine has its own
```

Point `NAWAH_ANGLE_DIR` at it.

## Building

### From Linux, with llvm-mingw

```sh
# once
curl -LO https://github.com/mstorsjo/llvm-mingw/releases/download/20261215/llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz
tar xf llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64.tar.xz
export PATH=$PWD/llvm-mingw-20261215-ucrt-ubuntu-22.04-x86_64/bin:$PATH

./engine/platform/windows/get-angle.sh /tmp/angle
cmake -S . -B build-windows \
      -DCMAKE_TOOLCHAIN_FILE=engine/platform/windows/mingw-toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release \
      -DNAWAH_ANGLE_DIR=/tmp/angle
cmake --build build-windows -j
```

`build-windows/nawah_windows.exe` comes out with the ANGLE DLLs copied beside it,
so that directory can be zipped and run as it is.

### On Windows, with Visual Studio

```bat
cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64 -DNAWAH_ANGLE_DIR=C:\angle
cmake --build build-windows --config Release
```

MSVC links the `.dll.lib` that ANGLE's build ships, so no import libraries need
making there.

## Running

```
nawah_windows.exe [scene.nawah]
```

The scene comes from the argument, then `NAWAH_SCENE`, then the build's
`NAWAH_DEFAULT_SCENE` (default `scenes/empty.nawah`).

| Input | Does |
| --- | --- |
| `W` `A` `S` `D` | walk |
| `Q` `E` | down, up |
| `Shift` | run |
| Hold left mouse button | turn the camera |
| `R` | recentre the camera |
| `Esc` | release the pointer, then close |

| Variable | Does |
| --- | --- |
| `NAWAH_WIDTH`, `NAWAH_HEIGHT` | client size in pixels (default 1280x720) |
| `NAWAH_MSAA` | samples per pixel, `0` for none (default 4) |
| `NAWAH_ANGLE_WARP` | `1` forces ANGLE's software D3D11 device (WARP). The layer falls back to it by itself when the hardware device fails, which is what a VM or a remote desktop session needs. |

## Things worth knowing

* **The program is console-subsystem.** It opens a console window beside the
  game. That is deliberate while the engine is young: every model that failed to
  load, the GL version, the renderer name and the frame rate all go to stderr,
  and on a machine nobody is watching that is the only report there is. Hiding it
  is one link flag (`-mwindows`) once the engine has nothing left to say.
* **ANGLE wants a Direct3D 11 device.** On a machine with no GPU at all, the
  hardware device fails and WARP renders in software. It is slow, but it draws.
* **The renderer's own defaults are the desktop ones.** `nawah::g_quality` is the
  high tier unless something sets it, which is what this layer wants.
