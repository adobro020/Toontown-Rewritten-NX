# The first real game run on the console (2026-12-03, handheld)

Build `f0abc3d21871` (Phase 10's, banner "Phase 8 build", a stale label),
uploaded with `make deploy-play` (`list.txt` = `play`). Firmware 23.0.1,
kaiHEN 20261117.1. The owner's own account, one login. Log
`build/console-logs/20261203-235030/runtime.log` (not committed; it holds
earlier phases' runs too). `tools/scan-logs.sh`: `nothing found in 5 file(s)`.

## Verdict

**Login, update, the engine's start, its window, its first frame and the
connection to TTR's game server all worked on the console. The game server
then refused the play cookie** ("The accounts database rejected your
playcookie", code 122) and the engine quit cleanly when the owner closed it
(exit 19). No fault, no violation, every budget far from its limit.

## Times (seconds from the app's start)

| s | What |
|---|---|
| 48.7 | the login request (the launcher's own; one login in the session) |
| 54.1 | `Login successful!`; the game files already up to date |
| 54.5 | the handoff: `execve /usr/bin/box64 /mnt/game/TTREngine` (envc 18) |
| 85.0 | the engine's GLX window (30.5 s after the handoff; the bench: 40 s) |
| 86.0 | `Using gameServer from launcher: gameserver.toontownrewritten.com:7198` |
| 86.7 | the first frame |
| 93.8 | the engine asks `https://toontownrewritten.com/api/status` |
| 93.9 | **`Handling Python exception`, `Entering Panic`**, then `Lost connection to gameserver` |
| 95.2–97.0 | the engine connects to the game server (TLS, `Successfully connected`) |
| 98.6 | `Server is booting us out (122): The accounts database rejected your playcookie` |
| 190.8 | `Exiting cleanly` (the owner closed it), exit 19 |

The recompiler: one 64 MB JIT region, about 61,000 publishes in the first
minute of the engine (1.7 s in all), violations 0. Kernel blocks at most 667
of 8,000, code mappings at most 27 of 512. 140 frames in the 10 s around
the window, 527 in the next 10 s (the error screen).

## What is not known yet

- **The Python exception.** The engine writes its traceback to its own log
  file, which is kept in memory (ADR 0018) and was gone at exit. From the
  next build the host copies that file, filtered, into the runtime log
  (`enginelogs_dump`).
- **Why the cookie was refused.** The cookie was used 43 s after the login,
  well within the 15 minutes an unofficial write-up gives it. The bench's
  engine test checks the cookie reaches the engine byte for byte under
  Box64 (`game_server.cookies == [fake cookie]`), so damage on the way is
  unlikely. The engine's messages suggest a connection existed before the
  panic (`Connection to server was active for 0:00:29.8`), which would make
  the reconnect a second use of a one-use cookie. The NAT's 10-second
  counters saw no connection to port 7198 before 95 s, but a short one
  could fall between them. The traceback should settle it.

## Next run

The build with the log copy (and no master password, ADR 0026), one login,
the same steps. Then `make logs`, `tools/scan-logs.sh`, and the
`[game log …]` lines after `TEST play`.
