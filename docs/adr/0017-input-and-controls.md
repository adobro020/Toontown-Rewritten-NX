# 0017 — Input: an X11 shim fed by the host, a controller profile in JSON

Date: 2026-12-01. Status: accepted (Phase 8); the default bindings are
**provisional** until the owner reads the game's own (below). Inputs:
`prompts/phase-08-display-audio-input.md` (decision 3, work items 1, 4, 6),
`docs/recon/engine-91bff107.md` §3 and §5 (X11 and input),
`docs/hardware/probe-summary.md` (Input), STATUS question 16, Box64
`wrapped/wrappedlibx11.c` at v0.4.4.

## Context

The game is played with keyboard and mouse. Panda3D's X11 window reads key
events (`XLookupKeysym` for the key, `Xutf8LookupString` with an input
context for text), pointer motion and buttons, and the window's
`ConfigureNotify`; it opens `libXcursor`, `libXi`, `libXrandr` and
`libXxf86dga` at run time (the last fails in the reference run and the
engine carries on). The console has a pad, a touch screen, Joy-Con 2 mouse
mode, and USB keyboards and mice; the software keyboard for text. HOME and
sleep stop the process silently (Budgets item 7).

## Decisions

1. **The X11 shim is Xlib without a server** (`guest/shims/x11`): one
   display, one screen the console's size, every window fills it (asked to
   move or resize, it answers with a `ConfigureNotify` of the screen's
   size, as a full-screen window manager would). The `Display` is Xlib's
   own structure (`Xlibint.h`): programs read it through Xlib's macros and
   Box64 reads some of its hooks. `_XLockMutex_fn` and `_XUnlockMutex_fn`
   exist because Box64 dereferences them at load. Drawing, fonts,
   selections answer as Xlib does when nothing happens, logged once.
   `XQueryExtension` says yes to GLX, RANDR and XKEYBOARD only: no XInput
   or DGA, so the core events carry everything.
2. **Events are made by the host's input service** (`host/bridge/input.c`),
   read by the shim whenever the program looks at its queue
   (`NX2HOST_INPUT_POLL`, up to 64 at a time). Keys travel as X key
   symbols; the shim gives each the key of a US keyboard (Xorg's evdev
   numbering), with Shift for a shifted symbol, and spare keys for symbols
   no key types (text). The pointer is kept by the host: absolute sources
   place it, relative ones move it.
3. **Sources** (`runtime/host/nx_av.c`, 120 Hz): the pad through the
   profile; touch as an absolute pointer, a touch pressing button 1 where
   it lands and releasing it when lifted; the Joy-Con 2 mouse through
   libounce's Nmouse, the merged pointer's samples **with delta**
   (`hidGetNmouseStatesWithDelta`; Phase 1 read positions only, which
   stayed 0: question 16), used when the sensor tracked (flags bit 1); USB
   mouse (movement, three buttons, wheel as buttons 4 and 5) and keyboard
   (usage codes to key symbols). The bench's source is a script through
   the same service and profile (`bench_av.c`).
4. **Text**: the profile's "keyboard" button opens the system's software
   keyboard; what is typed arrives as key presses and releases (Latin-1 as
   itself, the rest as Unicode key symbols). It is never logged.
5. **The controller profile is JSON** (`docs/controls.md`): each of the
   pad's 16 buttons does one action (`key:<keysym>`, `mouse:<1-7>`,
   `keyboard`, `none`); the left stick is four keys with a threshold and
   hysteresis; the right stick moves the pointer (`speed`, `deadzone`).
   The card's `data/controls.json` replaces the built-in profile; a file
   that does not parse is logged and the built-in one used.
6. **Display modes** (`data/display.json`): the game renders at 1280×720
   (default) or 1920×1080, or `"auto"`: 1280×720 handheld and 1920×1080
   docked, with a dock or undock reported the way X11 would
   (`ConfigureNotify` to the windows, `RRScreenChangeNotify` to programs
   that selected it). XRandR lists both sizes and refuses to set another
   (the host chooses).
7. **HOME and sleep are the system's**: nothing passes them to the game.

## The default bindings: provisional

The prompt asks for the game's own default key bindings, read from its
options screen by the owner (a human with an account; never automated
here, rule 5). Not done yet: the built-in profile follows the commonly
documented defaults (arrow keys to move, Control to jump, Delete to throw,
Escape for the menu) and is marked "provisional" in its name. When the
owner sends the list, the profile is changed and this ADR updated.

## Consequences

- The bench's input echo test checks the whole chain in order: keys,
  Shift, the profile's pad button and stick, pointer and buttons, a mouse's
  movement, text with an accented letter and a shifted symbol, a mode
  change (`tests/guest/x86_64/display/input-echo.expect`).
- No relative pointer mode yet: Panda3D's comes from DGA, which is absent,
  so it falls back to an absolute pointer. The service has the mode
  (`NX2HOST_INPUT_SET` `relative`) for when Phase 9 shows it is needed.
- The pointer is not drawn by anyone yet: X has no server to draw a cursor
  and the shim does not draw one. The engine's cursor (Panda3D's own or an
  X cursor) is Phase 9's question, with the engine on the screen.
