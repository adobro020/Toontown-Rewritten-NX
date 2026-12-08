#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - reads what the bench's host played (its file sink,
# runtime/host/bench_av.c -A: int16 stereo at 48 kHz) and checks the audio
# tests' sound (Phase 8, tests/guest/x86_64/display/audio.c):
#
#   audio_check.py tone <file>     one tone of 440 Hz (+-1%) lasting 1 s (+-5%),
#                                  the same on both sides, and nothing else
#   audio_check.py stream <file> <seconds>
#                                  300, 600, 900 Hz a second each, in that
#                                  order round and round, with no gap of
#                                  silence inside the sound
#
# Frequencies are counted from zero crossings in 50 ms windows. Prints what it
# found; exit 0 when it is what the test played, 1 when not.
import array
import sys

RATE = 48000
WINDOW = RATE // 20
QUIET = 300          # |sample| under this is silence (the tests play at 0.4-0.5 of full scale)


def load(path: str) -> tuple[array.array, array.array]:
    a = array.array("h")
    with open(path, "rb") as f:
        a.frombytes(f.read())
    return a[0::2], a[1::2]


def sound_span(left: array.array) -> tuple[int, int]:
    loud = [i for i in range(0, len(left), 16) if abs(left[i]) > QUIET]
    return (loud[0], loud[-1]) if loud else (0, 0)


def frequency(x: array.array, start: int, n: int) -> float:
    crossings = 0
    prev = x[start]
    for i in range(start + 1, start + n):
        if (prev < 0) != (x[i] < 0):
            crossings += 1
        prev = x[i]
    return crossings * RATE / (2.0 * n)


def longest_gap(x: array.array, start: int, end: int) -> int:
    """The longest run of silence (frames) between start and end."""
    run = longest = 0
    # A sine passes zero every half cycle: silence is a run longer than a
    # 300 Hz half cycle (80 frames) under QUIET.
    for i in range(start, end):
        if abs(x[i]) <= QUIET:
            run += 1
            longest = max(longest, run)
        else:
            run = 0
    return longest


def tone(path: str) -> int:
    left, right = load(path)
    a, b = sound_span(left)
    if b <= a:
        print(f"audio: {path}: no sound")
        return 1
    length = (b - a) / RATE
    f = frequency(left, a + RATE // 10, RATE // 2)
    peak = max(abs(v) for v in left[a:b])
    # OpenAL Soft dithers each side on its own when it makes 16-bit samples:
    # "alike" is within a few steps.
    same = all(abs(left[i] - right[i]) <= 8 for i in range(a, b, 97))
    ok = abs(f - 440) <= 4.4 and abs(length - 1.0) <= 0.05 and same and peak > 5000
    print(f"audio: tone of {f:.1f} Hz for {length:.3f} s, peak {peak}, both sides alike: {same}: "
          f"{'as played' if ok else 'NOT what was played'}")
    return 0 if ok else 1


def stream(path: str, seconds: float) -> int:
    left, _ = load(path)
    a, b = sound_span(left)
    if b <= a:
        print(f"audio: {path}: no sound")
        return 1
    length = (b - a) / RATE
    want = [300, 600, 900]
    got = []
    # The middle of each second of sound.
    for k in range(int(round(seconds))):
        at = a + k * RATE + RATE // 4
        if at + RATE // 2 > len(left):
            break
        got.append(frequency(left, at, RATE // 2))
    order = all(abs(g - want[k % 3]) <= want[k % 3] * 0.02 for k, g in enumerate(got))
    gap = longest_gap(left, a, b)
    ok = order and len(got) == int(round(seconds)) and abs(length - seconds) <= 0.1 and gap <= 120
    print(f"audio: stream of {length:.3f} s, seconds at " + ", ".join(f"{g:.0f}" for g in got) +
          f" Hz, longest silence inside {gap} frames ({1000.0 * gap / RATE:.1f} ms): "
          f"{'as played' if ok else 'NOT what was played'}")
    return 0 if ok else 1


def main() -> int:
    if len(sys.argv) >= 3 and sys.argv[1] == "tone":
        return tone(sys.argv[2])
    if len(sys.argv) >= 4 and sys.argv[1] == "stream":
        return stream(sys.argv[2], float(sys.argv[3]))
    print("usage: audio_check.py tone <file> | stream <file> <seconds>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
