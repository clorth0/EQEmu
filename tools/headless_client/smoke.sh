#!/usr/bin/env bash
# One-bot smoke check. Needs a database and a built server, same as the load script.
#   ./tools/headless_client/smoke.sh
#
# Checks:
#   1. Walk moves the saved character position in qeynos (spawn x is about -510).
#   2. --zones qeynos,qeynos2,qeytoqrg walks to each zone line, visits each zone,
#      logs no MQZone/CheatDetected/Closest zone point lines, and disconnects cleanly.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export HEADLESS_MAX_PLAYERS=1
export HEADLESS_LOAD_SECONDS="${HEADLESS_LOAD_SECONDS:-12}"
export HEADLESS_ZONES="${HEADLESS_ZONES:-qeynos,qeynos2,qeytoqrg}"
export HEADLESS_SMOKE=1
exec python3 "${ROOT}/perf/player_load.py" --smoke
