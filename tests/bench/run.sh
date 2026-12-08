#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The PC bench's test suites (make bench, make test-nx2like), in
# docker/bench-arm64 after runtime/build-bench.sh:
#
#   tests/bench/run.sh plain     upstream's five tests and ours, one gx
#                                process each, then the console's list in
#                                one process
#   tests/bench/run.sh nx2like   the same under the console's constraints
#                                (gx-bench -x), then one deliberate violation
#                                of each of C1-C4 and C6, which must end the
#                                run with that constraint named
#
# The guest runs natively (arm64 container on Apple silicon), not under
# qemu-user. Logs: build/bench/logs/<mode>/<test>.log. Exit 0 when all pass.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
B=$ROOT/build/bench
GX=$B/gx-bench
IMG=$B/test-rootfs.ext4
LOGS=$B/logs/$MODE
TIMEOUT=${TIMEOUT:-180}
case $MODE in
plain) X='' LIKE='' ;;
nx2like) X=-x LIKE=1 ;;
# The Switch 1 (ADR 0032): nx2-like, on a Cortex-A57 under qemu-user with the
# Switch 1's memory and its three cores (tests/bench/gx-a57.sh, docker/bench-nx1).
nx1like) X="-x -c 3" LIKE=1 GX=$ROOT/tests/bench/gx-a57.sh TIMEOUT=$((TIMEOUT * 4)) ;;
*) echo "run.sh: plain, nx2like or nx1like" >&2; exit 2 ;;
esac
if [ ! -x "$GX" ] || [ ! -e "$IMG" ]; then
	echo "run.sh: build first (make bench-build)" >&2
	exit 2
fi
rm -rf "$LOGS"
mkdir -p "$LOGS"

failed=0
passed=0
results=()
note() { results+=("$1"); }

# run <name> <expected exit> <pattern that must be in the log> <gx args...>
run() {
	local name=$1 want=$2 pattern=$3 log=$LOGS/$1.log code
	shift 3
	# The log gets gx's lines (-l) and, appended, its raw stderr: the fault
	# report (C1) is written there directly, as the log's lock may be held.
	# shellcheck disable=SC2086,SC2094
	timeout "$TIMEOUT" "$GX" $X -l "$log" "$@" >>"$log" 2>&1
	code=$?
	if [ "$code" = "$want" ] && grep -q -- "$pattern" "$log" &&
		{ [ "$want" != 0 ] || ! grep -q '^\(.*\] \)\?FAIL' "$log"; }; then
		passed=$((passed + 1))
		note "PASS  $name"
		return 0
	fi
	failed=$((failed + 1))
	note "FAIL  $name (exit $code, wanted $want), see ${log#"$ROOT"/}"
	tail -n 25 "$log" | sed 's/^/      /' >&2
	return 1
}

# check <name> <condition text> <command...>: an extra property of a log.
check() {
	local name=$1 what=$2
	shift 2
	if "$@"; then
		note "  ok  $name: $what"
	else
		failed=$((failed + 1))
		note "FAIL  $name: $what"
	fi
}

echo "== $MODE: one gx process per test ($([ "$MODE" = nx1like ] && echo "qemu-user as a Cortex-A57" || echo "native arm64, no qemu-user"))"
for t in hello threads timers dl; do
	run "$t" 0 '\] PASS$' "$IMG" "/bin/$t"
done
run net 0 '\] PASS$' -n "$IMG" /bin/net
run netconnect 0 '\] PASS$' -n "$IMG" /bin/netconnect
run netcard 0 '\] PASS$' -n "$IMG" /bin/netcard
run dmiid 0 '\] PASS$' "$IMG" /bin/dmiid
run x86data 0 '\] PASS$' "$IMG" /bin/x86data
log=$LOGS/x86data.log
if [ -n "$LIKE" ]; then
	# Plain mode has one window for everything; only here are they apart.
	placed=$(sed -n 's/.*\] placed: at \(0x[0-9a-f]*\).*/\1/p' "$log")
	check x86data "the mapping gx placed is outside the window of images" \
		bash -c "grep 'foreign code of /data/x86-blob.elf at $placed' '$log' | grep -vq 'window of images'"
fi
check x86data "no x86 word was patched (no veneer pool opened for it)" \
	bash -c "! grep -q 'no veneer left' '$log'"
run bridge 0 '\] PASS$' "$IMG" /bin/bridge
log=$LOGS/bridge.log
check bridge "the guest's log line reached the host log, its secret redacted" \
	bash -c "grep -q 'guest info: bridge test line, password=\[REDACTED\]' '$log' && ! grep -q hunter2 '$log'"
run stdio 0 '\] PASS$' -p -i "a line from the host" "$IMG" /bin/stdio
log=$LOGS/stdio.log
check stdio "stdin and fd 3 carried the host's line, fd 4 carried the reply" \
	bash -c "grep -q 'stdin: \"a line from the host\"; fd 3: \"a line from the host\"' '$log' &&
		 grep -q 'fd4: reply to \"a line from the host\"' '$log'"
check stdio "secrets on stdout and stderr redacted in the log" \
	bash -c "grep -q 'password=\[REDACTED\]' '$log' && grep -q 'token=\[REDACTED\]' '$log' &&
		 ! grep -q 'hunter2\|abc123' '$log'"
# In the container's own file system: over the Mac's shared folder (virtiofs)
# hostfs hung removing a file just written (not looked into; the console's
# folder is the SD card).
hostdir=$(mktemp -d)
run mounts 0 '\] PASS$' -m "$hostdir:/mnt/data" "$IMG" /bin/mounts
# What the test made is gone again; what is left is the guest's HOME and
# XDG folders, which the host makes on data/ (runtime/ext/guestenv.c).
check mounts "the file reached the host folder and was removed again" \
	bash -c "grep -q 'wrote and read back' '$LOGS/mounts.log' && ! ls -A '$hostdir' | grep -q mounts-test"
check mounts "the guest's HOME and XDG folders are on data/" \
	bash -c "[ \"\$(ls -A '$hostdir' | tr '\n' ' ')\" = 'config home share state ' ]"
rm -rf "$hostdir"
run semexit 0 '\] PASS$' "$IMG" /bin/semexit
run signals 0 '\] PASS$' "$IMG" /bin/signals
run ptrace 0 '\] PASS$' "$IMG" /bin/ptrace
note "      $(grep -o 'ptrace(PTRACE_TRACEME) = .*' "$LOGS/ptrace.log" | head -1)"
run execve 0 '\] PASS$' "$IMG" /bin/execve 100
log=$LOGS/execve.log
check execve "no environment value in the log" bash -c "! grep -q 'fake-[0-9a-f]\{8\}' '$log'"
note "      $(grep -o 'after 100 rounds.*' "$log" | head -1)"
if [ "$MODE" = plain ]; then
	run jitcount 0 '\] PASS$' "$IMG" /bin/jitcount 1000
else
	run jitcount 0 '\] PASS$' "$IMG" /bin/jitcount 100
fi
note "      $(grep -o 'jitcount: [0-9]* of .*' "$LOGS/jitcount.log" | head -1)"
if [ -n "$LIKE" ]; then
	# RO's records follow the console's kaiHEN (runtime/ext/rolimit.h, ADR
	# 0027): by default the oldest supported, 512, which the 513th mapping
	# passes; with HEN protocol 14 (kaiHEN 20261201.1) 3584, so 1,000
	# libraries (2,000 mappings) fit.
	run jitcount-ro512 102 'nx2like: C2: [0-9]* code mappings, more than 512$' "$IMG" /bin/jitcount 600
	GX_KAIHEN_PROTOCOL=14 run jitcount-ro3584 0 '\] PASS$' "$IMG" /bin/jitcount 1000
	check jitcount-ro3584 "the bench modelled 3584 records and 1,000 libraries were mapped" \
		bash -c "grep -q \"RO's JIT records: 3584\" '$LOGS/jitcount-ro3584.log' &&
			 grep -q 'jitcount: 1000 of 1000 mappings made' '$LOGS/jitcount-ro3584.log'"
	note "      $(grep -o 'jitcount: [0-9]* of .*' "$LOGS/jitcount-ro3584.log" | head -1)"
fi

echo "== $MODE: the console's list in one process (runlist.c)"
hostdir=$(mktemp -d)
# As many as the list has (lists/bench.txt, copied to /etc/bench.txt).
n=$(grep -cv '^[[:space:]]*\(#\|$\)' "$(dirname "$0")/lists/bench.txt")
run list 0 "tests done: $n passed, 0 failed, of $n" -n -m "$hostdir:/mnt/cache" -L /etc/bench.txt "$IMG"
rm -rf "$hostdir"

if [ -n "$LIKE" ]; then
	echo "== $MODE: deliberate violations (each must end the run naming its constraint)"
	run v_c1 101 'nx2like: C1 violated' "$IMG" /bin/v_c1
	run v_c2 102 'nx2like: C2 violated' "$IMG" /bin/v_c2
	run v_c3 103 'nx2like: C3 violated' "$IMG" /bin/v_c3
	run v_c4 104 'nx2like: C4 violated' "$IMG" /bin/v_c4
	run v_c6 106 'nx2like: C6 violated' "$IMG" /bin/v_c6
fi

echo "== $MODE: budgets (peaks per test)"
for f in "$LOGS"/*.log; do
	line=$(grep -o 'budgets at exit: .*' "$f" | tail -1)
	[ -n "$line" ] && printf '  %-11s %s\n' "$(basename "${f%.log}")" "${line#budgets at exit: }"
done

echo "== $MODE: summary"
printf '%s\n' "${results[@]}"
echo "$MODE: $passed passed, $failed failed"
[ "$failed" = 0 ]
