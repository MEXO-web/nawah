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

named=$(grep -o "refers to '[^']*', which could not be read" "$log" \
    | sed "s/^refers to '//; s/', which could not be read$//" \
    | sort -u)
[ -n "$named" ] || exit 1

echo "--- missing dependency, not a broken build ---"
echo "Models this scene loads were skipped because files they name are not here."
counts=$(grep -o '[0-9]* model(s) loaded, [0-9]* skipped' "$log" | tail -1)
[ -n "$counts" ] && echo "The engine reports: $counts."
echo "Nothing is wrong with the build, the models or the engine: the bytes the models"
echo "name are simply not carried in this repository yet."
echo
echo "Named in the log:"
for f in $named; do
    case "$f" in
        scenes/packed/textures/nawah_plaster_nawah_plaster_diff_4k.jpg) size=25,255 ;;
        scenes/packed/textures/nawah_plaster_nawah_plaster_ao_4k.jpg)   size=25,302 ;;
        scenes/packed/textures/nawah_plaster_nawah_plaster_nor_gl_4k.png) size=96,265 ;;
        scenes/packed/textures/tex_wall-grime.png)                      size=98,235 ;;
        *) size='size unknown' ;;
    esac
    echo "  $f  ($size bytes on production)"
done
echo
known_named=$(printf '%s\n' "$named" | grep -c '^scenes/packed/textures/nawah_plaster_\|^scenes/packed/textures/tex_wall-grime\.png$')
if [ "$known_named" -gt 0 ]; then
    echo "These belong to the four texture dependencies of the models reconciled on 2026-12-29"
    echo "(four in all; the log names $known_named of them). All four exist in production."
    echo "Whether they belong in this repository depends on one open question: is the live"
    echo "site the product the repository must reproduce, or a showcase of the engine while"
    echo "the product is the game? That question is not answered, so these files are not"
    echo "added and this check stays red on purpose. It is not an oversight, and it is not"
    echo "something to silence with a skip: docs/ci-red.md records the decision and what"
    echo "would close it."
else
    echo "The decision on what belongs in this repository is open; see docs/ci-red.md."
fi
exit 0
