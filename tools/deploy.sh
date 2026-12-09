#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Uploads build output to the console over FTP (Sphaira's server), into
# the app's folder and nowhere else (CLAUDE.md rule 6): sdmc:/switch/
# Toontown-Rewritten-NX2/ for a Switch 2 (the default), sdmc:/switch/
# Toontown-Rewritten-NX/ with SWITCH=1.
#
#   tools/deploy.sh [LOCAL[:REMOTE_REL]]...
#   make deploy IP=<console> [PORT=<ftp port>] [SWITCH=1] [FILES="..."]
#
# With no arguments it uploads the NROs that exist in build/ (probe.nro,
# probe-memory.nro). REMOTE_REL is relative to the app's folder and defaults to
# the file's name. If LOGSERVER_HOST is set (tools/console.local), it also
# writes data/logsink.conf so that the console streams its log to
# tools/logserver.py on the Mac.
#
# Uploading is outward-facing: run it when the person who owns the console
# asked for it.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=tools/console-lib.sh
. "$root/tools/console-lib.sh"
console_load "$root"

declare -a items=("$@")
if [ ${#items[@]} -eq 0 ]; then
    for f in build/probe.nro build/probe-memory.nro; do
        [ -f "$root/$f" ] && items+=("$f")
    done
    [ ${#items[@]} -gt 0 ] || console_die "nothing to deploy: build/probe.nro is missing (make probe)"
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

if [ -n "${LOGSERVER_HOST:-}" ]; then
    [[ $LOGSERVER_HOST =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}$ ]] ||
        console_die "LOGSERVER_HOST must be the Mac's IPv4 address"
    printf 'host=%s\nport=%s\n' "$LOGSERVER_HOST" "${LOGSERVER_PORT:-28771}" >"$tmp/logsink.conf"
    items+=("$tmp/logsink.conf:data/logsink.conf")
fi

commands="mkdir -p -f $REMOTE_ROOT/logs"$'\n'"mkdir -p -f $REMOTE_ROOT/data"$'\n'
bytes=0
for item in "${items[@]}"; do
    local_path=${item%%:*}
    rel=${item#*:}
    [ "$rel" = "$item" ] && rel=$(basename "$local_path")
    case "$local_path" in /*) ;; *) local_path="$root/$local_path" ;; esac
    [ -f "$local_path" ] || console_die "no such file: $local_path"
    remote=$(remote_path "$rel")
    commands+="mkdir -p -f $(dirname "$remote")"$'\n'
    commands+="put \"$local_path\" -o \"$remote\""$'\n'
    size=$(wc -c <"$local_path" | tr -d " ")
    bytes=$((bytes + size))
    echo "deploy: $rel ($size bytes) -> sdmc:$remote"
done

start=$(date +%s)
lftp_run <<<"$commands"
end=$(date +%s)
echo "deploy: $bytes bytes to $CONSOLE_IP:$CONSOLE_PORT in $((end - start)) s"
