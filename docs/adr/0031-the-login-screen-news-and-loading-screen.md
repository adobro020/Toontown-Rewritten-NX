# 0031 — A drawn login screen, the game's news, and a loading screen

Date: 2026-12-07. Status: **accepted** (the owner's request and decisions
of 2026-12-07). Waives, for these two things only, rules 5 and 8 of
`CLAUDE.md`; to be looked at again before any public release (gate G8).

## Context

The owner asked for a login screen as close as possible to the official
launcher's (a chalkboard of news on the left, a television with a green
screen on the right, username, password, Remember Me, a big GO), with no
first-run notice and no "starting the launcher" screen; the game's real
news, from the API the official launcher uses; the username and password
filled in next time; and, instead of the black screen while the game
loads, its log and Box64's progress line by line on the green screen.

Two rules stood in the way: rule 8 (no TTR artwork or look-alike assets)
and rule 5 (only the endpoints Simple TTR Launcher uses; it shows no news).
The owner answered: "As close as possible, ignore rule 8"; news "every time
it starts, ignore rule 5"; Box64's progress as "a count line twice a
second".

## Options

1. Keep the Phase 6 screens; add a news panel only.
2. A login screen drawn from the official layout, with original shapes
   (no copied image, logo, font or character), news from TTR's public news
   API once per start, and a loading screen that holds the display until
   the game asks for it.
3. The same with TTR's own images. Not considered: copying their artwork
   is not ours to do, waiver or not.

## Decision

**Option 2.**

- **The look** (`host/gui/ui_art.c`, `ui_screens.c`): vector shapes filled
  with smooth edges and gradients (stb_truetype's rasteriser), drawn once
  per canvas size and kept. The layout follows the official launcher's: gold frame,
  chalkboard on an easel, a television with knobs and a speaker, a desk
  with the form and a red GO, a light bulb, gears, cables. Nothing is
  traced or copied; there is no character. "Toontown-Rewritten-NX" keeps its
  "unofficial" tag on the screen.
- **No notice, no starting screen**: the login screen is the first; its
  television says the launcher is starting. What the notice said is in
  Settings ("How saved passwords are kept"), About, and the README.
- **The form** answers the launcher's own prompts. GO turns it into
  upstream's commands (`set_setting use-stored-accounts`, `add_account` or
  `change_password`, `remove_account`, `play` with `account`); Remember Me
  is upstream's saved account (ADR 0026's scrambled file), on by default.
  The launcher source is untouched (rule 3). A password typed into the
  form waits in memory for GO (registered with the log filter first, dots
  only on screen, wiped when sent, changed, or at the handoff): the one
  place a secret is held rather than sent at once.
- **The news** (`guest/adapter/nx2_news.py`): `GET
  https://www.toontownrewritten.com/api/news` once per start, from a
  daemon thread with a 10 s timeout, never retried; the last post is kept
  in `cache/news.json` and shown first. The protocol's `news` message.
- **The loading screen**: the UI answers the handoff once the screen is
  up and stays (the form greyed) while the game loads. The television
  shows the host log as it is written: a tap of the last 64 lines after the
  redaction filter (`log_tap_read`, rule 4 as for every sink), and twice
  a second Box64's count of code published to the JIT regions (one
  publish per translated block, plus a few that link blocks; its bytes).
  The game's first GL call (its X display opening) asks for the screen
  (`nx_av.c`): the UI releases everything as before, then the game's EGL
  starts. If the game exits with an error first, its last lines stay up
  until a button closes the app.

## Consequences

- One request per start to TTR's website that upstream does not make
  (rule 5 waived); with the test redirect on, it goes to the fake server.
- Assets look like a third party's design (rule 8 waived). Before the
  repository or a release is public (G8), this needs the owner's decision
  again.
- The UI's memory (fonts, two framebuffers, the drawn scene, its thread's
  8 MB stack) is held while the game loads, not given back before it
  starts. It is given back when the game opens its window. Phase 11's
  memory numbers have to be measured again on the console. **Pending
  hardware.**
- The handoff is answered earlier. A game that faults (C1) still ends the
  process without a word. Only a clean exit with an error code leaves
  its lines on screen.
- Tests: scenarios 02–24 (form, news, loading, game stopped), the flow
  tests with Remember Me on and off, the log tap's unit test, an adapter
  test for the news. `news` is a passive message for the test drivers.
