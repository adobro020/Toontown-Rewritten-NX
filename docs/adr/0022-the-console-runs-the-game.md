# 0022 — The console's default list is the game

Date: 2026-12-02. Status: accepted (Phase 9). Inputs: work item 1 of
`prompts/phase-09-first-boot.md`, `runtime/ext/runlist.c`.

## Context

Until Phase 8 the image's `/etc/console.txt` was a test list (Phase 6's:
the login UI against the fake API and the stub engine). Phase 9 starts the
real game.

## Decision

- `/etc/console.txt` (and `/etc/console-play.txt`) is one entry, `play`: the
  login UI drives the adapter against TTR's real login API, the patcher
  installs into `game/`, and the handoff execs `/usr/bin/box64` with
  `/mnt/game/TTREngine` (the adapter's default `NX2_ENGINE_EXEC`, which was
  wrong before: `/opt/box64/bin/box64`).
- An entry named `play` is the game, not a test: its exit code alone is its
  verdict, and its output is never read for `PASS` or `FAIL`.
- Earlier lists stay in the image: `console-gui.txt` (Phase 6),
  `console-flow.txt`, `console-x86_64.txt`, `console-display.txt`, picked by
  `data/nx2-test/list.txt`. `make deploy-play` writes "play" there so that an
  earlier phase's choice does not win.
- Box64's rc file has a `[TTREngine]` section (interpreter, log level 1):
  the place Phase 10 turns the recompiler on.

## Consequences

The image is still a debug build (the adapter keeps its test redirection,
unused by this list); `NX2_BUILD=release` stays Phase 11's.
