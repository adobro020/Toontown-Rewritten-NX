#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Copies the app folder's logs/ (sdmc:/switch/Toontown-Rewritten-NX2/, or
# Toontown-Rewritten-NX/ with SWITCH=1) from the console (Sphaira's FTP
# server) into build/console-logs/<date-time>/ (git-ignored). Nothing on the
# console is changed or deleted. With a folder under the app's (Phase 8:
# data/nx2-test/frames, the frame captures), that folder instead, into
# build/console-logs/<date-time>-<its last name>/.
#
#   tools/pull-logs.sh [folder]
#   make logs IP=<console> [PORT=<ftp port>] [SWITCH=1]
#   make frames IP=<console>
#
# Read what comes back before committing any of it under docs/hardware/:
# the logs are filtered on the console (host/platform/log.c), but check.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=tools/console-lib.sh
. "$root/tools/console-lib.sh"
console_load "$root"

what=${1:-logs}
dest="$root/build/console-logs/$(date +%Y%m%d-%H%M%S)"
[ "$what" = logs ] || dest="$dest-${what##*/}"
mkdir -p "$dest"
remote=$(remote_path "$what")

start=$(date +%s)
if ! lftp_run <<<"mirror --verbose=1 --no-perms \"$remote\" \"$dest\""; then
    # Leave no empty folder behind for "latest" to be confused with.
    rmdir "$dest" 2>/dev/null || true
    exit 1
fi
end=$(date +%s)

count=$(find "$dest" -type f | wc -l | tr -d ' ')
bytes=$(find "$dest" -type f -exec cat {} + | wc -c | tr -d ' ')
echo "$what: $count files, $bytes bytes from $CONSOLE_IP:$CONSOLE_PORT in $((end - start)) s -> ${dest#"$root"/}"
[ "$what" != logs ] || ln -sfn "$(basename "$dest")" "$root/build/console-logs/latest"

if [ -f "$dest/probe-results.jsonl" ]; then
    python3 "$root/tools/probe_report.py" summary "$dest/probe-results.jsonl" || true
fi
