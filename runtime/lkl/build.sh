#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds LKL (Linux as a library) at the pinned commit with the recorded
# configuration, for one target:
#
#   bench  liblkl.a for aarch64 Linux (docker/bench-arm64, native gcc)
#   nx     lkl-nro.o for the console (docker/ounce-devkit, aarch64-none-elf)
#
#   runtime/lkl/build.sh <bench|nx> <out dir>
#
# Run by `make lkl-bench` / `make lkl-nx` inside the container. The kernel
# trees live in $LKL_TREES (a Docker volume: a kernel tree on the Mac's shared
# folder builds several times slower and costs the Mac's disk); only the
# results are copied to <out dir> (build/lkl-<target>/ in the repository).
#
# What is done to the kernel tree, and why (each is from Chromium NX v0.2.0,
# gx/build-lkl.sh and gx/build-nx.sh, unless said otherwise):
#   - hostfs, UML's filesystem of host files, made to build in LKL
#     (runtime/lkl/hostfs/): SD card folders as kernel filesystems on the
#     console (host side: hostfs_nx.c), host folders on the bench (host side:
#     the kernel's own hostfs_user.c, compiled for userspace).
#   - hostfs keeps the names it looked up (Chromium NX: each lookup otherwise
#     went to the SD card); so mkdir and symlink must not leave the new name
#     negative (ours, runtime/lkl/hostfs-names.patch, Phase 4).
#   - defconfig: OPTIONS on, WITHOUT off (see below).
# The resulting .config is checked against runtime/lkl/config-<target>; a
# difference fails the build (CONFIG_CHECK=update rewrites the record).
set -euo pipefail

TARGET=${1:?usage: build.sh <bench|nx> <out dir>}
OUT=${2:?usage: build.sh <bench|nx> <out dir>}
HERE=$(cd "$(dirname "$0")" && pwd)
# shellcheck source=runtime/lkl/pin.env
. "$HERE/pin.env"
TREES=${LKL_TREES:-/lkl}
MIRROR="$TREES/linux.git"
TREE="$TREES/linux-$TARGET"
JOBS=${JOBS:-$(nproc)}

# UNIX: AF_UNIX sockets and socketpair() (curl's resolver thread, Python's
# multiprocessing primitives). The others are what programs expect of any
# Linux: timerfd, signalfd, file locks, inotify, fadvise/madvise. HOSTFS is ours
# to add (see above). TUN: the guest's eth0 is a TAP device, a software card
# with no permanent address and no parent device, as a container's veth
# (ADR 0029); the host moves its frames to and from gx's NAT
# (runtime/ext/tapnet.c).
# DMI and DMIID: the SMBIOS table above, as /sys/class/dmi/id (ADR 0030).
OPTIONS="UNIX TIMERFD SIGNALFD FILE_LOCKING INOTIFY_USER ADVISE_SYSCALLS HOSTFS TUN DMI DMIID"
# Each of these keeps kernel threads waiting, every one a host thread, and
# nothing here uses them.
WITHOUT="XFS_FS BTRFS_FS BLK_DEV_NVME NVME_CORE IPV6"

case $TARGET in
bench) CROSS= ;;
nx)
	export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
	export PATH=$DEVKITPRO/devkitA64/bin:$PATH
	CROSS=aarch64-none-elf- ;;
*) echo "build.sh: unknown target $TARGET" >&2; exit 2 ;;
esac

stage() { printf '== lkl-%s: %s\n' "$TARGET" "$*"; }

# One shallow mirror of the pinned commit, one work tree per target (a
# kernel tree holds one .config).
if [ ! -d "$MIRROR" ]; then
	stage "fetching $LKL_REPO at $LKL_COMMIT (shallow)"
	git init -q --bare "$MIRROR"
	git -C "$MIRROR" fetch -q --depth 1 "$LKL_REPO" "$LKL_COMMIT"
fi
if [ ! -d "$TREE" ]; then
	stage "work tree $TREE"
	git -C "$MIRROR" worktree add -q --detach "$TREE" "$LKL_COMMIT"
fi
have=$(git -C "$TREE" rev-parse HEAD)
[ "$have" = "$LKL_COMMIT" ] || { echo "build.sh: $TREE is at $have, not $LKL_COMMIT" >&2; exit 1; }
grep -q '^PATCHLEVEL = 12$' "$TREE/Makefile" || { echo "build.sh: not Linux 6.12" >&2; exit 1; }

LKL="$TREE/tools/lkl"
dirty=0
# hostfs in LKL.
if ! grep -q "^config HOSTFS" "$TREE/arch/lkl/Kconfig"; then
	printf '\nconfig HOSTFS\n\tbool "Host filesystem (gx)"\n\tdefault y\n' >>"$TREE/arch/lkl/Kconfig"
	dirty=1
fi
for f in Makefile os.h init.h kern.h hostfs_lkl.c; do
	if ! cmp -s "$HERE/hostfs/$f" "$TREE/fs/hostfs/$f"; then
		cp "$HERE/hostfs/$f" "$TREE/fs/hostfs/$f"
		dirty=1
	fi
done
# An SMBIOS table (ours, ADR 0030): LKL has no firmware; arch/lkl/kernel/
# dmi.c builds one naming gx as the system, and the kernel's DMI scan and
# dmi-id driver read it as on any computer (/sys/class/dmi/id).
if ! grep -q "^config DMI$" "$TREE/arch/lkl/Kconfig"; then
	printf '\nconfig DMI\n\tbool "SMBIOS table built into LKL (Toontown-Rewritten-NX)"\n\tdefault y\n\tselect DMI_SCAN_MACHINE_NON_EFI_FALLBACK\n' >>"$TREE/arch/lkl/Kconfig"
	dirty=1
fi
if ! grep -q "CONFIG_DMI) += dmi.o" "$TREE/arch/lkl/kernel/Makefile"; then
	# shellcheck disable=SC2016  # a make variable, written as it is
	printf '\nobj-$(CONFIG_DMI) += dmi.o\n' >>"$TREE/arch/lkl/kernel/Makefile"
	dirty=1
fi
if ! cmp -s "$HERE/dmi/dmi.c" "$TREE/arch/lkl/kernel/dmi.c"; then
	cp "$HERE/dmi/dmi.c" "$TREE/arch/lkl/kernel/dmi.c"
	dirty=1
fi
if ! cmp -s "$HERE/dmi/dmi.h" "$TREE/arch/lkl/include/asm/dmi.h"; then
	cp "$HERE/dmi/dmi.h" "$TREE/arch/lkl/include/asm/dmi.h"
	dirty=1
fi
# ...and so a folder or link it makes must not keep a negative name (ours,
# Phase 4: a folder made by mkdir was "not found" until the next start).
if ! grep -q "gx: hostfs keeps the names it looked up" "$TREE/fs/hostfs/hostfs_kern.c"; then
	git -C "$TREE" apply "$HERE/hostfs-names.patch"
	dirty=1
fi
if grep -q "sb->s_d_op = &simple_dentry_operations;" "$TREE/fs/hostfs/hostfs_kern.c"; then
	sed -i 's|\tsb->s_d_op = &simple_dentry_operations;|\t/* gx: names kept (build-nx.sh) */|' \
		"$TREE/fs/hostfs/hostfs_kern.c"
	dirty=1
fi
for opt in $OPTIONS; do
	grep -q "^CONFIG_$opt=y" "$TREE/arch/lkl/configs/defconfig" ||
		{ echo "CONFIG_$opt=y" >>"$TREE/arch/lkl/configs/defconfig"; dirty=1; }
done
for opt in $WITHOUT; do
	if ! grep -q "^# CONFIG_$opt is not set" "$TREE/arch/lkl/configs/defconfig"; then
		sed -i "/^CONFIG_$opt=/d" "$TREE/arch/lkl/configs/defconfig"
		echo "# CONFIG_$opt is not set" >>"$TREE/arch/lkl/configs/defconfig"
		dirty=1
	fi
done
if [ $dirty = 1 ]; then
	rm -f "$TREE/.config" "$LKL/lib/lkl.o" "$LKL/liblkl.a"
fi

log="$TREES/build-$TARGET.log"
build() {
	stage "make $* (log: $log)"
	make -C "$LKL" CROSS_COMPILE="$CROSS" -j"$JOBS" "$@" >"$log" 2>&1 ||
		{ tail -n 60 "$log"; exit 1; }
}
if [ "$TARGET" = bench ]; then
	[ -e "$LKL/liblkl.a" ] || build "$LKL/liblkl.a"
else
	[ -e "$LKL/lib/lkl.o" ] || build "$LKL/lib/lkl.o"
fi

# The configuration is part of the pin.
for opt in $OPTIONS; do
	grep -q "^CONFIG_$opt=y" "$TREE/.config" || { echo "CONFIG_$opt did not stick" >&2; exit 1; }
done
for opt in $WITHOUT; do
	! grep -q "^CONFIG_$opt=y" "$TREE/.config" || { echo "CONFIG_$opt is still on" >&2; exit 1; }
done
# Comment lines carry the compiler's version: not part of the record.
grep -v '^#' "$TREE/.config" | grep . | LC_ALL=C sort >"$TREES/config-$TARGET"
record="$HERE/config-$TARGET"
if [ "${CONFIG_CHECK:-check}" = update ] || [ ! -e "$record" ]; then
	cp "$TREES/config-$TARGET" "$record"
	stage "recorded $record"
elif ! diff -u "$record" "$TREES/config-$TARGET"; then
	echo "build.sh: the kernel's configuration differs from $record (CONFIG_CHECK=update to accept)" >&2
	exit 1
fi

stage "copying to $OUT"
rm -rf "$OUT"
mkdir -p "$OUT"
cp -r "$LKL/include" "$OUT/include"
if [ "$TARGET" = bench ]; then
	cp "$LKL/liblkl.a" "$OUT/liblkl.a"
	# UML's userspace half of hostfs, for the bench host (host side of
	# lkl_hostfs_ops): the kernel's own file, compiled against glibc.
	cp "$TREE/fs/hostfs/hostfs_user.c" "$TREE/fs/hostfs/hostfs.h" "$OUT/"
else
	# Without debug information, and with .rodata writable: the kernel's
	# holds pointers that are relocated when the NRO is loaded, and the
	# loader maps read-only data before it relocates (Chromium NX,
	# build-nx.sh).
	${CROSS}objcopy --strip-debug "$LKL/lib/lkl.o" "$OUT/lkl-stripped.o"
	${CROSS}objcopy --set-section-flags .rodata=alloc,load,contents,data \
		--rename-section .rodata=.kernel.rodata "$OUT/lkl-stripped.o" "$OUT/lkl-nro.o"
	rm "$OUT/lkl-stripped.o"
	# LKL's host library sources that are not POSIX-specific (Chromium NX
	# compiles them into the NRO with its own host operations).
	mkdir -p "$OUT/lib"
	cp "$LKL"/lib/{iomem.c,iomem.h,jmp_buf.c,jmp_buf.h,utils.c,virtio.c,virtio.h,virtio_net.c,virtio_blk.c,net.c,fs.c,endian.h} \
		"$OUT/lib/"
fi
printf 'LKL_COMMIT=%s\nTARGET=%s\nINPUTS=%s\n' "$LKL_COMMIT" "$TARGET" "${LKL_INPUTS:-}" >"$OUT/STAMP"
stage "finished"
