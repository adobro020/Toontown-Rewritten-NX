# kaiHEN 20261201.1 checklist — update kaiHEN, then measure RO's JIT limit

For the console's owner. About 30 minutes, handheld. Phase 11 side task
(ADR 0027, `docs/upstream-notes.md` "Phase 11: kaiHEN 20261201.1").

Why: the app is now built against libkaihen 20261201.1. In that kaiHEN
release RO keeps up to 3,584 JIT mappings for one program instead of 512.
The app asks kaiHEN which release is running and logs the limit it found.
These runs check that on your console: first Phase 1's probe, then a
count of real code mappings through gx. Nothing here logs in anywhere,
and nothing touches anything outside `sdmc:/switch/Toontown-Rewritten-NX/` apart from
the kaiHEN update itself, which you do the way kaiHEN's own instructions
say.

## Before you start

- **Do not update the console's firmware** without first checking which
  firmware versions kaiHEN 20261201.1 supports (its README and release
  notes). A firmware update can leave you without homebrew. Updating kaiHEN
  does not need a firmware update.
- **kaiHEN warns that homebrew can brick a console**, and a console used
  for homebrew may lose access to Nintendo's online services. Updating
  kaiHEN is your decision and your risk; this project only reads and
  writes its own folder.
- **kaiHEN is tethered** (it is started again after every restart, as you
  did for 20261117.1). The 20261201.1 release notes say: if another kaiHEN
  build has run since the console's last restart, **restart the console
  before starting 20261201.1** (its LayeredFS installs once per boot).
- Leave kaiHEN's new settings file (`sdmc:/kaihen/config/kaihen.ini`) as it
  comes. Toontown-Rewritten-NX needs none of the new features (mods, the cheat-plugin
  memory service, `[modules] attach`). Keep them off.

## 1. Update kaiHEN on the SD card

1. On the Mac, download `kaiHEN-20261201.1.zip` from
   https://github.com/ouncebrew/kaihen/releases/tag/20261201.1 and check it:

   ```bash
   shasum -a 256 kaiHEN-20261201.1.zip
   ```

   It must print
   `352ab7668b3bea2aa096718bc9aef687880dcddac31ca634b1229c5d6559d1be`.
2. Install it the way kaiHEN's README and release notes say for your
   setup: the zip's `sdcard/` contents go to the card's root (kaiHEN's own
   tool copies that folder for you). This project does not cover kaiHEN's
   installation tool (CLAUDE.md rule 7). OunceShell is now at
   `switch/ounceshell/ounceshell.nro`; the old `switch/ounceshell.nro` is
   removed by kaiHEN's tool.
3. **Restart the console** (hold POWER, Power Options, Restart), then start
   kaiHEN 20261201.1 as you normally start kaiHEN.
4. Start a game holding R to reach hbmenu. If hbmenu or OunceShell shows a
   `2346-02xx` number instead of starting, stop and send me the number.

## 2. Build and upload the probe (Mac, then console)

1. On the Mac, on this branch: `make probe` (two lines ending in `OK`)
   and `make nro` (ends with two `sha256` lines). Note the commit:
   `git rev-parse --short=12 HEAD`.
2. On the console, open Sphaira with its FTP server on (port 5000).
3. On the Mac:

   ```bash
   make deploy FILES="build/probe.nro"
   ```

## 3. Phase 1's probe, JIT part (handheld)

1. Close Sphaira. **Close the game** (HOME, then close) and start it
   again holding R, so the process is fresh.
2. From hbmenu, start **Toontown-Rewritten-NX probe (unofficial)**. Press **A** (safe
   set) and wait for `Safe set: done` (1–2 minutes). The JIT part creates
   a 256 MB region and then small regions until the console refuses one.
   A pause of several seconds is normal.
3. Note two lines: `identity.kaihen` (should be PASS: HEN protocol 14)
   and `jit.region_count` (how many regions it made).
4. Press **+** to quit to hbmenu, open Sphaira with its FTP server on, and on the Mac:
   `make logs`.

What I expect, not yet known: on 20261117.1 the kernel refused the 271st
small region before RO's 512 (Phase 1). If the kernel still refuses at
about 270, the region count says nothing about RO's new limit, which is
why section 4 measures it the way the app uses it.

## 4. Code mappings through gx (handheld)

1. With Sphaira's FTP server on, on the Mac:

   ```bash
   make deploy-jitlimit
   ```

   This uploads `Toontown-Rewritten-NX.nro` and `rootfs.ext4` of this build and
   `data/nx2-test/list.txt` saying `jitlimit`.
2. Close Sphaira and **close the game**. Start the game again holding R,
   and start **Toontown-Rewritten-NX (unofficial)** first, before any other homebrew:
   kernel memory records are shared by everything run in the same game
   process.
3. The screen shows the test list running one test, `jitcount`. It maps
   the code of a small library up to 1,000 times (about 2,000 code
   mappings), then gives it all back. Wait for
   `tests done: 1 passed, 0 failed, of 1` (under a minute) and note the
   line. If the screen freezes for more than 60 s, press HOME and close
   the game; if HOME does not answer, hold POWER for 12 s. Every step is
   in the log on the card.
4. Press **+**. The game closes (C9: this build cannot return to hbmenu).
5. Start the game holding R, open Sphaira with its FTP server on, and on the Mac: `make logs`.

What the log should say on 20261201.1 (`logs/runtime.log`):

- `gx: kaiHEN: HEN protocol 14 (built against 14); RO records up to 3584
  JIT mappings for us`;
- `jitcount: 1000 of 1000 mappings made (none refused)`.

On an older kaiHEN it would say `assuming RO's 512` or `HEN protocol 13`,
and jitcount would stop at about 252 libraries (RO refused the 513th
mapping in Phase 3).

## 5. Put the game's list back

```bash
make deploy-play
```

This writes `list.txt` saying `play` again, so the app starts the login
and the game as before. Or delete `sdmc:/switch/Toontown-Rewritten-NX/data/nx2-test/list.txt`
with Sphaira's file browser.

## 6. What to send back

`make logs` has already copied everything into `build/console-logs/`. Tell
me in the chat:

- the kaiHEN version you installed, whether you restarted the console
  first, and the firmware version (unchanged, I hope);
- the `identity.kaihen` and `jit.region_count` lines from section 3;
- the `tests done` line from section 4, and anything unexpected on screen.

I then compare the logs with the bench run of the same commit and record
the verdict in `docs/hardware/kaihen-20261201-<date>-handheld.md`. Until
then the new limit on the console is **pending human**.
