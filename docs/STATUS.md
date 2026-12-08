# Status

Last updated: 2026-12-07 (Phase 11 side task, ADR 0031: the login screen drawn after the official launcher's layout (original shapes; rule 8 waived by the owner), the game's latest news on it (TTR's news API once per start; rule 5 waived by the owner), no notice and no starting screen, Remember Me filling in the form, and a loading screen that keeps the log and Box64's progress on the television until the game opens its window; mock, flow, adapter and bench tests pass, the NRO builds; **console run pending human**; Phase 11: **the game plays on the console** (run 6: toon selection, a playground; 19.7 fps there, target 30); **code 122 solved** on the bench and the console: with a firmware identity naming gx (ADR 0030) the game server accepts the play cookie and the toon selection screen opens; the console run is next; before that, the guest's card: its own address per install (ADR 0028) did not end code 122 on the bench; nor did a TAP device with no permanent address (ADR 0029): the card is not the cause; next, a firmware identity naming gx (ADR 0030), its logged-in run pending; before that, code 122 split: refused under gx in plain mode and with the recompiler off; accepted on Linux with stock Box64 and with our Box64, gx's environment and a working time sync; the cause is in what gx and LKL answer the engine (G8 ground, stopped for the owner's decision); before that, 2026-12-05: console run 5 with the signal fix: no panic, the engine idle at its title for two and a half minutes; code 122, the refused play cookie, unchanged, so not the panic's consequence; console transfers through Sphaira's FTP server, the SD card at `/sdmc:`; before that: the engine's "Handling Python exception" panic found on the bench: gx answered rt_sigaction, rt_sigprocmask and sigaltstack without writing the old values, so Box64 handed the engine stack garbage as a signal's current handler; gx patch 0022 and bench test `signals`; the console run with the fix pending human; earlier, 2026-12-04: a network diagnostic for the refused play cookie: a line per connection, name lookup and certificate lookup (gx patches 0020, 0021) and the console's clock against the login server's; console run 2 failed as run 1, the engine having never reached the game server before its panic; the game's own log, filtered, copied into the runtime log after the engine exits, for the first console run's Python exception (ADR 0018 amended); no master password any more: saved passwords in a scrambled file on the card, the owner's decision, ADR 0026; Phase 10 done: Box64's recompiler on kaiHEN's staged JIT, G6 passed on the console at 36× the interpreter; the engine's console session skipped by the owner, to Phase 11; Phase 11 next).

## Feasibility gates

| Gate | Question | Decided in | State | Evidence |
|---|---|---|---|---|
| G1 | TTREngine loadable at an arbitrary high address (PIE, no low-4 GB dependence)? | Phase 2 | **passed** (2026-11-24) | `readelf -h`: `Type: DYN (Position-Independent Executable file)`; `readelf -l`: first `LOAD` at `0x0000000000000000`, `FLAGS_1: PIE`, relocations only `RELATIVE`/`GLOB_DAT`/`64`/`JUMP_SLOT`, no `TEXTREL`; no `MAP_32BIT` in the start-up syscall trace; stock Box64 maps it at `0x100000000` and it runs. `docs/recon/engine-91bff107.md` §2 |
| G2 | Unmodified TTREngine runs under stock Box64 on ARM64 Linux? | Phase 2 | **passed** (2026-11-24): offline to the title screen; logged in by the human to the toon selection screen with dynarec and interpreter | offline (network off, placeholder cookie): window, GLX context, OpenAL, fonts, title screen at ~68 fps (llvmpipe) with the dynarec. Toon selection needs the human's login: `docs/recon/human-run.md`. `docs/recon/engine-91bff107.md` §3–4 |
| G3 | Console gives enough memory, JIT regions, GL, sockets, keyboard applet? | Phase 1 | **passed with limits** (2026-11-29, handheld) | guest memory 8,512 MiB once the heap is given back; JIT regions up to 256 MB, range publish 0.024–0.55 ms, but only ~270 small scattered regions live; GL 4.6 Compatibility Profile with fixed-function when asked for explicitly; DNS + TCP 443 work; software keyboard in text and password modes. Kernel blocks refused at ~10,460 (2 MB system resource). Budgets below. `docs/hardware/probe-summary.md`, `docs/hardware/probe-20261129-handheld.json`. Docked and the destructive probes not run (owner's decision) |
| G4 | Python 3.12 with `cryptography` and `requests` runs on gx on the console? | Phase 4 | **passed** (2026-11-29, handheld) | console, build `da00f68669b5`: `tests done: 9 passed, 0 failed, of 9`: the launcher's 23 imports and its own 4 (1.905 s from start to "imports done"), TLS with the certificate checked and refused when it should be, Fernet and Argon2id with the launcher's parameters, the keyring backend, folder listings, eight downloads at once, the 100 MB patch work; 19 code mappings of 512. Two earlier attempts failed outside Python (the test's server; the arena), both fixed with tests. Bench: plain and nx2-like 10 of 10. `docs/hardware/phase-04-20261129-handheld.md` |
| G5 | Box64 interpreter runs real x86-64 programs on gx with no signals? | Phase 7 | **passed** (2026-12-01, handheld) | console, build `aa1848d5761a`: `tests done: 15 passed, 0 failed, of 15`. Our x86-64 programs under Box64 (interpreter only): dynamic and static, threads and TLS, SSE/x87, allocator, `dlopen` of an x86-64 library, C++ exceptions and `std::thread`, setjmp, clocks, files on the card's `game/`, 1 MB through the NAT to the Mac, signal handlers never called, ptrace(TRACEME) = 0. Benchmark **88.2** (the bench's M4: about 400). Kernel blocks at most 347 of 8,000, code mappings at most 10 of 512, no shared memory, no counter reads to rewrite. Bench, plain and nx2-like: the same 15, and Box64's own suite 30 of 34 with the other 4 classified. **No start-up step and no test needs a delivered signal.** `docs/hardware/phase-07-20261201-handheld.md`, `docs/box64-notes.md`, `docs/perf/box64.md` |
| G6 | Staged-JIT dynarec passes Box64's tests and gives ≥ 10× the interpreter? | Phase 10 | **passed** (2026-12-03, handheld) | console, build `f0abc3d21871`: `tests done: 17 passed, 0 failed, of 17` (run 2; run 1 16 of 17, a TCP echo stall, issue #50), **benchmark 3,188.8 / 3,195.5: 36× Phase 7's interpreter (88.2)**; kaiHEN's staged JIT: 93,982 publishes at 33 µs each, 0 violations, no refusal, one 64 MB region per program, code mappings at most 12 of 512, kernel blocks 407 of 8,000; self-modifying code and an eight-thread stress pass. Bench: Box64's suite 30 of 34 with the recompiler (the interpreter's set), the comparison with the interpreter only stock Box64's own divergences, a ten-minute stress with 0 violations, 33.5×; the engine to its window in 40 s (interpreter 131 s). The engine on the console: Phase 11 (owner's decision). `docs/hardware/phase-10-20261203-handheld.md`, `docs/jit-design.md`, `docs/perf/box64.md`, `docs/perf/engine.md` |
| G7 | Game playable at Phase 11 frame-rate targets? | Phase 11 | open | run 6 (2026-12-07, handheld): playable (toon selection, Daisy Gardens); the playground 19.7 fps on average at 720p against 30, toon selection 46 fps; handoff to first frame 32 s; 0 audio underruns. `docs/hardware/phase-11-20261203-handheld.md` |
| G8 | Public release acceptable to the TTR team's rules? | before Phase 12 (human) | open (partly decided) | 2026-11-24: the human chose to make the **repository public** now. Whether a public *release* is acceptable to the TTR team is still open and still needed before Phase 12. |

## Phases

| Phase | Title | State | Notes |
|---|---|---|---|
| 0 | Workspace, toolchain and repository | **done** (2026-11-24) | merged in adobro020/Toontown-Rewritten-NX#1; see below |
| 1 | Hardware probes (G3) | **done** (2026-11-29, handheld; docked and destructive skipped by the owner) | see below; `docs/hardware/probe-summary.md` |
| 2 | Reference baselines (G1, G2) | **done** (human runs 2026-11-24) | see below; memory samples of the logged-in runs not taken |
| 3 | gx runtime | **done** (2026-11-29; handheld run passed, docked skipped by the owner) | see below; `docs/runtime-notes.md`; `docs/hardware/phase-03-20261129-handheld.md` |
| 4 | Python guest (G4) | **done** (2026-11-30; console 9 of 9, handheld) | see below; `docs/perf/python.md`; ADR 0011; `docs/hardware/phase-04-20261129-handheld.md` |
| 5 | Launcher adapter | **done** (2026-11-30; console 1 of 1, handheld) | see below; `docs/protocol.md`; ADR 0012; `docs/hardware/phase-05-20261130-handheld.md` |
| 6 | Native login UI | **done** (2026-11-30; console run A passed, handheld, signed off; touch-only, sleep/wake and photos not run by the owner's decisions) | see below; `docs/ui.md`; ADR 0013; `docs/hardware/phase-06-checklist.md` |
| 7 | Box64 interpreter (G5) | **done** (2026-12-01; console 15 of 15, handheld; merged in adobro020/Toontown-Rewritten-NX#28) | see below; `docs/box64-notes.md`; `docs/perf/box64.md`; ADR 0014; `docs/hardware/phase-07-20261201-handheld.md` |
| 8 | Display, audio, input | **done** (2026-12-02; bench, two handheld console runs; the five-minute sound check skipped by the owner's decision) | see below; `docs/display-audio-input.md`; `docs/controls.md`; ADRs 0015-0017; `docs/hardware/phase-08-checklist.md` |
| 9 | First boot | **bench done; console: the download fixed and passed with the fake API (run 5b); the real login and the engine on the console skipped by the owner's decision (2026-12-03), left to Phase 10's engine run** | see below; ADRs 0018-0023; `docs/perf/engine.md`; `docs/hardware/phase-09-bench-run.md`, `docs/hardware/phase-09-checklist.md` |
| 10 | Staged-JIT dynarec (G6) | **done: G6 passed on the console (2026-12-03, 36× the interpreter); the engine's console session skipped by the owner (to Phase 11)** | see below; ADR 0025; `docs/jit-design.md`, `docs/perf/box64.md`, `docs/perf/engine.md`, `docs/hardware/phase-10-20261203-handheld.md` |
| 11 | Playable (G7) | **in progress**: the engine's panic at its first download fixed (gx patch 0022: sigaction and friends now give back the old values), **confirmed on the console 2026-12-05 (run 5, build `4327ebc4bbf2`)**; code 122 (the game server refuses the play cookie) remains: the logged-in bench run refuses it too, the reference run (Linux, stock Box64) is accepted (2026-12-07), so it comes from our runtime; neither the console's limits (plain mode, refused) nor Box64's recompiler (interpreter only, refused) is the cause, and the Linux reference run with our Box64 and gx's environment is accepted, with the engine's time sync working too (2026-12-07): what is left is what gx and LKL answer the engine; an offline comparison (2026-12-07) found the identity answers that differ: the network card (gx shows a physical-looking `virtio_net` card with QEMU's default address `52:54:00:12:34:56`, a constant the same for every user, where the accepted container shows a virtual card with no permanent address) and DMI (absent under gx); the machine id is absent on both sides, so not the cause; the owner chose to change the card's address (ADR 0028, accepted 2026-12-07: one random, locally assigned address per install, built; **its logged-in bench run refused**, code 122, 2026-12-07); the owner's fallback, ADR 0029: `eth0` a TAP device, a software card with no parent and no permanent address, as the container's veth, built and checked on the bench (test `netcard`); **its logged-in bench run refused too** (2026-12-07): the card is not the cause. Next, the owner's choice: gx gives the engine a firmware identity naming the runtime, maker `Toontown-Rewritten-NX (unofficial)`, model `gx`, no identifier (ADR 0030), built and checked on the bench (test `dmiid`); **its logged-in bench run is accepted (2026-12-07): the toon selection screen, no code 122.** The missing firmware identity was the cause. **On the console too (run 6, 2026-12-07, handheld): toon selection, Daisy Gardens' playground, a clean exit.** First frame rates at 720p: toon selection 46 fps, the playground 19.7 fps on average (target 30: not met), handoff to first frame 32 s, 0 audio underruns. Next: the handheld checklist (`docs/hardware/phase-11-checklist.md`: play test, a one-hour soak by the owner's decision, sleep, Wi-Fi loss, forced kill); frame-rate work set aside by the owner (2026-12-07) | `docs/hardware/phase-11-20261203-handheld.md` |
| 12 | Release (G8) | not started | |
| — | Rename and a Switch 1 build | **built; Switch 1 not run on a console (the owner's decision, 2026-12-07)** | The project is `Toontown-Rewritten-NX` in every file (the SD folder `sdmc:/switch/Toontown-Rewritten-NX/`, the guest's `/opt/Toontown-Rewritten-NX/`, the NRO, the NACP title, the DMI maker of ADR 0030; the GitHub repository's name unchanged); the name left the login screen's top left (2026-12-07). Two NROs (ADR 0032): `make nro` (Switch 2, as before) and `make nro1` (Switch 1 under Atmosphère: libnx, Mesa, Chromium NX's Switch 1 memory model, libnx code memory for the staged JIT), same `rootfs.ext4`. Checked: `tools/check_a57.py` (no instruction an A57 lacks in the program or LKL) and `make test-nx1like` (the bench suites under `qemu-aarch64 -cpu cortex-a57`, the Switch 1's memory, 3 cores) |

### Phase 0 acceptance

| Criterion | State | Evidence |
|---|---|---|
| `make doctor` exits 0 on this Mac | **done** | exit 0, "all requirements met, 1 warning(s)" (disk); output in adobro020/Toontown-Rewritten-NX#1 |
| fresh `git clone --recurse-submodules` + `make hello` → `build/hello.nro` with `NRO0` at 0x10 | **done locally** | clone of this repository (submodules fetched from GitHub) into `build/fresh-clone`, devkit image rebuilt with `--no-cache`; `00000010: 4e52 4f30 0000 0000 0030 0400 0000 0000  NRO0.....0......`; NRO SHA-256 `bac21a921412427f6f331e4551315094399fa28efe6ca873ef1638fdabb8b2ad`, identical to the first build |
| Same build passes in GitHub Actions | **done** | PR #1 run https://github.com/adobro020/Toontown-Rewritten-NX/actions/runs/45339233652 (both jobs pass; `hello-nro` artifact uploaded); `main` after merge: https://github.com/adobro020/Toontown-Rewritten-NX/actions/runs/45340795984 (success) |
| Dummy `TTREngine` commit rejected by hook and CI | **done** | hook, on a local throwaway branch (deleted): `FAIL game-file: TTREngine`. CI: draft adobro020/Toontown-Rewritten-NX#2 (committed with `--no-verify`), job https://github.com/adobro020/Toontown-Rewritten-NX/actions/runs/45341621350/job/138266366932 failed at "Guard rails (tree at HEAD)": `guardrails: FAIL game-file: TTREngine (index) matches a TTR game file pattern`. PR closed unmerged, branch deleted |
| `TTR_PLAYCOOKIE=<value>` line rejected by hook and CI | **done** | hook: `FAIL play-cookie: demo-cookie.env:1`. CI: draft adobro020/Toontown-Rewritten-NX#3 (`--no-verify`), job https://github.com/adobro020/Toontown-Rewritten-NX/actions/runs/45341619156/job/138266359494 failed at "Guard rails (tree at HEAD)": `guardrails: FAIL play-cookie: demo-cookie.env:1 (index) assigns a value to TTR_PLAYCOOKIE` (value not printed). PR closed unmerged, branch deleted. The dummy value stays visible in the closed PR's history; it was never a real cookie |
| `docs/upstream-notes.md` lists hash + licence for every upstream; matches `git submodule status` | **done** | `af80b26…` launcher (4.0), `2f130fa…` box64 (v0.4.4), `8652bc7…` chromium-nx (v0.2.0) in both |
| `docs/dev-setup-macos.md` names every installed tool and version | **done** | |
| Repository is private (`gh repo view --json visibility`) | superseded | the human decided on 2026-11-24 to make it public (G8). https://github.com/adobro020/Toontown-Rewritten-NX → `{"defaultBranchRef":{"name":"main"},"visibility":"PUBLIC"}`; labels and 13 milestones created |

Branch protection on `main` (2026-11-24, at the human's request; the third
job added 2026-11-29): all three CI jobs required ("guardrails, lint, unit
tests, doctor", "build hello.nro (devkit container)", "build probe.nro
(devkit container)"), branch must be up to date, force-pushes and deletion blocked,
admins can override (`enforce_admins` off). Read back with
`gh api repos/adobro020/Toontown-Rewritten-NX/branches/main/protection`. If a CI job is
renamed or a required job added, update `tools/github/setup-project.sh
protect` and re-run it in the same PR.

No hardware is needed for Phase 0. Optional smoke test: copy
`build/hello.nro` to `sdmc:/switch/` and start it from hbmenu (not done).

### Phase 1 acceptance

| Criterion | State | Evidence |
|---|---|---|
| Redaction filter unit tests pass on macOS (`make test`), including values split across two writes | **done** | `make test`: `63 passed` (tests/unit + tests/launcher). `tests/unit/test_log_c.py` builds `tests/unit/c/test_log.c` + `host/platform/log.c` with `-Wall -Wextra -Werror` and ASan/UBSan: `test_log: 124540 checks, 0 failures` on macOS clang and on Debian 12 gcc 12.2 (bench container). Every case is fed whole, in two writes split at every byte, byte by byte and in random pieces; lines longer than the 1 KB line buffer with the secret across the piece edge; `log_flush` mid-line passes nothing on |
| `make deploy IP=…` then `make logs IP=…` under 60 s for a 5 MB NRO (human-timed) | **done** (timed with `time` on the Mac, at the owner's request) | `make deploy`: 17,932,682 bytes in 2.3 s; `make logs`: 0.6 s (OunceShell FTP, 2026-11-29). Tools tested against a fake `lftp` (`tests/unit/test_deploy_tools.py`: only `/switch/Toontown-Rewritten-NX/` paths, `..` refused, password never in argv, `console.local` read but never executed, port defaults to 21, no remote deletes). Note: `probe.nro` is 16.8 MB (OunceVK linked in), so the timed upload is larger than the criterion's 5 MB |
| `probe-report.json` for handheld and docked; every probe has a verdict; no "not run" without reason | **handheld: done; docked: skipped by the owner's decision (2026-11-29)** | `docs/hardware/probe-20261129-handheld.json`: 39 of 42 probes with a verdict (sessions 1, 2, 4; raw logs in `docs/hardware/runs/`); `tools/probe_report.py check --modes handheld` lists only the 3 destructive probes as missing. Every `not_run` has a reason (Joy-Con mouse: device found, no movement in the samples though the owner slid it; USB keyboard and mouse: none attached). Docked not run: what G3 asks (memory, JIT, GL availability, sockets, keyboard applet) comes from the loader, kaiHEN and the driver, not the mode. What docked could still change (TV output size, GL on it, audio over HDMI, the keyboard and pad off the console) is left to Phase 8/11 |
| Each destructive probe's outcome recorded; for each that killed the process the last log line names the stage | **skipped by the owner's decision (2026-11-29)** | C1 and C4 rest on Chromium NX's evidence; for C2 the loader hints no code-mapping syscall. The mechanism is in place: marker + `STAGE … begin` synced before the step; `marker_conclude()` records `last_log_line` and `last_line_names_stage` at the next start |
| Generated code through the JIT API returned 42 on the main thread and a second thread | **done** | sessions 1 and 2: `returned_first`/`returned_last` 42 in 1, 16, 64, 256 MB regions; `jit.second_thread`: main 42, second thread 42, after republish 43; `jit.region_*mb`, `jit.second_thread` (second thread waits, invalidates its own range, then calls; then a range republish to 43) |
| `probe-summary.md` marks C1–C6 confirmed / refuted / changed with the measured value | **done** | `docs/hardware/probe-summary.md`: C1, C4 not measured here (destructive skipped); C2 changed (≈270 live small regions, not 512); C3 consistent; C5 confirmed (8,512 MiB); C6 confirmed (refusal at ≈10,460 blocks) |
| G3 written verdict; if "pass with limits", limits copied below as budgets | **done: passed with limits** | "Budgets from Phase 1" below |

Built and checked here (2026-11-29):

- `make probe`: `build/probe.nro` (16,783,557 bytes) and
  `build/probe-memory.nro` (1,149,125 bytes), `NRO0` at 0x10; two builds in
  a row give the same SHA-256 (the commit is compiled in, no build date).
  The JIT provider is linked (`nm`: `__nx_jit_map_code`,
  `__nx_jit_publish_alias`, `kaihenJitPublishRanges`), and so are EGL and
  Vulkan.
- CI: new job "build probe.nro (devkit container)". `tools/github/setup-project.sh
  protect` lists it as a required check; re-run at the human's request on
  2026-11-29, after PR #7 merged (open question 11).
- `make lint` passes (shellcheck `-x`, Python compile).
- Design: ADR 0007 (two builds; JSON lines; 64 KB record pieces instead of
  1 MB, because 12,000 × 1 MB is more memory than the console has).

Not run on the Mac and cannot be: anything of the probe itself. The probe
has no bench tier (it is Horizon-only code); every number comes from the
console.

### Phase 2 acceptance

| Criterion | State | Evidence |
|---|---|---|
| `make test` runs the launcher contract suite on macOS; all step-2 scenarios pass | **done** | `45 passed, 7 subtests passed in 19.32s` (tests/unit + tests/launcher, Python 3.12.x on macOS). Scenarios: success with fresh install and launch; failure with and without banner; partial → partial → success; partial rejected; queue 3 → 2 → 1 → success; queue failure; login HTTP errors with retries; network failure (HTTP 500 and refused); stored accounts with keyring off and master password (Argon2id + Fernet round trip, wrong password ×3, account selection); keyring path; disable encryption; incremental bsdiff update; up-to-date; unknown local version; Linux file selection; compressed / decompressed / post-patch hash mismatch; mirror failover; all mirrors down; mirror list down; manifest retry; non-JSON manifest; declined install dir; `Popen` and `run` launch arguments and environment |
| `git status` in `third_party/Simple-TTR-Launcher` clean after the run | **done** | `make test` ends with `test: third_party/Simple-TTR-Launcher clean after the run`; `git -C third_party/Simple-TTR-Launcher status --porcelain` prints nothing |
| `launcher-contract.md` lists every `input`, `pwinput`, print-prompt, `confirm`, `clear`, `webbrowser`, `tqdm`, `subprocess` call site with file and line | **done** | `docs/recon/launcher-contract.md` §2–3, at `af80b26` |
| Recon answers ELF type, load addresses, needed libraries, imported symbol counts per library, with output quoted | **done** | `docs/recon/engine-91bff107.md` §2–3; names in `engine-91bff107-imports.txt` |
| G1 verdict with `readelf -h` / `readelf -l` lines | **done: passed** | engine doc §2 |
| Syscall, signal, GL and audio facts from a run that reached the engine's own window | **done offline; in-game items pending human** | engine doc §4–5 (runs reached the title screen) |
| G2 verdict or "pending human run" with the run sheet ready | **done: passed** | offline to the title screen; human runs reached `AvatarChooser.enter` (toon selection) in both modes and exited normally; engine doc §4, "Logged-in runs" |
| CI game-file check passes: nothing from `ref/` tracked | **done locally** | `python3 tools/guardrails/check.py --all` → `guardrails: ok`; `git check-ignore -v ref/game/TTREngine` → `.gitignore:16:ref/`. CI run: on the PR |

Pending human (Phase 2): the logged-in runs in `docs/recon/human-run.md`
(dynarec with syscall counts, then interpreter only) to the toon selection
screen.

Deviations from the phase prompt, with reasons:

- The recon document is `docs/recon/engine-91bff107.md`, not
  `ttrengine-<version>.md`: the guard rails reject file names starting with
  `ttrengine` (ADR 0005).
- `make test` now uses pytest in a `.venv` (ADR 0004).
- Syscalls were collected with strace answering `PTRACE_TRACEME` with 0
  (strace fault injection, offline). Without it the engine exits under any
  tracer; attaching later is impossible (engine doc §5).
- GL version string/extension list in use could not be logged (engine doc §5,
  GL); replaced by the 174 entry points the engine resolves and runs with GL
  capped at 1.5 and 2.1.

### Phase 3 acceptance

Branch `phase-03/gx-runtime` (local commits, not pushed). LKL `d0f76a7`
(Linux 6.12) with the recorded config; Chromium NX `8652bc7` plus 10
patches (`runtime/patches/`, ADR 0008). The bench runs natively in the
arm64 container (no qemu-user).

| Criterion | State | Evidence |
|---|---|---|
| `make bench` passes upstream's five tests plus ours | **done** | `plain: 14 passed, 0 failed`: hello, threads, timers, dl, net (upstream); netconnect, x86data, bridge, stdio, mounts, ptrace, execve, jitcount, and the console's list in one process (`tests done: 11 passed, 0 failed, of 11`). Logs `build/bench/logs/plain/` |
| `make test-nx2like` passes the same list; a violating program for each of C1–C4, C6 aborts naming it | **done** | `nx2like: 19 passed, 0 failed`. `v_c1`: `nx2like: C1 violated (a fault ends the process without a word)`, exit 101; `v_c2`: `C2: mmap of memory writable and executable`, 102; `v_c3`: `C3: a second view at once of a shared file, without shared memory`, 103; `v_c4`: `C4: mrs x0, cntvct_el0 … in code made executable`, 104; `v_c6`: `C6: 8001 kernel memory blocks, more than 8000`, 106 |
| x86-64 data test: identical checksums before and after mapping | **done** | `placed`, `fixed` (in a reservation) and `mprotect` mappings: `file 298f410743e60f97, mapped 298f410743e60f97: identical`; in nx2-like the placed one is outside the image window; no veneer pool opened (gmem patch 0002) |
| `execve`: A (3 threads, 256 MB) execs B, which sees the variable and 1 thread; 100 rounds; committed memory within 1 MB | **done** | `B round 100: NX2_TEST_COOKIE present, 1 thread`; `after 100 rounds: 10444 KB committed, 10444 KB in round 1, difference 0 KB` (plain and nx2-like); A's threads wait in a futex, `nanosleep` and `read`; no environment value in the log |
| Network on the bench: DNS and an HTTPS-port TCP connect through LKL and the NAT | **done** | `netconnect`: `dns: example.com is …`, `tcp: connected to …:443` (nothing sent); upstream `net` (UDP DNS + HTTP) passes too |
| CI runs bench and nx2-like on an arm64 runner; link the run | **done** | job `gx bench, nx2-like and Toontown-Rewritten-NX.nro (arm64)` (`ubuntu-24.04-arm`) green at `734044c`: https://github.com/adobro020/Toontown-Rewritten-NX/actions/runs/46316006081 (bench, nx2-like, `make nro`). Two fixes it needed: `build/` made by the user before the root LKL container; the host pipe's last line passed on before exit (a race seen only on the runner) |
| Hardware: console log shows the tests passing, peak blocks and code mappings under budget | **done** (handheld, 2026-11-29, build `734044c7f4d5`) | `tests done: 11 passed, 0 failed, of 11` in one process; hello, threads, timers, netconnect (DNS + TCP 443), dl, x86data (`identical` ×3), execve (`difference 0 KB` after 100 rounds) all pass; kernel blocks at most 1,216 of 8,000, code mappings at most 8 outside `jitcount`. Log `docs/hardware/runs/20261129-phase03-handheld/runtime.log`; verdict and findings `docs/hardware/phase-03-20261129-handheld.md` |

Built and checked here (2026-11-29): `make lint` (shellcheck covers the new
scripts); `make series-check` (10 patches apply); the patch series, hosts
and `runtime/ext` compile with `-Werror` for our files on gcc 12 (bench)
and devkitA64 gcc 15 (console). Not run anywhere: the console host
(`runtime/host/nx.c`) itself — it exists only as the console build until
the hardware run.

Measured on the bench (STATUS questions 6 and 15):

- `ptrace(PTRACE_TRACEME)` from an aarch64 guest: **0** (plain and nx2-like,
  and on the console).
- Code mappings: **two per mapped library** (code + veneer pool):
  `jitcount 1000` → 2,007; hello alone 6–7. On the console RO refused the
  513th (252 libraries mapped): gx's limit is RO's 512 per session, not
  Phase 1's ~270 (question 15).

Deliverables: `runtime/` (README in ADR 0008), `runtime/lkl/`,
`runtime/host/{bench,nx,hostfs_posix}.c`, `runtime/ext/`, `host/bridge/`,
`guest/shims/libnx2host.so`, `tests/bench/`, `docker/lkl-nx/`,
`docs/runtime-notes.md` (with the syscall gap table, §7), ADRs 0008–0010,
`docs/hardware/phase-03-checklist.md`, `THIRD_PARTY.md` and
`docs/upstream-notes.md` updated.

Deviations from the phase prompt, with reasons:

- Host heap H = 2 GiB, guest data ~6,976 MiB (ADR 0010).
- The bench's block counter models runs of equal state (gaps counted) and
  caps at 8,000; the code-mapping cap was 270 (Phase 1's small-region
  number) and is 512 since the console's `jitcount` measured it.
- No docked run: the owner's decision of 2026-11-29 (question 18).
- `rootfs.ext4` for Phase 3 is the test root (busybox-free), built by
  `runtime/build-bench.sh`, not `make rootfs` (Phase 4).

### Phase 4 acceptance

Branch `phase-04/python-guest` (local commits on `origin/main` `ceb5922`;
not pushed). The guest's root: ADR 0011,
`rootfs/README.md`. Numbers: `docs/perf/python.md`.

| Criterion | State | Evidence |
|---|---|---|
| Two consecutive `make rootfs` runs give the same SHA-256; size reported, under 300 MB | **done** | at `82365f6`: `make rootfs`, then the rebuilds inside `make bench` and `make test-nx2like`: `sha256: 6ec4f24faea614ad78078333c90232b110f79be9877f5c1a1c498d92fbb33ee0` all three times; `image: 157286400 bytes (150 MiB), files 100 MiB`. Across machines: compare with the hash CI prints (step "Root file system") |
| Every wheel in the image is in the lock with a hash; nothing installed from source without a note | **done** | `rootfs/requirements.lock` (18 wheels, SHA-256 each), installed with `--require-hashes --only-binary=:all: --no-deps`; `rootfs/check_installed.py` in the image: `18 installed, 18 locked, 0 differences`. The one source build: pwinput (no wheel on PyPI), built from its hash-pinned sdist with a hash-pinned setuptools to the same bytes every time (`rootfs/wheels.sh`, ADR 0011 §3, `THIRD_PARTY.md`). Debian: `rootfs/debian-packages.lock` (9 packages, `.deb` SHA-256) |
| `make bench` and `make test-nx2like` run all guest Python tests: all PASS | **done** | at `82365f6`: `plain: 15 passed, 0 failed`, `python plain: 10 passed, 0 failed`; `nx2like: 20 passed, 0 failed`, `python nx2like: 10 passed, 0 failed` (nine tests each in their own process, then the console's list of nine in one process: `tests done: 9 passed, 0 failed, of 9`). `py-live` reports SKIP unless `TTR_LIVE=1`; run once with it (nx2-like, the commit before the DNS fix): HTTP 200 |
| The HTTPS test validates the certificate (wrong clock, untrusted CA fail as they should) | **done** | `t_ssl.py`: the fake's CA trusted: handshake and requests GET work; the system's store and certifi's (requests' default): `certificate verify failed: unable to get local issuer`; a certificate from the same CA not valid for two more hours (what a client with a wrong clock sees): `not yet valid`; a wrong name: `hostname mismatch`; the guest's clock within 120 s of the server's `Date` |
| Argon2id within the kernel library's and guest's budgets, peak recorded | **done** | launcher's parameters (t=3, m=64 MiB, p=4), known answer matches: 0.107 s nx2-like; guest memory +67 MB during it (of ~6,976); kernel MemFree 237 MB before and after |
| Keyring backend tests pass; the file holds none of the test passwords, plain or base64 | **done** | `make test`: `72 passed` (8 in `tests/unit/test_nx2_keyring.py`); on gx `t_keyring.py` PASS (both modes). Both assert no password (and no user name) in the file, plain or in standard or URL-safe base64, padded or not |
| Shared objects for the launcher's imports: count reported, below budget with ≥ 50% headroom | **done** | 14 libraries (15 with our bridge); code mappings 18, at most 19 of 512 (96% left); `docs/perf/python.md` |
| Hardware: all guest tests PASS on the console; start to "imports done" under 8 s; G4 marked | **done** (handheld, 2026-11-29, third attempt) | `tests done: 9 passed, 0 failed, of 9` (build `da00f68669b5`, log `docs/hardware/runs/20261129-phase04-handheld/runtime-run3.log`); **1.905 s** from `TEST py-imports begin` to "imports done"; G4 marked passed above. First attempt 8 of 9 (the fake API on macOS reset connections past a backlog of 5: fixed, `tests/unit/test_fake_api_concurrency.py`); second stopped at start (regions 392 GB apart, past the 256 GB arena: now 512 GB, nx2-like takes the widest layout). `docs/hardware/phase-04-20261129-handheld.md` |

Found and fixed on the way (bench tests first; `docs/runtime-notes.md` §8):

- hostfs: a folder made by `mkdir` was "not found" until the next start
  (`runtime/lkl/hostfs-names.patch`; `mounts` test).
- hostfs_nx: folders could not be opened on the console, the cause of
  issue #16 (patch 0012; the console run lists `/mnt/cache`: 5 entries).
- `gmem_reset()` read shared files from memory it had freed: the program
  after one that used tqdm never started (bench), or would have ended
  silently at the game's `execve` (console) (patch 0011; `semexit` test).
- DNS of both address families waited 5 s (NAT drops the second answer):
  `options single-request` in the image.
- On the console: the fake API reset connections past a backlog of 5
  (macOS), and a launch put the stack and alias regions 392 GB apart,
  past gx's 256 GB arena (now 512 GB, nx2-like takes that widest layout).

Built and checked here (2026-11-30): `make lint`, `make test` (72 passed,
launcher submodule clean), `make guardrails` (ok, no leaks), `make
series-check` (12 patches), `make nro` (`build/nx/Toontown-Rewritten-NX.nro` with the new
root). Not run anywhere: the console host with this root.

Deviations from the phase prompt, with reasons:

- `/etc/resolv.conf` is not rewritten from the console's DNS settings: it
  names the NAT's resolver, which forwards to them (ADR 0011 §7).
- The image has no shell, no coreutils and no package manager (nothing in
  the guest runs them; C7 forbids the processes anyway).
- The live TTR test is opt-in (`TTR_LIVE=1`): CI runs `make bench` on every
  push, and rule 5 allows one request per test run, chosen by a person.

### Phase 5 acceptance

Branch `phase-05/launcher-adapter` (local commits on `origin/main` `71f3e55`;
not pushed). Evidence from commit `b37e3cb` (code) unless noted; the root
image `89b84e10…fdb80` (`make rootfs`, the same in the bench runs and in `make
nro`).

| Criterion | State | Evidence |
|---|---|---|
| CI check: the launcher submodule tree hash equals the pinned one | **done locally; CI pending the push** | `third_party/launcher.tree` = `7bd127e…` (`af80b26^{tree}`); the guard rails compare it with the checked-out launcher's `HEAD^{tree}` (`guardrails: ok`; `tests/unit/test_guardrails.py`: missing and wrong pinned tree refused). CI also runs `tools/check_sttrl_contract.py --pin` (the files equal the pin, blob by blob) as its own step |
| Phase 2 scenarios through the adapter and driver, three environments | **done** | macOS (`make test`): `34 passed` in `tests/adapter` (140 in all). `make bench`: `== adapter plain: 34 passed in 34.96s`. `make test-nx2like`: `== adapter nx2like: 34 passed in 35.61s`. Scenarios: success with a fresh install and the handoff; wrong-password banner (verbatim); token accepted on the second try (two token prompts, banners in each prompt's context, the last responseToken echoed); token rejected; queue 3 → 2 → 1; network down then recovered (three refused connections, upstream's retries, the next `play` succeeds); bsdiff update (patches fetched, not full files); hash mismatch; disk full (a real ENOSPC: a 2 MB HFS+ image on the Mac, a 2 MB tmpfs on the bench); mirror list down; engine missing; handoff cancelled by the host; cancel at every prompt of every flow (14 cases) |
| Account management: add, change password, remove, wrong master password ×3 | **done** | same three runs: `test_add_account_then_play_stored`, `test_change_password` (out-of-range choice asked again; the login sends the new password), `test_remove_account`, `test_wrong_master_password_three_times` (settings unchanged, no request); plus the policy tests (ADR 0012) |
| Leak scan of every log and file under data/, cache/, logs/ after the suite, automated | **done** | after each test, every file under its data/, cache/, logs/ and install folder, and every log (adapter or gx log, the driver's transcript), searched for every secret it used, plain and in base64: `leak scan (local|gx-plain|gx-nx2like): 34 tests' … searched …: 0 found`. The control `tests/unit/test_drive_scan.py` finds a planted one in each folder and form. The bench also fails on any `[REDACTED]` in a host log: `PASS  no [REDACTED] in any host log` (issue #23) |
| Handoff: stub engine by execve, both variables, working directory, interpreter's threads and memory gone | **done** | every success scenario (three environments): `"gameserver_set":true,"playvar_set":true`, cwd = argv1's directory = the install directory. Under gx (counters, nx2-like, the console's list): interpreter `threads 2, committed 86,712,320` → stub engine `1 guest thread(s), 14276 KB committed`; the suite asserts 1 thread and less than a quarter of the memory |
| A release build ignores the redirect flag (test) | **done** | `tests/unit/test_adapter_release.py`: the release copy (`tools/stage_adapter.py --build release`, no `nx2_testhooks.py`) logs `release build, test redirect IGNORED` first and connects to `www.toontownrewritten.com:443` (refused by the test's socket guard), never the redirect; the debug control goes to the redirect |
| Drift check passes at the pin, fails on a renamed function | **done** | `contract: ok (16 functions, 10 module names, 9 calls, 14 prompts, 7 texts, files equal the pin)`; `tests/unit/test_sttrl_contract.py`: `helper.confirm` renamed in a copy → `contract: FAIL helper.confirm: not defined`, exit 1; five other drifts named too |
| Hardware: scripted fake-server flow, login to stub-engine handoff, over Wi-Fi, 200 MB fixture with its hash verified | **done** (handheld, 2026-11-30, build `b37e3cb`) | `tests done: 1 passed, 0 failed, of 1`; `drive adapter-flow: script done (12 of 12 steps)`; the 200 MiB file (210,644,610 bytes) downloaded at 10.5 MiB/s over Wi-Fi and decompressed at 4.5 MiB/s, the handoff only after the patcher's SHA-1 checks; stub engine `TTR_GAMESERVER present, TTR_PLAYCOOKIE present`, the install directory, 1 thread and 14 MB (the interpreter had 2 and 103 MB); 68.6 s in all; no `[REDACTED]`, no fixture secret in the log. Fake API: `7 requests served; big file asked 1 time(s); login done: True; unexpected: none`. `docs/hardware/phase-05-20261130-handheld.md`, log `docs/hardware/runs/20261130-phase05-handheld/runtime.log` |

Deliverables: `guest/adapter/` (`nx2_launcher.py`, `nx2_shims.py`,
`nx2_protocol.py`, `nx2_secrets.py`, `nx2_contract.py`, `nx2_build.py`,
`nx2_testhooks.py`), `docs/protocol.md`, `tools/drive.py`,
`tools/check_sttrl_contract.py`, `tools/stage_adapter.py`,
`tests/stub-engine/`, `tests/adapter/`, ADR 0012, the hardware checklist.
Runtime: `gx-bench -P`, `runtime/ext/protodrive.c` (the console's scripted
driver), per-program scripts and variables in test lists, `hostpipes_drain`,
16 KB protocol lines, `sys.secret` (`docs/runtime-notes.md` §9).

Issues: **#21** done (`runtime/ext/cachetmp.c`: the host empties `cache/tmp`
before the first program; the bench leaves a file and a folder and checks
they are gone; the console log will show `/mnt/cache/tmp emptied`). **#23**
done (the guest test reworded; two of the adapter's own lines and the prompt
labels reworded the same way; the bench fails on any `[REDACTED]` in a host
log). Noted, not taken: #19 (NAT DNS, upstream), #20 (bench model of
Horizon's fs calls; the console run of `cachetmp.c` is its only check until
then).

Deviations from the phase prompt, with reasons:

- `thread_map` does not exist in launcher 4.0 (contract §2): the patcher's
  `ThreadPoolExecutor` is capped instead, through a `Patcher` subclass (4
  workers, `NX2_DOWNLOAD_WORKERS`). The console run measures whether 4 suits
  the card and the NAT.
- Two substitutions beyond the prompt's list, both in `nx2_contract.py` and
  checked: `launcher.platform`/`patcher.sys` report Linux (the game is always
  the Linux build under Box64; on the Mac upstream would pick the macOS app),
  and `launcher.requests` wraps `post` (the login answer's tokens and cookie
  registered before the launcher reads them). `Encrypt.decrypt` is wrapped
  for the same reason.
- Messages beyond the prompt's list: `ready`, `result` (a command's outcome),
  `accounts`/`settings` after every command, and `engine` (tests only).
- The console runs only the scripted flow (one program); Phase 4's Python
  tests stay on the bench (`/etc/bench.txt`). The fixture's "game" goes to
  `cache/nx2-test/game/`, not `game/`.
- The release image is not built yet (Phase 12): `rootfs/build.sh` takes
  `NX2_BUILD=release`; the test stages the release adapter on the Mac.

### Phase 6 acceptance

Branch `phase-06/native-login-ui` (from `origin/main` `c05e079`; not pushed).
Code commit `4362c11`. Console build from it (`make nro`, clean tree):
`Toontown-Rewritten-NX.nro` SHA-256 `e6c4e1b3…c902` (25 MB: OunceVK's GL stack is linked
in now; Phase 5's was 9 MB), `rootfs.ext4` `bf3a3829…4fe8`, the image both
bench runs below used. `make test`: 146 passed (tests/gui 6, tests/adapter
34). Bench (`make bench`, `make test-nx2like`): plain 15 + python 10 +
adapter 34 + UI flows 3 + drive-list PASS; nx2-like 20 + 10 + 34 + 3 +
drive-list PASS; leak scans 0; no `[REDACTED]` in any host log.
Evidence from the branch's code; "local" is this Mac (macOS 27.2.1, Apple
clang), "bench" docker/bench-arm64 (GCC 12, arm64), "x86-64" docker/ref-amd64
(GCC 12, as CI's runner).

| Criterion | State | Evidence |
|---|---|---|
| `make gui-mac` renders every screen in `docs/ui.md`; golden-image tests pass in CI; the PNGs attached to the PR | **done locally; CI pending the push; PNGs to attach** | `make gui-mac`: `scenarios: 19 passed, 0 failed, of 19`, `gui-mac: 43 screens in build/gui-mac/png` (every screen of docs/ui.md, dark; a set light; a set at 720p). `tests/gui/test_scenarios.py` compares each with `host/gui/golden/` (8/255 per channel on at most 0.1 % of pixels). The goldens are **byte-identical** across the three compilers: `43 exact of 43` on bench and x86-64. CI renders them again and uploads them (`login-ui-screens` artifact) |
| Each protocol message type has a UI test through the mock bridge asserting the screen | **done** | the guest's 14 types (`hello`, `accounts`, `settings`, `ready`, `prompt` of all four kinds, `status`, `progress`, `link`, `handoff`, `result` ok/failed/cancelled, `fatal`, `engine`, and the new `queue`, `plan`) each sent by a scenario that then asserts the screen, focus, text and every line the UI sent (`expect sent`); unknown types, non-JSON lines and another protocol version too. `test_every_message_type_has_a_scenario` keeps it so |
| Automated check: no secret prompt answer in any UI log; the keyboard in password mode for every `secret` prompt | **done** | the runner fails any run where a `secret` prompt opens the keyboard in another mode (all runs, scenarios and end-to-end). `test_no_secret_in_the_ui_log`: every text typed into a password-mode keyboard (written to a side file by the runner) is searched in the UI's log plain and in base64: none; no `[REDACTED]` (the UI never even tried); 8+ secret prompts, each logged `(password mode)`. End to end (`tests/gui/test_flow.py`, real adapter): the typed password and code are searched in the UI's log, the adapter's log and every file under data/, cache/, logs/ and the install folder: none |
| Asset audit in the PR | **done** (THIRD_PARTY.md) | one font (Atkinson Hyperlegible Regular and Bold, SIL OFL 1.1, google/fonts `3be84ec`, unmodified); **no images, no sounds**: every shape is drawn by `host/gui/tk_*.c`; vendored code stb_truetype / stb_image_write (public domain or MIT) and qrcodegen (MIT). Nothing from Nintendo, Disney or TTR |
| Hardware: login to handoff, controller only | **passed, with touch mixed in** (2026-11-30, run A) | `TEST adapter-ui PASS (exit 0, 266606 ms)`, stub engine `TTR_GAMESERVER present, TTR_PLAYCOOKIE present`; mostly pad, but five taps were used, so the controller alone is shown only by the rehearsal. `docs/hardware/phase-06-20261130-handheld.md`. Before: `docs/hardware/phase-06-checklist.md` run A. Rehearsed: headless UI + real adapter + fake API, D-pad/A/B only (`test_login_to_handoff[controller]`): PASS locally, and under gx on the bench, plain and nx2-like (`tests/gui/test_flow.py: 3 passed`, each mode) |
| Hardware: the same, touch only | **not run** (run B skipped by the owner) | run A's five taps each reached the widget meant (the touch range is 1280×720, as assumed). Before: run B. Rehearsed: taps only (`[touch]`), same three places |
| Hardware: token prompt, queue and each error dialog seen and photographed | **seen; not photographed** (the owner's decision) | `ui: screen error` twice (could not connect; incorrect password), `ui: screen token`, `ui: screen queue` 3 → 2 → 1; the drawn content is the golden images. Before: run A (fake scenario `tour`: refused network, wrong password, security code, queue 3→2→1). Rehearsed end to end: `test_tour` |
| Hardware: cancelling the software keyboard returns to the previous screen | **passed** (run A) | `ui: keyboard cancelled; prompt id=1 still open`, the same prompt answered after; again at the master password. Before: run A step A06. Mock: `09-cancel.scn`, `test_tour` (keyboard cancel, nothing sent, the same prompt open) |
| Hardware: p95 frame time under 20 ms during a 200 MB download, input responsive | **passed** (run A) | `ui: frame times on the update screen: 4080 frames, p50 16.7 ms, p95 17.2 ms, max 19.1 ms`. Before: the log's `ui: frame times on the update screen: … p95 …` line (frame-time counter, `host/gui/frametime.c`). Mac window: p50 16.7 ms, p95 17.1 ms (vsync; not the console's number) |
| Hardware: sleep and wake during login returns to a usable screen | **not run** (the owner's decision) | no `ui: resumed` in the log. Before: run A step A18 (`ui: resumed after … ms`). Mock: `16-lifecycle.scn` (a 20 s pause mid-update: same screen, the speed measured again) |
| Hardware: the log shows the GL context destroyed and memory released before the stub engine starts | **passed** (run A) | `STAGE ui-release`, `GL context destroyed`, `window surface destroyed`, `179855 KB freed`, then the answer, then the execve and the stub engine, in that order. Before: `STAGE ui-release`, `ui: GL context destroyed`, `ui: window surface destroyed`, `ui: released: … KB freed`, then the answer and the stub engine. Mock: `04-login-controller.scn` (`expect release` before `expect sent … value:true`; nothing sent before the release) |
| The human signs off the checklist | **done** (2026-11-30) | signed off by the console's owner with run B, sleep/wake and photos not run; `docs/hardware/phase-06-checklist.md` sign-off table | `docs/hardware/phase-06-checklist.md`, sign-off table |

Deliverables: `host/gui/` (toolkit, screens, console backend `nx/gui_nx.c`,
Mac mock `mock/`, 19 scenarios, 43 golden images, vendored code and font),
`docs/ui.md`, ADR 0013, `make gui-mac` / `gui-mac-run` / `gui-golden` /
`gui-console` / `deploy-gui`, `tests/gui/` (scenarios and goldens, leak and
keyboard-mode checks, the end-to-end flows), the integrated NRO
(`runtime/host/nx.c`, `runtime/build-nx.sh`), the checklist.
Adapter 0.6.0: the `queue` and `plan` messages (protocol 1, additive,
`docs/protocol.md`), with tests in `tests/adapter`; the fake API's `tour`
scenario; the scripted drivers pass the new types over.

Deviations from the phase prompt, with reasons:

- **No docked run (the owner's decision, 2026-11-30).** The checklist is
  handheld only and every hardware criterion is judged on the handheld run.
  Not checked on hardware, said plainly: dock and undock handling (the
  operation-mode hook, the framebuffer kept at 1080p and scaled by the
  system), TV output, and the UI at a docked resolution. Covered on the Mac
  mock only: 1080p ↔ 720p mid-update with the state kept (`16-lifecycle.scn`,
  F5 in the window), every screen's 720p layout for the main ones (golden
  images).
- **SDL2 not used on the console** (ADR 0013): the portlib links against
  libounce, but it is built against libnx's headers, pumps the applet loop
  itself and has no password-mode keyboard; the prompt's fallback (EGL and
  GLES through OunceVK, libounce's input) is what Phase 1 ran on this
  console. SDL2 drives the Mac window.
- **Master password change not offered.** (Moot since ADR 0026, 2026-12-03:
  no master password at all; saved passwords are in a scrambled file that
  anyone with the card could read, the owner's decision.) Upstream has no such operation,
  and its only route (remove encryption, then set a new one) writes every
  saved password to the card in clear in between, which ADR 0012 forbids.
  The settings screen says so. A follow-up (an adapter command that
  re-encrypts in memory with upstream's own Encrypt) is proposed as an issue.
- **"Game log on or off"** is recorded in `data/ui.json`; nothing reads it
  until the engine runs (Phase 9).
- **Storage use** counts the app's four folders on a thread when asked
  (the game folder may hold thousands of files).
- **Two protocol additions** (`queue`, `plan`) instead of parsing upstream's
  "You are queued in position N." and guessing the file count.
- The touch screen's coordinate range on Switch 2 was not known: the UI
  assumes 1280×720 and switches to 1920×1080 at the first coordinate beyond
  it. Run A's five taps were all within 1280×720 and hit what was meant.
- **After the console run**: the update screen's counting (finding 2 of the
  run) fixed in the UI only; goldens regenerated and still byte-identical
  across the three compilers; not on the console.
- **Run B, sleep/wake and photos skipped** (the owner's decisions, 2026-11-30).

### Phase 7 acceptance

Branch `phase-07/box64-interpreter` (from `origin/main` `af82a9a`), merged
in adobro020/Toontown-Rewritten-NX#28 as `0d8d07b` (2026-12-01, all five checks green). Box64 v0.4.4 + `box64/patches/` (2 patches), banner
`Box64 v0.4.4 5b67616`; gx series 15 patches (13-15 new). Root image
`rootfs.ext4` SHA-256 `e9eeb74b19fe2255d0923fd83616dd242bc8eb97ed4e235842a436b95a7af037`
(178 MiB), the same in two consecutive builds (`make box64-perf`, then
`make bench`) and the one both suites below ran. Bench: Apple M4,
docker/bench-arm64. Logs of the last run: `build/bench/logs/box64-nx2like/`
(the plain ones are overwritten by the nx2-like run's `bench-build`; their
summary is quoted from `make bench`'s output).

| Criterion | State | Evidence |
|---|---|---|
| `make bench` and `make test-nx2like` pass every program in `tests/guest/x86_64/`; both summaries | **done** | `make bench` (2026-12-02): `plain: 15 passed, 0 failed`; `python plain: 10 passed, 0 failed`; `== adapter plain: 34 passed`; `box64 plain: 17 passed, 0 failed` (the 15 x86-64 programs one process each, `list (tests done: 15 passed, 0 failed, of 15)` chosen as the console chooses it, the suite). `make test-nx2like`: `nx2like: 20 passed, 0 failed`; `python nx2like: 10 passed, 0 failed`; `== adapter nx2like: 34 passed`; `box64 nx2like: 18 passed, 0 failed` (the same plus the constraints check). The programs: hello (dynamic, static-pie), sysinfo, threads (TLS, 8-way mutex contention, condition variable, barrier), fp (double, SSE, SSE2, SSSE3, MXCSR, x87), alloc (100,000 malloc/calloc/realloc/free, 64 MB mmap), jmp, time (clocks and rdtsc), signals (handlers installed, never called; no hang), ptrace, dlopen (an x86-64 library, callback, wrapped libm), cxx (exceptions through 21 frames, across threads, `std::thread`, `std::async`), files (4 MB on `/mnt/game`), sockets (loopback TCP and UDP; 1 MB through the NAT to the echo server: `sockets: 1 MB echoed by 10.0.2.2:… through the NAT`), bench |
| Box64's suite: pass count in both modes; every non-pass classified, none unknown | **done** | both modes: `box64-suite: 30 passed, 4 expected non-passes (classified), of 34`. Expected: test09 fork (C7), test21 longjumpInSignals (a delivered SIGSEGV: C1/C8; nx2-like exit 101), test11 tlsData and test19 backtrace (non-PIE at 0x400000: the guest has no memory below 4 GB). Tests 05 and 08 match with line breaks taken out (the host log cuts lines at 1 KB). `docs/box64-notes.md` §9 |
| nx2-like: no memory writable and executable, no shared memory (counters zero); memory-record and JIT-mapping peaks under budget | **done** | `PASS  constraints: in 49 runs, nothing writable and executable, no code among data, no shared memory` (each log's `gx: constraints at exit: asked for memory writable and executable 0, code among data 0, shared memory 0`); peaks over every run: kernel blocks 82 of 8,000, code mappings 10 of 512, image pool 43 MB, data 199 MB |
| Our build on gx within 15% of stock Box64's interpreter on the same container | **done** | `make box64-perf` (median of 3): stock interpreter 406.7, ours on gx plain 403.5 (−0.8%), nx2-like 406.5 (−0.0%), ours on Linux 403.3; native 22,682, stock recompiler 16,221. `docs/perf/box64.md` |
| Each patch in `box64/patches/` applies cleanly to the pinned tag and states its reason | **done** | `box64/series.sh check`: `series: 2 patches apply cleanly to v0.4.4` (refuses a patch without `Why:` and `Upstream:`); in `make series-check` and CI. Both "could be offered as it is" |
| Hardware: the same list passes on the console; benchmark score recorded; G5 marked | **done** (handheld, 2026-12-01, build `aa1848d5761a`) | `tests done: 15 passed, 0 failed, of 15` in 82 s; `bench: score 88.2` (crc 7.3 s, mandel 23.7 s, sort 8.2 s, calls 11.6 s); `ptrace(PTRACE_TRACEME) = 0`; `1 MB echoed by <mac-address>:28795 through the NAT`; peaks 347 kernel blocks, 10 code mappings. G5 marked passed above. Verdict and findings: `docs/hardware/phase-07-20261201-handheld.md`; log `docs/hardware/runs/20261201-phase07-handheld/runtime.log` |

Built and checked here: `make lint` (shellcheck of the new scripts, Python
compile); unit tests (`tests/unit`: 74 passed, the list selector's C test
among them); `make test` (147 passed, launcher submodule clean);
`make guardrails` (ok). Console build: `make nro` at `589c9b4` (tree with
the docs uncommitted, so its banner says `-dirty`): `Toontown-Rewritten-NX.nro`
`7ecdbb96…52ab8` (25 MB), `rootfs.ext4` `e9eeb74b…7af037`; `nx.c`'s list
choice compiles with devkitA64. Not run anywhere: the console host's new
code (the list choice on the card, the result on the UI's stop screen):
the handheld run is its first.

Found and fixed on the way (bench first; `docs/runtime-notes.md` §11,
`docs/box64-notes.md`):

- gx pushed argv strings downward; Box64's argv shuffle ran off the stack
  (gx patch 0013).
- Box64's bridges asked RWX memory below 2 GB (Box64 patches 0001, 0002).
- LKL's `/proc/self/maps` was empty and `/proc/cpuinfo` had one processor:
  Box64 believed the address space free and the program saw one CPU (gx
  patch 0015; the bench now announces six processors to Box64's tests).
- x86-64 files went into the image pool (gx patch 0014, issue #13).
- The bench's arena sat above 2^47, where no console address is (now from
  4 GB up).

Deviations from the phase prompt, with reasons:

- **The console's "test menu" is a file**: `data/nx2-test/list.txt` naming
  `x86_64` makes the app run `/etc/console-x86_64.txt` instead of the login
  (`runlist_choose()`, unit-tested; the bench's `-L auto` takes the same
  path). The login UI is the app's screen; a menu of test lists in it would
  be test-only UI. While the list runs the UI shows its first screen, then
  the list's result on its stop screen.
- **The static test is `-static-pie`**: a non-PIE executable cannot get its
  addresses below 4 GB (§4 of the notes); TTREngine is PIE (G1).
- **Box64's suite output is compared from the host log** (gx sends fds 1
  and 2 there), with line breaks ignored for the two tests whose lines pass
  1 KB.
- **The x86-64 programs are built in docker/ref-amd64 on an x86-64
  machine**: on this Mac through Rosetta, in CI by a new x86-64 job whose
  artifact the arm64 job takes (the arm64 runner cannot run the x86-64
  container).
- **No docked run** (the owner's standing decision): the checklist is
  handheld only.

### Phase 8 acceptance

Branch `phase-08/display-audio-input` (from `origin/main` `0d8d07b`, rebased
on `8612467`). The guest's shims (`guest/shims/x11`, `gl`, `alsa`), the
host's gl, audio and input services (`host/bridge/gl.c`, `audio.c`,
`input.c`) with the bench's half (`runtime/host/bench_av.c`) and the
console's (`runtime/host/nx_av.c`), Debian's OpenAL Soft 1.19.1 in the
root, the x86-64 tests `tests/guest/x86_64/display/`, `tests/bench/display.sh`.
Decisions: ADR 0015 (GL: forward to the host's compatibility context;
gl4es lacks 51 of the engine's 260 GL entry points and stubs 4), ADR 0016
(audio: stock OpenAL Soft over our ALSA shim), ADR 0017 (input, the
controller profile, display modes; default bindings provisional).

| Criterion | State | Evidence |
|---|---|---|
| Symbol coverage report: every X11, GLX, GL and audio import exported; the "unimplemented, logged" set listed and justified | **done** | `make shim-coverage` (and the first check of `display.sh plain`): libX11 179 of 179, libOpenGL 86 of 86, libGLX 14 of 14, the 174 `glXGetProcAddress` names 174 of 174, OpenAL Soft 26 of 26, and the 96 ALSA functions OpenAL Soft and libsndio need, 96 of 96. 18 X11 imports answer as a failure, logged once (X drawing, X fonts, `XGetImage`), each justified in `docs/display-audio-input.md` |
| `make bench` and `make test-nx2like`: every graphics test's frame matches its golden image; the input echo receives every scripted event in order; the audio tests write the expected samples to the file sink | **done** | `display.sh plain`: `display plain: 10 passed, 0 failed`; `display.sh nx2like`: `display nx2like: 10 passed, 0 failed` (gl-triangle, gl-scene, gl-shader, gl-rtt: `0 of 921600 pixels off, match`; `input-echo: 23 events, ended by Escape`; `tone of 440.0 Hz for 0.999 s … as played`; `stream of 3.000 s, seconds at 300, 600, 900 Hz, longest silence inside 2 frames … as played`; the list in one process `7 passed`; constraints zero in every run; kernel blocks at most 77 of 8,000, code mappings at most 18 of 512). Whole suites (2026-12-01, the commit of this PR): `make bench`: `plain: 15 passed, 0 failed`; `python plain: 10 passed`; `adapter plain: 34 passed`; `box64 plain: 17 passed`; `display plain: 10 passed, 0 failed`. `make test-nx2like`: `nx2like: 20 passed`; `python nx2like: 10 passed`; `adapter nx2like: 34 passed`; `box64 nx2like: 18 passed`; `display nx2like: 10 passed, 0 failed`. Root image `1938dd13be58e2de916b9773bfdf2c372b56f4d89114f0d0a622488a4bea6fc0` (182 MiB), the same in every rebuild of the day |
| No hostcall on the per-draw path takes a lock (review note in the PR); the mini game loop's hostcall overhead reported per frame | **done** | `docs/display-audio-input.md` "The per-draw path": a GL call is a five-instruction stub into `gx_hostcall` and the host's function, no lock, copy or bridge call. Mini loop (bench, plain / nx2-like, the final `make bench` / `make test-nx2like`): 2,438 / 2,371 fps, 593 GL calls per frame, 0.10 µs per call as the program sees it, 0.06 ms per frame (14 %) |
| Hardware: each graphics test shows the expected picture (photo, frame capture) | **pass** (2026-12-02, second run) | all five captures match their golden images (at most 0.012 % of pixels off). The first run had missed and cut captures (fixed between the runs). `docs/hardware/phase-08-20261202-handheld.md` |
| Hardware: audio plays five minutes with zero underruns in the log | **skipped by the owner's decision** (2026-12-02) | not run on the console (both runs ended as the stream began); everything played (the tone twice, 20 s of the stream) had 0 underruns |
| Hardware: pad, touch, Joy-Con 2 mouse, USB keyboard, USB mouse each pass the echo test (or recorded as unavailable) | **pad, touch, Joy-Con 2 mouse pass; USB not available** (2026-12-02) | first run: the mouse code read the merged Nmouse pointer (no sources set): fixed; second run: the right Joy-Con moved the pointer (2,312 motions) and clicked, every click twice (its shoulder is also ZR): fixed after, not yet on the console |
| Hardware: text typed on the software keyboard arrives as key events | **pass** (2026-12-02) | `echo` arrived as four key presses with their text |
| Hardware: dock and undock while the mini loop runs keeps rendering | **not run** (the owner's standing decision: handheld only) | the code is there (`data/display.json` `"auto"`, `nx_av_poll_mode()`); the bench's input echo checks the X side of a mode change |
| The interpreter-mode frame rate of the mini loop recorded as Phase 10's baseline | **recorded** (2026-12-02, second run) | 60.0 fps, held by v-sync; work per frame before the swap 0.50 ms on average, 2.29 ms at worst (the M4: 0.20 ms); one GL call 0.44 µs (the M4: 0.11); 594 GL calls, 0.26 ms of them per frame |

Built and checked here (2026-12-01): `make lint`; `make test` (148 passed:
the new C unit tests of the input and audio services among them; launcher
clean); `make guardrails`; `make shim-coverage`; `make nro` (our files
`-Werror` with devkitA64; `Toontown-Rewritten-NX.nro` 25.6 MB, `e2026748…`, built from
the tree before its commit, so its banner says `-dirty`; `rootfs.ext4`
`1938dd13…`). Not run anywhere:
the console's half (`nx_av.c`: EGL on the window, audout, HID, Nmouse,
the software keyboard), which the checklist runs first.

Found and fixed on the way (bench first):

- The ALSA shim reported 3,071 frames of buffer with 1,023-frame periods;
  OpenAL Soft took that for an error and reset the device for ever (no
  sound, the source never stopped). Times now round to frames and the
  buffer is a whole number of periods.
- Debian's `libsndio7.0` (OpenAL Soft's dependency) binds 47 ALSA functions
  at load (`BIND_NOW`): all are in the shim, or OpenAL Soft would not load.
- Box64's X11 wrapper dereferences `_XLockMutex_fn` and `_XUnlockMutex_fn`
  at load, and loads `libxcb`, `libXau`, `libXdmcp` beside libX11: the shim
  exports the two, and empty libraries stand for the others.
- The Phase 3 bridge test asked the gl namespace's function 7 for an
  ENOSYS; that is `NX2HOST_GL_SWAP` now (asks 63).

Deviations from the phase prompt, with reasons:

- **The default controller profile is provisional**: the game's own key
  bindings are to be read from its options screen by the owner (decision
  3; ADR 0017, question 30).
- **The Panda3D rehearsal** (optional) is not done; the test programs cover
  the GL, X11 and OpenAL paths the engine takes (`docs/display-audio-input.md`).
- **No pointer is drawn yet** (ADR 0017): Phase 9's, with the engine.
- **Input latency** is measured from the event leaving the X queue to the
  end of the swap that shows it (the host's and the guest's clocks are not
  the same clock).
- **Dock and undock: not run** (handheld only).

### Phase 9 acceptance

Branch `phase-09/first-boot` (from `origin/main` `3ad56e6`). The image's
default list is the game (ADR 0022): the login UI, the launcher's own
update into `game/`, the handoff to our Box64 (interpreter) with
`TTREngine`. Decisions: ADR 0018 (the card's file modes; the engine's
`logs/` in memory: question 9 settled as recommended), ADR 0019 (the
last-session record, the report, the game log switch), ADR 0020 (free space
before a download), ADR 0021 (the pointer drawn by the host), ADR 0022 (the
console runs the game), ADR 0023 (the bench's live view).

| Criterion | State | Evidence |
|---|---|---|
| Bench, nx2-like, human-run with a real account: toon selection (screenshot), then a playground; no "unimplemented symbol" or "unknown syscall" lines | **skipped** (the owner, 2026-12-02: straight to the console run) | the run sheet is ready: `docs/hardware/phase-09-bench-run.md` (`make bench-play`: the login UI on the Mac, the runtime and the real game in `docker/bench-arm64`, the game in a browser at `127.0.0.1:8099`). Without a login, offline (placeholder cookie, unreachable game server), the real engine reaches the title screen on the bench in both modes (plain: first window 141 s after the handoff, 43 fps at the title; nx2-like: 131 s, 40 fps), with every constraint at zero and none of those lines in its log |
| Every problem found during rehearsal has a regression test that fails without its fix | **done** for the problems found so far (list below) | each fix's test is named beside it; the human's logged-in run may add more |
| The cookie test passes in CI | **done** (bench; CI runs the same `make bench` and `make test-nx2like`) | `tests/engine/test_engine.py` through `tests/bench/engine.sh`: a known fake cookie and the stub game server's token are in no file under `logs/`, `data/`, `cache/` or the install folder and in no line sent to the log server (plain and base64), with the game log off and on; `== engine plain: … 1 passed`, `== engine nx2like: … 1 passed` |
| Hardware, human-run with a real account (login and download from the UI; the window, toon selection, a playground, moving with the controller; sound; fifteen minutes; quit to HOME; logs scanned with `tools/scan-logs.sh`) | **failed at the download** (2026-12-02, three runs with the owner's account: login accepted, the download stops at 21 to 45 MB with the UI, the kernel stops answering; reproduced on 2026-12-03 with the fake API (run 4, no account): LKL's virtio-net poll thread spins at 0x2C on core 0 when the receive ring is full, and the kernel's threads that would refill it, and the UI, are on core 0 behind it; fixed by gx patch 0019 and the kernel's threads on every core; **run 5b passed** with the fake API (500 MB in 21 files to the handoff in 48 s, UI p95 18.4 ms); the real login and the engine on the console **skipped by the owner's decision (2026-12-03)**: Phase 10's engine run (its step 9) repeats them with the recompiler: `docs/hardware/phase-09-20261202-handheld.md`) | `docs/hardware/phase-09-checklist.md` (handheld; sessions A and B) |
| Peak memory and record counts under the Phase 1 budgets, margins written down | **bench: done; console: pending human** | `docs/perf/engine.md`: the real engine, nx2-like, title screen, 330 s: kernel blocks at most 199 of 8,000 (97.5 % left), code mappings 27 of 512 (95 % left), guest data 311 MB of 8,512 MiB, image pool 86 MB, the bench's whole host process 820 MB of 9,152 MiB; W+X, code among data, shared memory all 0. Toon selection and playground figures come with the human runs |
| `docs/STATUS.md` records the interpreter-mode frame rates | **bench recorded; console pending human** | title screen, bench (Apple M4, llvmpipe, interpreter only): handoff to the first frame 134 s (nx2-like) / first window 141 s (plain); **40 fps** nx2-like (1,000 frames in 25.1 s), **43 fps** plain (frames 1000 → 2000 in 23.1 s). Toon selection and playground: from the human runs |

Built and checked here (2026-12-02, the tree of this PR): `make bench`:
`plain: 15 passed, 0 failed`; `python plain: 10 passed`; `adapter plain: 35
passed`; `box64 plain: 17 passed`; `display plain: 12 passed, 0 failed`
(the live view and the cursor among them); engine plain: the repository's
folders PASS, `1 passed`. `make test-nx2like`: `nx2like: 20 passed`;
`python nx2like: 10 passed`; `adapter nx2like: 35 passed`; `box64 nx2like:
18 passed`; `display nx2like: 12 passed, 0 failed`; engine nx2like: PASS,
`1 passed`. `make test`: `162 passed`, leak scan 0 found, the launcher
clean. `make lint`, `make guardrails` (no leaks), `make series-check`
(gx `series: 17 patches apply cleanly`; Box64 `series: 3 patches apply cleanly to v0.4.4`). `make nro`:
`Toontown-Rewritten-NX.nro` `9dd50874…`, `rootfs.ext4` `da53d496…` (built from the tree
before its commit, so the banner says `-dirty`). Not run anywhere: the
console's half of this phase (`nx.c`'s session hooks, the last-session
screen on the console, the engine on Horizon), which the checklist runs.

Found and fixed on the way (bench first), each with its test:

- **The card's files had mode 0644**, so Box64 refused `TTREngine` ("is
  not an executable file"; the launcher's `chmod` cannot set bits on FAT):
  files show 0755 as Linux's vfat does (`runtime/ext/cardfs.h`, gx patch
  0016; the bench's nx2-like mode models it). Test: the engine test in
  nx2-like mode asserts the file has no execute bit on the host and Box64
  runs it.
- **The engine writes `Successful login: <token>`** to `logs/` beside
  itself and to stdout (question 9): `game/logs` is a 16 MB tmpfs inside
  LKL (`runtime/ext/enginelogs.c`), the engine's output reaches the log
  only with the game log on, and "successful login" is a redaction key.
  Tests: `test_log.c` ("engine login"), the engine test (nothing in
  `game/logs` on the card, `Successful login: [REDACTED]` in the log).
- **No `/etc/services`**: the engine's NTP lookup by service name failed
  ("Servname not supported for ai_socktype") and its clock sync gave up for
  15 minutes. Debian's `netbase` is in the image. Test: `x64-sysinfo`
  checks `getservbyname("ntp", "udp")` is 123.
- **The engine's cursor**: libXcursor's file loading and image cursors were
  missing ("cursor changing will not work"), and nothing drew a pointer.
  The shim implements them and tells the host; the GL service draws the
  pointer over each frame (ADR 0021, issue #35). Test: `cursor` in the
  display suite (the green image's pixel at the hot spot).
- **Box64's libXcursor wrapper** passed the program's `XcursorFile`
  (x86-64 `read`/`seek` callbacks) to the native library, which called
  them as aarch64 code: the `cursor` test crashed at once, and the engine
  would have when it set its pointer. Box64 patch 0003 runs them through
  the emulator. Test: `cursor` (it faulted without the patch).
- **The adapter's default exec target** was `/opt/box64/bin/box64`; the
  image has `/usr/bin/box64` (the lists set it explicitly, which hid it).
  Test: `tests/unit/test_adapter_exec_default.py`; the engine test asserts
  the handoff's `exec`.
- **A `play` entry** in a run list was judged by `PASS` lines; the game
  prints none. Its exit code alone decides now. Test: `test_runlist_choose.c`.
- **The bench's hostfs never finished listing a folder of the Mac's**:
  Colima's virtiofs ignores `seekdir()` to a saved position, and the
  kernel's hostfs seeks before every read, so the listing restarted for
  ever (bench only; the console's hostfs is `hostfs_nx.c`). `make
  bench-play` keeps its folders there, so it would have hung at start.
  `runtime/host/hostfs_posix.c` keeps each stream's position. Test:
  `tests/bench/engine.sh` lists and empties folders of the repository (on
  the Mac it timed out without the fix).
- **A bench run ended by a signal said nothing of its budgets** (the
  measurement's `timeout`, Ctrl-C in `make bench-play`): gx-bench now takes
  SIGTERM and SIGINT on a thread of its own and logs the budgets and the
  av counts "when stopped". Checked by hand (`timeout 5` on a sleeping
  program: `gx: budgets when stopped: ...`); a tool for the bench only.
- **The console's C driver** did not pass over the new `stage` message (the
  bench's console-list run failed). Test: `tests/unit/test_drive_lists.py`
  (the C and Python lists are the same).

Issues: #29 closed by this phase (Box64 wraps `libopenal.so.1`: the
engine's log says `Using native(wrapped) libopenal.so.1`, the bundled copy
never loads); #35 (the pointer) implemented, to confirm on the console;
#36 (relative mode) to close when the console run shows no need; #37 (the
Panda3D rehearsal) skipped as optional; #27 and #38 are checklist items.

Deviations from the phase prompt, with reasons:

- **The human-run items are pending**: the bench rehearsal and both
  console sessions need the owner's login.
- **Measurements without a login** are of the title screen only (no
  automated logins, rule 5); toon selection and playground frame rates come
  from the human runs.
- **The update screen's counting (#27) and one click per press (#38)** are
  console checks in the checklist.

Decided by the owner (2026-12-02): screenshots of the game's screens from
the human runs may be committed under `docs/hardware/` as evidence (the
repository's own assets stay original, rule 8).
The bench rehearsal with a real account is skipped (the owner, 2026-12-02):
the console run is the first logged-in run; the toon selection and the
playground are seen there first.
The game's log may go to the card (question 9): "Keep the game's log" is
now on by default (ADR 0019 amended), redacted; the raw file with the token
stays in memory. Tests: `test_session_c.py` (the default), GUI scenario 14
(the toggle on, then off), the engine test (off when saved off; on with no
`ui.json`).

### Phase 10 acceptance

Branch `phase-10/staged-jit` (from `origin/main`, with PRs #46 and #47
merged in). Box64's ARM64 recompiler on kaiHEN's staged JIT: Box64 writes
its code in a staging buffer and the host publishes it to an execute
mapping Box64 never writes (C2), one publish per block, a publish epoch so
other threads refetch before entering new code, no write-protection
(file-backed x86 text immutable, other x86 code CRC-checked on every
entry), no patching of published code. Design: `docs/jit-design.md`
(written before the code), ADR 0025. Box64 patches 0004-0011
(`box64/series.sh check`: 11 apply cleanly to v0.4.4). Host: the bridge's
`jit` namespace (`host/bridge/jit.c`), the bench's model of the console's
rules (`runtime/host/bench_jit.c`), the console's half over libounce's Jit
API and `kaihenJitPublishRanges` (`runtime/host/nx_jit.c`, not run on the
console yet). One Box64 binary, two profiles: the recompiler
(`/etc/box64.box64rc`, the default) and Phase 7's interpreter
(`/etc/box64-interpreter.box64rc`, through `BOX64_RCFILE`).

| Criterion | State | Evidence |
|---|---|---|
| The audit lists every site in the four categories with file, function and disposition | **done** | `docs/jit-design.md` §10 (A: addresses from the emit pointer; B: writes into emitted code; C: memory protection and the fault handler) and §9 (D: system registers), each site changed, moved or not needed with the reason |
| Bench nx2-like: no divergence in the comparison mode across the Phase 7 programs; Box64's suite passes at least the interpreter's set | **done** (final build, 2026-12-03) | `BOX64_DYNAREC_TEST=1 tests/bench/box64.sh nx2like`: `box64 nx2like: 22 passed, 0 failed`. The only divergences are the ones **stock Box64 v0.4.4 has itself** on Linux without the staged JIT, in the same number (the benchmark 768,000: XMM registers left stale; suite tests 16, 17, 22, 30, 31: MXCSR and x87 exception flags), and those of programs that race with the comparison (smc, the suite's thread test). The script checks each log against stock's count. Suite with the recompiler: 30 of 34, the same 30 as the interpreter, the other 4 classified (fork, exec, signals) |
| The bench JIT layer reports zero violations across the suite, including the ten-minute thread stress | **done** | `STRESS=600 tests/bench/box64.sh nx2like` (the build before the last no-host-only fix, gx path identical): `22 passed, 0 failed`; `jitstress for 600 s: 8 threads, 45,346,422 calls, 9,072,602 functions written, 10,192 shared rewrites, 2,216 library cycles`; `staged JIT: in 52 runs, violations 0, at most 1 region(s)`; every block entry checked against the thread's epoch in nx2-like mode |
| Benchmark with the recompiler ≥ 10× the interpreter on the bench | **done: 33.5×** (nx2-like; 34.9× plain) | `make box64-perf` (`docs/perf/box64.md`), final build: recompiler on gx nx2-like 8,256.2, interpreter profile 246.1 (medians of three); ours at 87% of stock Box64's recompiler (9,465.1); the interpreter profile within 1.2% of stock's interpreter (Phase 7's criterion still met) |
| JIT regions ≤ 16 mappings; total with native libraries reported and under the cap; staging overhead reported | **done** | every run of the suite and the stress: 1 region of 64 MB (default cap 4, hard cap 16); code mappings at most 12 of 512 with the libraries; the engine at most 28 of 512. Staging: as much again as each region (64 MB), host memory, not executable |
| The interpreter profile still passes its suite | **done** | `PROFILE=interpreter tests/bench/box64.sh nx2like`: `20 passed, 0 failed` (17 of 17, suite 30 of 34); `make test-nx2like` now runs it |
| Hardware: the Phase 7 x86-64 tests and benchmark pass with the recompiler, publish statistics in the log | **passed** (2026-12-03, handheld, build `f0abc3d21871`) | run 2: `tests done: 17 passed, 0 failed, of 17`, benchmark **3,188.8** (run 1: 3,195.5; 16 of 17, the TCP echo stalled once, issue #50); `nx2jit: after the program: … publishes 93982 (26095 KB, 3112.294 ms) … violations 0`; `docs/hardware/phase-10-20261203-handheld.md` |
| Hardware: the engine reaches a playground and runs thirty minutes; frame rates beside the interpreter baseline | **skipped by the owner's decision (2026-12-03)**: to Phase 11 | the bench instead: the real engine with the recompiler, offline, reaches its window **40 s** after the handoff (interpreter 131 s) and holds 38–40 fps at the title (llvmpipe-bound, as the interpreter's 40); `docs/perf/engine.md` |
| G6 marked in `docs/STATUS.md` | **done: passed** | gate table above |

Found and fixed on the way, each with the test that caught it:

- **Two threads failing the same block's check at once** worked on a
  block the first had freed and the allocator had reused (jitstress: a
  crash in `InvalidDynablock`): patch 0011 looks the block up again under
  the lock; the deferred-free ring is 2048 deep under NX2JIT.
- **The exit's flush of that ring read through cleared entries** (smc
  faulted at exit, address 8; an upstream bug the heavier use exposed):
  patch 0011.
- **`cntpct_el0` traps at EL0 on the bench's VM** (x64-time: SIGILL): RDTSC
  uses Box64's software counter under NX2JIT (patch 0010); the emitted
  fallback reads `cntpct_el0`, never `cntvct_el0` (C4).
- **Suite tests 16, 17, 30, 31, 32 differed** under the recompiler: upstream
  runs them with `BOX64_DYNAREC_FASTNAN/FASTROUND/X87DOUBLE/CALLRET` set;
  `tests/bench/box64.sh` now does the same.
- **The tested-block statistic was never counted** (patch 0007), and
  **Box64 run directly on Linux** (the local model, no host) faulted on its
  first block: Box64's own `mmap` hook dropped `PROT_EXEC` from the local
  execute view (patch 0005). Neither touched gx or the console.

Found, not fixed here: issue #48 (Box64 v0.4.4 crashes when threads
`dlopen` and `dlclose` x86-64 libraries at once, interpreter too; jitstress
serializes its library cycles). Not done: tuning (§13: the defaults pass
and give 33.5×; publish batching, region size, CALLRET and BIGBLOCK
are measured once the console's numbers exist) and the translation cache
(§14: evaluated, not built). gx-bench does not report the JIT's statistics
when stopped by a signal (the engine measurement); the console's heartbeat
does.

Decided by the owner (2026-12-03): the engine's console session (Phase 9's
sessions A and B with the recompiler) is skipped; Phase 11's first console
run is the first run of the real game on the console.

## Budgets from Phase 1 (G3 passed with limits; later phases must respect them)

Measured on the owner's console, handheld, firmware 23.0.1, kaiHEN
20261117.1 (`docs/hardware/probe-summary.md`). Re-probe after any kaiHEN or
firmware change.

1. **Memory.** The game process has 9,152 MiB; the loader's heap is about
   9,070 MiB. Host heap kept (H) + guest data must fit in it: with H =
   512 MiB the guest mapped 8,512 MiB. Chromium NX keeps H = 3 GiB on
   Switch 2 (GPU driver, image pool); Phase 3 chooses H and records the
   guest's share. `svcMapPhysicalMemory` maps 64 MiB in about 4.5 ms.
2. **Kernel memory blocks: about 10,400 in all**, counting the unmapped gaps
   between mappings, then `0xce01`. They come out of the process's 2 MB
   system resource (about 195 bytes each), which **hbmenu, OunceShell and
   earlier programs in the same game process share** (a high-water mark:
   about 320 KB used in a fresh process, nearly all after a JIT-heavy
   program). gx's cap (8,500 *mapped* blocks) does not count gaps: count
   all blocks, cap at 8,000, and keep guest mappings contiguous. Start
   `Toontown-Rewritten-NX.nro` first after launching the game.
3. **JIT regions: few and large.** 256 MB regions work (create 13 ms, full
   publish 94 ms, about 0.37 ms per MB); publish by range (0.024 ms for
   4 KB, 0.55 ms for 1 MB). At most about 270 small regions at scattered
   addresses could be live at once, refused by the kernel, not RO's 512.
   Budget: the dynarec uses at most 4 regions. **gx's own code mappings
   (RO `MapJitCode` in its image window) stop at RO's 512 per session**
   (Phase 3 console run: RO refused the 513th; the kernel had not refused,
   1,216 blocks). Each mapped library costs two (code + veneer pool), so a
   guest has room for about 250 libraries, less the dynarec's regions on
   the same session. *kaiHEN 20261201.1 (2026-12-05, ADR 0027):* RO keeps
   one table of 4096 for all its clients, at most **3584** for one program;
   the app learns which from HEN's protocol version (14) and assumes 512
   otherwise; the nx2-like bench keeps 512 unless `GX_KAIHEN_PROTOCOL=14`.
   On the console: **pending human** (`docs/hardware/kaihen-20261201-checklist.md`).
4. **GL.** Ask EGL for a compatibility profile explicitly
   (`EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR` = compatibility, 3.3 or later):
   that gives GL 4.6 Compatibility with fixed-function. A request with no
   profile or for 2.1 returns a core context. Phase 8's GLX shim must make
   the compatibility request whatever the engine asks for. Max texture
   16,384; 2 EGL configs (RGBA8, with or without D24S8).
5. **Threads.** 6 cores (mask `0x3f`), equal speed; 299 free threads at
   start. Graphics work on threads with stacks of at least 4 MB (Zink).
6. **Storage.** About 260 MB/s write, 440 MB/s read, but 4.7 ms to create a
   small file: an install of thousands of files costs tens of seconds; the
   rootfs is one image file.
7. **Pauses.** HOME and sleep stop the process silently (17–26 s seen, no
   message, the counter runs on). Nothing may assume time is continuous;
   network sessions must survive a pause or reconnect.

## Environment notes

- Development Mac: Apple silicon, macOS 27.2.1. arm64 containers native;
  x86-64 containers via Rosetta (Colima `--vz-rosetta`).
- Container images built here: ounce-devkit ~3.0 GB, bench-arm64 ~1.0 GB,
  ref-amd64 ~0.7 GB. Each built in about a minute after base pulls.

## Open questions (for the human)

1. **Disk space.** The Mac has ~14–17 GB free (14 GB after Phase 0's images); the plan budgets 40 GB (LKL
   build trees, rootfs images, Box64 builds, three container images).
   Phase 0 fits. Phases 3–4 likely will not. Free space or move the
   Colima VM disk to an external drive before Phase 3. `make doctor` warns
   below 40 GB and fails below 10 GB.
   *Phase 2 update:* 13 GB free at the end of Phase 2 (24 GB at its start).
   The Colima disk file now holds 17 GB (images 10.2 GB, of which 2.4 GB are
   superseded bench images; build cache 4.9 GB). `docker image prune` and
   `docker builder prune` would reclaim some of it inside the VM, but the
   sparse disk file only shrinks on the Mac after `fstrim` in the VM. Not
   done: your call. Phase 3 will fail `make doctor` below 10 GB.
2. **Repository visibility (decided).** Public, by the human's decision on
   2026-11-24. On a public repository branch protection is enforced on the
   free plan and GitHub's arm64 runners are free, which settles the earlier
   plan question. Commits use a GitHub noreply author address. Labels and
   milestones requested; branch protection on `main` not yet requested.
3. **TTR team.** The repository being public does not answer whether TTR
   accepts a public release (G8). Contacting them before Phase 12 remains
   the human's call.
4. **Launcher pin.** Pinned to release 4.0; `master` is 5 commits ahead
   (progress display and formatting). Stay on the release or move to
   `master`? Recommendation: stay on 4.0 until Phase 2's contract tests.
   *Phase 2 update:* the contract suite now exists. `master` reformats
   every module and changes the progress display and download helper
   signatures; nothing in it is needed. Recommendation: stay on 4.0; re-run
   `make test` on any bump, and bump only when a release follows.
5. **Colima configuration changed.** The project folder was added to
   Colima's mounts and Colima was restarted with Rosetta; Docker's config
   gained the Homebrew plugin path. Backups end in `.bak-ttrnx2`.
6. **`PTRACE_TRACEME` on the console (new, Phase 2).** The engine calls
   `ptrace(PTRACE_TRACEME)` once at start-up and exits if it fails; on
   normal Linux the launcher becomes its tracer. On the console the call
   goes through Box64 (x86-64 → aarch64 syscall translation; its ptrace
   handling is not yet checked) to gx, which has no ptrace case of its own
   and forwards it to LKL (`gx/gsys.c` line 693 at chromium-nx v0.2.0,
   `return lkl_syscall(nr, params);`). What LKL answers (0, `-EPERM` or
   `-ENOSYS`) is **untested**. A decision is needed only if it is not 0:
   then gx (or Box64) would have to answer with success, i.e. answer an
   anti-debugging check the TTR team put in the client. Either way the check
   belongs with the G8 conversation with the TTR team. If a decision is
   needed, the recommendation stays: "PTRACE_TRACEME succeeds, no tracer
   exists" (the honest state of a process nobody traces), mentioned when
   contacting TTR.
   *Phase 3 update:* on the bench, `ptrace(PTRACE_TRACEME)` from an aarch64
   guest through gx and LKL returns **0** (plain and nx2-like,
   `tests/bench/ptrace.c`). The x86-64 path through Box64 is still Phase 7.
   **Phase 3 follow-up (bench test):** on the PC bench, gx + LKL in plain
   and nx2-like mode, run a tiny aarch64 program that calls
   `ptrace(PTRACE_TRACEME, 0, 0, 0)` and record the return value and
   errno; then the same through Box64 with an x86-64 test program (Phase 7
   once Box64 runs on gx). The result settles whether this question needs
   a decision.
   *Phase 7 update (answered on the bench, 2026-12-02):* through Box64 an
   x86-64 program's `ptrace(PTRACE_TRACEME)` returns **0**, plain and
   nx2-like (`tests/guest/x86_64/ptrace.c`); a second call returns `EPERM`
   ("already traced"), as on Linux. **No decision is needed**: the engine's
   check passes as it does on an ordinary Linux machine, with nothing in gx
   or Box64 answering for it. The console's answer comes with the Phase 7
   run (`x64-ptrace` in the list). Mentioning the check in the G8
   conversation with the TTR team stays your call.
   *Console, 2026-12-01:* `ptrace(PTRACE_TRACEME) = 0, errno 0` (Phase 7
   run, handheld). Settled: no decision needed.
7. **Human run (done 2026-11-24).** Both modes reached the toon selection
   screen. The first attempt used `STRACE=1` and exited at the engine's
   `ptrace` check; logged-in runs now refuse strace. Still missing: your
   notes on how each run felt, and memory samples (the sampler was broken;
   fixed, not re-run).
8. **Colima stopped once on its own** during Phase 2 (between runs);
   `colima start --vz-rosetta` brought it back with no loss.
9. **The engine logs a login token (new, human runs).** On login the
   engine writes `Successful login: <token>` to its own log in the install
   directory. The client may not be changed (rule 2), and secrets must not
   reach a file (rule 4). On the console that directory is on the SD card,
   which any homebrew can read. Options: put the engine's `logs/` on a
   tmpfs inside LKL so it never reaches the card (recommended: it also
   survives a silent crash, C1, which an exit-time scrub would not); or
   scrub the file on exit; or ask TTR. Decide before Phase 9.
   *Phase 9:* implemented as recommended (the tmpfs, ADR 0018). The owner
   (2026-12-02): "log to sd card is fine". Taken as: the game's log goes to
   the card's `logs/runtime.log` through the redaction filter ("Keep the
   game's log" on in both run sheets); the engine's raw `game/logs/` file,
   with the token in clear, stays in memory (rule 4). Then (same day) the
   switch's default became on for everyone (ADR 0019 amended).
10. **Heartbeats under the interpreter.** The interpreter-only run missed
    the server's heartbeat once and reconnected; when (loading or idle) is
    unknown. Phase 7's console interpreter will be slower still; plan for
    it.
    *Phase 7 update (2026-12-01):* measured: the console runs Box64's
    interpreter about 4.6× slower than the bench's M4 (benchmark 88.2
    against about 400; native M4 22,682), and a 0.3 s sleep took 0.473 s
    there. The engine under the interpreter on the console will be very
    slow; the recompiler (Phase 10, G6) is the answer.
11. **Required CI check for `probe.nro` (decided, 2026-11-29).** At your
    request, `tools/github/setup-project.sh protect` was re-run after PR #7
    merged: "build probe.nro (devkit container)" is now required on `main`
    with the other two jobs. Read back with `gh api
    repos/adobro020/Toontown-Rewritten-NX/branches/main/protection`: all three contexts,
    `strict` true, force-pushes and deletion blocked, `enforce_admins` off.
12. **The memory-record probe may stop the console answering (new,
    Phase 1).** `probe-memory.nro` maps up to 12,000 pieces to find where
    the kernel stops serving the process (C6: about ten thousand). It checks
    an SD-card write every 250 pieces and stops before the process's kernel
    resource is spent, then gives everything back; but if the limit is not
    where expected the console may freeze and need POWER held for 12 s (the
    checklist says so). A forced power-off while a file is being written can
    leave the SD card's file system marked dirty. Your call whether to run
    that set.
    *Ran 2026-11-29 (session 4): a clean refusal (`0xce01`) at about 10,460
    blocks, no freeze; the SD card answered throughout.*
13. **Console address (Phase 1).** It is in the git-ignored
    `tools/console.local` on this Mac only; the guard rails reject that file
    in any commit.
14. **Docked probe run skipped (decided, 2026-11-29).** The owner chose not
    to run the probes docked. Recorded in the Phase 1 table; the docked
    display, audio and controller checks move to Phase 8 (display, audio,
    input) and the frame-rate work of Phase 11.
15. **JIT region count (new, Phase 1; for Phase 3).** C2's "512 JIT
    mappings" is about 270 in practice for small regions at the random
    addresses libounce's `jitCreate` picks; the kernel refuses first
    (`0xce01`). The dynarec is unaffected (few large regions). Whether gx's
    image loader, which maps code through RO directly at addresses of its
    own, meets the same limit is unmeasured. Phase 3 measures it on the
    bench and asks you for one console run before Phase 4 depends on it.
   *Phase 3 update (answered, 2026-11-29):* gx makes **two code mappings
   per mapped library** (its code, and the veneer pool committed
   read/execute). On the console (`jitcount 600`, handheld) 252 libraries
   made 512 code mappings and **RO refused the next one** (`0x416`); the
   kernel did not refuse first (1,216 blocks, no `0xce01`). gx's limit is
   RO's per-session table, 512, shared with the dynarec's JIT regions.
   Budgets item 3 and ADR 0010 updated; the nx2-like cap is 512.
   *kaiHEN 20261201.1 update (2026-12-05):* RO's table is now 3584 for us
   (ADR 0027); gx's own table was raised to 4096 so RO still refuses
   first. Re-measured on the console by the `jitlimit` list (question 32).
16. **Joy-Con 2 mouse (new, Phase 1; for Phase 8).** One device was found
    and you slid it, but every sample read x = y = 0. Phase 8 looks at how
    the samples are read (the delta form, flags).
17. **Gap issues (decided, 2026-11-29: filed).** From the syscall gap table
    (`docs/runtime-notes.md` §7): G-1 Box64's RWX memory refused on the
    console (C2), adobro020/Toontown-Rewritten-NX#10; G-2 Box64's `sh -c lscpu` (C7), #11;
    G-3 guest `mount` options read a whole page, #12; G-4 x86-64 file
    `MAP_FIXED` in a small reservation lands in the image window, #13; G-5
    `#!` scripts in `execve`, #14.
18. **Docked run of the Phase 3 build (decided, 2026-11-29).** The prompt
    asks for one run handheld and one docked; the owner chose **no docked
    run**, as in Phase 1. The hardware criterion is judged on the handheld
    run alone. What runs here (memory, RO, kernel blocks, sockets) does not
    depend on the mode.
19. **Required check for the new CI job (decided, 2026-11-29: required).**
    "gx bench, nx2-like and Toontown-Rewritten-NX.nro (arm64)" is required on `main`
    since its first green run (`tools/github/setup-project.sh protect` re-run
    at the owner's request; read back: four required checks, strict, no
    force-push or deletion, admins not enforced).
20. **Disk (Phase 3).** 42 GiB free on the Mac at the end of Phase 3; the
    `Toontown-Rewritten-NX-lkl` Docker volume holds the kernel trees (6.1 GB: two worktrees,
    shallow fetch) inside the Colima disk.
21. **Findings of the Phase 3 console run (decided, 2026-11-29: filed).**
    From `docs/hardware/phase-03-20261129-handheld.md`: (1) after RO refuses
    a code mapping, gx's error path leaves one mapping and its page behind
    (`unmap … failed (0xd401)`), adobro020/Toontown-Rewritten-NX#15; (2) hostfs on the
    console listed 0 entries in `/mnt/cache` where the bench lists 3 (needed
    by the launcher's patcher in Phase 5), #16; (3) 20 KB stays committed
    after each `gmem_reset()` on the console (constant, not a leak across
    execs), #17.
22. **Phase 4 console run (done, 2026-11-29).** Third attempt 9 of 9,
    handheld, live TTR request off (it was made once on the bench). The
    fixture (`cache/nx2-fixture.bz2`, 50 MB) and `data/nx2-test/` may be
    deleted from the card; nothing needs them later.
23. **Follow-ups found in Phase 4 (decided, 2026-11-30: filed).** (a) gx's
    NAT drops a second DNS answer on one socket (worked around with
    `single-request`; the fix is upstream's), adobro020/Toontown-Rewritten-NX#19; (b) a model
    of Horizon's fs calls so `hostfs_nx.c` runs on the bench, #20; (c) empty
    `cache/tmp` at start (Phase 5), #21; (d) licence texts of the libraries
    linked into CPython, before a release, #22; (e) the log filter redacts a
    guest test's result line, #23. Not filed: a libffi closure under C2 is
    untested (nothing of ours uses one); resets cost about 57 ms on the
    console since the 512 GB arena (they walk the hole too). Issue #16:
    fixed by patch 0012 (the console lists folders); closed by PR #18.
24. **Phase 5 console run (done, 2026-11-30).** 1 of 1, handheld. You may
    delete `cache/nx2-test/` (about 200 MB of made-up data) and
    `data/nx2-test/` from the card; nothing needs them later.
25. **Phase 5 PR (open).** adobro020/Toontown-Rewritten-NX#24, closes #21 and #23;
    merging is your call. Found on the console: bz2 of incompressible data
    at 4.5 MiB/s (the game's files compress; Phase 4's 7.1 MiB/s stands for
    them), and the download pool of 4 is untested with a full install's
    thousands of files (Phase 9).
26. **Phase 6 console run (done, 2026-11-30, handheld).** Run A passed
    (build `4362c11`); run B (touch only), sleep and wake, and the photos were
    skipped by your decision: those criteria stay "not run". You signed the
    checklist off on 2026-11-30. You may delete
    `cache/nx2-test/` (about 200 MB) and `data/nx2-test/` from the card.
    `docs/hardware/phase-06-20261130-handheld.md`.
27. **Follow-up issues found in Phase 6 (decided, 2026-11-30: filed).**
    (a) Changing the master password: an adapter command that verifies the
    old one, decrypts in memory and re-encrypts with upstream's `Encrypt`,
    writing launcher.json once (ADR 0012 forbids upstream's route through
    clear text), adobro020/Toontown-Rewritten-NX#26 (moot since ADR 0026: no master
    password). (b) The touch range is settled
    (1280×720, run A); no issue needed. (c) The update screen's counting,
    found in run A, is fixed after the run and not yet run on the console:
    a check in Phase 9's first install, adobro020/Toontown-Rewritten-NX#27.
28. **Phase 7 console run (done, 2026-12-01, handheld).** 15 of 15, score
    88.2. Delete `data/nx2-test/list.txt` and `echo.txt` from the card if
    not done yet (the app runs the x86-64 list while `list.txt` is there).
    Two findings (decided, 2026-12-01: **not filed**, your decision; kept
    in the verdict): (a) the end-of-run report appeared twice, 5 s apart,
    after the list was done (harmless here, unexplained, new with this
    build); (b) a 0.3 s sleep took 0.473 s on the console (0.347 s on the
    bench), which matters for frame pacing and heartbeats (question 10).
    `docs/hardware/phase-07-20261201-handheld.md`.
29. **Follow-ups found in Phase 7 (decided, 2026-12-02: filed).** (a) The engine's
    bundled `libopenal.so.1` needs an x86-64 `libatomic.so.1`, which Box64
    does not ship: Phase 9 adds Debian's amd64 `libatomic1` or a wrapper,
    adobro020/Toontown-Rewritten-NX#29. (b) Box64's bundled x86-64 `libstdc++`/`libgcc_s`
    are GPL binaries: a release must offer GCC 14's source or take Debian's
    amd64 packages (whose source Debian keeps) instead; Phase 12, #30.
    (c) gx ignores `mmap` hints (Linux uses a free hinted range): harmless
    for Box64 (it accepts the address given, with a warning in plain mode),
    #31 (low priority, no milestone). Issues #10
    (RWX: solved for the interpreter; the recompiler's part stays for
    Phase 10), #11 (lscpu: fails cleanly, nothing to change) and #13 (x86
    files in the image window: solved by gx patch 0014) can be closed or
    updated by this phase's PR.
30. **The game's default key bindings (new, Phase 8; your action).** The
    prompt asks for them to be read from the game's own options screen
    (Options, Controls) and turned into the default controller profile.
    Please send the list (each action and its key) when you next run the
    game on the Mac; until then the built-in profile is marked provisional
    (`docs/controls.md`, ADR 0017).
31. **Follow-ups found in Phase 8 (decided, 2026-12-02: filed).** Filed at
    your approval: the pointer, adobro020/Toontown-Rewritten-NX#35; relative mode, #36;
    the Panda3D rehearsal, #37; the one-click fix to confirm on the console,
    #38. The five-minute sound check: skipped by your decision. Originally: (a) Draw the
    pointer: no X server draws a cursor and the shim does not (Phase 9,
    with the engine on screen). (b) A relative pointer mode, if Phase 9
    shows the engine needs one (Panda3D's comes from DGA, absent here).
    (c) The optional Panda3D rehearsal (prompt work item 8). (d) Issue #29
    (the bundled x86-64 `libopenal.so.1` needs `libatomic.so.1`): with
    Box64 wrapping `libopenal.so.1` the bundled copy is never loaded (ADR
    0016); Phase 9 confirms with the engine, then the issue can be closed.
32. **kaiHEN 20261201.1 (new, 2026-12-05, Phase 11 side task; your action
    when convenient).** The app is now built against libkaihen 20261201.1
    (`docker/ounce-devkit`; libounce and OunceVK unchanged). RO in that
    release keeps up to 3,584 JIT mappings for us instead of 512; the app
    reads HEN's protocol version at start and keeps 512 on anything older,
    so a console still on 20261117.1 works as before. Nothing in Toontown-Rewritten-NX
    needs the update today (the engine uses at most 28 mappings). When you
    choose to update: `docs/hardware/kaihen-20261201-checklist.md`
    (restart the console first if another kaiHEN build ran since boot; do
    not update the firmware without checking kaiHEN's supported versions),
    then the Phase 1 probe and the `jitlimit` list. The rest of that
    release (mods, cheat-plugin memory access, code patching) is not used
    (rules 6, 7). `kaihenMapJitImage` was evaluated and not adopted (ADR
    0027). Hardware results: pending.
33. **Phase 11's soak: one hour, not two (decided, 2026-12-07).** The
    phase prompt asks for a two-hour soak; the owner chose one hour. The
    test is the same (committed memory, kernel blocks and code mappings,
    first and last 15 minutes within 3%); a slow leak that shows only in
    the second hour would be missed. Dock and undock are not tested in
    Phase 11 either (the owner's standing decision: handheld only). The
    checklist: `docs/hardware/phase-11-checklist.md`.
34. **The login screen's look and the news (decided, 2026-12-07; ADR
    0031).** The owner waived rule 8 (a look after the official launcher's;
    the art is original shapes, nothing copied, no character) and rule 5
    (one request per start to TTR's news API) for these two things. Both
    are to be decided again before anything is public (G8). The first-run
    notice is gone by the same request; its warnings are in Settings, About
    and the README. The UI's memory is now held while the game loads, until
    the game opens its window: Phase 11's memory numbers need a new console
    run.
35. **The rename and the Switch 1 build (2026-12-07; ADR 0032).** Done by
    the owner's request. Open for the owner:
    - **The SD card.** The app now lives in `sdmc:/switch/Toontown-Rewritten-NX/`.
      Rename the console's `sdmc:/switch/ttr-nx2/` to that name before the
      next run to keep the saved account, `net-address` and `ui.json`.
    - **The GitHub repository** was renamed to `adobro020/Toontown-Rewritten-NX`
      at the owner's request (2026-12-08); GitHub redirects the old name.
    - **ADR 0030's maker string changed** with the name (`Toontown-Rewritten-NX
      (unofficial)`): the engine sees a different DMI maker than in run 6.
      A logged-in run on the console would confirm code 122 stays away.
    - **The Switch 1 build has run on a Switch 1** (2026-12-08,
      `docs/hardware/switch1-20261208-handheld.md`): login, news, download,
      the handoff, the game's GL and audio, as far as the playground. Three
      runs ended there on the kernel's memory records (8,000, with 1.3 GB
      free). ADR 0033 (data stays read and write) did not help; the third
      run's log showed the records come from hundreds of small map calls.
      ADR 0034 maps data by the 256 KB granule, checked by
      `tests/unit/test_nx1_memory_c.py`. **The fourth run played**: 673 s
      in Daisy's Garden and a street, normal exit, records at most 6,807 of
      8,000, about 8.7 fps. Most records are now the heap's side of the pool;
      the margin is about 1,200.
    - **Docker:** the images were retagged `toontown-rewritten-nx/...` and the
      volumes copied (`Toontown-Rewritten-NX-lkl`, `-p9game`); the old
      `ttr-nx2/...` images and `ttr-nx2-*` volumes are still there (about
      12 GB) for the owner to delete. Colima's mount list now names the
      folder with its exact case (a lowercase entry mounted nothing).
