#!/usr/bin/env bash
# Check a publish against the site it is about to replace.
#
#   ./tools/publish-parity.sh --live <the site's nawah/> --payload <the staged tree> --repo <checkout>
#
# Why this exists: tools/publish-web.sh rebuilds nawah/ from scratch. On 28
# December 2026 the live tree held 402 files (552 MB) with no source anywhere in
# this repository - the page itself (index.html), graph.mjs, play.js,
# history.mjs, the service worker, touch/, slice/, hud/ and the *-b64.mjs
# atlases. One run of the publish script from main would have deleted all of
# them.
#
# The rule, from the project owner: no publish may reduce production content
# unless every file it removes is either documented as no longer needed or has a
# tested equivalent. So:
#
#   * a file the payload does not carry, and the repository has no source for,
#     stops the publish. This is the default and there is no flag that skips it.
#   * a file the payload carries with different bytes is reported, counted and
#     listed: a replacement is not a removal, but the run has to say how much of
#     the site changes.
#
# Exit 0: nothing disappears without a source, and the changed files are listed.
# Exit 3: the publish would delete files the repository cannot reproduce.
#         Nothing has been touched.
set -euo pipefail

live=""
payload=""
repo=""
while [ $# -gt 0 ]; do
    case "$1" in
        --live) live="${2:-}"; shift 2 ;;
        --payload) payload="${2:-}"; shift 2 ;;
        --repo) repo="${2:-}"; shift 2 ;;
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

live=$(cd "$live" && pwd)
payload=$(cd "$payload" && pwd)
repo=$(cd "$repo" && pwd)

gone=$(mktemp)
changed=$(mktemp)
trap 'rm -f "$gone" "$changed"' EXIT

gone_count=0
gone_bytes=0
changed_count=0
changed_bytes=0

while IFS= read -r -d '' file; do
    rel="${file#"$live"/}"
    if [ -f "$payload/$rel" ]; then
        # Carried by the new tree. Same bytes is nothing to say; different bytes
        # is a replacement, which is reported, not refused.
        if ! cmp -s "$file" "$payload/$rel"; then
            size=$(stat -c%s "$payload/$rel")
            changed_count=$((changed_count + 1))
            changed_bytes=$((changed_bytes + size))
            printf '%s\t%s\n' "$size" "$rel" >> "$changed"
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

if [ "$changed_count" -gt 0 ]; then
    echo "publish-parity: $changed_count file(s), $changed_bytes bytes, would be replaced with different bytes:"
    sort -rn "$changed" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  replaced %12s  %s\n' "$size" "$rel" >&2
    done
fi

if [ "$gone_count" -gt 0 ]; then
    echo "publish-parity: refusing to publish." >&2
    echo "publish-parity: $gone_count file(s), $gone_bytes bytes, are on the site with no source in the repository." >&2
    echo "publish-parity: the publish would delete them. Nothing was touched." >&2
    echo "publish-parity: largest first:" >&2
    sort -rn "$gone" | head -20 | while IFS=$'\t' read -r size rel; do
        printf '  would delete %12s  %s\n' "$size" "$rel" >&2
    done
    exit 3
fi

echo "publish-parity: every file on the site is carried by the staged tree or has a source here"
