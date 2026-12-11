#!/usr/bin/env bash
# Check that lobby and player limits are configurable from the command line.
#
# Usage: limits.sh <server-binary>

set -uo pipefail

HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

command -v python3 >/dev/null || exit 77

exec python3 "$HERE/limits.py" "$@"
