#!/usr/bin/env bash
# The one rule about publishing, in one place.
#
#   ./tools/parity-policy.sh --live <site tree> --payload <tree about to replace it> --repo <checkout> \
#                            [--accept-changed <file>] [--accept-removed <file>] [--json]
#
# Every publish path calls this: tools/publish-parity.sh is a thin wrapper around
# it, and tools/deploy.sh is meant to be the other one. Two scripts each deciding
# for themselves what may be deleted is not one rule, it is two, and the weaker
# one is a back door into production.
#
# What it decides, for every file in the live tree:
#
#   same      the payload carries the same bytes and the same kind of file.
#   removed   the payload does not carry it, and the repository has no source for
#             it. Refused unless its path is listed in --accept-removed.
#   changed   the payload carries different bytes, or a different kind of file
#             (a symlink where the live tree has a regular file, an executable
#             where it has one that is not). Refused unless its path is listed in
#             --accept-changed.
#   covered   the payload does not carry it but the repository holds a source at
#             the same path, so it could be rebuilt. That is a possibility, not a
#             result: a file that disappears from the site is a change someone
#             sees, and rebuilding it was never tested. Refused unless declared,
#             with its own code and its own message, because "this would be lost"
#             and "this would go but could be rebuilt" are different sentences.
#
# An exception file is the documented decision: one path per line, and the line
# under it a '# ' comment saying why. There is no blanket exemption and no flag
# that skips the rule.
#
# Exit 0: nothing leaves the site undeclared, and every change is declared.
# Exit 3: the payload would remove files the repository cannot reproduce.
# Exit 4: the payload would change files whose change is not declared.
# Exit 5: the payload would drop files the repository could rebuild, undeclared.
# Exit 2: bad arguments.
# In every refusal nothing has been touched - this script only reads.
set -uo pipefail

live=""
payload=""
repo=""
accept_changed=""
accept_removed=""
json=0

while [ $# -gt 0 ]; do
    case "$1" in
        --live) live="${2:-}"; shift 2 ;;
        --payload) payload="${2:-}"; shift 2 ;;
        --repo) repo="${2:-}"; shift 2 ;;
        --accept-changed) accept_changed="${2:-}"; shift 2 ;;
        --accept-removed) accept_removed="${2:-}"; shift 2 ;;
        --json) json=1; shift ;;
        *) echo "parity-policy: unknown argument: $1" >&2; exit 2 ;;
    esac
done
for name in live payload repo; do
    value="${!name}"
    if [ -z "$value" ] || [ ! -d "$value" ]; then
        echo "parity-policy: --$name is not a directory: ${value:-<missing>}" >&2
        exit 2
    fi
done
for name in accept_changed accept_removed; do
    value="${!name}"
    if [ -n "$value" ] && [ ! -f "$value" ]; then
        echo "parity-policy: --${name//_/-} is not a file: $value" >&2
        exit 2
    fi
done

live=$(cd "$live" && pwd)
payload=$(cd "$payload" && pwd)
repo=$(cd "$repo" && pwd)

declared() {
    local list="$1" path="$2"
    [ -z "$list" ] && return 1
    grep -qxF -- "$path" "$list"
}

# The kind of thing at a path, so a symlink and a regular file with the same
# bytes do not pass as the same file.
kind() {
    if [ -L "$1" ]; then echo "symlink"
    elif [ -f "$1" ]; then
        if [ -x "$1" ]; then echo "file+exec"; else echo "file"; fi
    elif [ -d "$1" ]; then echo "dir"
    else echo "other"; fi
}

# Where the repository keeps the source for a published path: the editor's
# modules are published under editor/ and kept under engine/platform/web/editor/;
# everything else is the same path on both sides.
source_for() {
    case "$1" in
        editor/*) echo "$repo/engine/platform/web/editor/${1#editor/}" ;;
        *) echo "$repo/$1" ;;
    esac
}

same=0; same_bytes=0
covered=0; covered_bytes=0
covered_ok=0; covered_ok_bytes=0
removed=0; removed_bytes=0
removed_ok=0; removed_ok_bytes=0
changed=0; changed_bytes=0
changed_ok=0; changed_ok_bytes=0

removed_list=$(mktemp); changed_list=$(mktemp); removed_ok_list=$(mktemp); changed_ok_list=$(mktemp); covered_list=$(mktemp)
trap 'rm -f "$removed_list" "$changed_list" "$removed_ok_list" "$changed_ok_list" "$covered_list"' EXIT

while IFS= read -r -d '' path; do
    rel="${path#"$live"/}"
    size=$(stat -c%s "$path" 2>/dev/null || echo 0)
    live_kind=$(kind "$path")

    if [ -e "$payload/$rel" ] || [ -L "$payload/$rel" ]; then
        payload_kind=$(kind "$payload/$rel")
        if [ "$live_kind" = "$payload_kind" ] && cmp -s "$path" "$payload/$rel"; then
            same=$((same + 1)); same_bytes=$((same_bytes + size))
            continue
        fi
        changed=$((changed + 1)); changed_bytes=$((changed_bytes + size))
        if declared "$accept_changed" "$rel"; then
            changed_ok=$((changed_ok + 1)); changed_ok_bytes=$((changed_ok_bytes + size))
            printf '%s\t%s\t%s\n' "$size" "$rel" "$live_kind->$payload_kind" >> "$changed_ok_list"
        else
            printf '%s\t%s\t%s\n' "$size" "$rel" "$live_kind->$payload_kind" >> "$changed_list"
        fi
        continue
    fi

    if [ -e "$(source_for "$rel")" ]; then
        covered=$((covered + 1)); covered_bytes=$((covered_bytes + size))
        if declared "$accept_removed" "$rel"; then
            covered_ok=$((covered_ok + 1)); covered_ok_bytes=$((covered_ok_bytes + size))
            printf '%s\t%s\n' "$size" "$rel" >> "$removed_ok_list"
        else
            printf '%s\t%s\n' "$size" "$rel" >> "$covered_list"
        fi
        continue
    fi

    removed=$((removed + 1)); removed_bytes=$((removed_bytes + size))
    if declared "$accept_removed" "$rel"; then
        removed_ok=$((removed_ok + 1)); removed_ok_bytes=$((removed_ok_bytes + size))
        printf '%s\t%s\n' "$size" "$rel" >> "$removed_ok_list"
    else
        printf '%s\t%s\n' "$size" "$rel" >> "$removed_list"
    fi
done < <(find "$live" -mindepth 1 \( -type f -o -type l \) -print0)

undeclared_removed=$((removed - removed_ok))
undeclared_changed=$((changed - changed_ok))
undeclared_covered=$((covered - covered_ok))

status=0
if [ "$undeclared_removed" -gt 0 ]; then status=3
elif [ "$undeclared_changed" -gt 0 ]; then status=4
elif [ "$undeclared_covered" -gt 0 ]; then status=5
fi

if [ "$json" = "1" ]; then
    printf '{"live":"%s","payload":"%s","same":%d,"covered":%d,"covered_undeclared":%d,"removed":%d,"removed_undeclared":%d,"removed_bytes":%d,"changed":%d,"changed_undeclared":%d,"changed_bytes":%d,"exit":%d}\n' \
        "$live" "$payload" "$same" "$covered" "$undeclared_covered" "$removed" "$undeclared_removed" "$removed_bytes" "$changed" "$undeclared_changed" "$changed_bytes" "$status"
    exit "$status"
fi

echo "parity-policy: live    $live"
echo "parity-policy: payload $payload"
echo "parity-policy: same      $same file(s), $same_bytes bytes"
echo "parity-policy: covered   $covered file(s), $covered_bytes bytes, of them $undeclared_covered undeclared (not carried, but the repository holds a source)"
echo "parity-policy: removed   $removed file(s), $removed_bytes bytes, of them $undeclared_removed undeclared"
echo "parity-policy: changed   $changed file(s), $changed_bytes bytes, of them $undeclared_changed undeclared"

if [ "$undeclared_removed" -gt 0 ]; then
    echo "parity-policy: REFUSED - the payload would remove files that have no source in the repository." >&2
    echo "parity-policy: $undeclared_removed file(s), $removed_bytes bytes at risk. Nothing was touched. Largest first:" >&2
    sort -rn "$removed_list" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  would remove %12s  %s\n' "$size" "$rel" >&2
    done
fi
if [ "$undeclared_changed" -gt 0 ]; then
    echo "parity-policy: REFUSED - the payload would change files whose change is not declared." >&2
    echo "parity-policy: $undeclared_changed file(s), $changed_bytes bytes. Nothing was touched. Largest first:" >&2
    sort -rn "$changed_list" | head -20 | while IFS=$'\t' read -r size rel kinds; do
        printf '  would change %12s  %s  (%s)\n' "$size" "$rel" "$kinds" >&2
    done
    echo "parity-policy: a change is accepted only when its path is listed in --accept-changed, one path per line," >&2
    echo "parity-policy: with the reason on the line below it as a '# ' comment." >&2
fi
if [ "$undeclared_covered" -gt 0 ]; then
    echo "parity-policy: REFUSED - the payload would drop files the repository could rebuild, and that was not declared." >&2
    echo "parity-policy: $undeclared_covered file(s), $covered_bytes bytes. Nothing was touched. Largest first:" >&2
    sort -rn "$covered_list" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  would drop %12s  %s  (rebuildable, not rebuilt)\n' "$size" "$rel" >&2
    done
    echo "parity-policy: rebuilding it is a possibility, not a result. Declare it in --accept-removed with the reason," >&2
    echo "parity-policy: or carry it in the payload." >&2
fi
if [ "$status" -eq 0 ]; then
    echo "parity-policy: accepted - nothing leaves the site undeclared, and every change is declared"
fi
exit "$status"
