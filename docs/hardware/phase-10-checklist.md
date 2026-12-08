# Phase 10 hardware checklist — the recompiler on the staged JIT (gate G6)

For the console's owner. **Handheld only** (your standing decision: no
docked runs). Two sessions, which may be on the same day:

1. **The x86-64 tests and the benchmark with the recompiler** (about 20
   minutes): Phase 7's list, two new tests, and the CPU benchmark, now
   translated to ARM64 code instead of interpreted.
2. **The game with the recompiler** (about 1½ hours): Phase 9's sessions
   A and B, which you skipped on 2026-12-03, with the recompiler on. Log in,
   download or update, the toon selection, a playground for **thirty
   minutes**, quit; then the life-cycle steps.

**Session 2 is skipped by your decision of 2026-12-03.** Only session 1
runs in Phase 10. G6 is marked from it as far as it goes (the benchmark on
the console); the engine on the console, a playground, its frame rate and
the life-cycle steps pass to Phase 11, whose first console run is then the
first run of the real game on the console. Session 2 stays below as that
run's starting point.

**This is the first build that asks the console for executable memory.**
Box64 now writes its translated ARM64 code into kaiHEN's JIT regions:
a staging buffer it writes, an execute mapping it never writes, and a
"publish" call to kaiHEN in between (`docs/jit-design.md`). Up to 4
regions of 64 MB (cap 16), counted against the 512 code mappings. Nothing
else changes in what the app may touch: only `sdmc:/switch/Toontown-Rewritten-NX/`.

You need the console with kaiHEN working (firmware 23.0.1, kaiHEN
20261117.1, as before), its Joy-Con 2, the Mac on the same Wi-Fi with
OunceShell's FTP reachable (`tools/console.local`), your TTR account (and
the email for ToonGuard if your account uses it) for session 2, headphones
or the speakers on, and a phone for photos and the clock. About **2 GB
free** on the SD card if the game is not there yet (the upload is about
230 MB; the game about 700 MB).

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build
  only reads and writes its own folder (`sdmc:/switch/Toontown-Rewritten-NX/`); the risk
  of running homebrew at all is yours. A console used for homebrew may lose
  access to Nintendo's online services.
- **Logging in to TTR from homebrew** (session 2) uses your real account on
  TTR's real servers, as the launcher on a PC does. The project is
  unofficial and not affiliated with the Toontown Rewritten team; the
  account is yours and so is that choice.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first** (the kernel's
  record store is shared with hbmenu and OunceShell).
- The build **cannot return to hbmenu**: when it is done, + closes the game
  (C9).

## 1. Build (Mac, once for both sessions)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

## Session 1. The x86-64 tests and the benchmark

What runs: **17 small x86-64 test programs of our own** under Box64 with
its recompiler, one after the other. The 15 of Phase 7, then two new ones:
`smc` (programs that rewrite their own code: the recompiler must notice
without write-protecting anything) and `jitstress` (eight threads writing
and calling new code for 10 seconds, loading a library now and then). Then
the benchmark. **No game files, no TTR servers, no account.**

### 1.1 The echo server (Mac, first terminal)

```bash
make box64-console
```

As in Phase 7: it prints `echo: listening on 0.0.0.0:28795, advertised as
<address>:28795`. If the address is not the Mac's Wi-Fi address, Ctrl-C and
start it again with `ADVERTISE=<the Mac's address>`. Allow incoming
connections if macOS asks. Leave it running until 1.4.

### 1.2 Upload

1. On the console: start a game holding R, hbmenu, **OunceShell**, leave it
   on its FTP screen.
2. On the Mac, in a second terminal:

   ```bash
   make deploy-box64
   ```

### 1.3 Handheld run

1. Close OunceShell and **close the game** (HOME, then close). Start the
   game again holding R, hbmenu, **Toontown-Rewritten-NX (unofficial)**.
2. Wait for **"The launcher has stopped (tests done: N passed, M failed,
   of 17)."** The bench runs the list in about 30 s; on the console expect
   one to three minutes (in Phase 7 the benchmark alone took 51 s; with the
   recompiler it should take a few seconds). Note the sentence exactly and
   roughly how long it took.
3. Press **+**. The game closes.

If nothing has changed on the screen for 10 minutes: note that, then HOME
and close the game. **If the process ends by itself** (back at the HOME
menu without the sentence), note the time: the log's last `STAGE` or
`TEST … begin` line names the step (C1).

### 1.4 Bring back the log

1. First terminal: Ctrl-C stops the echo server. Note its line `echo:
   <console's address> sent and got back 1048576 bytes`, if there.
2. Start the game holding R, hbmenu, **OunceShell** (FTP screen).
3. On the Mac: `make logs`. It copies `logs/` into
   `build/console-logs/<date>/`.
4. With OunceShell still open: delete
   `sdmc:/switch/Toontown-Rewritten-NX/data/nx2-test/list.txt` and `echo.txt` (or let
   session 2's `make deploy-play` replace `list.txt` with `play`).

### What the log is checked for

| Step | Pass on the console means |
|---|---|
| start | `gx: 17 programs in /etc/console-x86_64.txt` |
| recompiler | in each program `[BOX64] Dynarec for ARM64`, `[BOX64] nx2jit: staged JIT from the host, regions of 64 MB, at most 4`, then `nx2jit: region 1: 64 MB, staging …, execute …` from the host (kaiHEN's `jitCreate` gave a separate staging buffer) |
| each test | `TEST x64-<name> PASS`; on the bench all 17 pass |
| smc | `smc: cross-thread: … changes seen`, and `smc: file-backed … the rewritten code ran: no (documented …)` (the documented limit, not a failure) |
| jitstress | `jitstress: 10 s, 8 threads, … calls, … functions written, … library cycles` and PASS |
| publish statistics | after each program `nx2jit: before the next program: regions 1 live, …, publishes N (K KB, T ms), syncs …, violations 0`: the publish count and time (the latency per publish is T / N) for `docs/perf/box64.md` |
| benchmark | `bench: crc … s, mandel … s, sort … s, calls … s` and **`bench: score N`**: Phase 7's interpreter scored 88.2 on the console; **G6 on the console needs at least 882** |
| budgets | `budgets after the program:` code mappings (regions + libraries) under 512, kernel blocks under 8,000; no RO refusal, no `0xce01` |
| verdict | `gx: tests done: 17 passed, 0 failed, of 17` |

## Session 2. The game with the recompiler (skipped in Phase 10: Phase 11)

Phase 9's checklist (`docs/hardware/phase-09-checklist.md`) sessions A and
B, with these changes:

- **Upload** (A2): `make deploy-play`, as there. If the game is already on
  the card from an earlier run, the update in A3.4 is quick (a check).
- **Waiting** (A4): with the recompiler the engine should reach its first
  window much sooner than the interpreter's 2½ minutes on the Mac; on the
  bench the recompiler's numbers are in `docs/perf/engine.md`. **Still wait
  up to 30 minutes** of an unchanging dark screen before calling it a hang.
- **Note the times** (with the phone's clock, to the minute): the dark
  screen (A3.5), the first picture (A4.1), the toon selection (A5.1), the
  playground (A5.2).
- **Thirty minutes in the playground** (instead of A5.7's fifteen) without
  the process ending. Walk for a minute or two at the start, at 15 minutes
  and at the end. Note how it feels: smooth, playable but slow, or a slide
  show. If the game shows a frame-rate counter of its own (its options
  have one in some versions), a photo of it now and then helps; the log
  has the count anyway (`av: … frames shown, … in the last 10 s` every
  10 seconds).
- Everything else as there: the pointer, one click per press, sound, the
  relative-mode question, the controls page photo if you have a moment
  (A4.2, A4.3, A5.3 to A5.6), quitting from the game (A6), the log and the
  scan before sharing (A7: `make logs`, then `tools/scan-logs.sh --ask`,
  which must say `nothing found`), and session B whole (sleep, HOME, a lost
  connection, close from HOME, the last-session notice and its report).

**You log in yourself**, on the console. Nobody else types your details.
**One login per session**: if the login fails twice, stop and send the
log; do not keep retrying (rule 5). Your password, the cookie and the token
are redacted from `logs/runtime.log`; the game's own log (with the token)
is kept in memory and never reaches the card (ADR 0018).

### What the log is checked for (beyond Phase 9's)

| What | Where in the log |
|---|---|
| The recompiler ran the engine | `[BOX64] nx2jit: staged JIT from the host` after the handoff (`gx: execve /usr/bin/box64`) |
| Regions and code mappings | `nx2jit: region N` lines (at most 4 by default; cap 16); the heartbeat's `budgets now: … code mappings N` under 512 with margin |
| Publish count and time | the heartbeat's `nx2jit: now: … publishes N (K KB, T ms) …, violations 0`; at the end `nx2jit: box64: N region(s) …, tested blocks M` (M: blocks built from code the game wrote at run time, `docs/jit-design.md` §7) |
| Frame rate | the heartbeat's `av: … in the last 10 s`, divided by 10, beside the times you noted: the title screen, the toon selection, the playground |
| Thirty minutes | heartbeats `gx: after N s` through the playground, no gap, no silent end |

## Afterwards

`data/nx2-test/list.txt` saying `play` may stay: `play` is the default.
The game in `game/` stays for the next phases.

Tell me the logs are there, with your notes and times, and send the photos.
I read both logs fully, compare them with the bench runs of the same
commit (`tests/bench/box64.sh nx2like`, and the engine's title-screen run in
`docs/perf/engine.md`), and record the verdict in
`docs/hardware/phase-10-<date>-handheld.md`; then G6 is marked in
`docs/STATUS.md` from the benchmark score and the playground's frame rate.

## Sign-off

| Item | Result | Initials |
|---|---|---|
| Session 1: 17 of 17 passed | passed, 2026-12-03, handheld, build `f0abc3d21871` (run 2; run 1 16 of 17, TCP echo stall, issue #50) | |
| Benchmark score (≥ 882 for G6) | 3,188.8 (run 1: 3,195.5) | |
| Echo server saw 1 MB | yes, run 2: `sent and got back 1048576 bytes` | |
| Session 2 | skipped (the owner, 2026-12-03): Phase 11 | |
