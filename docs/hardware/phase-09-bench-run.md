# Phase 9 bench run sheet — the whole start with the real game, on the Mac

For the project's owner. This is the **rehearsal** before the console: the
same build of the runtime, the adapter, the unmodified launcher, our Box64
(interpreter only) and the shims, in `docker/bench-arm64` on the Mac, in
**nx2-like mode** (the console's limits: the card's file modes, no shared
memory, no writable-and-executable memory, the console's mapping and record
budgets). Failures here are visible; on the console they are silent (C1).

What you see:

- the **login UI in a window on the Mac** (the console's screens, drawn by
  `host/gui/mock`): you log in with **your own account**, typing your own
  username and password (and a ToonGuard or authenticator code if your
  account asks). Nobody else types them, and nothing logs in automatically;
- the launcher's own update, which downloads what is missing of the game
  into a **Docker volume** on the Mac (`ttr-nx2-p9game`, about 600 MB used
  now; it never goes into the repository);
- the handoff, then **TTREngine's window in a browser** at
  <http://127.0.0.1:8099/>, about 10 pictures a second, with the browser's
  keyboard and mouse going back to the game (`gx-bench -V`,
  `runtime/host/bench_view.c`). The view only listens on the Mac's own
  address.

**One login for the whole run.** If something fails after the login, stop
and send the log; do not log in again and again (rule 5).

**Time: about 30 to 45 minutes**, most of it waiting: the engine starts in
about **2½ minutes** under the interpreter on the bench before its first
window, and loading a playground takes minutes too. The picture in the
browser is only 10 frames a second by design; the game itself draws faster
(about 43 frames a second at the title screen on the bench).

## Before you start

- Colima running: `colima status`, or `colima start --vz-rosetta`.
- About 3 GB free on the Mac (the game volume grows to the full install,
  plus the images).
- A browser on the Mac (Safari or Chrome).
- Your account's details at hand. If your account uses ToonGuard, the email
  with the code arrives during the login.

## 1. Build (Mac, in the repository)

```bash
make bench-build rootfs x86-tests
```

It ends with the root image's `sha256:` line. Note the commit:
`git rev-parse --short=12 HEAD`.

## 2. Start

```bash
make bench-play
```

(`MODE=plain` for the plain bench if nx2-like mode fails and you want to
tell the two apart.) The terminal says where the log is and where the
game's window will be. A window titled **TTR NX2 (unofficial) - Mac mock**
opens with the login screen: **this window, not the browser, is where you
log in**. It is not brought to the front: it may open behind other windows
or on another desktop. Cmd-Tab to `ttr-nx2-gui` (or Mission Control) to
find it.

Before logging in, check **Settings → Keep the game's log** says **On**
(the default since your decision of 2026-12-02; tap it if it says Off). The engine's own
lines then reach the log, through the redaction filter: its
`Successful login:` line arrives as `[REDACTED]`. The engine's own log
file (`game/logs/`, with the token in clear) still stays in memory.

## 3. Log in and update (the UI window)

1. Type your username and password; **Play**. If asked, the ToonGuard or
   authenticator code.
2. The update screen counts what it downloads (issue #27: note whether the
   numbers and the bar move steadily). The first run downloads what is
   missing; later runs check and go on.
3. The UI says the game is starting, then its window turns black (it has
   let go of the screen, as on the console): the game is in the browser from
   here. Leave the black window open; it closes when the runtime ends.

## 4. The game (the browser)

1. Open <http://127.0.0.1:8099/>. Until the engine's first window the page
   says "No picture yet" (about 2½ minutes after the update); if it says
   "The bench is not running", `make bench-play` has stopped.
2. **Click the picture once** so keyboard and mouse go to the game. The
   mouse is the game's mouse; the arrow keys walk; Ctrl jumps; Enter opens
   the chat.
3. The title, then **Play**, then the **toon selection**: take a picture
   (open <http://127.0.0.1:8099/frame.jpg> in a new tab and save it). Keep
   it with the log (see "Send back").
4. Pick a toon and wait for the **playground** (minutes). Take a picture.
5. Walk a little with the arrow keys; open and close the chat; a few
   minutes are enough here (the fifteen minutes are the console's).
   Optional: the game's **Options → Controls** page lists its own keys
   (ADR 0017's profile is still provisional: a picture of that page helps),
   and its screenshot key: press it once and note whether the game says it
   saved one (it lands in the game's folder, which is the card on the
   console).
6. **Quit from the game's own menu** (the book icon → the options page →
   Quit, or the Escape key's menu, as TTR offers it). The terminal says
   `bench_play: the runtime exited 0` and the black UI window closes.

If the picture stops changing for more than **10 minutes** while loading,
call it a hang: press Ctrl-C in the terminal (once: the runtime writes its
report to the log, then stops).

## 5. Send back

1. Scan the logs first (nothing in them should hold your password, the
   cookie or the game's login token; this checks):

   ```bash
   tools/scan-logs.sh --ask build/bench-play/logs build/bench-play/data
   ```

   At the hidden prompt, type your username, then your password, then an
   empty line. It says `nothing found` or lists file and line (never the
   value). If it finds something, do not share the logs: send its output.
2. Send `build/bench-play/logs/gx.log` and `build/bench-play/data/ui.log`
   (or commit them under
   `docs/hardware/runs/phase-09-bench-<date>/` on the phase branch), and
   say how far the run got.
3. The pictures go with the log (your decision of 2026-12-02: screenshots
   of the game's screens may be committed under `docs/hardware/`). They
   should show no account name or email; toon names are fine.

## What I look for in the log

- `gx: last-session record` and the stages: `login`, `patch`, `handoff`,
  `window`, `frame`, `network`, then `ended` with code 0;
- no `Unsupported Syscall`, no `not found in lib`, no `Unimplemented`
  (Box64), no `shim: ... not implemented`;
- the budgets at exit (`gx: budgets at exit: ...`, or `when stopped` after
  Ctrl-C) and the frame counts, for `docs/perf/engine.md`;
- `Successful login: [REDACTED]` (the game log is on), and never a value.

## If something goes wrong

- **The UI says the login failed**: check the account on TTR's website; do
  not retry more than once.
- **No picture after 5 minutes** and the terminal shows nothing new: Ctrl-C
  and send the log.
- **The browser page does not load**: the view starts with the runtime;
  check nothing else uses port 8099 (`lsof -i :8099`).
- **The engine says it was started without the launcher** ("please log in
  using the launcher"): the handoff lost the cookie. Send the log.
- **Anything that looks like an integrity or environment check** refusing
  to start: stop there and tell me; it is not to be worked around (the
  phase prompt; gate G8).
