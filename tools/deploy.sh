#!/usr/bin/env bash
# Publish a tested artifact to the live site - and refuse if it is not the one
# that was tested.
#
# The live page is served from MEXO-web/isla-web, branch gh-pages, folder
# nawah/. Nothing in this repository's workflow publishes anything: the deploy
# is this script, run by a person. That only counts as a gate if the gate is in
# the command that does the publishing, so the check lives here and not in a
# document.
#
#   bash tools/deploy.sh --artifact <dir> --digest <sha256> --commit <sha> \
#                        [--repo <path to an isla-web clone>] [--push]
#
#   bash tools/deploy.sh --artifact <dir> --digest-file <path> --commit <sha> ...
#
# --artifact     the unpacked artifact directory (the zip GitHub hands out)
# --digest       the digest the test job recorded for it
# --digest-file  the same digest, as downloaded from the run:
#                  gh run download <run-id> -n nawah-web-tested-digest
#                This is the one to prefer: the number then comes from the test
#                job itself instead of being copied by hand.
# --commit       the commit the test ran against
# --repo         a local clone of MEXO-web/isla-web on gh-pages (default ../isla-web)
# --push         actually push; without it the script stages and stops
#
# The digest is the one the CI prints as "digest after test": the sorted sha256
# listing of every file in the artifact, hashed once more.
set -euo pipefail

artifact=""; expected=""; commit=""; repo="../isla-web"; push=0
while [ $# -gt 0 ]; do
    case "$1" in
        --artifact)    artifact="${2:-}"; shift 2 ;;
        --digest)      expected="${2:-}"; shift 2 ;;
        --digest-file) expected="$(tr -d '[:space:]' < "${2:-}")"; shift 2 ;;
        --commit)      commit="${2:-}";   shift 2 ;;
        --repo)        repo="${2:-}";     shift 2 ;;
        --push)        push=1;            shift ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$artifact" ] || [ -z "$expected" ] || [ -z "$commit" ]; then
    sed -n '11,32p' "$0" >&2
    exit 2
fi
if [ ! -d "$artifact" ]; then echo "no such artifact directory: $artifact" >&2; exit 2; fi
if [ ! -d "$repo/.git" ]; then echo "no clone at $repo (pass --repo)" >&2; exit 2; fi

digest() { (cd "$artifact" && find . -type f -print0 | sort -z | xargs -0 sha256sum); }

# 1. The digest is recomputed from the bytes that are about to be uploaded.
#    Never from a number carried in someone's head or in a chat message.
actual=$(digest | sha256sum | cut -d' ' -f1)
echo "artifact:        $artifact"
echo "commit tested:   $commit"
echo "digest recorded: $expected"
echo "digest here:     $actual"

# 2 and 3. Any difference refuses the deploy. There is deliberately no --force,
# no --skip-check and no environment variable that turns this off: a gate with a
# key is not a gate.
if [ "$actual" != "$expected" ]; then
    echo "" >&2
    echo "REFUSING TO PUBLISH: this artifact is not the one that was tested." >&2
    echo "The bytes here hash to $actual, the test signed off on $expected." >&2
    echo "Publish the tested artifact, or test this one first." >&2
    exit 1
fi

branch=$(git -C "$repo" rev-parse --abbrev-ref HEAD)
if [ "$branch" != "gh-pages" ]; then
    echo "REFUSING: $repo is on '$branch', not 'gh-pages' - that is not the live branch." >&2
    exit 1
fi
if [ -n "$(git -C "$repo" status --porcelain)" ]; then
    echo "REFUSING: $repo has uncommitted changes; the deploy would carry them along." >&2
    exit 1
fi

for f in index.html index.js index.wasm; do
    if [ ! -f "$artifact/$f" ]; then echo "the artifact has no $f" >&2; exit 1; fi
done

echo ""
echo "--- what would change ---"
for f in index.html index.js index.wasm; do
    was=$(sha256sum "$repo/nawah/$f" 2>/dev/null | cut -d' ' -f1 || echo "absent")
    now=$(sha256sum "$artifact/$f" | cut -d' ' -f1)
    printf "nawah/%-12s %s -> %s\n" "$f" "${was:0:16}" "${now:0:16}"
done

cp "$artifact/index.html" "$repo/nawah/index.html"
cp "$artifact/index.js"   "$repo/nawah/index.js"
cp "$artifact/index.wasm" "$repo/nawah/index.wasm"

# 4. The digest goes into the deploy commit, so the live branch itself records
#    which tested bytes it carries.
git -C "$repo" add nawah/index.html nawah/index.js nawah/index.wasm
git -C "$repo" commit -q -m "deploy: nawah at ${commit:0:7} (artifact digest ${expected})" \
    -m "Tested artifact nawah-web-preview, digest ${expected}."
echo ""
echo "committed in $repo:"
git -C "$repo" log -1 --format='  %h %s'

if [ "$push" = "1" ]; then
    git -C "$repo" push origin gh-pages
    echo ""
    echo "pushed. The live page is the tested artifact only once the served bytes match:"
    echo "  curl -sS https://mexo-web.github.io/isla-web/nawah/index.html | sha256sum"
    echo "  (expected index.html $(sha256sum "$artifact/index.html" | cut -d' ' -f1))"
    echo ""
    echo "To undo it, see docs/rollback.md - the same file, restored to the recorded"
    echo "sha256, and the live URL checked against that hash."
else
    echo ""
    echo "not pushed (no --push). Review the commit, then re-run with --push."
fi
