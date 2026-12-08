# Phase 8 hardware checklist — a screen, speakers and controls for x86-64 programs

For the console's owner. **Handheld only** (your standing decision: no
docked runs). About 30 minutes, most of it waiting through a five-minute
sound. You need the console with kaiHEN working (firmware 23.0.1, kaiHEN
20261117.1, as before), its Joy-Con 2, and the Mac on the same Wi-Fi with
OunceShell's FTP reachable (`tools/console.local`). **If you have a USB
keyboard and a USB mouse** (and the cable or dock adapter to plug them into
the console in handheld mode), have them ready; without them, say so and
those two items are recorded as not available. About 220 MB free on the SD
card. Headphones or the speakers at a moderate volume.

What runs: `Toontown-Rewritten-NX.nro` (a test build: **Toontown-Rewritten-NX (unofficial)** in hbmenu)
runs, one after the other in one process, **8 small x86-64 test programs of
our own** under Box64 (interpreter only), through the new display, sound
and input layers: four pictures, a tone, an **input echo** that shows what
you press, a spinning-cubes loop for a minute, and **five minutes of
tones**. There is **no login screen** in this run: the screen is the test
programs' from the start.

**No game files, no TTR servers, no account**: nothing logs in anywhere.
The pictures are saved as PNG files in `sdmc:/switch/Toontown-Rewritten-NX/data/nx2-test/frames/`;
everything else goes to `sdmc:/switch/Toontown-Rewritten-NX/logs/runtime.log`. **What you
type on the software keyboard appears in the log** as key events (that is
the test): type only the word given below. Nothing outside
`sdmc:/switch/Toontown-Rewritten-NX/` is touched.

## Before you start

- **Do not update the console's firmware** without first checking which
  versions kaiHEN supports.
- **Homebrew can brick a console** (kaiHEN's authors say so). This build only
  reads and writes its own folder; the risk of running homebrew at all is
  yours. A console used for homebrew may lose access to Nintendo's online
  services.
- **Start the game fresh, and start `Toontown-Rewritten-NX.nro` first.**
- The build **cannot return to hbmenu**: when it is done, + closes the game
  (C9). Do not press HOME during the run except where step 4 says.
- The upload is about **215 MB** (the root image about 182 MB, the NRO about
  25 MB, two small files).
- The run leaves `data/nx2-test/list.txt` on the card: while it is there the
  app runs this list instead of the login. **Delete it afterwards** (step 6).

## 1. Build (Mac)

1. `make nro`. It ends with two `sha256` lines (`Toontown-Rewritten-NX.nro` and
   `rootfs.ext4`). Note the commit: `git rev-parse --short=12 HEAD`.

## 2. Upload

1. On the console: start a game holding R to reach hbmenu, start
   **OunceShell**, leave it on its FTP screen.
2. On the Mac:

   ```bash
   make deploy-display
   ```

   It uploads the NRO, the root, `data/nx2-test/list.txt` (saying
   `display`) and `data/display.json` (1280×720).

## 3. Start

1. Close OunceShell and **close the game** (HOME, then close). Start the game
   again holding R (a fresh process), go to hbmenu.
2. Start **Toontown-Rewritten-NX (unofficial)**. The screen stays as it is for a few
   seconds while Linux and Box64 start.

## 4. Watch, listen, press (in this order)

Note anything that differs from what is written, with roughly when.

1. **Four pictures**, each for a moment (a second or less each, maybe
   longer on the console): **a coloured triangle** on dark blue (red, green
   and blue corners blending); **a checkered cube** (yellow and blue) on a
   green floor fading into a grey-blue sky; **two panels**: an orange-to-blue
   gradient with a lighter oval, and a rainbow square; **a red and blue
   hourglass** in a white frame with a small copy beside it. If you can,
   **take a photo of the screen** at each (they go by fast: one photo of
   any of them is enough; the files on the card are the real record).
2. **A tone**: one second of a steady beep (440 Hz).
3. **The input echo** (up to three minutes): a dark screen with a yellow
   cross (the pointer) and a row of green bars growing along the bottom, a
   bar per event received. Do these, slowly, one at a time:
   1. press **A, B, Y, L, R, ZL, ZR, −** once each, and each direction of the
      **+ pad**;
   2. push the **left stick** up, down, left, right;
   3. move the **right stick**: the cross should move;
   4. **touch** the screen in two or three places: the cross should jump
      there;
   5. **Joy-Con 2 mouse**: take a Joy-Con off, put it on the table on its
      side and slide it; press its shoulder button (a click). Note whether
      the cross moved, and which Joy-Con you used (the first run's build
      read the wrong pointer: fixed, and the log now counts the samples);
   6. if attached: **USB mouse** (move, click) and **USB keyboard** (type
      `hello`);
   7. press **X**: the software keyboard opens. Type **`echo`** and OK.
      Bars should be added for the letters;
   8. press **+** to end the echo (or wait out the three minutes).
4. **Spinning cubes** for a minute (8 rows of 8 small cubes in blues, pinks
   and greys, each turning). Nothing to do; if the picture stutters, note
   it. (The first run's build showed none: a bug in the test, fixed.)
5. **Five minutes of tones**: three tones (low, middle, high), a second
   each, round and round. **Listen for gaps or crackles**; note any, with
   roughly when. (This is the "zero underruns" check; the log counts them
   too.)
6. The run ends: the screen shows nothing new; after a few seconds press
   **+** (or HOME and close the game if + does nothing within a minute).

If nothing changes for 10 minutes at any point, note where, then press HOME
and close the game.

## 5. Bring back the log and the pictures

1. Start the game holding R again, hbmenu, **OunceShell** (FTP screen).
2. On the Mac:

   ```bash
   make logs
   ```

   ```bash
   make frames
   ```

   `make logs` copies `logs/` into `build/console-logs/<date>/`; `make
   frames` copies `data/nx2-test/frames/` (five PNG files: the four
   pictures and one of the cubes) into
   `build/console-logs/<date>-frames/`.

## 6. Put the login back

With OunceShell (still open): delete
`sdmc:/switch/Toontown-Rewritten-NX/data/nx2-test/list.txt`. You may also delete
`data/nx2-test/frames/` once step 5 is done, and `data/display.json`.

Then tell me the log and pictures are there, with your notes from step 4,
and send the photos if you took any. I read the whole log, compare the four
pictures with the bench's golden images, and record the verdict in
`docs/hardware/phase-08-<date>-handheld.md`.

## What the log is checked for

| Step | Pass on the console means |
|---|---|
| start | `Toontown-Rewritten-NX (unofficial) Phase 8 build <commit>`, `gx: the display list: no login UI`, `chose /etc/console-display.txt`, `gx: 8 programs in /etc/console-display.txt`; `STAGE display-mode end rc=0`, `display: 1280x720` |
| GL | `STAGE gl-egl end rc=0`, `gl: EGL …`, `gl: GL 4.6 (Compatibility Profile) …, renderer zink …` (compatibility, whatever the program asked), `libGL (Toontown-Rewritten-NX GLX shim): 1120 GL functions from the host, 0 missing` |
| pictures | `gl: frame 3 captured (1280x720) to /mnt/data/nx2-test/frames/<name>-3.png` for the four; each `TEST gl-… PASS`; the PNGs against the golden images (`tests/bench/lib/frames.py compare`; a GPU may round edges differently: a few tenths of a percent of pixels) |
| audio | `STAGE audio-out end rc=0`, `audio: audio out 48000 Hz, 2 channels …`, `TEST audio-tone PASS`; the stream's `audio: stream N closed, 0 underruns`; `TEST audio-stream PASS` (the source never ran dry) and `av: … 0 underruns (0 frames of silence), audio out ran dry 0 times` (the guest never starved the host, and the host never starved audout) |
| input | `input: pad, touch screen, USB keyboard and mouse, Joy-Con 2 mouse (Nmouse)` (or why not); `input-echo` lines `event KeyPress …`, `event ButtonPress …`, `event MotionNotify …` for what you did; `STAGE input-keyboard end rc=0` and `event KeyPress e e` … for `echo`; `TEST input-echo PASS` |
| loop | `mini-loop: N frames in 60.0 s: F fps …`, `… GL calls per frame; one host call … us …`, input latency: **the interpreter-mode baseline for Phase 10** |
| budgets | kernel blocks well under 8,000 and code mappings under 512 after each program; no `0xce01`, no RO refusal |
| C1 | if the process ends, the last `STAGE`/`TEST … begin` line names where |

Not run (your standing decision, handheld only): **dock and undock** while
the loop runs (the criterion is recorded as not run). Optional extra, if you
want: put `{"resolution": "1920x1080"}` in `data/display.json` (or deploy
with `make deploy-display DISPLAY=1920x1080`) and repeat step 4.1 only.

## Sign-off

| Item | Result | Initials |
|---|---|---|
| Four pictures as described (photo or files) | | |
| Tone heard; five minutes of tones without gaps | | |
| Pad, sticks | | |
| Touch | | |
| Joy-Con 2 mouse | | |
| USB keyboard / USB mouse (or "none attached") | | |
| Software keyboard: `echo` arrived | | |
| Spinning cubes ran a minute | | |
| `list.txt` deleted afterwards | | |
