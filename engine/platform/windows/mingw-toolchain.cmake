# Cross-compiling the Windows build from Linux, with llvm-mingw.
#
#   cmake -S . -B build-windows \
#         -DCMAKE_TOOLCHAIN_FILE=engine/platform/windows/mingw-toolchain.cmake \
#         -DNAWAH_ANGLE_DIR=/path/to/angle
#
# llvm-mingw carries its own Windows headers, import libraries and C runtime, so
# it needs no installation and no root: unpack it anywhere and put its bin/ on
# PATH. https://github.com/mstorsjo/llvm-mingw/releases
#
# Nothing here sets CMAKE_FIND_ROOT_PATH: llvm-mingw's sysroot lives inside its
# own directory, which the compiler already knows about, and pointing CMake at
# /usr/<triple> instead would send find_package looking in the wrong place.

set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)

# The executables CMake builds here cannot run on the machine doing the build, so
# every try_run would fail for the wrong reason.
set(CMAKE_CROSSCOMPILING_EMULATOR "")

# The compiler test needs a program it can link, and a link needs ANGLE, which is
# not configured yet at that point. A static library test avoids the round trip.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
