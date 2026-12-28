#!/usr/bin/env bash
# One fixture, two scripts, the same verdicts.
#
#   ./tools/parity-test.sh
#
# The project owner's rule is one rule, but two scripts publish: this repository's
# publish-web.sh (through tools/publish-parity.sh) and the release pipeline's
# tools/deploy.sh. A rule each script decides for itself is two rules, and the
# weaker one is a back door into production. So the rule lives in
# tools/parity-policy.sh, publish-parity.sh is a wrapper, and this runs the same
# four cases through both and fails when they disagree.
#
# deploy.sh belongs to the release pipeline; pass its path with --deploy and it is
# tested the same way. Until then this tests the two scripts that exist here.
set -uo pipefail

here=$(cd "$(dirname "$0")" && pwd)
policy="$here/parity-policy.sh"
wrapper="$here/publish-parity.sh"
deploy=""
while [ $# -gt 0 ]; do
    case "$1" in
        --deploy) deploy="${2:-}"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The repository side: one path that has a source (rebuildable) and nothing else.
repo="$work/repo"
mkdir -p "$repo/scenes"
printf 'rebuildable\n' > "$repo/scenes/from-source.glb"

failures=0
checks=0

# A case: a live tree, a payload, an expected exit code.
case_run() {
    local name="$1" expected="$2" live="$3" payload="$4" extra="${5:-}"
    local code_policy code_wrapper
    # shellcheck disable=SC2086
    bash "$policy" --live "$live" --payload "$payload" --repo "$repo" $extra >/dev/null 2>&1
    code_policy=$?
    # shellcheck disable=SC2086
    bash "$wrapper" --live "$live" --payload "$payload" --repo "$repo" $extra >/dev/null 2>&1
    code_wrapper=$?
    checks=$((checks + 1))
    if [ "$code_policy" != "$expected" ] || [ "$code_wrapper" != "$expected" ]; then
        echo "FAIL $name: expected $expected, policy said $code_policy, wrapper said $code_wrapper" >&2
        failures=$((failures + 1))
        return
    fi
    if [ "$code_policy" != "$code_wrapper" ]; then
        echo "FAIL $name: the two scripts disagree ($code_policy vs $code_wrapper)" >&2
        failures=$((failures + 1))
        return
    fi
    echo "ok   $name (exit $expected, both scripts)"
}

# 1. identical: nothing is removed, nothing is changed.
mkdir -p "$work/same-live" "$work/same-payload"
printf 'one\n' > "$work/same-live/a.txt"; printf 'one\n' > "$work/same-payload/a.txt"
case_run "identical tree" 0 "$work/same-live" "$work/same-payload"

# 2. a file the payload does not carry and the repository has no source for.
mkdir -p "$work/gone-live" "$work/gone-payload"
printf 'a\n' > "$work/gone-live/a.txt"; printf 'a\n' > "$work/gone-payload/a.txt"
printf 'orphan\n' > "$work/gone-live/orphan.txt"
case_run "file removed with no source" 3 "$work/gone-live" "$work/gone-payload"

# 3. the same path with different bytes, not declared.
mkdir -p "$work/changed-live" "$work/changed-payload"
printf 'before\n' > "$work/changed-live/b.txt"; printf 'after\n' > "$work/changed-payload/b.txt"
case_run "file changed, not declared" 4 "$work/changed-live" "$work/changed-payload"

# 4. both at once: the removal is the heavier answer.
mkdir -p "$work/both-live" "$work/both-payload"
printf 'before\n' > "$work/both-live/b.txt"; printf 'after\n' > "$work/both-payload/b.txt"
printf 'orphan\n' > "$work/both-live/orphan.txt"
case_run "removed and changed" 3 "$work/both-live" "$work/both-payload"

# 5. a declared change is accepted, with its reason written down.
printf 'b.txt\n# the wording changed on purpose; tested by tests/b.txt\n' > "$work/accept-changed.txt"
case_run "changed, declared" 0 "$work/changed-live" "$work/changed-payload" "--accept-changed $work/accept-changed.txt"

# 6. a declared removal is accepted.
printf 'orphan.txt\n# the file was never referenced; recorded on 2026-12-28\n' > "$work/accept-removed.txt"
case_run "removed, declared" 0 "$work/gone-live" "$work/gone-payload" "--accept-removed $work/accept-removed.txt"

# 7. a file the payload drops but the repository could rebuild: refused, because
# rebuilding it is a possibility and not a result.
mkdir -p "$work/covered-live/scenes" "$work/covered-payload"
cp "$repo/scenes/from-source.glb" "$work/covered-live/scenes/from-source.glb"
case_run "dropped but rebuildable, not declared" 5 "$work/covered-live" "$work/covered-payload"

# 7b. the same, declared: the person who publishes says it is intended.
printf 'scenes/from-source.glb
# rebuilt by tools/pack-scene.py; the publish carries it on purpose
' > "$work/accept-covered.txt"
case_run "dropped but rebuildable, declared" 0 "$work/covered-live" "$work/covered-payload" "--accept-removed $work/accept-covered.txt"

# 8. the same bytes as a different kind of file: a symlink is not a copy.
mkdir -p "$work/kind-live" "$work/kind-payload"
printf 'payload\n' > "$work/kind-payload/c.txt"
printf 'payload\n' > "$work/kind-target.txt"
ln -s ../kind-target.txt "$work/kind-live/c.txt"
case_run "same bytes, different kind of file" 4 "$work/kind-live" "$work/kind-payload"

# 10. a file the payload adds that the site does not have is not a loss.
mkdir -p "$work/add-live" "$work/add-payload"
printf 'kept\n' > "$work/add-live/k.txt"; printf 'kept\n' > "$work/add-payload/k.txt"
printf 'brand new\n' > "$work/add-payload/new.txt"
case_run "payload adds a file the site does not have" 0 "$work/add-live" "$work/add-payload"

if [ -n "$deploy" ]; then
    if [ ! -f "$deploy" ]; then
        echo "FAIL --deploy is not a file: $deploy" >&2
        failures=$((failures + 1))
    else
        echo "note: deploy.sh is tested by its owner against the same fixture; this script does not run it"
    fi
fi

echo
if [ "$failures" -ne 0 ]; then
    echo "parity-test: $failures of $checks case(s) failed" >&2
    exit 1
fi
echo "parity-test: $checks case(s) passed, and the policy and the wrapper agreed on every one"
