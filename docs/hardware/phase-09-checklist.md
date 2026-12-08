# Phase 9 hardware checklist — the game, end to end (interpreter)

For the console's owner. **Handheld only** (your standing decision: no
docked runs). Two sessions, which may be on the same day:

- **A. First boot** (about 1½ to 2 hours, mostly waiting): log in on the
  console, download the game to the SD card, and play: the toon selection,
  a playground, walking, fifteen minutes there, then quit from the game.
- **B. Life cycle** (about 45 minutes): sleep, HOME, a lost connection, a
  close from the HOME menu, and the notice the next start shows.

**Skipped by your decision of 2026-12-03** (after the download fix passed
with the fake API, run 5b): sessions A and B are not run in Phase 9.
Phase 10's engine run repeats them with the recompiler; this checklist is
its starting point.

The bench rehearsal (`docs/hardware/phase-09-bench-run.md`) is skipped by
your decision of 2026-12-02: this is the first run with a login, so the
whole log matters, even from a run that fails early.

You need the console with kaiHEN working (firmware 23.0.1, kaiHEN
20261117.1, as before), its Joy-Con 2, the Mac on the same Wi-Fi with
OunceShell's FTP reachable (`tools/console.local`), your TTR account (and
the email for ToonGuard if your account uses it), headphones or the
speakers on, and a phone for photos. **About 2 GB free on the SD card**
(the upload is about 230 MB; the game about 700 MB; the launcher refuses
to start a first download with less than 1.5 GB free).

What runs: `Toontown-Rewritten-NX.nro` (**Toontown-Rewritten-NX (unofficial)** in hbmenu), now with
the game as its default: the login screen, the launcher's own update into
`sdmc:/switch/Toontown-Rewritten-NX/game/`, then **TTREngine itself under our Box64,
interpreter only**. It will be **very slow**: this phase is about whether
it works, not how fast (Phase 10 adds the recompiler).

**You log in yourself**, on the console, with the controller or the touch
screen. Nobody else types your details. **One login per session**: if the
login fails twice, stop and send the log; do not keep retrying (rule 5).
With "Keep the game's log" on (A3.2) the game's output goes to
`logs/runtime.log` on the card, through the redaction filter. The game's own
log file (`game/logs/`) is kept in memory and never reaches the card: it
carries the login token in clear (ADR 0018), and the engine cannot be
changed to leave it out. Your password, the cookie and the token are
redacted from `logs/runtime.log`; step A7 checks that before anything is
shared.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build only
  reads and writes its own folder (`sdmc:/switch/Toontown-Rewritten-NX/`); the risk of
  running homebrew at all is yours. A console used for homebrew may lose
  access to Nintendo's online services.
- **Logging in to TTR from homebrew** uses your real account on TTR's real
  servers, as the launcher on a PC does. The project is unofficial and not
  affiliated with the Toontown Rewritten team; the account is yours and so
  is that choice.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first.**

## A. First boot

### A1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

### A2. Upload

1. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
2. On the Mac:

   ```bash
   make deploy-play
   ```

   It uploads the NRO, the root image and `data/nx2-test/list.txt` (saying
   `play`, so an earlier phase's test list does not win).

### A3. Log in and download

1. Close OunceShell and **close the game** (HOME, then close). Start the
   game again holding R, hbmenu, **Toontown-Rewritten-NX (unofficial)**.
2. The login screen. First open **Settings** and check that **Keep the
   game's log** says **On** (the default now; an earlier build may have
   saved Off on your card: tap it to turn it on), then back. The setting is
   kept for session B.
3. Log in with your account: the software keyboard for
   the fields (A on a field, or touch it). If asked, the ToonGuard or
   authenticator code.
4. The **update screen**: the first time, about 700 MB. Watch it for a
   minute or two and note (**issue #27**): do the numbers and the bar move
   steadily, or jump? Does the free-space line go down as it downloads?
   Take a photo halfway.
5. When it is done the screen says the game is starting, then goes **dark**.
   Note the time.

### A4. The game starts (wait)

Under the interpreter the engine needs a long time before its first window:
about 2½ minutes on the Mac, probably **10 to 20 minutes** on the console.
**Wait up to 30 minutes** of an unchanging dark screen before calling it a
hang (then: HOME, close the game, and go to A7). Do not press anything
while it loads.

1. Note the time the **first picture** appears (the title screen).
2. **The pointer (issue #35)**: move it with the **right stick**, then with
   a **Joy-Con 2 as a mouse** (on its side on the table). The game's own
   pointer (a white glove) should be drawn and follow. Then **touch** the
   screen: the pointer should vanish while you use touch, and come back
   when you move the stick or the mouse again. Note what you saw.
3. **One click per press (issue #38)**: click **Play** once with **ZR**
   (the left mouse button), or with the Joy-Con mouse's button, or by touch.
   Note whether any press acted twice (two clicks for one press).

### A5. Toon selection and a playground

1. The **toon selection** screen: **take a photo**. Note the time.
2. Pick a toon (ZR or touch) and wait for the **playground** (it may take
   many minutes). **Take a photo.** Note the time.
3. **Walk**: the left stick or the + pad (the arrow keys). **A** jumps
   (Control). Note whether the toon moves and how it feels (it will be
   slow).
4. **Sound**: note whether you hear the music and footsteps, and whether
   it crackles.
5. **Relative mode (issue #36)**: TTR is played with the pointer free, no
   mouse-look. Note if anything in the game seemed to want the pointer
   captured (the camera turning with the mouse, the pointer stuck in the
   middle). If nothing did, the issue is closed.
6. If you have a moment: the game's **Options → Controls** page lists its
   own key bindings. A photo of it lets me fix the controller profile
   (ADR 0017, still "provisional").
7. **Fifteen minutes in the playground** without the process ending: stay
   there (walking now and then is fine). Note the start and end times.

### A6. Quit from the game

1. Quit from the game's own menu (**+** is Escape; or the book's options
   page → Quit). The game should end and the console return to the **HOME
   menu** (the homebrew's process ends there: it cannot return to hbmenu,
   C9). Note what happened.

### A7. Bring back the log

1. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
2. On the Mac:

   ```bash
   make logs
   ```

   It copies `logs/` into `build/console-logs/<date>/`.
3. **Scan before sharing**:

   ```bash
   tools/scan-logs.sh --ask build/console-logs/<date>
   ```

   (Use the folder `make logs` printed.) At the hidden prompt type your
   username, then your password, then an empty line. It must say
   `nothing found`. If it lists anything, do not share the log: send me
   its output (file and line, never the value).
4. Tell me the log is there, with your notes and times from A3 to A6, and
   send the photos (they go into `docs/hardware/` with the verdict: your
   decision of 2026-12-02).

## B. Life cycle

Start as in A3.1 (OunceShell can stay closed). Before the login screen, a
screen **The last session** appears if session A did not end cleanly: note
its words (a photo is easiest), then **Continue**.

1. Log in (one login). The update is quick now (a check). Wait for the
   game and go to the **toon selection** or a playground.
2. **Sleep**: press the power button briefly. Wait **one minute**, wake the
   console. Note: is the game still there, does it carry on, or does it
   show **its own "lost connection" dialog**?
3. **HOME**: press HOME, wait **30 seconds**, go back to the game. Note the
   same.
4. **A lost connection**: in the HOME menu's quick settings, turn on
   **airplane mode** (or switch the Wi-Fi off) for **one minute**, return
   to the game. The game should show **its own dialog** about the lost
   connection. Note its words; turn airplane mode off again.
5. **Close from HOME**: if the game is still running, press HOME and
   **close** the game (X). Then start it again (holding R, hbmenu, Toontown-Rewritten-NX).
6. Before the login screen, a screen **The last session** should say the
   last session was closed by the system (the HOME menu or the power
   button), with **Save a report** and **Continue**. Choose
   **Save a report** and note the file name it shows (`logs/report-N.txt`),
   then quit from the login screen (+ or B, as it offers).
7. Bring back the log as in A7 (`make logs`, then `tools/scan-logs.sh
   --ask`). The report is in the same folder.

Not on this checklist: **a card too full for the download** (the launcher
refuses before downloading). Filling the card on purpose is not worth the
risk; the bench and the UI tests cover it (ADR 0020).

## Afterwards

`data/nx2-test/list.txt` saying `play` may stay: `play` is the default now.
Delete it if you go back to an earlier phase's tests. The game in `game/`
stays for the next phases.

I read the whole log, compare it with the bench run of the same commit,
and record the verdict in `docs/hardware/phase-09-<date>-handheld.md`.
