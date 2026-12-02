# Phase 8 hardware run — 2026-12-02, handheld (first run, ended early)

**Result: partial.** The first six of the list's eight programs passed on
the console. The owner ended the run about 20 s into the five-minute audio
stream (their choice), so the list did not finish and there is no `tests
done` line. It found:

- the **Joy-Con 2 mouse does nothing**: the console's code read the wrong
  Nmouse pointer;
- **no cubes in the mini loop**: a bug in the test program;
- **only one of the four pictures was captured**, and that file was cut short.

All three are fixed after the run, and the fixes are tested on the bench
(below). They are not yet run on the console.

The owner's console, handheld (the standing decision: no docked runs),
firmware 23.0.1, kaiHEN 20261117.1, started fresh from hbmenu.

- **Build:** `9f24bb3c65c1`, the tree merged into `main` (PR #33).
  `ttr-nx2.nro` SHA-256 `8e9bbde3…68aeb8`; `rootfs.ext4` `1938dd13…0fc316`,
  the image `make bench` and `make test-nx2like` used.
- **Upload:** `make deploy-display` (1280×720), 216,412,251 bytes in 21 s.
- **Log:** `docs/hardware/runs/20261202-phase08-handheld/runtime.log`, this
  run's 874 lines of the pulled file (which also holds earlier phases'
  runs). I read it in full. It has no addresses and no secrets; what was
  typed on the software keyboard (`echo`) is in it, as the checklist said.

## What the log shows

| Step | On the console | Verdict |
|---|---|---|
| start | `Phase 8 build 9f24bb3c65c1`, `chose /etc/console-display.txt`, `8 programs`, no login UI; `STAGE display-mode end rc=0`, `display: 1280x720` | as expected |
| GL | `STAGE gl-egl end rc=0`, `EGL 1.4 (Mesa Project), window 1280x720`; every context `GL 4.6 (Compatibility Profile) Mesa 26.2.2 … zink Vulkan 1.4 (Switch 2 GPU (NVK model 0x808))`, though 2.1 was asked (Budgets item 4 holds); `1120 GL functions from the host, 16 missing` (which ones: the next run logs their names) | **pass** |
| pictures | `gl-triangle`, `gl-scene`, `gl-shader`, `gl-rtt`: each `PASS` in 0.38-0.48 s. Only `gl-triangle-3.png` was captured, and it was cut at 3.5 MiB (716 of 720 rows). Those 716 rows against the bench's golden image: **0 of 458,240 compared pixels off, mean difference 0.025** (Zink on NVK draws what llvmpipe draws). The owner saw the pictures go by; no photo | **pass** for drawing; capture **fixed** (below) |
| audio | `STAGE audio-out end rc=0`, `audio out 48000 Hz, 2 channels, format 2; 3 buffers of 1024 frames`; `audio-tone PASS`, `stream 1 closed, 0 underruns`. The owner heard the tone and the stream's tones | **pass** (tone); five minutes: **not run** (ended early by choice) |
| pad | A, B, Y, L, R, ZL, ZR: `Control_L`, `Delete`, `Return`, `Prior`, `Next`, buttons 3 and 1, through the default profile; + pad and left stick: `Up`, `Down`, `Left`, `Right`; + ended the echo (`Escape`) | **pass** |
| right stick | the pointer moved smoothly (`MotionNotify` steps of about 5 px at 60 Hz) | **pass** |
| touch | `MotionNotify` to the touch, `ButtonPress 1`/`ButtonRelease 1` where it landed (three taps) | **pass** |
| Joy-Con 2 mouse | the owner: "didn't work". `input: … Joy-Con 2 mouse (Nmouse)` (it initialised), but no movement from it | **fail**, **fixed** (below), not yet run |
| USB keyboard, mouse | none attached | not available |
| software keyboard | `STAGE input-keyboard end rc=0`; `echo` arrived as `KeyPress e e`, `c c`, `h h`, `o o` | **pass** |
| mini loop | `3603 frames in 60.0 s: 60.0 fps (slowest frame 28.2 ms)`; `593 GL calls per frame; one host call 0.44 us; 0.26 ms per frame (2%)`; `input latency 16.6 ms`. The owner saw no cubes | **fail** (the test's own bug), **fixed** |
| budgets | kernel blocks at most 373 of 8,000; code mappings at most 18 of 512; no refusal | **pass** |

## The three findings, and the fixes (branch `phase-08/console-run-fixes`)

1. **Joy-Con 2 mouse.** `nx_av.c` read only the *merged* Nmouse pointer.
   That pointer follows only the devices chosen with
   `hidSetMergedNmouseSourceTypes()`, and none were chosen (libounce's
   `nmouse.h`). Phase 1's probe found the device through the per-device
   handles. Now each Joy-Con handle is read
   (`hidGetAllNmouseHandles`, `hidGetNmouseStatesWithDelta`), with the
   position's change used if the deltas stay zero. The merged sources are
   set as well. The log gets the first 12 samples that move or press, and a
   count per program (`av: Joy-Con mouse: N device(s) seen, … samples, …
   moved`), so the next run shows what the device sends even if it still
   does not work.
2. **No cubes.** The mini loop's projection put the far plane at 10 and
   the cubes at 12, so every cube was clipped, on the bench too. The bench
   never captured that test's frame. Now the far plane is at 50 and the
   cubes at 6, lit with `GL_NORMALIZE`. The bench captures frame 3 and
   compares it with a new golden image (`golden/mini-loop.png`), and the
   console's list captures it too. The 60 fps is the display's v-sync, not
   the interpreter's limit: the loop now also reports its **work per frame
   before the swap**, which is Phase 10's real baseline.
3. **Captures.** The shim numbered frames by the host's count, which runs
   on across the programs of a list, so only the first program reached
   "frame 3". It now counts its own program's frames; the bench's
   one-process list checks this by capturing its second program's frame.
   The file was cut because the run ended with its last 17 KB still in
   the kernel's cache. Captures are now `fsync`ed before they are closed.

On the bench after the fixes: `display plain: 10 passed, 0 failed`,
`display nx2like: 10 passed, 0 failed`. The new mini-loop frame matches its
golden image, and the list run's second-program capture matches. `make nro`
builds (`070d8dde…`).

## Criteria

| Criterion (prompt) | State |
|---|---|
| each graphics test shows the expected picture | **pass** on screen, by the owner's eye; the triangle's capture matches. The other three captures are for the next run |
| five minutes of audio with zero underruns | **not run** (ended early); the tone and 20 s of the stream played without an underrun |
| pad, touch, Joy-Con 2 mouse, USB keyboard, USB mouse in the echo | pad and touch **pass**; Joy-Con 2 mouse **fail** (fixed, to re-run); USB keyboard and mouse **not available** |
| software keyboard text as key events | **pass** |
| dock and undock | **not run** (handheld only) |
| mini loop's interpreter frame rate (Phase 10's baseline) | **60.0 fps, v-sync bound**; one GL call 0.44 µs as the x86 program sees it (4× the M4's 0.11), 0.26 ms of GL calls per frame. The work per frame comes with the next run |

A second run of the fixed build (the same checklist, the audio stream to
the end if the owner wants it) settles the Joy-Con mouse, the four
captures, the five minutes of sound and the baseline.
