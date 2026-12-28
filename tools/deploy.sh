#!/usr/bin/env bash
# Publish a tested artifact to the live site.
#
#   bash tools/deploy.sh --artifact <dir> --digest-file <path> --commit <sha> \
#                        [--repo <isla-web clone>] [--source-repo <nawah checkout>] \
#                        [--exclude-file <path>] [--push]
#
# This script owns two things and delegates the third:
#
#   1. Artifact identity. The digest is recomputed from the bytes about to be
#      uploaded and compared with the digest the test job recorded. Any
#      difference refuses.
#   2. Publishing. Stage the tested files, commit with the digest in the message,
#      push only with --push.
#   3. The rule about what may be removed or changed. That rule is NOT here. It
#      lives in tools/parity-policy.sh, and publish-web.sh goes through the same
#      file. Two scripts each deciding for themselves is two rules, and the
#      weaker one is a back door into production.
#
# Exit codes: 0 published (or nothing to publish), 1 artifact identity mismatch,
# 3 the payload would remove files the repository cannot reproduce,
# 4 the payload would change files whose change is not declared, 2 bad arguments.
#
# --artifact      the unpacked artifact directory (the zip GitHub hands out)
# --digest        the digest the test job recorded for it
# --digest-file   the same digest, as downloaded from the run:
#                   gh run download <run-id> -n nawah-web-tested-digest
# --commit        the commit the test ran against
# --repo          a local clone of MEXO-web/isla-web on gh-pages (default ../isla-web)
# --source-repo   the nawah checkout the policy looks in for buildable sources
#                 (default: this script's repository)
# --exclude-file  paths (one per line, relative to nawah/) whose removal or
#                 change is accepted, each with its reason on a '# ' line above.
#                 No blanket exemption.
# --push          actually push; without it the script stages and stops.
set -uo pipefail

artifact=""; expected=""; commit=""; repo="../isla-web"; push=0; check_only=0
accept_changed=""; accept_removed=""
exclude_file=""
here=$(cd "$(dirname "$0")" && pwd)
source_repo="$(cd "$here/.." && pwd)"

while [ $# -gt 0 ]; do
    case "$1" in
        --artifact)     artifact="${2:-}"; shift 2 ;;
        --digest)       expected="${2:-}"; shift 2 ;;
        --digest-file)  expected="$(tr -d '[:space:]' < "${2:-}")"; shift 2 ;;
        --commit)       commit="${2:-}";   shift 2 ;;
        --repo)         repo="${2:-}";     shift 2 ;;
        --source-repo)  source_repo="${2:-}"; shift 2 ;;
        --exclude-file) exclude_file="${2:-}"; shift 2 ;;
        --push)         push=1;            shift ;;
        --check-only)   check_only=1;      shift ;;
        --accept-changed) accept_changed="${2:-}"; shift 2 ;;
        --accept-removed) accept_removed="${2:-}"; shift 2 ;;
        *) echo "deploy: unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$artifact" ] || [ -z "$expected" ] || [ -z "$commit" ]; then
    sed -n '26,44p' "$0" >&2
    exit 2
fi
if [ ! -d "$artifact" ]; then echo "deploy: no such artifact directory: $artifact" >&2; exit 2; fi
if [ ! -d "$repo/.git" ]; then echo "deploy: no clone at $repo (pass --repo)" >&2; exit 2; fi
if [ ! -f "$here/parity-policy.sh" ]; then
    echo "deploy: tools/parity-policy.sh is missing; refusing to publish without the shared rule" >&2
    exit 2
fi

# --- 1. Artifact identity -----------------------------------------------------
digest() { (cd "$artifact" && find . -type f -print0 | sort -z | xargs -0 sha256sum); }
actual=$(digest | sha256sum | cut -d' ' -f1)
echo "artifact:        $artifact"
echo "commit tested:   $commit"
echo "digest recorded: $expected"
echo "digest here:     $actual"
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

# --- 2. The live tree, as the policy wants to see it --------------------------
live_tmp=$(mktemp -d)
trap 'rm -rf "$live_tmp"' EXIT
if ! git -C "$repo" archive HEAD nawah 2>/dev/null | tar -x -C "$live_tmp" 2>/dev/null; then
    echo "deploy: $repo has no nawah/ folder on gh-pages; nothing to compare against" >&2
    exit 2
fi
live="$live_tmp/nawah"
if [ ! -d "$live" ]; then
    echo "deploy: $repo has no nawah/ folder on gh-pages; nothing to compare against" >&2
    exit 2
fi

# --- 3. The rule, from the one file that holds it -----------------------------
policy_args=(--live "$live" --payload "$artifact" --repo "$source_repo")
if [ -n "$exclude_file" ]; then
    if [ ! -f "$exclude_file" ]; then echo "deploy: no such exclude file: $exclude_file" >&2; exit 2; fi
    [ -z "$accept_changed" ] && accept_changed="$exclude_file"
    [ -z "$accept_removed" ] && accept_removed="$exclude_file"
fi
for pair in "accept-changed:$accept_changed" "accept-removed:$accept_removed"; do
    flag="${pair%%:*}"; value="${pair#*:}"
    if [ -n "$value" ]; then
        if [ ! -f "$value" ]; then echo "deploy: no such --$flag file: $value" >&2; exit 2; fi
        policy_args+=("--$flag" "$value")
        echo "declared in $flag: $(grep -vc '^[[:space:]]*\(#\|$\)' "$value" || true) path(s)"
    fi
done

set +e
policy_out=$(bash "$here/parity-policy.sh" "${policy_args[@]}" 2>&1)
policy_code=$?
set -e
printf '%s\n' "$policy_out"

line_of() { printf '%s\n' "$policy_out" | grep -m1 "^parity-policy: $1 " || true; }
num() { printf '%s' "$1" | sed -n "${2}p" | tail -1; }
same_line=$(line_of same); covered_line=$(line_of covered)
removed_line=$(line_of removed); changed_line=$(line_of changed)
same_n=$(num "$same_line" 's/.*same  *\([0-9]*\) file.*/\1/')
same_b=$(num "$same_line" 's/.*file(s), \([0-9]*\) bytes.*/\1/')
covered_n=$(num "$covered_line" 's/.*of them \([0-9]*\) undeclared.*/\1/')
[ -z "$covered_n" ] && covered_n=$(num "$covered_line" 's/.*covered  *\([0-9]*\) file.*/\1/')
covered_b=$(num "$covered_line" 's/.*file(s), \([0-9]*\) bytes.*/\1/')
removed_tot=$(num "$removed_line" 's/.*removed  *\([0-9]*\) file.*/\1/')
removed_n=$(num "$removed_line" 's/.*of them \([0-9]*\) undeclared.*/\1/')
removed_b=$(num "$removed_line" 's/.*file(s), \([0-9]*\) bytes.*/\1/')
changed_tot=$(num "$changed_line" 's/.*changed  *\([0-9]*\) file.*/\1/')
changed_n=$(num "$changed_line" 's/.*of them \([0-9]*\) undeclared.*/\1/')
changed_b=$(num "$changed_line" 's/.*file(s), \([0-9]*\) bytes.*/\1/')
for v in same_n same_b covered_n covered_b removed_tot removed_n removed_b changed_tot changed_n changed_b; do
    eval "[ -n \"\${$v:-}\" ]" || eval "$v=0"
done

case "$policy_code" in
    0) ;;
    3)
        echo "" >&2
        echo "REFUSING TO PUBLISH: ${removed_n} file(s), ${removed_b} bytes on the live site" >&2
        echo "have no source in the repository and no counterpart in this artifact." >&2
        echo "Deploying would delete them. The digest cannot see this: the artifact is" >&2
        echo "internally consistent and simply smaller than what is being served." >&2
        exit 3 ;;
    4)
        echo "" >&2
        echo "REFUSING TO PUBLISH: ${changed_n} path(s), ${changed_b} bytes exist on both sides" >&2
        echo "with different content or a different kind of file. A matching path hides a" >&2
        echo "changed file; declare the exact path in an --exclude-file with its reason." >&2
        exit 4 ;;
    5)
        # Not the same problem as 3. Nothing is lost forever here - the repository
        # can rebuild these - but the file still leaves the site until someone
        # builds it. Rebuilding is a possibility, not a result.
        echo "" >&2
        echo "REFUSING TO PUBLISH: ${covered_n} file(s), ${covered_b} bytes would leave the live" >&2
        echo "site even though the repository can rebuild them. A rebuild is a possibility," >&2
        echo "not a result: the file is gone from the site until someone builds it. If that" >&2
        echo "is intended, declare the exact paths in an --exclude-file with the reason." >&2
        exit 5 ;;
    *)
        echo "deploy: the shared policy refused the arguments (exit $policy_code)" >&2
        exit 2 ;;
esac

if [ "$check_only" = "1" ]; then
    echo ""
    echo "check only: verdict from tools/parity-policy.sh, exit $policy_code"
    echo "check only:   same      ${same_n} file(s), ${same_b} bytes"
    echo "check only:   covered   ${covered_n} file(s), ${covered_b} bytes (rebuildable from the repository)"
    echo "check only:   removed   ${removed_tot} file(s), ${removed_b} bytes, of them ${removed_n} undeclared"
    echo "check only:   changed   ${changed_tot} file(s), ${changed_b} bytes, of them ${changed_n} undeclared"
    echo "check only: nothing was published"
    exit 0
fi

for f in index.html index.js index.wasm; do
    if [ ! -f "$artifact/$f" ]; then echo "deploy: the artifact has no $f" >&2; exit 1; fi
done

if git -C "$repo" diff --quiet -- nawah/index.html nawah/index.js nawah/index.wasm; then
    echo ""
    echo "nothing to publish: the live files are already these exact bytes"
    exit 0
fi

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

# --- 4. Publishing ------------------------------------------------------------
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
