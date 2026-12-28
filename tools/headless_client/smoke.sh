#!/usr/bin/env bash
# One-bot smoke check. Needs a database and a built server, same as the load script.
#   ./tools/headless_client/smoke.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export HEADLESS_MAX_PLAYERS=1
export HEADLESS_LOAD_SECONDS="${HEADLESS_LOAD_SECONDS:-20}"
export HEADLESS_SMOKE=1
exec python3 "${ROOT}/perf/player_load.py" --smoke
