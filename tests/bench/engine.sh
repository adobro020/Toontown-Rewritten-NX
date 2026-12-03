#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The whole start through to the game (Phase 9) on the PC bench, in
# docker/bench-arm64 after `make bench-build rootfs x86-tests`:
#
#   tests/bench/engine.sh plain | nx2like
#
# tests/engine: the adapter under gx-bench, the fake TTR API serving the
# x86-64 stand-in as TTREngine, the handoff to our Box64; the cookie test
# (the cookie and the game's token in no file and no line sent to the log
# server), the game log switch, the engine's logs/ in memory, the card's
# modes and the last-session record. Logs: build/bench/logs/engine-<mode>/.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
LOGS=$ROOT/build/bench/logs/engine-$MODE
case $MODE in
plain | nx2like) ;;
*) echo "engine.sh: plain or nx2like" >&2; exit 2 ;;
esac
for f in "$ROOT/build/bench/gx-bench" "$ROOT/build/rootfs/rootfs.ext4" "$ROOT/build/x86_64/engine-stub"; do
	[ -e "$f" ] || { echo "engine.sh: no $f (make bench-build rootfs x86-tests)" >&2; exit 2; }
done
rm -rf "$LOGS"
mkdir -p "$LOGS"

# A folder of the repository as data/ and cache/ (make bench-play keeps them
# in build/): on the Mac, Colima's virtiofs ignored seekdir() and every
# listing there never ended (runtime/host/hostfs_posix.c). Here: a listing,
# and cache/tmp emptied, within a minute.
echo "== engine $MODE: folders of the repository through hostfs (listing, cache/tmp emptied)"
share=$LOGS/share
mkdir -p "$share/data/a" "$share/cache/tmp/x"
for i in $(seq 1 50); do echo "$i" >"$share/cache/tmp/x/f$i"; done
X=; [ "$MODE" = nx2like ] && X=-x
# shellcheck disable=SC2086,SC2094
if timeout 60 "$ROOT/build/bench/gx-bench" $X -c 6 -m "$share/data:/mnt/data" -m "$share/cache:/mnt/cache" \
	-l "$LOGS/share.log" "$ROOT/build/rootfs/rootfs.ext4" /opt/python/bin/python3.12 -c \
	"import os; assert 'a' in os.listdir('/mnt/data'); print('listing PASS')" >>"$LOGS/share.log" 2>&1 &&
	grep -q 'cache/tmp emptied: 50 file' "$LOGS/share.log"; then
	echo "PASS  folders of the repository (listing, 50 files emptied from cache/tmp)"
else
	echo "FAIL  folders of the repository (a listing or cache/tmp did not finish), see ${LOGS#"$ROOT"/}/share.log"
	share_failed=1
fi
rm -rf "$share"

echo "== engine $MODE: login, update, handoff to Box64 and the x86-64 stand-in (tests/engine)"
(cd "$ROOT" && NX2_DRIVE_TRANSPORT=gx-$MODE python3.12 -m pytest -p no:cacheprovider \
	--basetemp="/tmp/engine-$MODE" -q -rs tests/engine) >"$LOGS/pytest.txt" 2>&1
rc=$?
tail -n 4 "$LOGS/pytest.txt"
find "/tmp/engine-$MODE" -path '*/logs/*' -type f | while read -r f; do
	cp "$f" "$LOGS/$(basename "$(dirname "$(dirname "$(dirname "$f")")")")-$(basename "$f")"
done
[ -z "${share_failed:-}" ] || rc=1
exit $rc
