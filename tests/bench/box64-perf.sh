#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The Phase 7 benchmark (tests/guest/x86_64/bench.c) five ways, in
# docker/bench-arm64 (make box64-perf), ROUNDS times each (default 3), the
# median score reported (docs/perf/box64.md):
#
#   native            the same source built for aarch64 (-ffp-contract=off)
#   stock dynarec     stock Box64 v0.4.4 with its recompiler (make box64-bench)
#   stock interp      the same with BOX64_DYNAREC=0
#   ours, Linux       our build (box64/build/gx/box64) run directly here
#   ours, gx plain    our build in the guest's root under gx
#   ours, gx nx2-like the same under the console's constraints
#
# "stock interp" and "ours, gx" must be within 15% (Phase 7's criterion): a
# larger gap is the runtime's overhead to find. Output: build/perf/box64.txt.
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
run_gx() {   # run_gx <-x or empty>
	local log
	log=$(mktemp)
	# shellcheck disable=SC2086,SC2094
	"$ROOT/build/bench/gx-bench" $1 -c 6 -l "$log" "$ROOT/build/rootfs/rootfs.ext4" \
		/usr/bin/box64 /opt/ttr-nx2/tests/x86_64/bench >>"$log" 2>&1
	score <"$log"
	rm -f "$log"
}

declare -A runs
for r in $(seq "$ROUNDS"); do
	runs[native]+="$("$NATIVE/bench-native" | score) "
	runs[stock_dynarec]+="$(BOX64_DYNAREC=1 "$ROOT/build/box64-bench/box64" "$X86/bench" | score) "
	runs[stock_interp]+="$(BOX64_DYNAREC=0 "$ROOT/build/box64-bench/box64" "$X86/bench" | score) "
	runs[ours_linux]+="$("$ROOT/box64/build/gx/box64" "$X86/bench" | score) "
	runs[ours_gx_plain]+="$(run_gx "") "
	runs[ours_gx_nx2like]+="$(run_gx -x) "
	echo "box64-perf: round $r of $ROUNDS done" >&2
done
{
	echo "Phase 7 benchmark, $(date -u +%Y-%m-%d), $(nproc) processors, $(uname -m), median of $ROUNDS"
	for k in native stock_dynarec stock_interp ours_linux ours_gx_plain ours_gx_nx2like; do
		m=$(echo "${runs[$k]}" | tr ' ' '\n' | grep . | median)
		printf '%-18s %10s   (runs: %s)\n' "$k" "$m" "${runs[$k]% }"
	done
	si=$(echo "${runs[stock_interp]}" | tr ' ' '\n' | grep . | median)
	for k in ours_gx_plain ours_gx_nx2like; do
		m=$(echo "${runs[$k]}" | tr ' ' '\n' | grep . | median)
		awk -v a="$m" -v b="$si" -v k="$k" 'BEGIN { printf "%s vs stock_interp: %+.1f%% (criterion: within 15%%)\n", k, (a - b) / b * 100 }'
	done
} | tee "$OUT/box64.txt"
