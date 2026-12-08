#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# gx-bench as the Switch 1 would run it (the nx1-like mode, ADR 0032), in
# docker/bench-nx1: on a Cortex-A57 (qemu-user's model of it: an instruction
# the A57 does not have is SIGILL there, where natively it would run), with
# the Switch 1's memory budget (GX_CONSOLE=1: one pool of about 2 GB for
# the guest's data and images, runtime/host/bench.c). The suites pass -x as
# for nx2-like: the Switch 1 build keeps the Switch 2's constraints
# (runtime/host/nx.c). Arguments are gx-bench's.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
command -v qemu-aarch64 >/dev/null ||
	{ echo "gx-a57: no qemu-aarch64 (run in docker/bench-nx1: make test-nx1like)" >&2; exit 2; }
export GX_CONSOLE=1
# qemu drops its translations of code published through the JIT's second
# view only when told (runtime/host/bench_jit.c).
export GX_QEMU_TB_FLUSH=1
exec qemu-aarch64 -cpu cortex-a57 "$ROOT/build/bench/gx-bench" "$@"
