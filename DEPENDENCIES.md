THIRD-PARTY CODE

Everything the engine builds that it did not write itself is listed here, with
the version it was taken at, where it came from, and a hash of the copy in the
tree. The hash is over the vendored files as they sit here: for a directory,
sha256 of the sorted `sha256sum` lines of every file in it, so any edit to any
file changes the number.

Lua 5.4.7
  Source: https://www.lua.org/ftp/lua-5.4.7.tar.gz
  Path:   engine/third_party/lua/ (the src/ directory of the release)
  Files:  59
  sha256: 87913f190146dce61b0f4c6a068c6bfacb07abaf386a67a8b0835259f30106a9
  Version is also readable in the tree: LUA_VERSION_RELEASE in lua.h.

stb_image v2.34
  Source: https://github.com/nothings/stb (stb_image.h)
  Path:   engine/third_party/stb_image.h, engine/third_party/stb_image_impl.cpp
  sha256: a3e5f6a74f8667635e3f978c836f5fb2cc79c6ca8388b8665c3d6b311010331c
  Version is the first line of stb_image.h.

Khronos OpenGL ES headers
  Source: https://registry.khronos.org/EGL/, https://registry.khronos.org/OpenGL/
  Path:   engine/third_party/khronos/ (EGL/, GLES3/, KHR/)
  Files:  7
  sha256: 663423cb7c0f2ae21657115bfeb1ad50f22e471c6c856da2cc979b764c64dfa3
  These are the published headers, kept verbatim; they are what makes the
  desktop GL build and the Android GLES3 build compile against the same API.

What is not vendored: the build needs CMake and, for the web build, Emscripten.
The publish script pins the Emscripten version it uses (3.1.61) where it sets up
the toolchain, and the CI workflow pins the same number.
