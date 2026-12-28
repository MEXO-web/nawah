#!/usr/bin/env bash
# A thin wrapper. The rule lives in tools/parity-policy.sh - this script only
# carries the name publish-web.sh already calls. Two scripts deciding for
# themselves what may be deleted is two rules, and the weaker one is a back door.
#
#   ./tools/publish-parity.sh --live <site> --payload <staged tree> --repo <checkout> [--accept-changed <file>]
#
# See tools/parity-policy.sh for what it decides and what the exit codes mean.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
exec bash "$here/parity-policy.sh" "$@"
