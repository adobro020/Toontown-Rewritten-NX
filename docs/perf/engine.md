# TTREngine on gx: the interpreter baseline (Phase 9)

The real game, unmodified, under our Box64 (interpreter only, `box64/`
v0.4.4 + patches) on gx, through the X11, GLX and ALSA shims and the host's
GL, audio and input services. Phase 10's recompiler is measured against
these numbers.

Bench: Apple M4 Mac, `docker/bench-arm64` (native arm64), six processors,
Mesa 22.3.6 llvmpipe as the host's GL (the console has a real GPU: the
bench's frame rates say what the interpreter costs, not what the console
will draw). The game files: the launcher's own install (`TTREngine` build
`91bff107`, `ttr-live-v4.4.5h` on the title screen), kept in a Docker
volume, never in the repository.

**Without a login.** These runs give the engine a placeholder cookie and an
unreachable game server (no automated logins against TTR's servers, rule
5), so they reach the **title screen** and no further. Toon selection and
playground numbers come from the owner's runs (the bench rehearsal,
`docs/hardware/phase-09-bench-run.md`, and the console,
`docs/hardware/phase-09-checklist.md`) and are added here when the logs
come back.

## Title screen, bench

| Run | Handoff → first window | → first frame | Title screen frame rate | Notes |
|---|---|---|---|---|
| plain (`off3`, 2026-12-02) | 141.2 s | not captured (frame 100 at 169.1 s) | **43 fps** (frames 1000 → 2000 in 23.1 s; 300 → 600: 43; 600 → 1000: 46) | ran 15 minutes, killed by `timeout` |
| nx2-like (`measure`, 2026-12-02) | 131.3 s | 134.1 s | **40 fps** (frames 100 → 1100 in 25.1 s); 35 fps on average over the 196 s after the first frame (6,842 frames) | ended by `timeout` at 330 s (`gx: stopped by signal 15`); the engine loaded its own cursor (`input: cursor image 32x32, hot spot 1,2`) |

"Handoff" is the interpreter's `execve` of Box64 (gx logs it); "first
window" the engine's GLX window (the host's `gl: context`); frame times from
the GL service's captures. The 2½ minutes before the first window are the
engine's start-up under the interpreter (Python, Panda3D's modules, the
phase files' indexes): Phase 10's first target.

## Memory and records at exit (nx2-like), against the Phase 1 budgets

From the nx2-like run's report (`gx: budgets when stopped`, at 330 s,
the title screen shown for more than three minutes) and `time -v`:

| What | Peak | Phase 1 budget | Margin |
|---|---|---|---|
| Kernel memory blocks (C6) | 199 | 8,000 (gx's cap; about 10,400 refused) | 97.5 % left |
| Code mappings through RO (C2, C3) | 27 | 512 per session | 95 % left |
| Guest data (anonymous memory and files mapped as data) | 311 MB | 8,512 MiB for the guest | 96 % left |
| Image pool (programs and libraries) | 86 MB | in the guest's share | — |
| The kernel library's memory (LKL) | 256 MB (fixed, `mem=256M`) | in the host's share (H) | — |
| The whole host process (bench, `Maximum resident set size`) | 820 MB | 9,152 MiB for the game process | 91 % left |
| Asked for writable-and-executable memory, code among data, shared memory | 0, 0, 0 | 0 | — |

Audio: 1 underrun (320 frames, 6.7 ms) in 330 s, at the start. Input: 4
events, 0 dropped. The bench's host process includes Mesa's llvmpipe,
which the console replaces with its GPU driver (Chromium NX keeps 3 GiB for
the host there), so the console's host figure will differ; the guest's
figures should not. The title screen is the lightest scene: the playground
loads more models and textures, so these are lower bounds until the logged-in
runs.

## The console

Pending the owner's run (`docs/hardware/phase-09-checklist.md`): the time to
the first picture, the frame rates at the title, toon selection and a
playground, and the same budgets from `logs/runtime.log`. Phase 7's score
(88.2 on the console, about 400 on the bench) suggests the console's
interpreter is about 4.5 times slower than the bench's: about **10 to 11
minutes** to the first window.
