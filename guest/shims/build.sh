#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Builds the guest's shim libraries (Phase 8; ADRs 0015-0017) for aarch64
# Linux, in docker/bench-arm64, into a root-shaped folder:
#
#   <out>/usr/lib/libnx2host.so                      the bridge (Phase 3)
#   <out>/usr/lib/aarch64-linux-gnu/libX11.so.6      x11/: Xlib without a server
#            libXrandr.so.2 libXcursor.so.1 libXi.so.6 libXext.so.6
#            libXrender.so.1 libXfixes.so.3 libxcb.so.1 libXau.so.6 libXdmcp.so.6
#   <out>/usr/lib/aarch64-linux-gnu/libGL.so.1       gl/: GLX on the host's EGL,
#            the GL functions straight to the host's; libGLX.so.0,
#            libOpenGL.so.0 and libGL.so are links to it (one library)
#   <out>/usr/lib/aarch64-linux-gnu/libasound.so.2   alsa/: ALSA to the host's audio
#
# usage: build.sh <out>
# No -g and no build id: the same source gives the same bytes (the root image
# that carries them stays reproducible).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:?out}
LIB=$OUT/usr/lib/aarch64-linux-gnu
mkdir -p "$LIB" "$OUT/usr/lib"
GEN=$(mktemp -d)
trap 'rm -rf "$GEN"' EXIT

CFLAGS=(-O2 -std=gnu11 -Wall -Wextra -Werror -fPIC -fvisibility=hidden "-ffile-prefix-map=$HERE=."
	-I"$HERE" -I"$HERE/x11")
LDFLAGS=(-shared "-Wl,--build-id=none" "-Wl,-z,defs")
so() {   # so <soname> <sources and libraries...>
	local name=$1
	shift
	gcc "${CFLAGS[@]}" "${LDFLAGS[@]}" "-Wl,-soname,$name" -o "$LIB/$name" "$@"
}

# The bridge: default visibility (its functions are its interface).
gcc -O2 -Wall -Wextra -Werror -shared -fPIC "-ffile-prefix-map=$HERE=." -Wl,-soname,libnx2host.so \
	"-Wl,--build-id=none" "$HERE/nx2host.c" -o "$OUT/usr/lib/libnx2host.so"
NX2HOST=("-L$OUT/usr/lib" -lnx2host)

so libX11.so.6 "$HERE/x11/x11.c" "$HERE/x11/keyboard.c" "$HERE/x11/misc.c" "${NX2HOST[@]}" -lpthread
X11=("-L$LIB" -l:libX11.so.6)
so libXrandr.so.2 -DNX2_LIB_XRANDR "$HERE/x11/ext.c" "${X11[@]}" -lpthread
so libXcursor.so.1 -DNX2_LIB_XCURSOR "$HERE/x11/ext.c" "${X11[@]}" -lpthread
so libXi.so.6 -DNX2_LIB_XI "$HERE/x11/ext.c" "${X11[@]}" -lpthread
so libXext.so.6 -DNX2_LIB_XEXT "$HERE/x11/ext.c" "${X11[@]}" -lpthread
for l in libXrender.so.1 libXfixes.so.3 libxcb.so.1 libXau.so.6 libXdmcp.so.6; do
	so "$l" "$HERE/x11/ext.c" -lpthread
done

python3 "$HERE/gl/gen_list.py" /usr/include/GL/gl.h /usr/include/GL/glext.h "$GEN/gl_list.h"
so libGL.so.1 -I"$GEN" "$HERE/gl/thunks.c" "$HERE/gl/glx.c" "$HERE/gl/capture.c" "$HERE/gl/png.c" \
	"${X11[@]}" "${NX2HOST[@]}" -lpthread
ln -sf libGL.so.1 "$LIB/libGLX.so.0"
ln -sf libGL.so.1 "$LIB/libOpenGL.so.0"
ln -sf libGL.so.1 "$LIB/libGL.so"

so libasound.so.2 "$HERE/alsa/asound.c" "${NX2HOST[@]}"

ls -l "$LIB"
