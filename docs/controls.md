# Controls: the controller profile and the display setting

Phase 8, ADR 0017. The console turns the pad into the keyboard and mouse the
game expects; touch, a Joy-Con 2 in mouse mode, and USB keyboards and mice
work as themselves. This page is the format of the two files a player may
put on the SD card, and the defaults when they are absent.

## `sdmc:/switch/Toontown-Rewritten-NX/data/controls.json`

```json
{
  "format": "Toontown-Rewritten-NX-controls",
  "version": 1,
  "name": "my profile",
  "buttons": {
    "A": "key:Control_L", "B": "key:Delete", "X": "keyboard", "Y": "key:Return",
    "L": "key:Prior", "R": "key:Next", "ZL": "mouse:3", "ZR": "mouse:1",
    "Plus": "key:Escape", "Minus": "key:Tab", "LStick": "key:Shift_L", "RStick": "mouse:2",
    "Up": "key:Up", "Down": "key:Down", "Left": "key:Left", "Right": "key:Right"
  },
  "left_stick": { "as": "keys", "up": "Up", "down": "Down", "left": "Left", "right": "Right",
                  "threshold": 0.5 },
  "right_stick": { "as": "pointer", "speed": 900, "deadzone": 0.15 }
}
```

- `buttons`: one action per pad button (`A`, `B`, `X`, `Y`, `L`, `R`, `ZL`,
  `ZR`, `Plus`, `Minus`, `LStick`, `RStick`, `Up`, `Down`, `Left`, `Right`;
  a button left out does nothing):
  - `key:<name>`: a key, by its X key symbol name: `a`-`z`, `0`-`9`,
    `space`, `Return`, `Escape`, `Tab`, `BackSpace`, `Delete`, `Insert`,
    `Home`, `End`, `Prior` (Page Up), `Next` (Page Down), `Up`, `Down`,
    `Left`, `Right`, `F1`-`F12`, `Shift_L`, `Control_L`, `Alt_L`, and the
    rest of `guest/shims/x11/keysyms.h`;
  - `mouse:<n>`: a mouse button, 1 left, 2 middle, 3 right, 4 and 5 the
    wheel up and down;
  - `keyboard`: opens the console's software keyboard; what is typed
    reaches the game as key presses (for chat). Never logged;
  - `none`.
- `left_stick` (`"as": "keys"`): four keys, pressed when the stick passes
  `threshold` (0 to 1) of its travel, released below half of it.
- `right_stick` (`"as": "pointer"`): moves the pointer, `speed` pixels a
  second at full tilt, nothing inside `deadzone`.
- HOME and the power button are always the system's.

A file that does not parse, or names an unknown key or action, is reported
in `logs/runtime.log` ("the profile on the card is not one") and the
built-in profile is used.

## The built-in profile (provisional)

The table above is the built-in profile. It is **provisional**: the game's
own default key bindings have not been read from its options screen yet
(ADR 0017; the owner's to do with their account). It follows the commonly
documented defaults: arrows to move, Control to jump, Delete to throw,
Escape for the options.

| Pad | Does |
|---|---|
| Left stick, + pad | arrow keys (walk, turn) |
| A | Control (jump) |
| B | Delete (throw) |
| X | software keyboard (chat) |
| Y | Return |
| L, R | Page Up, Page Down |
| ZR, ZL | left, right mouse button |
| Right stick | the pointer |
| Right stick press | middle mouse button |
| Left stick press | Shift |
| + | Escape (options) |
| − | Tab |
| Touch screen | the pointer; a touch is a left click where it lands |

## `sdmc:/switch/Toontown-Rewritten-NX/data/display.json`

```json
{ "resolution": "1280x720" }
```

`"1280x720"` (the default), `"1920x1080"`, or `"auto"`: 1280×720 handheld
and 1920×1080 docked; a dock or undock then reaches the game as a change of
the screen's size (as X11 reports it). The console scales the picture to
its screen or the TV either way.
