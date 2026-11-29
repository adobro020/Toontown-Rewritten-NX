#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the PC bench in docker/bench-arm64 (native arm64, no qemu-user):
#   build/bench/gx-bench           gx with the bench host (runtime/host/bench.c)
#   build/bench/root/              the test root: the guest test programs, their
#                                  libraries, libnx2host.so
#   build/bench/test-rootfs.ext4   the same as an ext4 image (what the console
#                                  mounts; mke2fs -d)
# Needs build/lkl-bench (make lkl-bench). Run by `make bench-build`.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
LKL=$ROOT/build/lkl-bench
OUT=$ROOT/build/bench
SRC=$OUT/src
CC=${CC:-gcc}
[ -e "$LKL/liblkl.a" ] || { echo "build-bench: no $LKL/liblkl.a (make lkl-bench)" >&2; exit 1; }

rm -rf "$OUT"
mkdir -p "$OUT/obj" "$OUT/root/bin" "$OUT/root/lib" "$OUT/root/etc" "$OUT/root/data"
# Mount points: the root is mounted read-only, so they must be in the image
# (gx-bench mounts proc, sysfs and tmpfs on them; without /tmp the stdio
# placeholders cannot be made and the guest's first open gets fd 0).
mkdir -p "$OUT"/root/{proc,sys,dev,tmp,run,root,mnt}
"$ROOT/runtime/series.sh" apply "$SRC" >"$OUT/series.log"

# Upstream's files keep upstream's warnings policy; ours are -Werror.
WARN_UP="-Wall -Wextra -Wno-unused-parameter"
WARN_OURS="-Wall -Wextra -Werror -Wno-unused-parameter"
INC="-I$LKL/include -I$SRC/gx -I$ROOT/runtime/ext -I$ROOT/host/bridge -I$ROOT/host/platform"
CFLAGS="-O2 -g -std=gnu11 -DGX_ARENA_SIZE=(256UL<<30) $INC"

echo "== gx-bench"
objs=()
cc_one() {   # cc_one <warnings> <source> [extra flags...]
	local o
	o="$OUT/obj/$(basename "${2%.*}").o"
	# shellcheck disable=SC2086
	$CC $CFLAGS $1 "${@:3}" -c "$2" -o "$o"
	objs+=("$o")
}
for f in tramp.S gmem.c gelf.c gsys.c nat.c; do
	cc_one "$WARN_UP" "$SRC/gx/$f"
done
for f in runtime/ext/gexec.c runtime/ext/budget.c runtime/ext/hostpipes.c runtime/ext/runlist.c \
	host/bridge/registry.c host/platform/log.c runtime/host/bench.c; do
	cc_one "$WARN_OURS" "$ROOT/$f"
done
# The kernel's hostfs_user.c: the kernel's style, not ours.
cc_one "-w" "$ROOT/runtime/host/hostfs_posix.c" -I"$LKL" -I"$ROOT/runtime/lkl/hostfs"
$CC -o "$OUT/gx-bench" "${objs[@]}" "$LKL/liblkl.a" -lpthread -lrt -ldl
ls -la "$OUT/gx-bench"

echo "== guest programs"
GCFLAGS=(-O2 -g -Wall -pthread)
# libnx2host.so, the guest half of the bridge.
$CC -O2 -g -Wall -Wextra -Werror -shared -fPIC -Wl,-soname,libnx2host.so \
	"$ROOT/guest/shims/nx2host.c" -o "$OUT/root/lib/libnx2host.so"
for t in hello threads timers dl net; do
	$CC "${GCFLAGS[@]}" "$SRC/gx/tests/$t.c" -ldl -o "$OUT/root/bin/$t"
done
for t in "$ROOT"/tests/bench/*.c; do
	name=$(basename "${t%.c}")
	$CC "${GCFLAGS[@]}" -Wextra -Werror -I"$ROOT/guest/shims" "$t" -L"$OUT/root/lib" -lnx2host -ldl \
		-o "$OUT/root/bin/$name"
done
# A small aarch64 shared library for the code mapping count (jitcount.c).
$CC -O2 -shared -fPIC -Wl,-soname,libjitprobe.so "$ROOT/tests/bench/lib/jitprobe.c" \
	-o "$OUT/root/lib/libjitprobe.so"
# The x86-64 data file: an ELF header of machine x86-64 and bytes that look
# like svc #0 and mrs cntvct_el0 (tests/bench/x86data.c).
python3 "$ROOT/tests/bench/lib/make_x86_blob.py" "$OUT/root/data/x86-blob.elf"

# Their libraries, from this arm64 image.
for lib in ld-linux-aarch64.so.1 libc.so.6 libm.so.6; do
	cp -L "/lib/aarch64-linux-gnu/$lib" "$OUT/root/lib/$lib"
done
cp -L /etc/ssl/certs/ca-certificates.crt "$OUT/root/etc/" 2>/dev/null || true
echo "127.0.0.1 localhost" >"$OUT/root/etc/hosts"
echo "hosts: files dns" >"$OUT/root/etc/nsswitch.conf"
# Where gx's NAT forwards DNS to the host's resolver (nat.h, NAT_DNS).
echo "nameserver 10.0.2.3" >"$OUT/root/etc/resolv.conf"
cp "$ROOT"/tests/bench/lists/*.txt "$OUT/root/etc/"
# Their sizes for the console's rootfs budget.
du -sh "$OUT/root" | sed 's/^/root: /'

echo "== test-rootfs.ext4"
size_kb=$(( $(du -sk "$OUT/root" | cut -f1) * 2 + 8192 ))
mke2fs -q -t ext4 -L ttr-nx2-test -E root_owner=0:0 -d "$OUT/root" "$OUT/test-rootfs.ext4" "${size_kb}k"
ls -la "$OUT/test-rootfs.ext4"
