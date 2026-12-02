# 0016 — Audio: Debian's OpenAL Soft over an ALSA shim to the host's audio out

Date: 2026-12-01. Status: accepted (Phase 8). Inputs:
`prompts/phase-08-display-audio-input.md` (decision 2),
`docs/recon/engine-91bff107.md` §5 (Audio), Chromium NX `gx/guest/asound.c`,
OpenAL Soft 1.19.1 `Alc/backends/alsa.c` (tag `openal-soft-1.19.1`),
`docs/hardware/probe-summary.md` (Audio), issue #29.

## Context

The engine uses OpenAL (26 imports: buffers, sources, queued streaming,
listener, Doppler). Box64 wraps `libopenal.so.1` by name
(`library_list.h`): the reference run used the native arm64 OpenAL Soft
1.19.1, not the engine's bundled x86-64 copy, and opened ALSA's `default`
device as stereo float at 44.1 kHz, three periods of 1,023 frames. The
console's audio out (audout) plays 48 kHz, 16-bit stereo (Phase 1, heard by
the owner). There is no sound device in the kernel gx runs.

## Options

1. **Stock OpenAL Soft + an ALSA shim** (the prompt's precedent: Chromium
   NX's `guest/asound.c`, our `libasound.so.2` feeding the host).
2. Our own `libopenal.so.1` implementing the 26 functions (positional
   sources, Doppler, mixing, resampling) on the host.
3. OpenAL Soft's other backends (SDL2, OSS, PulseAudio): each needs a
   server or a device node that is not here.

## Decision

**Option 1.** Debian's `libopenal1` 1:1.19.1-2 (the version the reference
ran) in the guest's root (`rootfs/debian-packages.txt`), with
`/etc/openal/alsoft.conf` (`guest/shims/alsa/alsoft.conf`): ALSA only, 48 kHz
(OpenAL Soft mixes and resamples once, at the console's rate; nothing below
it resamples), 16-bit stereo, 1,024-frame periods, three of them, no
memory-mapped access. Our `libasound.so.2` (`guest/shims/alsa/asound.c`)
has every function OpenAL Soft's ALSA backend loads (it refuses the backend
if one is missing) and every one `libsndio.so.7` binds (Debian links it
with `BIND_NOW`; OpenAL Soft needs `libsndio.so.7`, which needs
`libasound.so.2`): 96 in all (the coverage report). It writes 16-bit stereo
frames to the bridge's audio namespace (`host/bridge/audio.c`), which keeps
a ring per stream and mixes for the device: audout on the console
(`runtime/host/nx_av.c`: three buffers of 1,024 frames, a thread above the
guest's priority), a clocked file sink on the bench (`bench_av.c`).

The buffer the shim reports is a whole number of periods: OpenAL Soft
takes more frames available than periods × period for an error and resets
the device, forever (found on the bench: 3,071 frames against 3 × 1,023).

**Underruns** are counted by the host: a running stream that ran dry and
was then written to again (an audible gap in the sound); one that is
dropped or closed while dry is the sound's end, not counted. Each stream's
count is logged at its close, the total at each program's end.

Debian's `libasound2` comes with `libsndio7.0`; its `libasound.so.2` is
replaced by ours in the root (`rootfs/build.sh`), its configuration files
stay and are not read.

Issue #29 (the bundled x86-64 `libopenal.so.1` needs an x86-64
`libatomic.so.1`): with Box64 wrapping `libopenal.so.1`, the bundled copy is
never loaded, as in the reference run. The issue stays open for Phase 9 to
confirm with the engine (it would matter only if the engine loaded its copy
by path).

## Consequences

- OpenAL Soft's quality (HRTF off, its resampler, its dithering) and its
  mixer thread; our code is the last 1 %: format conversion and a ring.
- Latency: three periods in OpenAL Soft (64 ms) plus three audout buffers
  (64 ms) at most; to be judged by ear in Phase 11.
- The bench reads the sound back: a tone's frequency and length, a stream's
  order and gaps (`tests/bench/lib/audio_check.py`).
- Licences: OpenAL Soft is LGPL-2.0-or-later (a shared library, unmodified,
  from Debian); libsndio ISC; libbsd BSD-3-Clause and others; libmd BSD-2/
  ISC/public domain; `THIRD_PARTY.md`.
