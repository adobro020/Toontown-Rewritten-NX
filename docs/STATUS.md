# Status

Last updated: 2026-11-29 (Phase 1, software side).

## Feasibility gates

| Gate | Question | Decided in | State | Evidence |
|---|---|---|---|---|
| G1 | TTREngine loadable at an arbitrary high address (PIE, no low-4 GB dependence)? | Phase 2 | **passed** (2026-11-24) | `readelf -h`: `Type: DYN (Position-Independent Executable file)`; `readelf -l`: first `LOAD` at `0x0000000000000000`, `FLAGS_1: PIE`, relocations only `RELATIVE`/`GLOB_DAT`/`64`/`JUMP_SLOT`, no `TEXTREL`; no `MAP_32BIT` in the start-up syscall trace; stock Box64 maps it at `0x100000000` and it runs. `docs/recon/engine-91bff107.md` §2 |
| G2 | Unmodified TTREngine runs under stock Box64 on ARM64 Linux? | Phase 2 | **passed** (2026-11-24): offline to the title screen; logged in by the human to the toon selection screen with dynarec and interpreter | offline (network off, placeholder cookie): window, GLX context, OpenAL, fonts, title screen at ~68 fps (llvmpipe) with the dynarec. Toon selection needs the human's login: `docs/recon/human-run.md`. `docs/recon/engine-91bff107.md` §3–4 |
| G3 | Console gives enough memory, JIT regions, GL, sockets, keyboard applet? | Phase 1 | open: **pending human** (probe runs) | `probe.nro` and `probe-memory.nro` build (Phase 1 below); no console numbers yet. The verdict needs the handheld and docked reports in `docs/hardware/` |
| G4 | Python 3.12 with `cryptography` and `requests` runs on gx on the console? | Phase 4 | open | — |
| G5 | Box64 interpreter runs real x86-64 programs on gx with no signals? | Phase 7 | open | — |
| G6 | Staged-JIT dynarec passes Box64's tests and gives ≥ 10× the interpreter? | Phase 10 | open | — |
| G7 | Game playable at Phase 11 frame-rate targets? | Phase 11 | open | — |
| G8 | Public release acceptable to the TTR team's rules? | before Phase 12 (human) | open (partly decided) | 2026-11-24: the human chose to make the **repository public** now. Whether a public *release* is acceptable to the TTR team is still open and still needed before Phase 12. |

## Phases

| Phase | Title | State | Notes |
|---|---|---|---|
| 0 | Workspace, toolchain and repository | **done** (2026-11-24) | merged in adobro020/ttr-nx2#1; see below |
| 1 | Hardware probes (G3) | **software done; hardware pending human** (2026-11-29) | see below; checklist `docs/hardware/phase-01-checklist.md` |
| 2 | Reference baselines (G1, G2) | **done** (human runs 2026-11-24) | see below; memory samples of the logged-in runs not taken |
| 3 | gx runtime | not started | |
| 4 | Python guest (G4) | not started | |
| 5 | Launcher adapter | not started | |
| 6 | Native login UI | not started | |
| 7 | Box64 interpreter (G5) | not started | |
| 8 | Display, audio, input | not started | |
| 9 | First boot | not started | |
| 10 | Staged-JIT dynarec (G6) | not started | |
| 11 | Playable (G7) | not started | |
| 12 | Release (G8) | not started | |

### Phase 0 acceptance

| Criterion | State | Evidence |
|---|---|---|
| `make doctor` exits 0 on this Mac | **done** | exit 0, "all requirements met, 1 warning(s)" (disk); output in adobro020/ttr-nx2#1 |
| fresh `git clone --recurse-submodules` + `make hello` → `build/hello.nro` with `NRO0` at 0x10 | **done locally** | clone of this repository (submodules fetched from GitHub) into `build/fresh-clone`, devkit image rebuilt with `--no-cache`; `00000010: 4e52 4f30 0000 0000 0030 0400 0000 0000  NRO0.....0......`; NRO SHA-256 `bac21a921412427f6f331e4551315094399fa28efe6ca873ef1638fdabb8b2ad`, identical to the first build |
| Same build passes in GitHub Actions | **done** | PR #1 run https://github.com/adobro020/ttr-nx2/actions/runs/45339233652 (both jobs pass; `hello-nro` artifact uploaded); `main` after merge: https://github.com/adobro020/ttr-nx2/actions/runs/45340795984 (success) |
| Dummy `TTREngine` commit rejected by hook and CI | **done** | hook, on a local throwaway branch (deleted): `FAIL game-file: TTREngine`. CI: draft adobro020/ttr-nx2#2 (committed with `--no-verify`), job https://github.com/adobro020/ttr-nx2/actions/runs/45341621350/job/138266366932 failed at "Guard rails (tree at HEAD)": `guardrails: FAIL game-file: TTREngine (index) matches a TTR game file pattern`. PR closed unmerged, branch deleted |
| `TTR_PLAYCOOKIE=<value>` line rejected by hook and CI | **done** | hook: `FAIL play-cookie: demo-cookie.env:1`. CI: draft adobro020/ttr-nx2#3 (`--no-verify`), job https://github.com/adobro020/ttr-nx2/actions/runs/45341619156/job/138266359494 failed at "Guard rails (tree at HEAD)": `guardrails: FAIL play-cookie: demo-cookie.env:1 (index) assigns a value to TTR_PLAYCOOKIE` (value not printed). PR closed unmerged, branch deleted. The dummy value stays visible in the closed PR's history; it was never a real cookie |
| `docs/upstream-notes.md` lists hash + licence for every upstream; matches `git submodule status` | **done** | `af80b26…` launcher (4.0), `2f130fa…` box64 (v0.4.4), `8652bc7…` chromium-nx (v0.2.0) in both |
| `docs/dev-setup-macos.md` names every installed tool and version | **done** | |
| Repository is private (`gh repo view --json visibility`) | superseded | the human decided on 2026-11-24 to make it public (G8). https://github.com/adobro020/ttr-nx2 → `{"defaultBranchRef":{"name":"main"},"visibility":"PUBLIC"}`; labels and 13 milestones created |

Branch protection on `main` (2026-11-24, at the human's request): both CI
jobs required, branch must be up to date, force-pushes and deletion blocked,
admins can override (`enforce_admins` off). Read back with
`gh api repos/adobro020/ttr-nx2/branches/main/protection`. If a CI job is
renamed or a required job added, update `tools/github/setup-project.sh
protect` and re-run it in the same PR.

No hardware is needed for Phase 0. Optional smoke test: copy
`build/hello.nro` to `sdmc:/switch/` and start it from hbmenu (not done).

### Phase 1 acceptance

| Criterion | State | Evidence |
|---|---|---|
| Redaction filter unit tests pass on macOS (`make test`), including values split across two writes | **done** | `make test`: `63 passed` (tests/unit + tests/launcher). `tests/unit/test_log_c.py` builds `tests/unit/c/test_log.c` + `host/platform/log.c` with `-Wall -Wextra -Werror` and ASan/UBSan: `test_log: 124540 checks, 0 failures` on macOS clang and on Debian 12 gcc 12.2 (bench container). Every case is fed whole, in two writes split at every byte, byte by byte and in random pieces; lines longer than the 1 KB line buffer with the secret across the piece edge; `log_flush` mid-line passes nothing on |
| `make deploy IP=…` then `make logs IP=…` under 60 s for a 5 MB NRO (human-timed) | **pending human** | tools done and tested against a fake `lftp` (`tests/unit/test_deploy_tools.py`: only `/switch/ttr-nx2/` paths, `..` refused, password never in argv, `console.local` read but never executed, port defaults to 21, no remote deletes). Note: `probe.nro` is 16.8 MB (OunceVK linked in), so the timed upload is larger than the criterion's 5 MB |
| `probe-report.json` for handheld and docked; every probe has a verdict; no "not run" without reason | **handheld: in progress; docked: skipped by the owner's decision (2026-11-29)** | 42 probe ids (`tools/probe_report.py check --modes handheld`; destructive ones once). Main build handheld: sessions 1–2 (`docs/hardware/runs/`); memory build pending. Docked not run: what G3 asks (memory, JIT, GL availability, sockets, keyboard applet) comes from the loader, kaiHEN and the driver, not the mode. What docked could still change (TV output size, GL on it, audio over HDMI, the keyboard and pad off the console) is left to Phase 8/11 |
| Each destructive probe's outcome recorded; for each that killed the process the last log line names the stage | **pending human** | marker + `STAGE … begin` synced before the step; `marker_conclude()` records `last_log_line` and `last_line_names_stage` at the next start |
| Generated code through the JIT API returned 42 on the main thread and a second thread | **pending human** | `jit.region_*mb`, `jit.second_thread` (second thread waits, invalidates its own range, then calls; then a range republish to 43) |
| `probe-summary.md` marks C1–C6 confirmed / refuted / changed with the measured value | **pending human** | written when the logs come back |
| G3 written verdict; if "pass with limits", limits copied below as budgets | **pending human** | |

Built and checked here (2026-11-29):

- `make probe`: `build/probe.nro` (16,783,557 bytes) and
  `build/probe-memory.nro` (1,149,125 bytes), `NRO0` at 0x10; two builds in
  a row give the same SHA-256 (the commit is compiled in, no build date).
  The JIT provider is linked (`nm`: `__nx_jit_map_code`,
  `__nx_jit_publish_alias`, `kaihenJitPublishRanges`), and so are EGL and
  Vulkan.
- CI: new job "build probe.nro (devkit container)". `tools/github/setup-project.sh
  protect` now lists it as a required check; **not re-run** (it changes the
  repository's settings: the human's call, open question 11).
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
   **Phase 3 follow-up (bench test):** on the PC bench, gx + LKL in plain
   and nx2-like mode, run a tiny aarch64 program that calls
   `ptrace(PTRACE_TRACEME, 0, 0, 0)` and record the return value and
   errno; then the same through Box64 with an x86-64 test program (Phase 7
   once Box64 runs on gx). The result settles whether this question needs
   a decision.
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
10. **Heartbeats under the interpreter.** The interpreter-only run missed
    the server's heartbeat once and reconnected; when (loading or idle) is
    unknown. Phase 7's console interpreter will be slower still; plan for
    it.
11. **Required CI check for `probe.nro` (new, Phase 1).** CI has a new job,
    "build probe.nro (devkit container)". `tools/github/setup-project.sh
    protect` lists it, but changing branch protection is yours: run
    `tools/github/setup-project.sh protect` after the PR's first green run
    if you want it required.
12. **The memory-record probe may stop the console answering (new,
    Phase 1).** `probe-memory.nro` maps up to 12,000 pieces to find where
    the kernel stops serving the process (C6: about ten thousand). It checks
    an SD-card write every 250 pieces and stops before the process's kernel
    resource is spent, then gives everything back; but if the limit is not
    where expected the console may freeze and need POWER held for 12 s (the
    checklist says so). A forced power-off while a file is being written can
    leave the SD card's file system marked dirty. Your call whether to run
    that set.
13. **Console address (Phase 1).** It is in the git-ignored
    `tools/console.local` on this Mac only; the guard rails reject that file
    in any commit.
14. **Docked probe run skipped (decided, 2026-11-29).** The owner chose not
    to run the probes docked. Recorded in the Phase 1 table; the docked
    display, audio and controller checks move to Phase 8 (display, audio,
    input) and the frame-rate work of Phase 11.
