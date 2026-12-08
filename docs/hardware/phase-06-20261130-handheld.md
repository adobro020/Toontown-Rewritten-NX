# Phase 6 hardware run — 2026-11-30, handheld

**Result: run A passed (`TEST adapter-ui PASS`, `tests done: 1 passed, 0
failed, of 1`); run B was not done (the owner's decision); no photos (the
owner's decision).** The login UI drew every screen of the fake-server tour
on the console, the person at the console logged in, the update ran with the
UI at 60 frames per second, and the UI released the GPU before the stub
engine started in the launcher's place.

The owner's console, handheld, firmware 23.0.1, kaiHEN 20261117.1, started
fresh from hbmenu. Build `4362c11977b8` (`Toontown-Rewritten-NX.nro` SHA-256 `e6c4e1b3…c902`,
25 MB; `rootfs.ext4` `bf3a3829…4fe8`, the image both bench runs passed with),
uploaded with `make deploy-gui` (182,535,067 bytes in 17 s). Fake API on the
Mac's Wi-Fi address (`make gui-console`: scenario `tour`, the first three
connections refused, 200 MiB fixture). No request to TTR. Its last line:

```
fake TTR API: 12 requests served; big file asked 1 time(s); login done: True; unexpected: none
```

Log: `docs/hardware/runs/20261130-phase06-handheld/runtime.log` (this run's
614 lines of the pulled file, which also held earlier phases' runs; the Mac's
address replaced by `<mac-address>`; SHA-256 of the unmasked extract
`fdd74c39b18fa081…`), read in full.

## Verdict, criterion by criterion

| Criterion | Verdict | Evidence (times from the program's start) |
|---|---|---|
| Login to handoff using only the controller | **passed, with touch mixed in** | the whole flow to `ui: -> answer id=9 (go ahead)` and the stub engine's `PASS`; most steps by pad, but five taps were used too (`ui: touch raw …` at 56.5, 62.7, 91.3, 102.4, 103.4 s), so this run does not show the controller alone. The Mac and bench rehearsal (`test_login_to_handoff[controller]`) does |
| The same using only touch | **not run** (run B skipped by the owner) | partly covered by run A's five taps: each reached the widget meant (Type username, Type password, OK, Log in) |
| Token prompt, queue and each error dialog seen (and photographed) | **seen; not photographed** (owner's decision) | `ui: screen error` after "Could not connect to the Toontown Rewritten login server…" (84.9 s) and after "Fake: incorrect username or password." (118.3 s); `ui: screen token` with context `["Requesting login...","Fake: please enter an authenticator token."]` (166.8 s); `ui: screen queue` with `queue` 3 → 2 → 1 → done (182.9–198.2 s). What the screens draw for this content is the golden images (`error.png`, `error-network.png`, `token.png`, `queue.png`), byte-identical across compilers; that the panel showed them as drawn rests on the owner having used them |
| Cancelling the software keyboard returns to the previous screen | **passed** | `STAGE ui-keyboard end rc=23897`, `ui: keyboard cancelled; prompt id=1 still open` (49.9 s), the same prompt answered at 60.2 s; again for the master password (159.1 s), then B cancelled that prompt: `result add_account cancelled`, home |
| p95 frame time under 20 ms during a 200 MB download, input responsive | **passed** | `ui: frame times on the update screen: 4080 frames, p50 16.7 ms, p95 17.2 ms, max 19.1 ms`; the run: 12,971 frames, p95 17.0 ms, max 25.9 ms; redraws took 5.7–9.7 ms (p95). Download 18.5 s (about 10.8 MiB/s), unpacking 47.5 s |
| Sleep and wake during login returns to a usable screen | **not run** | no `ui: resumed` line; the mock's lifecycle scenario is the only evidence |
| The log shows the GL context destroyed and memory released before the stub engine | **passed** | 266.451 `STAGE ui-release begin`, 266.515 `ui: GL context destroyed`, 266.566 `ui: window surface destroyed`, 266.738 `STAGE ui-release end rc=0`, 266.741 `released: … host heap in use 1012135 KB -> 832279 KB (179855 KB freed)`, 266.742 the answer, 266.746 the execve, 266.848 the stub engine |
| Rule 4 | **passed** | no `[REDACTED]`; each secret answer logged as `answer id=N (secret)` only; the guest's lines hold no typed value |

## Numbers

- Start: EGL and the GLES 3.2 context (Mesa 26.2.2, Zink on NVK) in 0.19 s,
  shaders 0.01 s, first frame at 0.25 s; the adapter's `hello` at 1.08 s,
  `ready` at 2.12 s. Default display 1920×1080 handheld; the console's colour
  setting read as dark.
- The UI and Mesa held about 180 MB of the host heap; 832 MB stayed in use
  after the release (the kernel's 256 MB, the image pool, gx's tables).
- Kernel blocks at most 453 of 8,000; code mappings at most 19 of 512.
- The handoff: interpreter 2 threads, 101.6 MB → stub engine 1 thread, 13.9 MB.

## Findings

1. **The touch screen reports Switch 1's range.** All five taps were within
   1280×720 and, scaled by 1.5, landed on the widgets meant: the UI's
   assumption holds (ADR 0013). The switch to a 1920×1080 range stays as a
   guard.
2. **The update screen mis-counted.** Upstream's four workers interleave
   download and decompress events; the UI reset its file table at every
   change of stage, so "All files: … of 4" and the speed restarted during
   the run, and upstream's decompress bar counts written bytes against the
   compressed size (it ended at 209.7 of 210.6 MB). Fixed after the run
   (one table per update; unpacking shows bytes, no bar; the speed is the
   downloads'); a scenario now interleaves the stages. Not run on the
   console.
3. The keyboard's cancel comes back as `rc=23897` (0x5D59, libnx's
   LibAppletBadExit), as expected.

Not checked on hardware (the owner's decisions): touch only, sleep and wake,
docked, photos.

**Signed off by the console's owner, 2026-11-30**, with those not run.
