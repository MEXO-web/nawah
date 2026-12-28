#!/usr/bin/env bash
# Check a publish against the site it is about to replace.
#
#   ./tools/publish-parity.sh --live <the site's nawah/> --payload <the staged tree> --repo <checkout> [--accept-changed <file>]
#
# Why this exists: tools/publish-web.sh rebuilds nawah/ from scratch. On 28
# December 2026 the live tree held 402 files (552 MB) with no source anywhere in
# this repository - the page itself (index.html), graph.mjs, play.js,
# history.mjs, the service worker, touch/, slice/, hud/ and the *-b64.mjs
# atlases. One run of the publish script from main would have deleted all of
# them. Worse, it would have replaced index.html - a hand-written page of 73
# elements - with the page the build makes from shell.html, which is a different
# page of 70. A deletion shows up in a file count; a replacement does not, and
# the site comes back looking like it worked.
#
# The rule, from the project owner: no publish may reduce production content,
# and no publish may change it, unless every affected file is either documented
# as no longer needed or has a tested equivalent. So there are two rules, with
# two messages, because "this will be removed" and "this will be changed" are
# different problems:
#
#   removal  a file the payload does not carry, and the repository has no source
#            for. Refused. There is no flag that skips it.
#   change   a file the payload carries with different bytes. Refused unless the
#            path is listed in the file given to --accept-changed, one path per
#            line, with the reason on the line after it as a # comment. That file
#            is the documented decision: it says which changes are intended and
#            tested, and a reviewer can read it.
#
# Exit 0: nothing is removed without a source, and every changed path is declared.
# Exit 3: the publish would remove files the repository cannot reproduce.
# Exit 4: the publish would change files whose change is not declared.
# In every refusal nothing has been touched.
set -euo pipefail

live=""
payload=""
repo=""
accept=""
while [ $# -gt 0 ]; do
    case "$1" in
        --live) live="${2:-}"; shift 2 ;;
        --payload) payload="${2:-}"; shift 2 ;;
        --repo) repo="${2:-}"; shift 2 ;;
        --accept-changed) accept="${2:-}"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
for name in live payload repo; do
    value="${!name}"
    if [ -z "$value" ] || [ ! -d "$value" ]; then
        echo "publish-parity: --$name is not a directory: ${value:-<missing>}" >&2
        exit 2
    fi
done
if [ -n "$accept" ] && [ ! -f "$accept" ]; then
    echo "publish-parity: --accept-changed is not a file: $accept" >&2
    exit 2
fi

live=$(cd "$live" && pwd)
payload=$(cd "$payload" && pwd)
repo=$(cd "$repo" && pwd)

gone=$(mktemp)
changed=$(mktemp)
undeclared=$(mktemp)
trap 'rm -f "$gone" "$changed" "$undeclared"' EXIT

gone_count=0
gone_bytes=0
changed_count=0
changed_bytes=0
undeclared_count=0
undeclared_bytes=0

declared() {
    [ -z "$accept" ] && return 1
    grep -qxF -- "$1" "$accept"
}

while IFS= read -r -d '' file; do
    rel="${file#"$live"/}"
    if [ -f "$payload/$rel" ]; then
        # Carried by the new tree. Same bytes is nothing to say; different bytes
        # is a change, and a change has to be declared.
        if ! cmp -s "$file" "$payload/$rel"; then
            size=$(stat -c%s "$payload/$rel")
            changed_count=$((changed_count + 1))
            changed_bytes=$((changed_bytes + size))
            printf '%s\t%s\n' "$size" "$rel" >> "$changed"
            if ! declared "$rel"; then
                undeclared_count=$((undeclared_count + 1))
                undeclared_bytes=$((undeclared_bytes + size))
                printf '%s\t%s\n' "$size" "$rel" >> "$undeclared"
            fi
        fi
        continue
    fi
    # Not carried. That is only allowed when the repository holds a source for
    # it: the editor's modules live under engine/platform/web/editor/ and are
    # published under editor/, every other path is the same on both sides.
    case "$rel" in
        editor/*) source="$repo/engine/platform/web/editor/${rel#editor/}" ;;
        *) source="$repo/$rel" ;;
    esac
    [ -e "$source" ] && continue
    size=$(stat -c%s "$file")
    gone_count=$((gone_count + 1))
    gone_bytes=$((gone_bytes + size))
    printf '%s\t%s\n' "$size" "$rel" >> "$gone"
done < <(find "$live" -type f -print0)

echo "publish-parity: site $live"
echo "publish-parity: staged $payload"
echo "publish-parity: would remove $gone_count file(s), $gone_bytes bytes"
echo "publish-parity: would change $changed_count file(s), $changed_bytes bytes, of them $undeclared_count undeclared"

status=0

if [ "$gone_count" -gt 0 ]; then
    echo "publish-parity: REFUSED - the publish would remove files that have no source in the repository." >&2
    echo "publish-parity: $gone_count file(s), $gone_bytes bytes at risk. Nothing was touched. Largest first:" >&2
    sort -rn "$gone" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  would remove %12s  %s\n' "$size" "$rel" >&2
    done
    status=3
fi

if [ "$undeclared_count" -gt 0 ]; then
    echo "publish-parity: REFUSED - the publish would change files whose change is not declared." >&2
    echo "publish-parity: $undeclared_count file(s), $undeclared_bytes bytes. Nothing was touched. Largest first:" >&2
    sort -rn "$undeclared" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  would change %12s  %s\n' "$size" "$rel" >&2
    done
    echo "publish-parity: a change is accepted only when its path is listed in the file given to --accept-changed," >&2
    echo "publish-parity: one path per line, with the reason on the line below it as a '# ' comment." >&2
    [ "$status" -eq 0 ] && status=4
fi

if [ "$status" -ne 0 ]; then
    exit "$status"
fi

echo "publish-parity: nothing is removed without a source, and every changed path is declared"
