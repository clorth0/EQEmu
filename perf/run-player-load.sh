#!/usr/bin/env bash
# Boot a local EQEmu stack and measure zone CPU/RSS with headless Titanium clients.
#
#   ./perf/run-player-load.sh
#   HEADLESS_LOAD_SECONDS=300 HEADLESS_MAX_PLAYERS=50 ./perf/run-player-load.sh
#
# Reuses the private MariaDB and PEQ import from perf/harness.py.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
exec python3 "${ROOT}/perf/player_load.py" "$@"
