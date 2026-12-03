# 0019 — The last-session record, the report, and the game log switch

Date: 2026-12-02. Status: accepted (Phase 9). Inputs: work items 1 and 5 of
`prompts/phase-09-first-boot.md`, C1, ADR 0013 (the UI's `ui.json`).

## Context

A fault ends the process without a word (C1); HOME's close and the power
button end it too. The next start must say how far the previous one got and
offer a report a person can send. Separately, the engine's stdout and stderr
are the guest's after the handoff: the prompt wants them in the log only
when the user turns on "game log", and always filtered.

## Decisions

1. **A record file, `data/last-session.json`** (`runtime/ext/session.c`),
   rewritten at each stage the session first reaches: `start`, `login` (the
   adapter's new `stage` message, sent when the launcher calls the patcher:
   it does so only after the login API said yes), `patch` (the `handoff`
   message: the patcher is done), `handoff` (the exec after it), `window`
   (the engine's context made current on the window), `frame` (its first
   swap), `network` (its first packet out, from gx's NAT, patch 0017). At the
   end, `"ended": true` and the exit code; the console writes
   `SESSION_EXIT_CLOSED` when the system closed the app while the game ran.
   Each write goes to a new file that replaces the old one.
2. **The next start reads it before writing its own.** Silent, closed, or a
   non-zero exit: the login UI opens on a "The last session" screen (in
   words: how it ended and after which stage, and the build), with **Save a
   report** and **Continue**. A clean end shows nothing.
3. **The report** is `logs/report-N.txt`: the record and the previous
   session's lines of `runtime.log` (from the offset the record holds to this
   session's), passed through the redaction filter again. It stays on the
   card until the user shares it; the screen says so and says what was
   removed.
4. **The game log switch** is the UI's existing "Keep the game's log"
   (`ui.json` `game_log`), read at start and again at the handoff. After the
   handoff, lines of fd 1 and 2 reach the log only with it on, and always
   through the filter (they are counted otherwise). The test list's verdicts
   still see every line.
5. **The bench does the same with `-R`** (record and `ui.json` in the folder
   on `/mnt/data`) and can send its log to a log server with `-S`, so the
   cookie test covers the TCP sink too.

## Consequences

- A few small writes to the card per session.
- The game log is **on by default** (the owner's decision of 2026-12-02,
  amending this record, which first had it off): a crash report holds the
  engine's own lines too, redacted, unless the user turned it off. The
  engine's raw `game/logs/` file, with the login token in clear, still
  stays in memory (ADR 0018). A `ui.json` written before the change keeps
  the "off" it saved: the setting is the player's once saved.
