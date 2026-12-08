# Phase 5 hardware checklist — the launcher adapter, scripted, on the console

For the console's owner. About 20 minutes. You need the console with kaiHEN
working (firmware 23.0.1, kaiHEN 20261117.1, as before), a controller, and
the Mac **on the same Wi-Fi** as the console, with OunceShell's FTP reachable
(`tools/console.local`). **About 500 MB free on the SD card** during the run
(the 200 MB download and its decompressed copy at once).

What runs: `Toontown-Rewritten-NX.nro` (a test build, not the app: **Toontown-Rewritten-NX adapter tests
(unofficial)** in hbmenu) starts Linux as a library, mounts the new
`rootfs.ext4` read-only and `data/`, `game/` and `cache/` of its folder, then
runs **the launcher adapter**: the unmodified Simple TTR Launcher, driven over
the protocol by the build itself following a script, which:

1. logs in to the **fake** TTR API on the Mac with made-up credentials
   (`nx2-fixture-user`; nothing logs in anywhere real);
2. lets the launcher's patcher install a made-up "game" into
   `cache/nx2-test/game/` (emptied first): small files and **one 200 MB file**,
   downloaded over Wi-Fi from the Mac, decompressed on the card, every SHA-1
   checked by the patcher itself;
3. answers the adapter's handoff, and the adapter starts a **stub engine** by
   `execve` in the Python interpreter's place: it reports whether the game
   server and play-cookie variables reached it (never their values), its
   working directory, and how many threads and how much memory are left.

Everything goes to `sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. It touches nothing
outside `sdmc:/switch/Toontown-Rewritten-NX/`. **TTR's real servers: no request at all**
(the adapter's test redirection sends TTR's host names to the Mac and refuses
everything else).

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
- The upload is about **160 MB** (the root image 150 MB, the NRO 9 MB, three
  small files). The 200 MB file is not uploaded: the console downloads it
  from the Mac during the run, as it would download the game.
- Afterwards you may delete `cache/nx2-test/` (about 200 MB of made-up data)
  and `data/nx2-test/` with OunceShell. `data/launcher/launcher.json` holds
  no account (the flow logs in without storing one) and may stay.

## 1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

## 2. The fake TTR API (Mac, first terminal)

1. Start it:

   ```bash
   make adapter-console
   ```

   The first time it makes the 200 MB file (about a minute; kept in
   `build/fixtures/` for later runs). It prints `fake TTR API for the
   console's adapter flow: 0.0.0.0:28790, the console connects to <the Mac's
   address>`. If the address is not the Mac's Wi-Fi address, stop it (Ctrl-C)
   and start it again with `ADVERTISE=<the Mac's address>`.
2. If macOS asks whether Python may accept incoming connections: **Allow**
   (the console connects to port 28790).
3. Leave it running until step 5.

## 3. Upload (console, then Mac's second terminal)

1. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
2. On the Mac, in a second terminal:

   ```bash
   make deploy-adapter
   ```

   It uploads the NRO, the root, and `data/nx2-test/` (the fake API's address,
   its CA file, the script), all under `sdmc:/switch/Toontown-Rewritten-NX/`.

## 4. Handheld run

1. Close OunceShell and **close the game** (HOME, then close). Start the game
   again holding R, so the process is fresh, and go to hbmenu.
2. Start **Toontown-Rewritten-NX adapter tests (unofficial)**. The screen shows the commit
   and `Running`.
3. Wait for `tests done: N passed, M failed, of 1`. The bench takes about
   2 s with an 8 MB file; on the console expect one to two minutes (the
   download over Wi-Fi, then bz2 at about 7.7 MiB/s: about 26 s for 200 MB,
   then the SHA-1s). Note the line exactly, and roughly how long it took.
4. Press **+**. The game closes; you are at the HOME menu.

If nothing has changed on the screen for 10 minutes, note that, then press
HOME and close the game.

## 5. Bring back the log

1. In the first terminal: Ctrl-C stops the fake API. Note its last line
   (`fake TTR API: N requests served; big file asked 1 time(s); login done:
   True; unexpected: none`).
2. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
3. On the Mac: `make logs`. It copies `sdmc:/switch/Toontown-Rewritten-NX/logs/` into
   `build/console-logs/<date>/`.
4. Tell me it is there, with the lines from 4.3 and 5.1 and anything odd. I
   read the whole log and compare it with the bench's run of the same list
   (`build/bench/logs/adapter-nx2like/drive-list.log`).

The log holds no account data: the credentials are made up, the adapter and
the host's log filter redact them anyway, and the play cookie (made up by the
fake API) only reaches the stub engine's environment. The Mac's address is in
`data/nx2-test/redirect.json` on the card, which is not copied back.

## What the log is checked for

| Step | Pass on the console means |
|---|---|
| start | `gx: /mnt/cache/tmp emptied: N file(s), B bytes` (issue #21) before the first program |
| first line | `nx2-adapter: adapter 0.5.0, protocol 1, debug build, TEST REDIRECT ON: …` |
| login | `drive adapter-flow: step … expect prompt: ok` for username and password; `Requesting login...`, `Login successful!` |
| download | `fd4: {"type":"progress","stage":"download","file":"nx2-big.bin",…}` up to `done` = `total` (the script expects that exact line); the time from the first to the last gives the Wi-Fi rate, the decompress events the card's bz2 rate |
| hashes | the patcher lets the game start only after every compressed and decompressed SHA-1 matched: the `handoff` line is the proof |
| handoff | `fd4: {"type":"handoff",…,"interpreter":{"threads":…,"committed":…}}`, then `gx: execve /opt/Toontown-Rewritten-NX/tests/stub-engine` |
| engine | `stub-engine: TTR_GAMESERVER present, TTR_PLAYCOOKIE present`, working directory the install directory, **1 guest thread** and far less memory committed than the interpreter had; `PASS` |
| verdict | `drive adapter-flow: script done (12 of 12 steps)`, `tests done: 1 passed, 0 failed, of 1` |
| rule 4 | no `[REDACTED]` and no fixture password in the log; `budgets after the program:` kernel blocks under 8,000 |

Then the Phase 5 hardware criterion is marked in `docs/STATUS.md` from this
log. Docked: not needed (as in Phases 1, 3 and 4, the mode changes nothing
here).
