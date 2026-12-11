#!/bin/bash
# Launch the Linux client. First argument: directory holding the game data (system/, Model/, Maps/, Sound/, ...).
#   ./run-linux.sh /path/to/data [--direct] [game args]
# --direct also offers the "Debug Server" entry (connect to a typed IP/port without a locator).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DATA="${1:?usage: run-linux.sh <game-data-dir> [--direct] [game args]}"
shift
if [ "${1:-}" = "--direct" ]; then export GUNZ_DIRECT_CONNECT=1; shift; fi
export GUNZ_DATA_DIR="$DATA"
exec "$HERE/build/linux-client/bin/Gunz" "$@"
