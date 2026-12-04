# 0018 — The SD card's file modes, and the engine's logs/ in memory

Date: 2026-12-02. Status: accepted (Phase 9). Inputs: work item 2 of
`prompts/phase-09-first-boot.md`, STATUS question 9, `docs/recon/engine-91bff107.md`,
Box64 `src/core.c` at v0.4.4, `third_party/chromium-nx/gx/hostfs_nx.c`.

## Context

What the engine does beside itself was watched on the bench (TTREngine under
our Box64 on gx, offline, to the title screen): it reads its files, and writes
`logs/` (its log), `settings.json` and `resources/` (a cache) in its install
folder. Names are used as the patcher wrote them; nothing depends on case.
Screenshots (the game's screenshot key) were not taken offline: where they
go and whether they work on the card is for the owner's logged-in runs.

Two problems came out of it.

1. **Execute bits.** On the console the card is FAT32 or exFAT behind
   Horizon's fs service: no owners, no modes. `hostfs_nx.c` answered every
   file 0644 and ignored chmod. The launcher's `os.chmod()` before the start
   therefore cannot take, and Box64 refuses a program without an execute bit
   ("is not an executable file", `src/core.c:1261`). The game could never
   have started on the console; the bench, on a real Linux folder, hid it.
2. **The login token.** On logging in the engine writes
   `Successful login: <token>` to its own log in `logs/`. The card can be read
   by any homebrew; rule 4 says no secret reaches a file; rule 2 says the
   engine is not changed.

## Decisions

1. **Files on the card are 0755, folders 0755** (`runtime/ext/cardfs.h`, gx
   patch 0016), as Linux's vfat shows them by default. Nothing on the card
   is ever run as an aarch64 program: the adapter execs only the image's
   programs (Box64), never a file under `data/`, `game/` or `cache/`.
2. **The bench's nx2-like mode models the card** (`hostfs_posix.c`): the
   same fixed modes, chmod and chown ignored. The engine test
   (`tests/engine`) checks in nx2-like mode that the launcher's chmod did not
   reach the file and Box64 ran it anyway.
3. **`game/logs/` is a tmpfs inside the kernel** (`runtime/ext/enginelogs.c`,
   16 MB, both hosts), mounted over the folder at start. The engine's log
   never reaches the card. An exit-time scrub was rejected: a fault ends the
   process silently (C1) and would leave the file.
4. **The token is a key of the redaction filter** (`successful login`, value
   to the end of the line) for the engine's stdout, which reaches the host
   log when the player keeps the game's log (ADR 0019).

## Consequences

- The engine's own log is gone when the process ends. Its stdout, filtered,
  is the game log (ADR 0019).
- **Amended 2026-12-03 (Phase 11):** after the engine exits normally, the
  host copies every file of `game/logs/` into its own log, a line at a time
  as `[game log <file>] …`, through the same redaction filter as the
  engine's stdout, only when the game log is on (`enginelogs_dump`, at most
  the first 256 KB and the last 768 KB of each file). The engine writes its
  Python tracebacks only there: the first console run with a real login
  showed `Handling Python exception` on stdout and nothing more. The file
  never reaches the card's `game/` folder; a fault (C1) still loses it. The
  bench's engine test checks the copy, with the token and the cookie
  redacted.
- 16 MB of kernel memory at most, used only as the engine writes. A longer
  session than that fills the tmpfs; the engine then fails its log writes,
  which Panda3D ignores. To be watched in Phase 11's long runs.
- `settings.json` and `resources/` stay on the card: they hold no secret
  (checked on the bench run; the human's real-account run is the final
  word, Phase 9 checklist).
