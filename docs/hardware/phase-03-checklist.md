# Phase 3 hardware checklist — the gx runtime on the console

For the console's owner. About 15 minutes. You need the console with kaiHEN
working (firmware 23.0.1, kaiHEN 20261117.1, as in Phase 1), a controller,
and the Mac on the same network with OunceShell's FTP reachable
(`tools/console.local`).

What runs: `Toontown-Rewritten-NX.nro` (a test build, not the app) starts Linux as a
library inside the homebrew process, mounts `rootfs.ext4` read-only, mounts
`data/`, `game/` and `cache/` of its folder, and runs eleven small test
programs one after another, writing everything to
`sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. It touches nothing outside
`sdmc:/switch/Toontown-Rewritten-NX/`. It does not log in anywhere: the network test looks
up `example.com` and opens a connection to its port 443, sending nothing.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports. An update can leave you without homebrew.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build
  only reads and writes its own folder; the risk of running homebrew at all
  is yours.
- A console used for homebrew may lose access to Nintendo's online services.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first.** The kernel's
  record store (Phase 1: about 10,400 blocks, 2 MB) is shared by every
  program run in the same game process; OunceShell and hbmenu use some.
- The last test (`jitcount`) maps code until the console refuses, then gives
  it all back. Phase 1's equivalent ended in a clean refusal. If instead the
  screen freezes for more than 60 s: press HOME and close the game; if HOME
  does not answer, hold POWER for 12 s. The log on the card says how far it
  got (every test starts with a synced `STAGE <name> begin` line).
- This build gives most of the game's memory back to the system when it
  starts, so it **cannot return to hbmenu**: when it is done, + closes the
  game and you are back at the HOME menu. That is expected (C9).

## 1. Build and upload (Mac, then console)

1. On the Mac: `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro`
   and `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.
2. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
3. On the Mac:

   ```bash
   make deploy FILES="build/nx2/Toontown-Rewritten-NX.nro build/nx2/rootfs.ext4"
   ```

   It uploads both to `sdmc:/switch/Toontown-Rewritten-NX/` (about 25 MB).

## 2. Handheld run

1. Close OunceShell and **close the game** (HOME, then close). Start the game
   again holding R, so the process is fresh, and go to hbmenu.
2. Start **Toontown-Rewritten-NX runtime tests (unofficial)**. The screen says
   `Toontown-Rewritten-NX (unofficial) - runtime tests`, the commit, and `Running`.
3. Wait for `tests done: N passed, M failed, of 11` (about a minute; the
   `execve` test does 100 rounds and `timers` takes about 6 s). Note the
   line exactly.
4. Press **+**. The game closes; you are at the HOME menu.

If nothing has changed on the screen after 5 minutes, note that, then press
HOME and close the game.

## 3. Bring back the log

1. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
2. On the Mac: `make logs`. It copies `sdmc:/switch/Toontown-Rewritten-NX/logs/` into
   `build/console-logs/<date>/`.
3. Tell me it is there, with the line from step 2.3 and anything odd you
   saw. I read the whole log and compare it with the bench's run of the same
   list (`build/bench/logs/*/list.log`).

The log holds no account data (nothing logs in), and the addresses of your
network are kept out of it. It does hold memory addresses of the process,
which are not personal.

## What the log is checked for

| Test | Pass on the console means |
|---|---|
| hello, threads, timers, dl | upstream's tests: `TEST <name> PASS` |
| x86data | `identical` three times: x86-64 bytes not patched |
| bridge | ABI 1, six pings, the secret in the log line shows `[REDACTED]` |
| ptrace | prints the answer (0 on the bench) |
| mounts | wrote and read back a file in `cache/` through hostfs; the guest's own hostfs mount refused |
| execve | `after 100 rounds: … difference` within 1 MB, `NX2_TEST_COOKIE present`, 1 thread |
| netconnect | a DNS answer and `connected to …:443` |
| jitcount | how many code mappings gx's loader could make before RO or the kernel refused (STATUS question 15) |
| every test | `budgets after the program:` line: kernel blocks under 8,000, code mappings, image pool free |

Docked: not run, by the owner's decision of 2026-11-29 (STATUS question
18).
