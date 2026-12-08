# Phase 6 hardware checklist — the login UI on the console (handheld)

For the console's owner. About 30 minutes, **handheld only** (the owner's
decision of 2026-11-30, as in Phases 1, 3, 4 and 5: no docked run; dock and
undock are checked on the Mac mock build only). You need the console with
kaiHEN working (firmware 23.0.1, kaiHEN 20261117.1), a controller attached
(the Joy-Con on the console are fine), a phone or camera for the photos, and
the Mac **on the same Wi-Fi** as the console, with OunceShell's FTP reachable
(`tools/console.local`). **About 500 MB free on the SD card** during each run.

What runs: `Toontown-Rewritten-NX.nro` (**Toontown-Rewritten-NX (unofficial)** in hbmenu) starts Linux as
a library and the launcher adapter (the unmodified Simple TTR Launcher inside)
against the **fake** TTR API on the Mac, and this time **you** drive it with
the login screens drawn by the app. You log in with made-up details; the fake
accepts anything and sends nothing anywhere real. The "game" it installs is
made-up data (one 200 MB file and a few small ones, into `cache/nx2-test/game/`,
emptied first); at the end the app hands the screen over and a **stub engine**
starts in the launcher's place, reports to the log, and the console goes back
to the HOME menu by itself. Everything goes to
`sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. Nothing outside
`sdmc:/switch/Toontown-Rewritten-NX/` is touched; **no request reaches TTR**.

Two runs:

- **Run A, controller only** (fake scenario "tour"): the network is down for
  the first login (an error), the password is "wrong" the second time (an
  error), the third time a security code is asked, then a queue, then the
  update and the handoff. You also try the keyboard's Cancel and sleep/wake.
- **Run B, touch only** (fake scenario "success"): the same login, straight
  through, with your finger only.

The secrets you type (any password, any code) are made up: still, never type
a real password into this test build.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build only
  reads and writes its own folder; running homebrew at all is your risk. A
  console used for homebrew may lose access to Nintendo's online services.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first** each time.
- The build **cannot return to hbmenu** (C9): it ends at the HOME menu.
- The first upload is about **165 MB** (the root image, the NRO, two small
  files); run B re-uploads only two small files.
- Afterwards you may delete `cache/nx2-test/` (about 200 MB of made-up data)
  and `data/nx2-test/` with OunceShell. `data/ui.json` (the notice accepted)
  and `data/launcher/launcher.json` (no account saved) may stay.

## 1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines. Note the commit:
   `git rev-parse --short=12 HEAD`.

## 2. The fake TTR API for run A (Mac, first terminal)

```bash
make gui-console
```

It prints `fake TTR API for the console (tour): 0.0.0.0:28790, the console
connects to <the Mac's address>; big file 200 MiB; the first 3 connection(s)
refused`. If the address is not the Mac's Wi-Fi address, stop it (Ctrl-C) and
start it again with `ADVERTISE=<the Mac's address>`. Allow incoming
connections if macOS asks. Leave it running.

## 3. Upload (console, then the Mac's second terminal)

1. Console: start a game holding R, hbmenu, **OunceShell**, FTP screen.
2. Mac, second terminal:

   ```bash
   make deploy-gui
   ```

## 4. Run A — the controller only (do not touch the screen)

Close OunceShell and **close the game**; start it again holding R; hbmenu;
start **Toontown-Rewritten-NX (unofficial)**. Photograph each screen marked 📷 (any phone
photo; name it by the number, e.g. `A04.jpg`).

| # | Do | You should see |
|---|---|---|
| A01 📷 | wait | **Before you start**: the unofficial notice. "I understand" is highlighted (amber ring) |
| A02 | press **Up**, then **Down** a few times | the text scrolls; the bar at its right moves |
| A03 | press **Down** until "I understand" is highlighted, **A** | **Starting the launcher**, a spinner after a moment, then **Play** within about 5 s; "Test server" top right |
| A04 📷 | — | **Play**: "Log in" highlighted, "Add account", "Settings", "Quit" |
| A05 | **A** on "Log in" | **Log in**: "Type the username of your game account." |
| A06 📷 | **A** on "Type username"; in the system keyboard press **B** (or its Cancel) | the keyboard closes and you are back on **Log in**, same screen |
| A07 | **A** again; type any name (e.g. `tester`), OK | **Password**: "Type the password for tester." |
| A08 | **A**, type any password, OK | the keyboard shows dots, not letters. Then **Logging in** with "Requesting login..." and "Retrying..." lines (the network is down on purpose: about 10 s) |
| A09 📷 | wait | **That did not work**: "Could not connect to the Toontown Rewritten login server…" (upstream's words). **OK** highlighted |
| A10 | **A** | back on **Play**, the last line at the bottom |
| A11 | Log in again: **A**, name, password | **That did not work**: "Fake: incorrect username or password." |
| A12 📷 | photo of that error, then **A** | **Play** |
| A13 | Log in a third time: **A**, name, password | **Security code**: "From the launcher" box with "Fake: please enter an authenticator token." |
| A14 📷 | photo, then **A** on "Type code", any code (e.g. `123456`), OK | the keyboard shows dots. Then **Waiting in the queue**: a big **3**, "Estimated wait: about 5 seconds", then 2, then 1 |
| A15 📷 | photo of the queue screen | |
| A16 | wait | **Updating the game**: "Downloading nx2-big.bin" with its bar, "All files: … downloaded", the speed, the free space |
| A17 📷 | photo when the first bar is about half way; then press **Up/Down/Left/Right** a few times | the screen keeps moving smoothly; nothing to select here, but no stutter |
| A18 | while it still downloads: press the **power button** (sleep), wait about 10 s, press it again to wake | the same screen comes back and goes on (the speed says "measuring" for a moment). If the download fails after waking, note it and photograph the error |
| A19 | wait | "Unpacking nx2-big.bin" (about 45 s), then **Starting the game** for a moment |
| A20 | wait | the screen goes dark; within a few seconds the console is at the **HOME menu** by itself |

Note roughly how long A16–A19 took. If nothing changes on the screen for 10
minutes, note it, press HOME and close the game.

## 5. Run B — touch only (do not press any button)

1. First terminal: Ctrl-C (note the fake's last line), then:

   ```bash
   make gui-console SCENARIO=success REFUSE=0
   ```

2. Console: OunceShell, FTP screen. Mac, second terminal (only the two small
   files change):

   ```bash
   make deploy FILES="build/console-stage-06/data/nx2-test/redirect.json:data/nx2-test/redirect.json build/console-stage-06/data/nx2-test/ca.pem:data/nx2-test/ca.pem"
   ```

3. Close the game, start it fresh holding R, hbmenu (buttons are fine up to
   here), start **Toontown-Rewritten-NX (unofficial)**. From now on **touch only**:

| # | Touch | You should see |
|---|---|---|
| B01 | (the notice was accepted in run A) | **Starting the launcher**, then **Play** |
| B02 | tap **Log in**, then **Type username**; type with the on-screen keys, tap OK | **Password** |
| B03 | tap **Type password**, type, OK | **Logging in**, then **Updating the game** |
| B04 | wait | **Starting the game**, dark, HOME menu |

If a tap selects the wrong thing (a neighbouring button), note which and
where you tapped: the log records the first touch positions, which tells me
the touch screen's coordinate range.

## 6. Bring back the log

1. First terminal: Ctrl-C; note the fake's last line (`… login done: True;
   unexpected: none`).
2. Console: OunceShell, FTP screen. Mac: `make logs`.
3. Tell me it is there, with the photos (or put them in
   `docs/hardware/runs/<date>-phase06-handheld/photos/`), your notes from A17,
   A18, A20 and B, and anything odd.

## What the log is checked for

| Criterion | Pass on the console means |
|---|---|
| login to handoff, controller only | run A reaches `ui: <- handoff`, `ui: -> answer id=… (go ahead)`, the stub engine's `TTR_GAMESERVER present, TTR_PLAYCOOKIE present`, `TEST adapter-ui PASS` |
| the same, touch only | run B the same, with `ui: touch raw …` lines and no pad input |
| token, queue, each error | `ui: screen token`, `ui: screen queue`, two `ui: <- result play failed` then `ui: screen error`; the photos A09, A12, A13/A14, A15 |
| keyboard cancel returns | `ui: keyboard cancelled; prompt id=… still open`, then the same prompt answered |
| p95 frame time under 20 ms during the 200 MB download | `ui: frame times on the update screen: N frames, p50 … ms, p95 … ms` (and the 5-second `ui: frames (update)` lines) |
| sleep and wake during login | `ui: resumed after … ms` while on the update screen, and the run continues to the handoff |
| GL context destroyed and memory released before the stub engine | in this order: `STAGE ui-release begin`, `ui: GL context destroyed`, `ui: window surface destroyed`, `ui: released: … KB freed`, `STAGE ui-release end`, `ui: -> answer id=… (go ahead)`, then the stub engine's lines |
| rule 4 | no `[REDACTED]` and nothing you typed as a password or code anywhere in the log (you tell me nothing; I check that the log holds no typed secret by its absence: every secret answer is logged as `(secret)` only) |

## Photo slots

| Slot | Screen | Photo |
|---|---|---|
| A01 | First-run notice | |
| A04 | Play (home) | |
| A06 | Log in, after the keyboard was cancelled | |
| A09 | Error: could not connect | |
| A12 | Error: incorrect username or password | |
| A13/A14 | Security code | |
| A15 | Queue | |
| A17 | Updating the game | |
| B (any) | one photo during run B | |

## Sign-off

| | |
|---|---|
| Runs done (A, B) | A only (2026-11-30, handheld); B, sleep/wake and photos skipped by the owner |
| Build (commit) | `4362c11977b8` |
| Anything odd | the update screen's counting (fixed after the run, `a1327ba`; not run on the console) |
| Signed off by the console's owner (name, date) | signed off by the console's owner, 2026-11-30, as recorded in `docs/hardware/phase-06-20261130-handheld.md` |
