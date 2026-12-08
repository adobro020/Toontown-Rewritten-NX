# Phase 7 hardware checklist — Box64 (interpreter) runs x86-64 programs on the console

For the console's owner. **Handheld only** (your standing decision: no
docked runs). About 15 minutes. You need the console with kaiHEN working
(firmware 23.0.1, kaiHEN 20261117.1, as before), a controller, and the Mac
**on the same Wi-Fi** as the console, with OunceShell's FTP reachable
(`tools/console.local`). About 200 MB free on the SD card.

What runs: `Toontown-Rewritten-NX.nro` (a test build: **Toontown-Rewritten-NX (unofficial)** in hbmenu)
starts Linux as a library, mounts the new `rootfs.ext4` read-only and the
`data/`, `game/` and `cache/` folders of its own folder, and runs, one after
the other in one process, **15 small x86-64 test programs of our own** under
**Box64**, the x86-64 emulator that will run the game later. Box64 is built
without its recompiler (interpreter only): it asks the console for no
executable memory at all. The programs check: hello (dynamic and static),
what the system reports, threads, floating point, memory allocation,
setjmp/longjmp, clocks, signal handlers that are never called, ptrace,
loading an x86-64 library, C++ exceptions and threads, files in `game/`, a
1 MB exchange with an echo server on the Mac, and a CPU benchmark with a
score.

**No game files, no TTR servers, no account**: nothing logs in anywhere,
and the `files` test only writes and removes its own folder
`game/x64-files-test/`. Everything goes to
`sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. It touches nothing outside
`sdmc:/switch/Toontown-Rewritten-NX/`.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build only
  reads and writes its own folder; the risk of running homebrew at all is
  yours. A console used for homebrew may lose access to Nintendo's online
  services.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first** (the kernel's record
  store is shared with hbmenu and OunceShell).
- The build **cannot return to hbmenu**: when it is done, + closes the game
  (C9).
- The upload is about **210 MB** (the root image, now with Box64, about
  180 MB; the NRO about 25 MB; two small files).
- The screen: the login UI starts as usual and shows its first screen
  ("Starting…") while the tests run (no program of this list uses it). When
  the list ends it shows **"The launcher has stopped (tests done: N passed,
  M failed, of 15)."** That sentence is the verdict.
- The run leaves `data/nx2-test/list.txt` on the card: while it is there,
  the app runs this test list instead of the login. **Delete it afterwards**
  (step 6) to get the login back.

## 1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

## 2. The echo server (Mac, first terminal)

1. Start it:

   ```bash
   make box64-console
   ```

   It prints `echo: listening on 0.0.0.0:28795, advertised as <address>:28795`
   and writes `build/console-stage-07/data/nx2-test/list.txt` (`x86_64`) and
   `echo.txt` (that address). If the address is not the Mac's Wi-Fi
   address, stop it (Ctrl-C) and start it again with
   `ADVERTISE=<the Mac's address>`.
2. If macOS asks whether Python may accept incoming connections: **Allow**.
3. Leave it running until step 5.

## 3. Upload (console, then Mac's second terminal)

1. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
2. On the Mac, in a second terminal:

   ```bash
   make deploy-box64
   ```

   It uploads the NRO, the root, `data/nx2-test/list.txt` and
   `data/nx2-test/echo.txt`, all under `sdmc:/switch/Toontown-Rewritten-NX/`.

## 4. Handheld run

1. Close OunceShell and **close the game** (HOME, then close). Start the game
   again holding R, so the process is fresh, and go to hbmenu.
2. Start **Toontown-Rewritten-NX (unofficial)**. The UI shows its first screen.
3. Wait for **"The launcher has stopped (tests done: …)"**. The bench runs
   the list in about 20 s (11 s of it the benchmark); the console's cores
   are slower, so expect one to three minutes. Note the sentence exactly, and
   roughly how long it took.
4. Press **+**. The game closes; you are at the HOME menu.

If nothing has changed on the screen for 10 minutes, note that, then press
HOME and close the game.

## 5. Bring back the log

1. In the first terminal: Ctrl-C stops the echo server. Note its line
   `echo: <console's address> sent and got back 1048576 bytes` (if there).
2. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
3. On the Mac: `make logs`. It copies `sdmc:/switch/Toontown-Rewritten-NX/logs/` into
   `build/console-logs/<date>/`.

## 6. Put the login back

With OunceShell (still open from step 5): delete
`sdmc:/switch/Toontown-Rewritten-NX/data/nx2-test/list.txt` (and `echo.txt` next to it).
Without `list.txt` the app runs the login UI again.

Then tell me the log is there, with the sentence from 4.3, the line from
5.1, and anything odd. I read the whole log and compare it with the bench's
run of the same list (`build/bench/logs/box64-nx2like/list.log`).

## What the log is checked for

| Step | Pass on the console means |
|---|---|
| start | `Toontown-Rewritten-NX (unofficial) Phase 7 build <commit>`, `gx: /mnt/data/nx2-test/list.txt chose /etc/console-x86_64.txt`, `gx: 15 programs in /etc/console-x86_64.txt` |
| Box64 | in each program: `[BOX64] Running on Unknown CPU with 6 cores`, the wrapped libraries (`Using native(wrapped) libc.so.6` …); one `clone(0x4111) asks for a process` (Box64's lscpu, refused cleanly) |
| each test | `TEST x64-<name> PASS (exit 0, … ms)`; the static hello, threads, C++ and the library load are the ones the console has never run |
| sysinfo | `6 processor(s) online, affinity 6`, `/proc/self/maps has … line(s)`, `timerfd`/`eventfd` checks without a FAIL |
| ptrace | `ptrace(PTRACE_TRACEME) = 0` (STATUS question 6 on the console) |
| sockets | `sockets: 1 MB echoed by <Mac>:28795 through the NAT` (a `SKIP` if `echo.txt` was missing) |
| files | `files: 4 MB written and read back in /mnt/game` |
| benchmark | `bench: crc … s, mandel … s, sort … s, calls … s` and **`bench: score N`**: the number for `docs/perf/box64.md` (the bench's: about 400) |
| verdict | `gx: tests done: 15 passed, 0 failed, of 15` |
| budgets | `budgets after the program:` kernel blocks well under 8,000 and code mappings under 512 at every program's end; no `0xce01`, no RO refusal |
| C1 | if a program ends the process, the last `STAGE`/`TEST … begin` line names it |

Then G5 is marked in `docs/STATUS.md` from this log, with the benchmark
score. Docked: not run (your decision; nothing here depends on the mode).

## Sign-off

| Item | Result | Initials |
|---|---|---|
| 15 of 15 passed on the console | passed, 2026-12-01, handheld (build `aa1848d5761a`; read out by the owner, the same in the log) | |
| Benchmark score | 88.2 | |
| Echo server saw 1 MB | yes: `sent and got back 1048576 bytes` | |
| `list.txt` deleted afterwards | (owner) | |
