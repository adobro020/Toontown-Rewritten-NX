#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Display, input and audio through the shims (Phase 8; ADRs 0015-0017), on
# the PC bench in docker/bench-arm64 after `make bench-build rootfs`:
#
#   tests/bench/display.sh plain      the x86-64 programs of
#   tests/bench/display.sh nx2like    tests/guest/x86_64/display under Box64
#                                     on gx, one process each, then the
#                                     display list in one process
#                                     (/etc/bench-display.txt)
#
# What is checked beyond each program's PASS:
#   - each graphics test's frame 3, captured by the GL shim, against its
#     golden image in tests/guest/x86_64/display/golden/ (tests/bench/lib/
#     frames.py: per-pixel tolerance). GOLDEN_UPDATE=1 takes the captures as
#     the new golden images (after looking at them);
#   - the input echo receives every scripted event in order (the program
#     compares, input-echo.expect);
#   - the audio tests' sound, read back from the host's file sink
#     (tests/bench/lib/audio_check.py), and no underrun in the host's count;
#   - nx2-like: nothing writable and executable, no code among data, no
#     shared memory (the host's counters), as box64.sh checks.
# The mini game loop's frame rate and host-call cost are put in the summary
# (Phase 10's interpreter baseline is the console's: docs/perf/display.md).
# Logs, captures, sound and a summary: build/bench/logs/display-<mode>/.
set -uo pipefail

MODE=${1:-plain}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
GX=$ROOT/build/bench/gx-bench
IMG=$ROOT/build/rootfs/rootfs.ext4
D=$ROOT/tests/guest/x86_64/display
GOLDEN=$D/golden
LOGS=$ROOT/build/bench/logs/display-$MODE
TIMEOUT=${TIMEOUT:-600}
T=/opt/Toontown-Rewritten-NX/tests/x86_64
case $MODE in
plain) X= ;;
nx2like) X=-x ;;
*) echo "display.sh: plain or nx2like" >&2; exit 2 ;;
esac
for f in "$GX" "$IMG"; do
	[ -e "$f" ] || { echo "display.sh: no $f (make bench-build rootfs)" >&2; exit 2; }
done
rm -rf "$LOGS"
mkdir -p "$LOGS"
work=$(mktemp -d)
data=$work/data
mkdir -p "$data"
trap 'rm -rf "$work"' EXIT

failed=0
passed=0
results=()
note() { results+=("$1"); }
gx() {   # gx <log> <gx-bench arguments...>
	local log=$1
	shift
	# shellcheck disable=SC2086,SC2094
	timeout "$TIMEOUT" "$GX" $X -c 6 -m "$data:/mnt/data" -l "$log" "$@" >>"$log" 2>&1
}
judge() {   # judge <name> <log> <exit code> [extra check result: 0 good]
	local name=$1 log=$2 code=$3 extra=${4:-0}
	if [ "$code" = 0 ] && [ "$extra" = 0 ] && grep -q '\] PASS$' "$log" && ! grep -q '\] FAIL' "$log" &&
		grep -q 'underruns (0 frames of silence)\|0 underruns' "$log"; then
		passed=$((passed + 1))
		note "PASS  $name"
		return 0
	fi
	failed=$((failed + 1))
	note "FAIL  $name (exit $code), see ${log#"$ROOT"/}"
	grep '\] FAIL\|nx2like:\|gx: fault\|frames:\|audio:' "$log" | head -n 10 | sed 's/^/      /' >&2
	tail -n 15 "$log" | sed 's/^/      /' >&2
	return 1
}

if [ "$MODE" = plain ]; then
	echo "== display $MODE: the engine's X11, GL, GLX and audio imports against the shims"
	log=$LOGS/coverage.md
	if "$ROOT/guest/shims/build.sh" "$work/shims" >/dev/null &&
		python3 "$ROOT/tools/shim_coverage.py" "$ROOT/docs/recon/engine-91bff107-imports.txt" \
			"$work/shims/usr/lib/aarch64-linux-gnu" /usr/lib/aarch64-linux-gnu/libopenal.so.1 \
			/usr/lib/aarch64-linux-gnu/libsndio.so.7 "$ROOT/guest/shims" >"$log" 2>&1; then
		passed=$((passed + 1))
		note "PASS  coverage ($(grep -c '| none |' "$log") of 6 groups complete; $(grep -o 'failure, logged once ([0-9]*)' "$log"))"
	else
		failed=$((failed + 1))
		note "FAIL  coverage, see ${log#"$ROOT"/}"
		cat "$log" >&2
	fi
fi

echo "== display $MODE: graphics, one gx process each, frame 3 against its golden image"
for t in gl-triangle gl-scene gl-shader gl-rtt; do
	log=$LOGS/$t.log
	gx "$log" -e "NX2_GL_CAPTURE=/mnt/data/frames/$t" -e NX2_GL_CAPTURE_FRAMES=3 "$IMG" /usr/bin/box64 "$T/$t"
	code=$?
	shot=$data/frames/$t-3.png
	extra=1
	if [ -s "$shot" ]; then
		cp "$shot" "$LOGS/$t-3.png"
		if [ -n "${GOLDEN_UPDATE:-}" ]; then
			mkdir -p "$GOLDEN"
			python3 "$ROOT/tests/bench/lib/frames.py" pack "$shot" "$GOLDEN/$t.png"
			echo "frames: $t: golden image replaced (GOLDEN_UPDATE)" >>"$log"
		fi
		python3 "$ROOT/tests/bench/lib/frames.py" compare "$shot" "$GOLDEN/$t.png" >>"$log" 2>&1
		extra=$?
	else
		echo "frames: no capture $shot" >>"$log"
	fi
	judge "$t ($(grep -o 'frames: .*: [0-9]* of [0-9]* pixels.*' "$log" | sed 's/.*: \([0-9]* of [0-9]* pixels\)[^:]*: /\1 off, /' | head -1))" \
		"$log" "$code" "$extra"
done

echo "== display $MODE: the live view (gx-bench -V: a frame and input over HTTP, Phase 9)"
log=$LOGS/view.log
# shellcheck disable=SC2086
timeout "$TIMEOUT" python3 "$ROOT/tests/bench/lib/view_check.py" "$log" "$GX" $X -c 6 -m "$data:/mnt/data" -- \
	"$IMG" /usr/bin/box64 "$T/mini-loop" 20
code=$?
judge "live view" "$log" "$code"

echo "== display $MODE: input echo (the script, through the controller profile)"
log=$LOGS/input-echo.log
gx "$log" -K "$D/input-echo.script" "$IMG" /usr/bin/box64 "$T/input-echo" "$T/display/input-echo.expect"
code=$?
judge "input-echo ($(grep -o 'input-echo: [0-9]* events[^"]*' "$log" | tail -1))" "$log" "$code"

echo "== display $MODE: the pointer (Phase 9, issue #35): the program's Xcursor image, drawn by the host"
log=$LOGS/cursor.log
gx "$log" -K "$D/cursor.script" "$IMG" /usr/bin/box64 "$T/cursor"
code=$?
# The image the program loaded (32x32, hot spot 3,4), drawn where the mouse
# moved the pointer (640+200+40, 360+150+30 from the screen's middle) and
# green under its hot spot, then hidden by a clear cursor.
chk=1
grep -q 'input: cursor image 32x32, hot spot 3,4' "$log" &&
	grep -q 'gl: pointer drawn at .*(32x32 image): pixel 00c000' "$log" &&
	grep -q 'input: pointer absolute, cursor hidden' "$log" && chk=0
judge "cursor ($(grep -o 'gl: pointer drawn at [^:]*' "$log" | head -1 | cut -c5-))" "$log" "$code" "$chk"

echo "== display $MODE: audio, read back from the host's file sink"
log=$LOGS/audio-tone.log
gx "$log" -A "$work/tone.raw" "$IMG" /usr/bin/box64 "$T/audio" tone
code=$?
python3 "$ROOT/tests/bench/lib/audio_check.py" tone "$work/tone.raw" >>"$log" 2>&1
chk=$?
judge "audio-tone ($(grep -o 'audio: tone of .*' "$log" | head -1 | cut -c8-))" "$log" "$code" "$chk"
log=$LOGS/audio-stream.log
gx "$log" -A "$work/stream.raw" "$IMG" /usr/bin/box64 "$T/audio" stream 3
code=$?
python3 "$ROOT/tests/bench/lib/audio_check.py" stream "$work/stream.raw" 3 >>"$log" 2>&1
chk=$?
judge "audio-stream ($(grep -o 'audio: stream of .*' "$log" | head -1 | cut -c8-))" "$log" "$code" "$chk"

echo "== display $MODE: the mini game loop"
log=$LOGS/mini-loop.log
gx "$log" -e NX2_GL_CAPTURE=/mnt/data/frames/mini-loop -e NX2_GL_CAPTURE_FRAMES=3 "$IMG" /usr/bin/box64 "$T/mini-loop" 8
code=$?
extra=1
if [ -s "$data/frames/mini-loop-3.png" ]; then
	cp "$data/frames/mini-loop-3.png" "$LOGS/mini-loop-3.png"
	[ -z "${GOLDEN_UPDATE:-}" ] ||
		python3 "$ROOT/tests/bench/lib/frames.py" pack "$data/frames/mini-loop-3.png" "$GOLDEN/mini-loop.png"
	python3 "$ROOT/tests/bench/lib/frames.py" compare "$data/frames/mini-loop-3.png" "$GOLDEN/mini-loop.png" >>"$log" 2>&1
	extra=$?
fi
judge "mini-loop (frame 3 $(grep -o '[0-9]* of [0-9]* pixels' "$log" | head -1) off)" "$log" "$code" "$extra"
while read -r l; do note "      $l"; done < <(grep -o 'mini-loop: [0-9]* frames in .*\|mini-loop: [0-9]* GL calls per frame.*\|mini-loop: work per frame.*' "$log")

echo "== display $MODE: the display list in one process (/etc/bench-display.txt)"
want=$(grep -cv '^\s*\(#\|$\)' "$ROOT/tests/guest/x86_64/lists/bench-display.txt")
log=$LOGS/list.log
gx "$log" -A "$work/list.raw" -L /etc/bench-display.txt "$IMG"
code=$?
python3 "$ROOT/tests/bench/lib/frames.py" compare "$data/frames/list-gl-scene-3.png" "$GOLDEN/gl-scene.png" \
	>>"$log" 2>&1
chk=$?
if [ "$code" = 0 ] && [ "$chk" = 0 ] && grep -q "tests done: $want passed, 0 failed, of $want" "$log"; then
	passed=$((passed + 1))
	note "PASS  list ($(grep -o 'tests done: .*' "$log" | tail -1); the second program's frame 3 captured and matching)"
else
	failed=$((failed + 1))
	note "FAIL  list (exit $code), see ${log#"$ROOT"/}"
	grep 'TEST .* FAIL\|tests done\|gx: fault' "$log" | head -n 20 | sed 's/^/      /' >&2
fi

if [ "$MODE" = nx2like ]; then
	bad=$(grep -L 'constraints at exit: asked for memory writable and executable 0, code among data 0, shared memory 0' \
		"$LOGS"/*.log | wc -l)
	runs=$(grep -l 'constraints at exit' "$LOGS"/*.log | wc -l)
	if [ "$bad" = 0 ] && [ "$runs" -gt 0 ]; then
		passed=$((passed + 1))
		note "PASS  constraints: in $runs runs, nothing writable and executable, no code among data, no shared memory"
	else
		failed=$((failed + 1))
		note "FAIL  constraints: $bad of the logs do not end with zero counters"
	fi
fi
peak_blocks=$(grep -ho 'kernel blocks [0-9]* (at most [0-9]*' "$LOGS"/*.log | grep -o 'most [0-9]*' | sort -k2 -n | tail -1)
peak_code=$(grep -ho 'code mappings [0-9]* (at most [0-9]*' "$LOGS"/*.log | grep -o 'most [0-9]*' | sort -k2 -n | tail -1)
note "      budgets: kernel blocks at ${peak_blocks:-?} of 8000, code mappings at ${peak_code:-?} of 512"

{
	printf '%s\n' "${results[@]}"
	echo "display $MODE: $passed passed, $failed failed"
} | tee "$LOGS/summary.txt"
[ "$failed" = 0 ]
