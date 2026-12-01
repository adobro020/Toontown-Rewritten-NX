#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The launcher adapter (Phase 5) on the PC bench, in docker/bench-arm64 after
# `make rootfs` and `make bench-build`:
#
#   tests/bench/adapter.sh plain      the scenario suite (tests/adapter) with
#   tests/bench/adapter.sh nx2like    the driver in this container and the
#                                     adapter in the guest root under gx-bench
#                                     -P; the login UI's flows (Phase 6, the
#                                     headless UI relayed to the adapter);
#                                     then the scripted list (the C driver,
#                                     runtime/ext/protodrive.c) with an 8 MB
#                                     big file
#
# NX2_SMALL_FS: a small file system for the disk-full scenario (the Makefile
# gives the container a 2 MB tmpfs). Logs: build/bench/logs/adapter-<mode>/.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GX=$ROOT/build/bench/gx-bench
IMG=$ROOT/build/rootfs/rootfs.ext4
LOGS=$ROOT/build/bench/logs/adapter-$MODE
case $MODE in
plain) X= ;;
nx2like) X=-x ;;
*) echo "adapter.sh: plain or nx2like" >&2; exit 2 ;;
esac
for f in "$GX" "$IMG"; do
	[ -e "$f" ] || { echo "adapter.sh: no $f (make bench-build rootfs)" >&2; exit 2; }
done
rm -rf "$LOGS"
mkdir -p "$LOGS"
failed=0

echo "== adapter $MODE: the scenario suite (tests/adapter), adapter under gx-bench -P"
(cd "$ROOT" && NX2_DRIVE_TRANSPORT=gx-$MODE python3.12 -m pytest -p no:cacheprovider \
	--basetemp="/tmp/adapter-$MODE" -q -rs tests/adapter) >"$LOGS/pytest.txt" 2>&1 || failed=1
tail -n 4 "$LOGS/pytest.txt"
# Every test's logs, for the record (the folders are in the container).
find "/tmp/adapter-$MODE" -name '*.log' -path '*/logs/*' | while read -r f; do
	t=$(echo "$f" | sed -E "s|/tmp/adapter-$MODE/([^/]+)/run/logs/(.*)|\1-\2|")
	cp "$f" "$LOGS/$t"
done

echo "== adapter $MODE: the login UI (tests/gui/test_flow.py), headless, adapter under gx-bench -P"
(cd "$ROOT" && NX2_DRIVE_TRANSPORT=gx-$MODE python3.12 -m pytest -p no:cacheprovider \
	--basetemp="/tmp/gui-$MODE" -q -rs tests/gui/test_flow.py) >"$LOGS/gui-flow.txt" 2>&1 || failed=1
tail -n 2 "$LOGS/gui-flow.txt"
find "/tmp/gui-$MODE" -name 'ui.log' | while read -r f; do
	t=$(echo "$f" | sed -E "s|/tmp/gui-$MODE/([^/]+)/.*|\1|")
	cp "$f" "$LOGS/gui-$t-ui.log"
done

echo "== adapter $MODE: the console's list with the C driver (/etc/bench-drive.txt)"
work=$(mktemp -d)
mkdir -p "$work/data" "$work/game" "$work/cache/tmp"
# Something an earlier run left in TMPDIR: the host empties it (issue #21).
echo "left by an earlier run" >"$work/cache/tmp/stale-file"
mkdir -p "$work/cache/tmp/stale-dir" && echo x >"$work/cache/tmp/stale-dir/f"
(cd "$ROOT" && exec python3.12 tools/drive.py serve --advertise 10.0.2.2 --bind 127.0.0.1 --port 0 \
	--stage "$work" --big-mb 8) >"$LOGS/fake-server.log" 2>&1 &
fake=$!
trap 'kill $fake 2>/dev/null; wait $fake 2>/dev/null; rm -rf "$work"' EXIT
for _ in $(seq 300); do
	[ -e "$work/data/nx2-test/adapter-flow.script" ] && break
	sleep 0.1
done
log=$LOGS/drive-list.log
# shellcheck disable=SC2086,SC2094
timeout 300 "$GX" $X -n -p -m "$work/data:/mnt/data" -m "$work/game:/mnt/game" \
	-m "$work/cache:/mnt/cache" -l "$log" -L /etc/bench-drive.txt "$IMG" >>"$log" 2>&1
code=$?
kill $fake 2>/dev/null
wait $fake 2>/dev/null
if [ "$code" = 0 ] && grep -q 'tests done: 1 passed, 0 failed, of 1' "$log" &&
	grep -q 'drive adapter-flow: script done' "$log" &&
	grep -q '/mnt/cache/tmp emptied: 2 file(s)' "$log" && [ ! -e "$work/cache/tmp/stale-file" ]; then
	echo "PASS  drive-list ($(grep -c 'drive adapter-flow: step' "$log") steps; cache/tmp emptied at start)"
else
	echo "FAIL  drive-list (exit $code), see ${log#"$ROOT"/}"
	grep 'FAIL\|drive \|Traceback\|TEST ' "$log" | tail -n 20 | sed 's/^/      /'
	failed=1
fi
# Rule 4: the script's fixture password is in no log or file of that run.
if grep -rqs 'nx2-fixture-Passw0rd' "$log" "$work/data/launcher" "$work/cache" "$work/game" 2>/dev/null; then
	echo "FAIL  drive-list: the fixture password is in a log or a file"
	failed=1
fi
# Issue #23: nothing secret is printed, so a [REDACTED] in a host log means a
# line the filter mistook for a secret (or a secret that got there).
hits=$(grep -l '\[REDACTED\]' "$LOGS"/*gx.log "$log" 2>/dev/null | wc -l)
if [ "$hits" != 0 ]; then
	echo "FAIL  [REDACTED] in $hits host log(s):"
	grep -h '\[REDACTED\]' "$LOGS"/*gx.log "$log" | sed 's/^/      /' | head -n 5
	failed=1
else
	echo "PASS  no [REDACTED] in any host log"
fi
cat "$LOGS/fake-server.log"
echo "== adapter $MODE: $(grep -E '^[0-9]+ (passed|failed)' "$LOGS/pytest.txt" | tail -1)"
grep 'leak scan' "$LOGS/pytest.txt"
[ "$failed" = 0 ]
