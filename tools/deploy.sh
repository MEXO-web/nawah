#!/usr/bin/env bash
# Publish a tested artifact to the live site - and refuse if it is not the one
# that was tested, or if it would leave the live site smaller than it found it.
#
# The live page is served from MEXO-web/isla-web, branch gh-pages, folder
# nawah/. Nothing in this repository's workflow publishes anything: the deploy
# is this script, run by a person. That only counts as a gate if the gate is in
# the command that does the publishing, so the check lives here.
#
#   bash tools/deploy.sh --artifact <dir> --digest-file <path> --commit <sha> \
#                        [--repo <path to an isla-web clone>] [--push]
#                        [--exclude-file <path>]
#
# --artifact      the unpacked artifact directory (the zip GitHub hands out)
# --digest        the digest the test job recorded for it
# --digest-file   the same digest, as downloaded from the run:
#                   gh run download <run-id> -n nawah-web-tested-digest
#                 This is the one to prefer: the number then comes from the test
#                 job itself instead of being copied by hand.
# --commit        the commit the test ran against
# --repo          a local clone of MEXO-web/isla-web on gh-pages (default ../isla-web)
# --exclude-file  exact paths (one per line, relative to nawah/) that are allowed
#                 to be absent or different, each with a `#` reason above it.
#                 No blanket exemptions: every exemption names a path.
# --push          actually push; without it the script stages and stops
#
# The digest is the one the CI prints as "digest after test": the sorted sha256
# listing of every file in the artifact, hashed once more.
set -euo pipefail

artifact=""; expected=""; commit=""; repo="../isla-web"; push=0; exclude_file=""
while [ $# -gt 0 ]; do
    case "$1" in
        --artifact)     artifact="${2:-}"; shift 2 ;;
        --digest)       expected="${2:-}"; shift 2 ;;
        --digest-file)  expected="$(tr -d '[:space:]' < "${2:-}")"; shift 2 ;;
        --commit)       commit="${2:-}";   shift 2 ;;
        --repo)         repo="${2:-}";     shift 2 ;;
        --exclude-file) exclude_file="${2:-}"; shift 2 ;;
        --push)         push=1;            shift ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$artifact" ] || [ -z "$expected" ] || [ -z "$commit" ]; then
    sed -n '10,31p' "$0" >&2
    exit 2
fi
if [ ! -d "$artifact" ]; then echo "no such artifact directory: $artifact" >&2; exit 2; fi
if [ ! -d "$repo/.git" ]; then echo "no clone at $repo (pass --repo)" >&2; exit 2; fi

exempt=""
if [ -n "$exclude_file" ]; then
    if [ ! -f "$exclude_file" ]; then echo "no such exclude file: $exclude_file" >&2; exit 2; fi
    exempt=$(grep -v '^[[:space:]]*#' "$exclude_file" | grep -v '^[[:space:]]*$' || true)
    echo "exemptions from $exclude_file: $(printf '%s' "$exempt" | grep -c . || true) path(s)"
fi
is_exempt() { [ -n "$exempt" ] && printf '%s\n' "$exempt" | grep -Fxq "$1"; }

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

# 4. Coverage: every file the live site serves has to be represented in the
#    artifact. A correct digest on an incomplete artifact is still a correct
#    digest - it says nothing about the files it does not contain, and a deploy
#    over the live folder deletes them.
#
# 5. Content: a path present on both sides with different bytes is refused too.
#    An identical path with different content is more dangerous than a missing
#    file, because nothing about it looks wrong.
missing_list=""; differ_list=""; live_count=0; missing_bytes=0
while IFS= read -r rel; do
    live_count=$((live_count + 1))
    is_exempt "$rel" && continue
    if [ ! -f "$artifact/$rel" ]; then
        missing_list="$missing_list$rel"$'\n'
        sz=$(git -C "$repo" cat-file -s "HEAD:nawah/$rel" 2>/dev/null || echo 0)
        missing_bytes=$((missing_bytes + sz))
    else
        was=$(git -C "$repo" show "HEAD:nawah/$rel" | sha256sum | cut -d' ' -f1)
        now=$(sha256sum "$artifact/$rel" | cut -d' ' -f1)
        if [ "$was" != "$now" ]; then
            differ_list="$differ_list$rel"$'\n'
        fi
    fi
done < <(git -C "$repo" ls-tree -r --name-only HEAD -- nawah | sed 's|^nawah/||')

missing_count=$(printf '%s' "$missing_list" | grep -c . || true)
differ_count=$(printf '%s' "$differ_list" | grep -c . || true)
echo ""
echo "live files under nawah/: $live_count"
echo "missing from the artifact: $missing_count"
echo "same path, different bytes: $differ_count"

if [ "$missing_count" -gt 0 ]; then
    echo ""
    echo "--- on the live site, not in the artifact ---"
    printf '%s' "$missing_list" | head -20
    [ "$missing_count" -gt 20 ] && echo "  ... and $((missing_count - 20)) more"
    echo "" >&2
    echo "REFUSING TO PUBLISH: ${missing_count} file(s), ${missing_bytes} bytes on the live site" >&2
    echo "have no counterpart in this artifact. Deploying would delete them." >&2
    echo "The digest cannot see this: the artifact is internally consistent and" >&2
    echo "simply smaller than what is being served." >&2
fi

if [ "$differ_count" -gt 0 ]; then
    echo ""
    echo "--- same path on the live site, different bytes ---"
    printf '%s' "$differ_list" | head -20
    [ "$differ_count" -gt 20 ] && echo "  ... and $((differ_count - 20)) more"
    echo "" >&2
    echo "REFUSING TO PUBLISH: ${differ_count} path(s) exist on both sides with different" >&2
    echo "content. A matching path hides a changed file; confirm the change is intended" >&2
    echo "and tested, or exempt the exact path in an --exclude-file with its reason." >&2
fi

if [ "$missing_count" -gt 0 ] || [ "$differ_count" -gt 0 ]; then
    exit 1
fi
echo "every live file is in the artifact, byte for byte"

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

if git -C "$repo" diff --quiet -- nawah/index.html nawah/index.js nawah/index.wasm; then
    echo ""
    echo "nothing to publish: the live files are already these exact bytes"
    exit 0
fi

cp "$artifact/index.html" "$repo/nawah/index.html"
cp "$artifact/index.js"   "$repo/nawah/index.js"
cp "$artifact/index.wasm" "$repo/nawah/index.wasm"

# 6. The digest goes into the deploy commit, so the live branch itself records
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
