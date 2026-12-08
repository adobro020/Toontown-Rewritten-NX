# Phase 4 hardware checklist — Python on the console (gate G4)

For the console's owner. About 20 minutes. You need the console with kaiHEN
working (firmware 23.0.1, kaiHEN 20261117.1, as before), a controller, and
the Mac **on the same Wi-Fi** as the console, with OunceShell's FTP reachable
(`tools/console.local`).

What runs: `Toontown-Rewritten-NX.nro` (a test build, not the app) starts Linux as a
library, mounts the new `rootfs.ext4` (Debian's glibc, CPython 3.12 and the
launcher's packages) read-only, mounts `data/`, `game/` and `cache/` of its
folder, and runs nine Python test programs one after another, writing
everything to `sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. It touches nothing
outside `sdmc:/switch/Toontown-Rewritten-NX/`.

What it talks to on the network:

- **the Mac** (the fake TTR API, `make fake-api-console`): TLS handshakes,
  eight downloads, a mirror list. No real account, no real password.
- **TTR's real servers: at most one request**, `GET /api/population` (public,
  no account, documented in TTR's api-doc), and only if you start the fake
  API with `TTR_LIVE=1`. Without it that test says SKIP. Your choice per run
  (CLAUDE.md rule 5).
- Nothing logs in anywhere.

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
- The upload is about **210 MB** (the root image 150 MB, a 50 MB test file
  for the patch test, the NRO 9 MB): about 30 s at Phase 1's speed. The test
  file stays in `cache/` afterwards (you may delete `cache/nx2-fixture.bz2`
  and `data/nx2-test/` with OunceShell; nothing needs them later).

## 1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

## 2. The fake TTR API (Mac, first terminal)

1. Without the live request:

   ```bash
   make fake-api-console
   ```

   or, to allow the one request to TTR:

   ```bash
   make fake-api-console TTR_LIVE=1
   ```

   It prints `fake TTR API for the guest: 0.0.0.0:28780 … guest connects to
   <the Mac's address>`. If the address is not the Mac's Wi-Fi address, stop
   it (Ctrl-C) and start it again with `ADVERTISE=<the Mac's address>`.
2. If macOS asks whether Python may accept incoming connections: **Allow**
   (the console connects to ports 28780 and 28781).
3. Leave it running until step 5.

## 3. Upload (console, then Mac's second terminal)

1. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
2. On the Mac, in a second terminal:

   ```bash
   make deploy-python
   ```

   It uploads the NRO, the root, the fake API's address and CA file, and the
   test file, all under `sdmc:/switch/Toontown-Rewritten-NX/`.

## 4. Handheld run

1. Close OunceShell and **close the game** (HOME, then close). Start the game
   again holding R, so the process is fresh, and go to hbmenu.
2. Start **Toontown-Rewritten-NX Python tests (unofficial)**. The screen shows the commit
   and `Running`.
3. Wait for `tests done: N passed, M failed, of 9`. The bench takes about
   15 s; the console may take a few minutes (the patch test decompresses
   100 MB). Note the line exactly, and roughly how long it took.
4. Press **+**. The game closes; you are at the HOME menu.

If nothing has changed on the screen for 10 minutes, note that, then press
HOME and close the game.

## 5. Bring back the log

1. In the first terminal: Ctrl-C stops the fake API. Note its last line
   (`fake TTR API: N requests served`).
2. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
3. On the Mac: `make logs`. It copies `sdmc:/switch/Toontown-Rewritten-NX/logs/` into
   `build/console-logs/<date>/`.
4. Tell me it is there, with the lines from 4.3 and 5.1 and anything odd. I
   read the whole log and compare it with the bench's run of the same list
   (`build/bench/logs/python-nx2like/list.log`).

The log holds no account data and no password (the keyring test's passwords
are made-up strings, and only their absence from a file is checked). Your
network's addresses stay out of it; the Mac's address is in
`data/nx2-test/config.json` on the card, which is not copied back.

## What the log is checked for

| Test | Pass on the console means |
|---|---|
| py-imports | every module the launcher imports, then the launcher's own four, imported; `imports done … s`: **under 8 s** from `TEST py-imports begin` (criterion); code mappings at most 256 of 512 (bench: 19) |
| py-noproc | `subprocess`, `os.system`, `os.fork`, `posix_spawn`: `ProcessesUnsupported` at once; stock functions fail fast too |
| py-files | `TMPDIR` and `tempfile` on `cache/`; 16 MiB through a temporary file; settings JSON on `data/`, replaced atomically; **folders listed** (issue #16, patch 0012); a folder made is usable at once |
| py-crypto | Fernet; Argon2id with the launcher's parameters equals the known answer; time and peak memory printed |
| py-keyring | the keyring backend on `data/`: three passwords round trip, none of them in the file |
| py-ssl | TLS to the Mac's fake API with its CA; refused with the system's and certifi's stores (untrusted CA) and with a certificate not valid yet (wrong clock); the console's clock within 2 minutes of the Mac's |
| py-downloads | eight downloads at once through the NAT, each SHA-1 checked |
| py-patch | SHA-1 and bz2 of the 100 MB file in `cache/` at the printed speed; a bsdiff patch applied in place |
| py-live | SKIP, or (with `TTR_LIVE=1`) HTTP 200 from `/api/population` |
| every test | `budgets after the program:` kernel blocks under 8,000; `STAGE next reset end` after each (patch 0011) |

Then G4 is marked in `docs/STATUS.md` from this log. Docked: not needed (as in
Phases 1 and 3, the mode changes nothing here).
