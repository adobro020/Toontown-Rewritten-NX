# kaiHEN 20261201.1 checklist — update kaiHEN, then measure RO's JIT limit

For the console's owner. About 15 minutes, handheld. Phase 11 side task
(ADR 0027, `docs/upstream-notes.md` "Phase 11: kaiHEN 20261201.1").

Why: the app is built against libkaihen 20261201.1, where RO keeps up to
3,584 JIT mappings for one program instead of 512. The app asks kaiHEN
which release is running and logs the limit it found. One run checks that
on your console. Nothing here logs in anywhere, and nothing touches
anything outside `sdmc:/switch/ttr-nx2/` apart from the kaiHEN update
itself, which you do the way kaiHEN's own instructions say.

## Before you start

- **Do not update the console's firmware.** Updating kaiHEN does not need
  it, and a firmware kaiHEN 20261201.1 does not support can leave you
  without homebrew. kaiHEN warns that homebrew can brick a console, and a
  console used for homebrew may lose access to Nintendo's online services:
  updating kaiHEN is your decision and your risk.
- Leave kaiHEN's new settings file (`sdmc:/kaihen/config/kaihen.ini`) as it
  comes. TTR NX2 needs none of its new features.

## 1. Update kaiHEN (about 5 minutes)

1. On the Mac, download `kaiHEN-20261201.1.zip` from
   https://github.com/ouncebrew/kaihen/releases/tag/20261201.1 and check it:

   ```bash
   shasum -a 256 kaiHEN-20261201.1.zip
   ```

   It must print
   `352ab7668b3bea2aa096718bc9aef687880dcddac31ca634b1229c5d6559d1be`.
2. Install it the way kaiHEN's README says (the zip's `sdcard/` contents go
   to the card's root). This project does not cover kaiHEN's installation
   tool (CLAUDE.md rule 7). OunceShell moves to
   `switch/ounceshell/ounceshell.nro`.
3. **Restart the console** (hold POWER, Power Options, Restart): the release
   notes ask for it when another kaiHEN build ran since the last restart.
   Then start kaiHEN 20261201.1 as you normally do.

## 2. Count code mappings through gx (about 5 minutes)

1. Start the game holding R, open OunceShell and leave it on its FTP
   screen. If hbmenu or OunceShell shows a `2346-02xx` number instead,
   stop and send me the number. (`make nro` below can run on the Mac
   while kaiHEN updates.)
2. On the Mac, on `main` (build first, then upload):

   ```bash
   make nro
   ```

   ```bash
   make deploy-jitlimit
   ```

   The first ends with two `sha256` lines. The second uploads
   `ttr-nx2.nro`, `rootfs.ext4` and `data/nx2-test/list.txt` saying
   `jitlimit`.
3. Close OunceShell and **close the game**. Start it again holding R and
   start **TTR NX2 (unofficial)** first, before any other homebrew.
4. The screen runs one test, `jitcount` (about 2,000 code mappings, then
   all given back). Wait for `tests done: 1 passed, 0 failed, of 1` (under
   a minute). If the screen freezes for more than 60 s, press HOME and
   close the game; if HOME does not answer, hold POWER for 12 s.
5. Press **+** (the game closes: this build cannot return to hbmenu).

## 3. Logs back, game list restored (about 2 minutes)

Start the game holding R, open OunceShell, and on the Mac:

```bash
make logs
```

```bash
make deploy-play
```

The second command puts `list.txt` back to `play`, so the app logs in and
starts the game as before.

## What to send back

Tell me in the chat: the kaiHEN version you installed, that the firmware
is unchanged, and the `tests done` line. `make logs` has already copied the
log into `build/console-logs/`. On 20261201.1, `logs/runtime.log` should
say:

- `gx: kaiHEN: HEN protocol 14 (built against 14); RO records up to 3584
  JIT mappings for us`;
- `jitcount: 1000 of 1000 mappings made (none refused)`.

On an older kaiHEN it would say `assuming RO's 512` or `HEN protocol 13`,
and jitcount would stop at about 252 libraries (RO refused the 513th
mapping in Phase 3).

I then compare the log with the bench run of the same commit and record
the verdict in `docs/hardware/kaihen-20261201-<date>-handheld.md`. Until
then the new limit on the console is **pending human**.

Phase 1's probe (`make probe`, its `jit.region_count`) is left out on
purpose: on 20261117.1 the kernel refused small regions at about 270,
before RO's 512, so the probe cannot show RO's new limit. The jitcount run
measures it the way the app uses it.
