#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The guest's Python tests (Phase 4, tests/guest/python) on the PC bench, in
# docker/bench-arm64 after `make rootfs` and `make bench-build`:
#
#   tests/bench/python.sh plain      one gx process per test, then the
#   tests/bench/python.sh nx2like    console's list in one process (runlist.c)
#
# The root is build/rootfs/rootfs.ext4 (the real one, as the console mounts
# it); data/ and cache/ are host folders in the container mounted with hostfs
# as on the console. The fake TTR API (tools/fake_ttr_api/guest.py) runs in
# the container; the guest reaches it at 10.0.2.2 through gx's NAT.
# TTR_LIVE=1 allows the one request to TTR's real servers (t_live.py); off,
# that test reports SKIP.
#
# Logs: build/bench/logs/python-<mode>/; numbers: summary.txt there.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GX=$ROOT/build/bench/gx-bench
IMG=$ROOT/build/rootfs/rootfs.ext4
FIXTURE=$ROOT/build/fixtures/nx2-fixture.bz2
LOGS=$ROOT/build/bench/logs/python-$MODE
TIMEOUT=${TIMEOUT:-300}
PY=/opt/python/bin/python3.12
case $MODE in
plain) X='' ;;
nx2like) X=-x ;;
# The Switch 1 (ADR 0032): nx2-like, on a Cortex-A57 under qemu-user with the
# Switch 1's memory and its three cores (tests/bench/gx-a57.sh, docker/bench-nx1).
nx1like) X="-x -c 3" GX=$ROOT/tests/bench/gx-a57.sh TIMEOUT=$((TIMEOUT * 4)) ;;
*) echo "python.sh: plain, nx2like or nx1like" >&2; exit 2 ;;
esac
for f in "$GX" "$IMG"; do
	[ -e "$f" ] || { echo "python.sh: no $f (make bench-build rootfs)" >&2; exit 2; }
done
rm -rf "$LOGS"
mkdir -p "$LOGS"
python3.12 "$ROOT/tools/make_fixture.py" "$FIXTURE" >/dev/null

# data/ and cache/ in the container's own file system (hostfs over the Mac's
# shared folder hung in Phase 3).
work=$(mktemp -d)
data=$work/data
cache=$work/cache
mkdir -p "$data" "$cache"
(cd "$ROOT" && exec python3.12 -m tools.fake_ttr_api.guest --data "$data" --cache "$cache" \
	--advertise 10.0.2.2 --fixture "$FIXTURE" ${TTR_LIVE:+--live}) >"$LOGS/fake-server.log" 2>&1 &
fake=$!
trap 'kill $fake 2>/dev/null; wait $fake 2>/dev/null; rm -rf "$work"' EXIT
for _ in $(seq 100); do
	[ -e "$data/nx2-test/config.json" ] && break
	sleep 0.1
done
[ -e "$data/nx2-test/config.json" ] || { cat "$LOGS/fake-server.log" >&2; exit 2; }

failed=0
passed=0
results=()
note() { results+=("$1"); }

# run <name> <expected exit> <pattern> <gx args...>
run() {
	local name=$1 want=$2 pattern=$3 log=$LOGS/$1.log code
	shift 3
	# shellcheck disable=SC2086,SC2094
	timeout "$TIMEOUT" "$GX" $X -n -m "$data:/mnt/data" -m "$cache:/mnt/cache" -l "$log" "$@" >>"$log" 2>&1
	code=$?
	if [ "$code" = "$want" ] && grep -q -- "$pattern" "$log" && ! grep -q '^\(.*\] \)\?FAIL' "$log"; then
		passed=$((passed + 1))
		note "PASS  $name$(grep -q '\] SKIP ' "$log" && echo " (with a SKIP: $(grep -o 'SKIP .*' "$log" | head -1))")"
		return 0
	fi
	failed=$((failed + 1))
	note "FAIL  $name (exit $code, wanted $want), see ${log#"$ROOT"/}"
	grep -- '\] check: .*FAILED\|\] FAIL\|Traceback\|Error' "$log" | head -n 20 | sed 's/^/      /' >&2
	tail -n 15 "$log" | sed 's/^/      /' >&2
	return 1
}

tests=(imports noproc files crypto keyring ssl downloads patch live)
echo "== python $MODE: one gx process per test (root build/rootfs/rootfs.ext4)"
for t in "${tests[@]}"; do
	# One request to TTR per run (rule 5): the live test makes it in the
	# list below, not here as well.
	if [ "$t" = live ] && [ -n "${TTR_LIVE:-}" ]; then
		note "  --  py-live: in the list only (one TTR request per run)"
		continue
	fi
	run "py-$t" 0 '\] PASS$' "$IMG" "$PY" "/opt/Toontown-Rewritten-NX/tests/t_$t.py"
done
echo "== python $MODE: the console's list in one process (runlist.c)"
n=${#tests[@]}
run list 0 "tests done: $n passed, 0 failed, of $n" -L /etc/bench.txt "$IMG"

# Numbers for docs/perf/python.md.
{
	echo "python $MODE, $(date -u +%Y-%m-%dT%H:%M:%SZ), image $(sha256sum "$IMG" | cut -c1-16)"
	log=$LOGS/py-imports.log
	libs=$(grep -o 'gx: code of [^ ]*' "$log" | sort -u | wc -l)
	echo "shared objects mapped as code for the launcher's imports: $libs"
	grep -o 'gx: code of [^ ]*' "$log" | sort -u | sed 's/gx: code of /  /'
	echo "budgets at exit (py-imports): $(grep -o 'budgets at exit: .*' "$log" | tail -1 | cut -d: -f2-)"
	start=$(sed -n 's/^\[ *\([0-9.]*\)\] gx: running.*/\1/p' "$log" | head -1)
	done=$(sed -n 's/^\[ *\([0-9.]*\)\] \[[0-9]*\] imports done.*/\1/p' "$log" | head -1)
	[ -n "$start" ] && [ -n "$done" ] &&
		echo "interpreter start to imports done (own process): $(echo "$done - $start" | bc) s"
	log=$LOGS/list.log
	start=$(sed -n 's/^\[ *\([0-9.]*\)\] TEST py-imports begin.*/\1/p' "$log" | head -1)
	done=$(sed -n 's/^\[ *\([0-9.]*\)\] \[[0-9]*\] imports done.*/\1/p' "$log" | head -1)
	[ -n "$start" ] && [ -n "$done" ] &&
		echo "interpreter start to imports done (in the list): $(echo "$done - $start" | bc) s"
	echo "metrics:"
	grep -ho '\] METRIC .*' "$LOGS"/py-*.log | sed 's/^\] METRIC /  /'
	echo "budgets at exit, per test:"
	for f in "$LOGS"/py-*.log; do
		printf '  %-13s %s\n' "$(basename "${f%.log}")" "$(grep -o 'budgets at exit: .*' "$f" | tail -1 | cut -d: -f2-)"
	done
	grep 'TEST .* (exit' "$LOGS/list.log" | sed 's/^\[[^]]*\] /  list: /'
} >"$LOGS/summary.txt"
cat "$LOGS/summary.txt"

# Issue #23: the guest's tests print nothing secret; a [REDACTED] in their
# logs is a line the host's filter mistook for one.
if grep -q '\[REDACTED\]' "$LOGS"/*.log; then
	failed=$((failed + 1))
	note "FAIL  [REDACTED] in a guest test's log: $(grep -l '\[REDACTED\]' "$LOGS"/*.log | xargs -n1 basename | paste -sd' ')"
fi

echo "== python $MODE: summary"
printf '%s\n' "${results[@]}"
echo "python $MODE: $passed passed, $failed failed"
[ "$failed" = 0 ]
