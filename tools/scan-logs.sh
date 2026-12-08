#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - look through logs for a secret before sharing them:
#
#   tools/scan-logs.sh [--ask] <file or folder> ...
#
# (tools/scan_logs.py says what it checks). Run it on logs pulled from the
# console (make logs) or from the bench (build/bench-play/logs) before they
# leave your machine. Exit status 0: nothing found.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PY=python3.12
command -v "$PY" >/dev/null 2>&1 || PY=python3
exec "$PY" "$ROOT/tools/scan_logs.py" "$@"
