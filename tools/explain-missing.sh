#!/bin/sh
# Read the engine's log and say, in words, why a scene could not be drawn.
#
#   sh tools/explain-missing.sh <log>
#
# Exit 0: the log shows files the models refer to and this repository does not
#         carry - a dependency gap, not a broken build. The explanation is printed.
# Exit 1: nothing recognised; the caller should treat it as an ordinary failure
#         and show the raw log.
#
# This script never hides a failure and never turns red into green: it only
# replaces silence with a sentence. The caller still exits non-zero.
set -u
log="${1:-}"
[ -f "$log" ] || { echo "explain-missing: no log at '$log'"; exit 1; }

missing=$(grep -o "refers to '[^']*', which could not be read" "$log" \
    | sed "s/^refers to '//; s/', which could not be read$//" \
    | sort -u)
[ -n "$missing" ] || exit 1

count=$(printf '%s\n' "$missing" | grep -c .)
echo "--- missing dependency, not a broken build ---"
echo "The models this scene loads refer to $count file(s) that are not in this repository."
echo "Nothing is wrong with the build, the models or the engine: the bytes the models"
echo "name are simply not carried here yet."
echo
echo "  (each line: the file the model asks for, then its size on production)"
for f in $missing; do
    case "$f" in
        scenes/packed/textures/nawah_plaster_nawah_plaster_diff_4k.jpg) size=25,255 ;;
        scenes/packed/textures/nawah_plaster_nawah_plaster_ao_4k.jpg)   size=25,302 ;;
        scenes/packed/textures/nawah_plaster_nawah_plaster_nor_gl_4k.png) size=96,265 ;;
        scenes/packed/textures/tex_wall-grime.png)                      size=98,235 ;;
        *) size='-' ;;
    esac
    printf '  %s  (%s bytes)\n' "$f" "$size"
done
echo
known=$(printf '%s\n' "$missing" | grep -c '^scenes/packed/textures/nawah_plaster_\|^scenes/packed/textures/tex_wall-grime\.png$')
if [ "$known" = "$count" ]; then
    echo "These are texture dependencies of the models reconciled on 2026-12-29 (four in all)."
    echo "They exist in production. Whether they belong in this repository depends on one"
    echo "open question: is the live site the product the repository must reproduce, or a"
    echo "showcase of the engine while the product is the game? That question is not"
    echo "answered, so these files are not added and this check stays red on purpose."
    echo "It is not an oversight, and it is not something to silence with a skip:"
    echo "docs/ci-red.md records the decision and what would close it."
else
    echo "The decision on what belongs in this repository is open; see docs/ci-red.md."
fi
exit 0
