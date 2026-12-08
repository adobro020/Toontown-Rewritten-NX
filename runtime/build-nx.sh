#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the console test build in docker/lkl-nx (the devkit plus a kernel
# build's tools):
#   build/nx/ttr-nx2.nro    gx with the console host (runtime/host/nx.c) and,
#                           from Phase 6, the login UI (host/gui/, ADR 0013)
#   build/nx/rootfs.ext4    the guest's root (rootfs/build.sh, `make rootfs`;
#                           Phase 3 used the bench's test root), with
#                           /etc/console.txt: what the NRO runs (Phase 4: the
#                           Python tests)
# Needs build/lkl-nx (make lkl-nx) and build/rootfs/rootfs.ext4 (make
# rootfs). Run by `make nro`. Same commit, same bytes: the commit is
# compiled in, no date.
#
# Follows Chromium NX gx/build-nx.sh (SWITCH2=1) for the flags, the LKL host
# library files, the objcopy of the kernel and the link; leaves out the
# browser, the launcher and every library they need (OunceVK, FFmpeg, curl,
# FreeType, ...).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
LKL=$ROOT/build/lkl-nx
OUT=$ROOT/build/nx
SRC=$OUT/src
COMMIT=${COMMIT:-unknown}
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
export PATH=$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH
CROSS=aarch64-none-elf-
LIBNX=$DEVKITPRO/libounce
PORTLIBS=$DEVKITPRO/portlibs/switch
# OunceVK (EGL, GLES 3) installs here, and must come before devkitPro's own
# Mesa in portlibs/switch (libounce's switch2_rules does the same).
PORTLIBS2=$DEVKITPRO/portlibs/switch2
[ -e "$LKL/lkl-nro.o" ] || { echo "build-nx: no $LKL/lkl-nro.o (make lkl-nx)" >&2; exit 1; }
[ -e "$ROOT/build/rootfs/rootfs.ext4" ] || { echo "build-nx: no guest root (make rootfs)" >&2; exit 1; }

rm -rf "$OUT"
mkdir -p "$OUT/obj" "$OUT/lkl"
"$ROOT/runtime/series.sh" apply "$SRC" >"$OUT/series.log"

# LKL's host library files that are not POSIX, as Chromium NX compiles them;
# its virtio block device replaced by gx's (requests on threads of their own).
cp "$LKL"/lib/* "$OUT/lkl/"
cp "$SRC/gx/lkl/virtio_blk.c" "$OUT/lkl/virtio_blk.c"
cat "$SRC/gx/lkl/virtio-defer.c" >>"$OUT/lkl/virtio.c"
mkdir -p "$OUT/include"
cp -r "$LKL/include/." "$OUT/include/"
printf '#define LKL_HOST_CONFIG_AARCH64 y\n#define LKL_HOST_CONFIG_VIRTIO_NET y\n#define LKL_HOST_CONFIG_VIRTIO_BLK y\n' \
	>"$OUT/include/lkl_autoconf.h"

CPU=$(sed -n 's/^SWITCH2_CPU[[:space:]]*:=[[:space:]]*//p' "$LIBNX/switch2_cpu.mk")
ARCH="$CPU -mtp=soft -fPIE"
# The arena spans the stack region and the alias region, wherever this
# launch put them: 512 GB, the whole 39-bit address space (Phase 4: with
# 256 GB a launch put them 392 GB apart and nothing could run). gmem's page
# table is one byte per page of it: 128 MB of the NRO's bss.
CFLAGS="-g -O2 -ffunction-sections $ARCH -D__SWITCH__ -D__SWITCH2__ -DGX_ARENA_SIZE=(512UL<<30) \
	-I$LIBNX/include -I$PORTLIBS2/include -I$PORTLIBS/include -I$OUT/include -I$SRC/gx/nx -I$SRC/gx \
	-I$ROOT/runtime/ext -I$ROOT/host/bridge -I$ROOT/host/platform -I$ROOT/host/gui -I$ROOT/host/gui/nx \
	-iquote $OUT/lkl"
WARN_UP="-Wall"
WARN_OURS="-Wall -Wextra -Werror -Wno-unused-parameter"

echo "== ttr-nx2.nro ($COMMIT)"
objs=()
cc_one() {   # cc_one <warnings> <source> [extra flags...]
	local o
	o="$OUT/obj/$(basename "${2%.*}").o"
	# shellcheck disable=SC2086
	${CROSS}gcc $CFLAGS $1 "${@:3}" -c "$2" -o "$o"
	objs+=("$o")
}
for f in tramp.S gmem.c gelf.c gsys.c nat.c; do
	cc_one "$WARN_UP" "$SRC/gx/$f"
done
cc_one "$WARN_UP" "$SRC/gx/hostfs_nx.c" '-DGX_HOSTFS_DIR="/switch/ttr-nx2"'
cc_one "$WARN_UP" "$SRC/nro/source/nx_host.c"
for f in iomem.c jmp_buf.c utils.c virtio.c virtio_net.c virtio_blk.c net.c fs.c; do
	cc_one "-w" "$OUT/lkl/$f"
done
for f in runtime/ext/gexec.c runtime/ext/hostpipes.c runtime/ext/runlist.c runtime/ext/guestenv.c \
	runtime/ext/protodrive.c runtime/ext/cachetmp.c runtime/ext/session.c runtime/ext/enginelogs.c runtime/ext/netaddr.c runtime/ext/tapnet.c \
	host/bridge/registry.c host/platform/log.c \
	host/bridge/gl.c host/bridge/audio.c host/bridge/input.c runtime/host/nx_av.c \
	host/bridge/jit.c runtime/host/nx_jit.c; do
	cc_one "$WARN_OURS" "$ROOT/$f"
done
cc_one "$WARN_OURS" "$ROOT/runtime/host/nx.c" "-DTTR_COMMIT=\"$COMMIT\""
# The login UI (Phase 6). No floating-point contraction where pixels are
# decided: the console draws exactly the Mac's golden images (ADR 0013).
python3 "$ROOT/host/gui/tools/embed.py" "$OUT/obj/font_data.c" \
	tk_font_regular="$ROOT/host/gui/assets/fonts/AtkinsonHyperlegible-Regular.ttf" \
	tk_font_bold="$ROOT/host/gui/assets/fonts/AtkinsonHyperlegible-Bold.ttf"
for f in gq.c json.c tk_canvas.c tk_text.c tk_widgets.c tk_qr.c ui.c ui_screens.c ui_art.c frametime.c nx/gui_nx.c; do
	cc_one "$WARN_OURS -std=gnu11 -ffp-contract=off" "$ROOT/host/gui/$f"
done
cc_one "-w -ffp-contract=off" "$ROOT/host/gui/tk_stb.c"
cc_one "-w -std=c99" "$ROOT/host/gui/third_party/qrcodegen/qrcodegen.c"
cc_one "-w" "$OUT/obj/font_data.c"
# shellcheck disable=SC2086
${CROSS}g++ -specs="$LIBNX/switch.specs" -g $ARCH -Wl,-Map,"$OUT/ttr-nx2.map" -Wl,--wrap=lkl_syscall \
	"${objs[@]}" "$LKL/lkl-nro.o" -L"$LIBNX/lib" -L"$PORTLIBS2/lib" -L"$PORTLIBS/lib" -lEGL -lkaihen -lounce_core -lm -o "$OUT/ttr-nx2.elf"
nacptool --create "TTR NX2 (unofficial)" "TTR NX2 contributors" "0.8.0" "$OUT/ttr-nx2.nacp"
# No icon: rule 8 (no artwork that is not the project's own).
elf2nro "$OUT/ttr-nx2.elf" "$OUT/ttr-nx2.nro" --nacp="$OUT/ttr-nx2.nacp"
cp "$ROOT/build/rootfs/rootfs.ext4" "$OUT/rootfs.ext4"
ls -la "$OUT/ttr-nx2.nro" "$OUT/rootfs.ext4"
sha256sum "$OUT/ttr-nx2.nro" "$OUT/rootfs.ext4" | sed "s|$OUT/||"
