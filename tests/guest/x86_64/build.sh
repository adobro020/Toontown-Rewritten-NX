#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# The x86-64 test programs of Phases 7 and 8 (tests/guest/x86_64), built in
# docker/ref-amd64 (Debian 12 x86-64, GCC 12) into the folder given:
#   build.sh <out>        x86-64 programs and libx64plugin.so
#   build.sh <out> arm64  bench-native (the benchmark for aarch64, the
#                         native line of docs/perf/box64.md), in bench-arm64
# No -g and no build id: the same source gives the same bytes, and the
# root image that carries them stays reproducible.
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:?out}
mkdir -p "$OUT"
CFLAGS=(-O2 -Wall -Wextra -Werror "-Wl,--build-id=none" "-ffile-prefix-map=$HERE=.")

if [ "${2:-}" = arm64 ]; then
	# No fused multiply-add: x86-64's baseline has none, and the Mandelbrot
	# count must come out the same on both.
	gcc "${CFLAGS[@]}" -ffp-contract=off -o "$OUT/bench-native" "$HERE/bench.c" -lm
	exit 0
fi
[ "$(uname -m)" = x86_64 ] || { echo "build.sh: run in docker/ref-amd64" >&2; exit 1; }
cc() { gcc "${CFLAGS[@]}" "$@"; }
cc -o "$OUT/hello" "$HERE/hello.c"
# Static: -static-pie, position independent, as gx can give no fixed low
# address (an ET_EXEC at 0x400000 is refused: docs/box64-notes.md §4).
cc -static-pie -o "$OUT/hello-static" "$HERE/hello.c"
cc -pthread -o "$OUT/threads" "$HERE/threads.c"
cc -mssse3 -o "$OUT/fp" "$HERE/fp.c" -lm
cc -o "$OUT/alloc" "$HERE/alloc.c"
cc -pthread -o "$OUT/sockets" "$HERE/sockets.c"
cc -shared -fPIC -o "$OUT/libx64plugin.so" "$HERE/plugin.c"
cc -o "$OUT/dlopen" "$HERE/dlopen.c" -ldl
g++ -O2 -Wall -Wextra -Werror "-Wl,--build-id=none" "-ffile-prefix-map=$HERE=." -pthread \
	-o "$OUT/cxx" "$HERE/cxx.cpp"
cc -o "$OUT/jmp" "$HERE/jmp.c"
cc -o "$OUT/time" "$HERE/time.c"
cc -o "$OUT/files" "$HERE/files.c"
cc -pthread -o "$OUT/signals" "$HERE/signals.c"
cc -o "$OUT/ptrace" "$HERE/ptrace.c"
cc -o "$OUT/sysinfo" "$HERE/sysinfo.c"
cc -o "$OUT/bench" "$HERE/bench.c" -lm
# Phase 10: self-modifying code and the recompiler under load (staged JIT).
cc -pthread -o "$OUT/smc" "$HERE/smc.c"
cc -pthread -o "$OUT/jitstress" "$HERE/jitstress.c" -ldl
# Phase 8: display, input and audio, linked as the engine is (GLVND's
# libOpenGL.so.0 and libGLX.so.0, libX11.so.6, libopenal.so.1).
D=$HERE/display
GLLIBS=(-lOpenGL -lGLX -lX11)
for t in gl-triangle gl-scene gl-shader gl-rtt input-echo; do
	cc -o "$OUT/$t" "$D/$t.c" "${GLLIBS[@]}" -lm
done
cc -o "$OUT/mini-loop" "$D/mini-loop.c" "${GLLIBS[@]}" -lm
# Phase 9: the engine's cursor through libXcursor.so.1, opened at run time as
# Panda3D opens it (issue #35).
cc -o "$OUT/cursor" "$D/cursor.c" "${GLLIBS[@]}" -ldl -lm
# Phase 9: TTREngine's stand-in for the full-path tests (tests/bench/engine.sh).
cc -o "$OUT/engine-stub" "$HERE/engine-stub.c" "${GLLIBS[@]}" -lm
cc -o "$OUT/audio" "$D/audio.c" -lopenal -lm
ls "$OUT"
