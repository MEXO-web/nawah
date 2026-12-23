#!/bin/sh
# Fetch an ANGLE build for x64 Windows and make import libraries for it.
#
#   ./get-angle.sh [destination]        default: ./angle
#
# What comes out, for -DNAWAH_ANGLE_DIR:
#   bin/libEGL.dll  bin/libGLESv2.dll  bin/d3dcompiler_47.dll
#   lib/libEGL.a    lib/libGLESv2.a
#
# The .a files are made from the DLLs' own export tables with dlltool, because
# the build ships MSVC import libraries and a mingw link wants the other kind.
# Both llvm-mingw's tools and the classic binutils dlltool work; the script uses
# whichever it finds.
set -eu

DEST=${1:-./angle}
# A pinned release, not "latest": a build that changes under a branch makes a
# failing link look like a bug in this repository.
URL=${ANGLE_URL:-https://github.com/mmozeiko/build-angle/releases/download/2026-12-20/angle-x64-2026-12-20.zip}

if command -v llvm-dlltool >/dev/null 2>&1; then DLLTOOL=llvm-dlltool
elif command -v dlltool >/dev/null 2>&1; then DLLTOOL=dlltool
else
    echo "get-angle: no dlltool found. Install binutils-mingw-w64 or llvm-mingw." >&2
    exit 1
fi

if command -v llvm-readobj >/dev/null 2>&1; then EXPORTS="llvm-readobj --coff-exports"
elif command -v objdump >/dev/null 2>&1; then EXPORTS="objdump -p"
else
    echo "get-angle: no objdump or llvm-readobj found." >&2
    exit 1
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "get-angle: downloading $URL"
curl -fsSL -o "$WORK/angle.zip" "$URL"
unzip -q "$WORK/angle.zip" -d "$WORK/unpacked"

SRC=$(find "$WORK/unpacked" -name libEGL.dll -printf '%h\n' | head -1)
if [ -z "$SRC" ]; then
    echo "get-angle: the archive has no libEGL.dll" >&2
    exit 1
fi

mkdir -p "$DEST/bin" "$DEST/lib"
for dll in libEGL.dll libGLESv2.dll d3dcompiler_47.dll; do
    [ -f "$SRC/$dll" ] && cp "$SRC/$dll" "$DEST/bin/"
done

for library in libEGL libGLESv2; do
    {
        echo "LIBRARY $library.dll"
        echo "EXPORTS"
        case "$EXPORTS" in
            llvm*) llvm-readobj --coff-exports "$DEST/bin/$library.dll" | awk '/Name: /{print "  "$2}' ;;
            *)     objdump -p "$DEST/bin/$library.dll" \
                       | awk '/\[Ordinal\/Name Pointer\] Table/{flag=1;next} flag&&/^\s*\[/{print "  "$NF}' ;;
        esac
    } > "$WORK/$library.def"
    $DLLTOOL -m i386:x86-64 -d "$WORK/$library.def" -l "$DEST/lib/$library.a"
done

echo "get-angle: done"
echo "  -DNAWAH_ANGLE_DIR=$DEST"
