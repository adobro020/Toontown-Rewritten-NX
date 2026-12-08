#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Box64 on gx (Phase 7, gate G5), on the PC bench in docker/bench-arm64 after
# `make bench-build rootfs`:
#
#   tests/bench/box64.sh plain      the x86-64 test programs of
#   tests/bench/box64.sh nx2like    tests/guest/x86_64/lists/console.txt, one
#                                   gx process each; then the same list in one
#                                   process, chosen as the console chooses it
#                                   (data/nx2-test/list.txt, gx-bench -L auto);
#                                   then Box64's own test suite
#                                   (third_party/box64/tests), every result
#                                   classified
#
# PROFILE=recompiler (the default since Phase 10) or PROFILE=interpreter
# (BOX64_RCFILE=/etc/box64-interpreter.box64rc: Phase 7's profile, same
# binary). DYNAREC_TEST=1 runs every program with BOX64_DYNAREC_TEST=1: each
# x86 instruction run by the recompiler and the interpreter and compared,
# a divergence printed by Box64 and counted as a failure here. STRESS=<s>
# also runs the thread stress (jitstress) for that long in a process of its
# own (the list's runs it for 10 s; make box64-verify: ten minutes).
#
# The root is build/rootfs/rootfs.ext4 (the console's). data/, cache/ and
# game/ are host folders mounted as on the console; an echo server in the
# container stands for the Mac's (tools/echo_server.py), reached at 10.0.2.2
# through gx's NAT. Six processors (-c 6), as the console announces.
#
# Checks beyond each program's PASS: in nx2-like mode the run asks for no
# memory writable and executable, no code among data and no shared memory
# (the host's counters are zero), and its kernel blocks and code mappings
# stay under the console's budgets. Logs and a summary:
# build/bench/logs/box64-<mode>/.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GX=$ROOT/build/bench/gx-bench
IMG=$ROOT/build/rootfs/rootfs.ext4
LIST=$ROOT/tests/guest/x86_64/lists/console.txt
SUITE=$ROOT/third_party/box64/tests
PROFILE=${PROFILE:-recompiler}
DYNAREC_TEST=${DYNAREC_TEST:-0}
LOGS=$ROOT/build/bench/logs/box64-$MODE
TIMEOUT=${TIMEOUT:-300}
CORES=6
case $MODE in
plain) X='' LIKE='' ;;
nx2like) X=-x LIKE=1 ;;
# The Switch 1 (ADR 0032): nx2-like, on a Cortex-A57 under qemu-user with the
# Switch 1's memory and its three cores (tests/bench/gx-a57.sh, docker/bench-nx1).
nx1like) X=-x LIKE=1 GX=$ROOT/tests/bench/gx-a57.sh CORES=3 TIMEOUT=$((TIMEOUT * 4)) ;;
*) echo "box64.sh: plain, nx2like or nx1like" >&2; exit 2 ;;
esac
case $PROFILE in
recompiler) ;;
interpreter) X="$X -e BOX64_RCFILE=/etc/box64-interpreter.box64rc" LOGS=$LOGS-interpreter ;;
*) echo "box64.sh: PROFILE=recompiler or interpreter" >&2; exit 2 ;;
esac
if [ "$DYNAREC_TEST" = 1 ]; then
	[ "$PROFILE" = recompiler ] || { echo "box64.sh: DYNAREC_TEST needs the recompiler" >&2; exit 2; }
	X="$X -e BOX64_DYNAREC_TEST=1" LOGS=$LOGS-test
fi
for f in "$GX" "$IMG"; do
	[ -e "$f" ] || { echo "box64.sh: no $f (make bench-build rootfs)" >&2; exit 2; }
done
rm -rf "$LOGS"
mkdir -p "$LOGS"

# Host folders in the container's own file system (hostfs over the Mac's
# shared folder hung in Phase 3).
work=$(mktemp -d)
data=$work/data cache=$work/cache game=$work/game tests=$work/box64-tests
mkdir -p "$data" "$cache" "$game" "$tests"
cp "$SUITE"/test[0-9][0-9] "$tests/"
python3 "$ROOT/tools/echo_server.py" --bind 0.0.0.0 --port 0 --advertise 10.0.2.2 --stage "$work" \
	>"$LOGS/echo-server.log" 2>&1 &
echo_pid=$!
trap 'kill $echo_pid 2>/dev/null; wait $echo_pid 2>/dev/null; rm -rf "$work"' EXIT
for _ in $(seq 100); do
	[ -s "$data/nx2-test/echo.txt" ] && break
	sleep 0.1
done
[ -s "$data/nx2-test/echo.txt" ] || { cat "$LOGS/echo-server.log" >&2; exit 2; }

failed=0
passed=0
results=()
note() { results+=("$1"); }
gx() {   # gx <log> <gx-bench arguments...>
	local log=$1
	shift
	# shellcheck disable=SC2086,SC2094
	timeout "$TIMEOUT" "$GX" $X -n -c "$CORES" -m "$data:/mnt/data" -m "$cache:/mnt/cache" -m "$game:/mnt/game" \
		-l "$log" "$@" >>"$log" 2>&1
}

echo "== box64 $MODE: the x86-64 programs, one gx process each"
while read -r name path args; do
	case $name in '' | '#'*) continue ;; esac
	log=$LOGS/$name.log
	# shellcheck disable=SC2086
	gx "$log" "$IMG" $path $args
	code=$?
	if [ "$code" = 0 ] && grep -q '\] PASS$' "$log" && ! grep -q '\] FAIL' "$log"; then
		passed=$((passed + 1))
		note "PASS  $name$(grep -q '\] SKIP ' "$log" && echo " (with a SKIP: $(grep -o 'SKIP .*' "$log" | head -1))")"
	else
		failed=$((failed + 1))
		note "FAIL  $name (exit $code), see ${log#"$ROOT"/}"
		grep '\] FAIL\|nx2like:\|gx: fault' "$log" | head -n 10 | sed 's/^/      /' >&2
		tail -n 12 "$log" | sed 's/^/      /' >&2
	fi
done <"$LIST"
note "      $(grep -o 'ptrace(PTRACE_TRACEME) = .*' "$LOGS/x64-ptrace.log" | head -1)"
note "      $(grep -o 'bench: score .*' "$LOGS/x64-bench.log" | head -1) (native and stock Box64: make box64-perf)"
note "      $(grep -o 'sockets: 1 MB echoed.*' "$LOGS/x64-sockets.log" | head -1)"
note "      $(grep -o 'jitstress: .*' "$LOGS/x64-jitstress.log" | head -1)"
note "      $(grep -o 'smc: cross-thread: .*' "$LOGS/x64-smc.log" | head -1)"
# docs/jit-design.md §7, limit 1: the recompiler does not notice code
# rewritten in a writable file mapping. Asserted, so a change is noticed.
if [ "$PROFILE" = recompiler ]; then
	if grep -q 'smc: file-backed .*the rewritten code ran: no' "$LOGS/x64-smc.log"; then
		note "      smc: file-backed writable text rewritten: the old code ran (documented limit)"
	else
		failed=$((failed + 1))
		note "FAIL  smc: file-backed writable text no longer behaves as documented (docs/jit-design.md §7)"
	fi
fi

STRESS=${STRESS:-0}
if [ "$STRESS" -gt 0 ]; then
	echo "== box64 $MODE: jitstress for $STRESS s"
	log=$LOGS/x64-jitstress-long.log
	TIMEOUT=$((STRESS + 300)) gx "$log" "$IMG" /usr/bin/box64 /opt/Toontown-Rewritten-NX/tests/x86_64/jitstress "$STRESS" \
		/opt/Toontown-Rewritten-NX/tests/x86_64/libx64plugin.so
	code=$?
	if [ "$code" = 0 ] && grep -q '\] PASS$' "$log" && ! grep -q '\] FAIL' "$log"; then
		passed=$((passed + 1))
		note "PASS  jitstress for $STRESS s: $(grep -o 'jitstress: .*' "$log" | head -1)"
	else
		failed=$((failed + 1))
		note "FAIL  jitstress for $STRESS s (exit $code), see ${log#"$ROOT"/}"
		grep '\] FAIL\|nx2like:\|gx: fault\|nx2jit: violation' "$log" | head -n 10 | sed 's/^/      /' >&2
	fi
fi

echo "== box64 $MODE: the console's list in one process (data/nx2-test/list.txt says x86_64)"
want=$(grep -cv '^\s*\(#\|$\)' "$LIST")
echo x86_64 >"$data/nx2-test/list.txt"
log=$LOGS/list.log
gx "$log" -L auto "$IMG"
code=$?
rm -f "$data/nx2-test/list.txt"
if [ "$code" = 0 ] && grep -q "tests done: $want passed, 0 failed, of $want" "$log" &&
	grep -q 'chose /etc/console-x86_64.txt' "$log"; then
	passed=$((passed + 1))
	note "PASS  list ($(grep -o 'tests done: .*' "$log" | tail -1))"
else
	failed=$((failed + 1))
	note "FAIL  list (exit $code), see ${log#"$ROOT"/}"
	grep 'TEST .* FAIL\|tests done' "$log" | head -n 20 | sed 's/^/      /' >&2
fi

# Box64's own suite (third_party/box64/tests/CMakeLists.txt at v0.4.4): each
# test's stdout against its reference, with the settings that file gives
# each test (the recompiler's precise NaN, rounding and x87 modes). Under gx a guest's stdout goes to the
# host log a line at a time (the "[1]" lines); the log cuts lines at 1 KB and
# ends the last one with a newline, so a test whose output matches with its
# line breaks taken out passes, said so. Expected non-passes, by cause (all
# x86-64 programs Box64 runs here, TTREngine included, avoid them; Phase 2):
#   fork   needs fork (C7: no processes)
#   signal needs a signal delivered (C1, C8)
#   exec   a non-PIE executable (ET_EXEC at 0x400000): the guest has no
#          memory below 4 GB (the console's regions lie where the kernel put
#          them); Box64 maps it elsewhere and it fails if it uses an absolute
#          address (G1: TTREngine is PIE)
echo "== box64 $MODE: Box64's own test suite"
s_pass=0 s_expected=0 s_fail=0
while read -r num name expect envs; do
	case $num in '' | '#'*) continue ;; esac
	log=$LOGS/suite-$num.log
	args=() genv=(-m "$tests:/mnt/box64-tests")
	# shellcheck disable=SC2086
	for w in ${envs//;/ }; do
		case $w in ARGS2=*) args+=("${w#ARGS2=}") ;; *=*) genv+=(-e "$w") ;; esac
	done
	gx "$log" "${genv[@]}" "$IMG" /usr/bin/box64 "/mnt/box64-tests/test$num" "${args[@]}"
	code=$?
	sed -n 's/^\[[ 0-9.]*\] \[1\] //p' "$log" >"$LOGS/suite-$num.out"
	ref=$SUITE/ref$num.txt
	if [ "$code" = 0 ] && cmp -s "$LOGS/suite-$num.out" "$ref"; then
		result=pass
	elif [ "$code" = 0 ] && cmp -s <(tr -d '\n' <"$LOGS/suite-$num.out") <(tr -d '\n' <"$ref"); then
		result="pass (line breaks differ: the host log's)"
	else
		result="exit $code, output differs"
	fi
	case $result,$expect in
	pass*,-) s_pass=$((s_pass + 1)); line=$result ;;
	pass*,*) s_fail=$((s_fail + 1)); line="FAIL: passed but listed as expected $expect (update the list)" ;;
	*,-) s_fail=$((s_fail + 1)); line="FAIL: $result (unknown: file an issue)" ;;
	*) s_expected=$((s_expected + 1)); line="expected ($expect): $result" ;;
	esac
	printf '  test%s %-26s %s\n' "$num" "$name" "$line" >>"$LOGS/suite-summary.txt"
done <<'EOF'
# num name expected-non-pass(- if it must pass) env-and-args(;-separated)
01 bootSyscall              -
02 bootSyscallC             -
03 printf                   -
04 args                     -      ARGS2=yeah
05 maths1                   -      ARGS2=7
06 threadsStart             -
07 trig                     -
08 pi                       -
09 fork                     fork
10 cppThreads               -
11 tlsData                  exec
12 fpu                      -
13 contexts                 -
15 linkingIndirectNoversion -
16 sse_asm                  -      BOX64_DYNAREC_FASTROUND=0
17 sse_intrinsics           -      BOX64_DYNAREC_FASTNAN=0;BOX64_DYNAREC_FASTROUND=0
18 aes                      -
19 backtrace                exec
20 irelative_reloc          -
21 longjumpInSignals        signal
22 x87                      -      BOX64_DYNAREC_FASTROUND=0
23 pshufb                   -
24 bswap                    -
25 x87cache                 -
26 feround                  -      BOX64_SYNC_ROUNDING=1
27 sse4_2                   -
28 shaext                   -
29 lock                     -
30 avx_intrinsics           -      BOX64_DYNAREC_FASTNAN=0;BOX64_DYNAREC_FASTROUND=0;BOX64_AVX=2;BOX64_DYNAREC_CALLRET=0
31 fpu_rounding             -      BOX64_DYNAREC_FASTROUND=0
32 x87pc                    -      BOX64_DYNAREC_X87DOUBLE=2
33 Boundary                 -
34 mmx                      -
35 xsave_xrstor             -
EOF
cat "$LOGS/suite-summary.txt"
total=$((s_pass + s_expected + s_fail))
if [ "$s_fail" = 0 ]; then
	passed=$((passed + 1))
	note "PASS  box64-suite: $s_pass passed, $s_expected expected non-passes (classified), of $total"
else
	failed=$((failed + 1))
	note "FAIL  box64-suite: $s_pass passed, $s_expected expected, $s_fail unexpected, of $total"
fi

# The staged JIT (Phase 10): in every run, no rule broken (the host's
# violations, the entry checks of nx2-like mode), at most 16 regions; with
# DYNAREC_TEST, no divergence between the recompiler and the interpreter.
if [ "$PROFILE" = recompiler ]; then
	runs=$(grep -l 'nx2jit: at exit' "$LOGS"/*.log | wc -l | tr -d ' ')
	bad=$(grep -h 'nx2jit: at exit' "$LOGS"/*.log | grep -vc 'violations 0$')
	viol=$(grep -h 'nx2jit: violation' "$LOGS"/*.log | head -3)
	# per program (a list's programs each make their own; the host's count
	# at exit adds them up)
	regions=$(grep -ho 'nx2jit: box64: [0-9]* region' "$LOGS"/*.log | awk '{print $3}' | sort -n | tail -1)
	pubs=$(grep -ho 'publishes [0-9]* ([0-9]* KB, [0-9.]* ms)' "$LOGS"/*.log |
		awk '{n+=$2; kb+=substr($3,2); ms+=$5} END {printf "%d publishes, %d KB, %.1f ms", n, kb, ms}')
	if [ "$bad" = 0 ] && [ -z "$viol" ] && [ "$runs" -gt 0 ] && [ "${regions:-0}" -le 16 ]; then
		passed=$((passed + 1))
		note "PASS  staged JIT: in $runs runs, violations 0, at most ${regions:-0} region(s) (cap 16); $pubs"
	else
		failed=$((failed + 1))
		note "FAIL  staged JIT: $bad run(s) with violations, regions up to ${regions:-?}"
		[ -n "$viol" ] && printf '      %s\n' "$viol" >&2
	fi
	if [ "$DYNAREC_TEST" = 1 ]; then
		# Divergences stock Box64 v0.4.4 has too (BOX64_DYNAREC_TEST=1 on
		# Linux, no staged JIT, 2026-12-03): exactly as many, or the port
		# changed something. The suite's are the exception flags the
		# recompiler does not track (MXCSR, x87 status bit 0); the
		# benchmark's are XMM registers the recompiler leaves stale where
		# the interpreter writes them (its results still check).
		declare -A stock=([x64-bench]=768000 [suite-16]=20 [suite-17]=2 [suite-22]=66 [suite-30]=2 [suite-31]=24)
		# Code or data another thread changes between the recompiler's run
		# of an instruction and the interpreter's: the comparison races
		# with the program. Reported, not judged.
		racy=" x64-smc x64-jitstress x64-threads x64-cxx suite-06 suite-10 "
		dbad=() dnote=()
		for f in "$LOGS"/*.log; do
			n=$(basename "$f" .log)
			# the list's programs are each checked in their own run above
			[ "$n" = list ] && continue
			c=$(grep -c 'DIFF: Dynarec' "$f")
			[ "$c" = 0 ] && [ -z "${stock[$n]:-}" ] && continue
			if [ -n "${stock[$n]:-}" ]; then
				[ "$c" = "${stock[$n]}" ] && dnote+=("$n $c (as stock)") || dbad+=("$n $c (stock ${stock[$n]})")
			elif [[ $racy == *" $n "* ]]; then
				dnote+=("$n $c (races with the program's own writes)")
			else
				dbad+=("$n $c")
			fi
		done
		if [ ${#dbad[@]} = 0 ]; then
			passed=$((passed + 1))
			note "PASS  BOX64_DYNAREC_TEST: no divergence but stock Box64's own and the racing programs'"
		else
			failed=$((failed + 1))
			note "FAIL  BOX64_DYNAREC_TEST: divergences: ${dbad[*]}"
		fi
		[ ${#dnote[@]} = 0 ] || note "      divergences as expected: ${dnote[*]}"
	fi
fi

# The console's constraints, from the host's counters at each program's end.
if [ -n "$LIKE" ]; then
	bad=$(grep -h 'gx: constraints ' "$LOGS"/*.log | grep -vc 'writable and executable 0, code among data 0, shared memory 0')
	runs=$(grep -lh 'gx: constraints ' "$LOGS"/*.log | wc -l)
	if [ "$bad" = 0 ] && [ "$runs" -gt 0 ]; then
		passed=$((passed + 1))
		note "PASS  constraints: in $runs runs, nothing writable and executable, no code among data, no shared memory"
	else
		failed=$((failed + 1))
		note "FAIL  constraints: $bad report(s) of memory the console cannot give"
	fi
fi
blocks=$(grep -ho 'kernel blocks [0-9]* (at most [0-9]*' "$LOGS"/*.log | sed 's/.*at most //' | sort -n | tail -1)
code=$(grep -ho 'code mappings [0-9]* (at most [0-9]*' "$LOGS"/*.log | sed 's/.*at most //' | sort -n | tail -1)
pool=$(grep -ho 'image pool [0-9]* MB (at most [0-9]*' "$LOGS"/*.log | sed 's/.*at most //' | sort -n | tail -1)
data_mb=$(grep -ho 'data [0-9]* MB (at most [0-9]*' "$LOGS"/*.log | sed 's/.*at most //' | sort -n | tail -1)
note "      peaks over every run: kernel blocks $blocks of 8000, code mappings $code of 512, image pool $pool MB, data $data_mb MB"

{
	echo "== box64 $MODE ($PROFILE$([ "$DYNAREC_TEST" = 1 ] && echo ", BOX64_DYNAREC_TEST=1")): summary"
	printf '%s\n' "${results[@]}"
	echo "box64 $MODE: $passed passed, $failed failed"
} | tee "$LOGS/summary.txt"
[ "$failed" = 0 ]
