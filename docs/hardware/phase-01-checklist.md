# Phase 1 hardware checklist — platform probes (gate G3)

For the console's owner. About 45 minutes in all. You need the console with
kaiHEN working, its SD card, a controller, the Mac on the same network, and,
if you have them, a Joy-Con 2, a USB keyboard and a USB mouse.

Every probe writes only under `sdmc:/switch/Toontown-Rewritten-NX/`. Nothing touches the
console's system memory (NAND), system settings, saves or other software.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports (its release notes). An update can leave you
  without homebrew.
- **Homebrew can brick a console.** kaiHEN's authors say so themselves; this
  project is built not to touch anything outside its own folder, but the
  risk of running homebrew at all is yours.
- A console used for homebrew may lose access to Nintendo's online
  services.
- **Never type a real password** into the probe's keyboard test. Type
  anything; the probe records only the length.
- If the screen freezes and nothing moves for 60 seconds: press HOME and
  close the game. If HOME does not answer, hold POWER for 12 seconds. Note
  which step it was.

## 1. Build and upload (Mac, then console)

1. On the Mac: `make probe`. It prints two lines ending in `OK`.
2. On the console: start a game holding R to reach hbmenu, then start
   **OunceShell** and leave it on its FTP screen.
3. On the Mac, timed (the acceptance criterion wants this under 60 s):

   ```bash
   time (make deploy && make logs)
   ```

   `make deploy` reads the console's address from `tools/console.local`.
   It uploads `probe.nro` and `probe-memory.nro` to `sdmc:/switch/Toontown-Rewritten-NX/`.
   If it says the transfer failed, the console is off or asleep or
   OunceShell is not open: fix that and run it again.
4. Tell me the `real` time it printed.

No FTP? Use the SD card reader: turn the console off, put the card in the
Mac, copy `build/probe.nro` and `build/probe-memory.nro` into
`switch/Toontown-Rewritten-NX/` on the card, eject, put the card back. To return logs,
copy the card's `switch/Toontown-Rewritten-NX/logs/` folder into
`build/console-logs/manual-<date>/` on the Mac. It works; it is just slower.

## 2. Handheld (console not in the dock)

Close OunceShell (+) first: the probe and OunceShell cannot both run.

1. From hbmenu, start **Toontown-Rewritten-NX probe (unofficial)**. The screen shows a
   menu with "handheld mode" in the header.
2. Press **A** (safe set). It prints each probe; wait for `Safe set: done`
   (about 1–2 minutes). The JIT part creates a 256 MB region: a pause of a
   few seconds is normal.
3. Press **A** for the menu, then **X** (graphics). The screen goes dark,
   then shows a **red triangle on blue** a few times and a **green** screen,
   then the text comes back with `Graphics: done`. Note what you saw.
4. Press **A**, then **Y** (audio and input). Follow the prompts:
   - a one-second **tone** plays: note whether you heard it;
   - press and hold **A**; touch the screen;
   - Joy-Con mouse: slide a Joy-Con 2 on its side on a table (B skips);
   - USB keyboard and mouse: use them if attached, or press B;
   - the software keyboard opens twice (text, then password mode): type
     anything that is not a real password, press OK.
5. Press **A**, then **R** (lifecycle). When it asks: press **HOME**, wait
   5 s, go back into the game; then press **POWER** once to sleep, wait
   10 s, press POWER again, unlock, go back to the game; then press **A**.
6. Press **+** to quit to hbmenu.
7. Start **Toontown-Rewritten-NX memory probe (unofficial)** (`probe-memory.nro`). Press
   **A**. It maps memory in steps, then counts memory records up to 12,000
   (about 2 minutes). Wait for `Memory: done`, press A. **The game closes
   and the HOME menu shows: that is expected** (this build cannot return to
   hbmenu).
8. Start the game holding R again, open OunceShell, and on the Mac run
   `make logs`.

## 3. Docked

Put the console in the dock (TV on) and repeat **all of section 2**. The
header must say "docked mode". The touch-screen prompt is skipped
automatically in this mode.

## 4. Destructive probes (last; one per launch; any mode)

Each of these is expected to **end the probe program** (the HOME menu may
say the software closed because of an error). That is the measurement.
Each needs its own launch:

1. Start **Toontown-Rewritten-NX probe**, press **L**, then **A** (unmapped read). Read
   the warning screen. Hold **ZL and ZR** and press **A**.
2. When it has ended: start the game holding R, start Toontown-Rewritten-NX probe again.
   It says the previous launch ended during a destructive probe and has
   recorded it. Press **+**.
3. Repeat 1–2 with **L** then **X** (cntvct_el0), and with **L** then **Y**
   (writable and executable memory; this one may simply return and say
   done; then press + instead).
4. Open OunceShell and run `make logs` on the Mac.

## 5. What to send back

Nothing to attach: `make logs` already copied everything into
`build/console-logs/` on the Mac. Tell me in the chat:

- the `time` from section 1;
- whether you heard the tone, and what the graphics probe showed;
- anything odd: a freeze (and at which step), an error message, a probe
  that took much longer than said;
- the firmware version shown in System Settings if the probe could not
  read it.

I then read every log line, merge the results into
`docs/hardware/probe-YYYYMMDD-handheld.json` and `…-docked.json`, write
`docs/hardware/probe-summary.md`, and decide gate G3.
