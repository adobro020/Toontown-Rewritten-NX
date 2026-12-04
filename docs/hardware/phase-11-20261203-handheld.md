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

## Run 2 (2026-12-04, handheld)

Build with the game's log copy (PR #53) and no master password (ADR 0026),
NRO `35897e78…`. The owner's account, one login. Log
`build/console-logs/20261204-001558/runtime.log` (the last session in it;
not committed). `tools/scan-logs.sh`: `nothing found in 5 file(s)`.

**The same failure at the same point.** The copy of the game's own log
worked (`gx: the game's log ttr-261204_051233_100.log: 7673 bytes, through
the filter`), but **the engine writes no traceback there either**: only
`Handling Python exception.`

| s | What |
|---|---|
| 64.2 | `Login successful!` |
| 64.6 | the handoff (`execve /usr/bin/box64`) |
| 94.5 | the GLX window |
| 95.5 | `Using gameServer from launcher: gameserver.toontownrewritten.com:7198` |
| 102.4 | `successfully synced: 53522.885ms` |
| 103.06 | `downloading stream https://toontownrewritten.com/api/status` |
| 103.16 | **`Handling Python exception.`**, `Entering Panic.` |
| 169.4 | `Successfully connected to s://…:7198` |
| 170.95 | **code 122**, the cookie refused (1.6 s after connecting) |
| 180.4 | `Exiting cleanly`, exit 19 |

What it settles:

- **The engine had not connected to the game server before the panic.**
  At the panic it was in `loginOff` and said `Last heartbeat from server
  was received 29.0684 seconds ago` and `Connection to server was active
  for 0:00:29.068434`: the same 29 s, the time since it started, not a
  connection. The network heartbeats agree: frames to the kernel stayed at
  49 from 70.2 s to 95.6 s (no packet at all), and the first connection to
  port 7198 is the one at 169.4 s. So the refused cookie was **used once**,
  105 s after the login.
- **The status download failed within 0.1 s**, after a few packets (frames
  to the kernel 49 → 61 between 95.6 s and 105.6 s, under 1 KB in). That is
  quick enough for a name lookup that failed, a refused connection, or a
  TLS handshake the engine itself gave up on (for example, no certificate
  authority where its OpenSSL looks).

Not settled: why the cookie was refused, and why the status download
raised. Two candidates for the cookie: a lifetime shorter than the time the
engine takes to start under Box64 (43 s in run 1, 105 s in run 2; a PC
takes a few seconds), or something in the panic's path. The 53.5 s "synced"
figure is unexplained.

## Next run (the network diagnostic build)

The build of PR "a line per connection" (gx patches 0020 and 0021, adapter
0.7.1). Same steps, one login. In the log, after `TEST play begin`:

- `nx2-adapter: clock: the login server says … this console …: the console
  is N s ahead of / behind the server`: whether the console's clock is off.
- `gx: nat: dns: asks for …` and `gx: nat: dns: <name> (A): <addresses>, in
  N ms`: every name the launcher and the engine look up, and the answer.
- `gx: nat: tcp N: to <address>:<port>` when a connection opens and `gx:
  nat: tcp N (<server name>): <how it ended> after N ms …; connected in …,
  sent … B (TLS: …), got … B (TLS: …)` when it ends: for the status page,
  whether it connected, whether the server answered the handshake and who
  hung up; for the game server, when the cookie went out (its first bytes)
  relative to the login.
- `gx: certificates: open|stat|access <path>: found | not there`: where the
  engine's OpenSSL looks for certificate authorities, and whether they are
  in the root.
