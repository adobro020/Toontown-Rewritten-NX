#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The Phase 7 benchmark (tests/guest/x86_64/bench.c) eight ways, in
# docker/bench-arm64 (make box64-perf), ROUNDS times each (default 3), the
# median score reported (docs/perf/box64.md):
#
#   native            the same source built for aarch64 (-ffp-contract=off)
#   stock dynarec     stock Box64 v0.4.4 with its recompiler (make box64-bench)
#   stock interp      the same with BOX64_DYNAREC=0
#   ours, Linux       our build (box64/build/gx/box64) run directly here: the
#                     recompiler on nx2jit's local model of the staged JIT
#   ours, gx plain    our build in the guest's root under gx, the recompiler
#                     profile (/etc/box64.box64rc, Phase 10's default)
#   ours, gx nx2-like the same under the console's constraints, with the
#                     console's publish latency
#   ours, gx interp   the interpreter profile (/etc/box64-interpreter.box64rc)
#                     under gx, plain and nx2-like
#
# Criteria: Phase 7's, the interpreter profile on gx within 15% of stock
# Box64's interpreter (a larger gap is the runtime's overhead to find);
# Phase 10's, the recompiler on gx nx2-like at least ten times the
# interpreter profile on gx nx2-like (gate G6 on the bench). Output:
# build/perf/box64.txt.
set -uo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
ROUNDS=${ROUNDS:-3}
OUT=$ROOT/build/perf
X86=$ROOT/build/x86_64
NATIVE=$ROOT/build/x86_64-native
mkdir -p "$OUT" "$NATIVE"
"$ROOT/tests/guest/x86_64/build.sh" "$NATIVE" arm64
export BOX64_NOBANNER=1 BOX64_LOG=0

score() { sed -n 's/.*bench: score \([0-9.]*\).*/\1/p' | tail -1; }
median() { sort -n | awk '{a[NR]=$1} END {print (NR ? a[int((NR+1)/2)] : "-")}'; }
run_gx() {   # run_gx <-x or empty> [more gx-bench options]
	local log
	log=$(mktemp)
	# shellcheck disable=SC2086,SC2094
	"$ROOT/build/bench/gx-bench" $1 ${2:-} -c 6 -l "$log" "$ROOT/build/rootfs/rootfs.ext4" \
		/usr/bin/box64 /opt/Toontown-Rewritten-NX/tests/x86_64/bench >>"$log" 2>&1
	score <"$log"
	rm -f "$log"
}

declare -A runs
med() { echo "${runs[$1]}" | tr ' ' '\n' | grep . | median; }
for r in $(seq "$ROUNDS"); do
	runs[native]+="$("$NATIVE/bench-native" | score) "
	runs[stock_dynarec]+="$(BOX64_DYNAREC=1 "$ROOT/build/box64-bench/box64" "$X86/bench" | score) "
	runs[stock_interp]+="$(BOX64_DYNAREC=0 "$ROOT/build/box64-bench/box64" "$X86/bench" | score) "
	runs[ours_linux]+="$("$ROOT/box64/build/gx/box64" "$X86/bench" | score) "
	runs[ours_gx_plain]+="$(run_gx "") "
	runs[ours_gx_nx2like]+="$(run_gx -x) "
	runs[ours_gx_interp_plain]+="$(run_gx "" "-e BOX64_RCFILE=/etc/box64-interpreter.box64rc") "
	runs[ours_gx_interp_nx2like]+="$(run_gx -x "-e BOX64_RCFILE=/etc/box64-interpreter.box64rc") "
	echo "box64-perf: round $r of $ROUNDS done" >&2
done
{
	echo "Phase 7 benchmark, $(date -u +%Y-%m-%d), $(nproc) processors, $(uname -m), median of $ROUNDS"
	for k in native stock_dynarec stock_interp ours_linux ours_gx_plain ours_gx_nx2like \
		ours_gx_interp_plain ours_gx_interp_nx2like; do
		printf '%-22s %10s   (runs: %s)\n' "$k" "$(med "$k")" "${runs[$k]% }"
	done
	si=$(med stock_interp)
	for k in ours_gx_interp_plain ours_gx_interp_nx2like; do
		awk -v a="$(med "$k")" -v b="$si" -v k="$k" \
			'BEGIN { printf "%s vs stock_interp: %+.1f%% (criterion: within 15%%)\n", k, (a - b) / b * 100 }'
	done
	for m in plain nx2like; do
		awk -v a="$(med "ours_gx_$m")" -v b="$(med "ours_gx_interp_$m")" -v m="$m" \
			'BEGIN { printf "recompiler vs interpreter on gx %s: %.1fx (criterion: at least 10x)\n", m, a / b }'
	done
} | tee "$OUT/box64.txt"
