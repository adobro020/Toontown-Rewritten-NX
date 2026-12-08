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

## Run 3 (2026-12-04, handheld): the network diagnostic build

Build `4750932df147` (gx patches 0020, 0021; adapter 0.7.1), NRO
`ad880d41…`. The owner's account, one login. Log
`build/console-logs/20261204-005043/runtime.log` (not committed).
`tools/scan-logs.sh`: `nothing found in 5 file(s)`. The same failure: panic
at the status download, then code 122, exit 19.

| s | What |
|---|---|
| 142.9–149.1 | the login: three TLS connections (`www`, `www`, `cdn.toontownrewritten.com`), all normal |
| 143.3 | `clock: the login server says 05:48:54 UTC, this console 05:48:00.9 UTC: the console is 53.5 s behind the server` |
| 149.1 | `Login successful!`; 149.5 the handoff |
| 156.5–177.8 | the engine's LibreSSL looks for `/builds/mirai/thirdparty/build/libressl/etc/ssl/cert.pem` and `…/certs/<hash>.0`: **not there** |
| 179.0–184.1 | DNS for `gameserver.toontownrewritten.com`: one address |
| 186.3–189.0 | the engine asks `time3.google.com` over NTP (UDP 123) twice |
| 191.01 | `successfully synced: 53323.094ms` |
| 191.43 | `downloading stream https://toontownrewritten.com/api/status` |
| 191.53 | DNS answer for `toontownrewritten.com` (A) |
| **191.54** | **`Handling Python exception`, `Entering Panic`**: before any TCP connection for the status page |
| 191.60–191.95 | the status page's connection anyway: TLS handshake, the request, 3.9 KB back; normal |
| 193.12 | `tcp 16: to <game server>:7198` (the first and only connection to it; TLS, the name "pre-approved") |
| 196.51 | **code 122**, the cookie refused; 47 s after the login, its first use |
| 219.2 | `Exiting cleanly`, exit 19 |

What it settles:

- **The console's clock is 53 s slow.** The adapter measured it against
  the login server's Date header (53.5 s ± 0.7 s), and the engine measured
  the same thing itself over NTP: its `successfully synced: 53323 ms`
  (also 52.7 s and 53.5 s in runs 1 and 2) is this offset, not a duration.
- **The Python exception is not a failed download.** It is raised before
  the status page's connection opens, and that connection then completes
  normally. Nor is it a certificate problem with that page.
- **The play cookie is used once**, 47 s after the login, and refused.
- The engine's LibreSSL finds no certificate authorities (its build's own
  path, absent from the root). The game server's certificate is accepted
  by name ("pre-approved") and the status page completed, so this did not
  cause the failure; it may matter elsewhere.

Not settled: what raises, and why the cookie is refused. Candidates: the
clock (the exception comes half a second after the engine finds the 53 s
offset), a cookie lifetime shorter than the engine's start under Box64, or
the panic itself.

## Next run

Set the console's clock right, without changing anything else: System
Settings, Date and Time, "Synchronize Clock via Internet" on (or the
time set by hand to match a phone to the second). Then the same steps, one
login. The adapter's clock line should read within a second or two, and
the engine's `successfully synced` should be small. If the panic and code
122 go away, the clock was the cause.

## Run 4 (2026-12-04, handheld): the clock set right

The same build, the console's clock set right by the owner. Log
`build/console-logs/20261204-011549/runtime.log` (not committed).
`tools/scan-logs.sh`: `nothing found in 5 file(s)`.

- **The clock is right now**: `the console is 0.4 s ahead of the server`;
  the engine's own NTP: `successfully synced: -620.624ms`.
- **The panic is unchanged**: `downloading stream …/api/status` at 100.36 s,
  `Handling Python exception` and `Entering Panic` at 100.47 s, before the
  DNS answer for the status page, and this time *before* the engine's time
  sync (103.2 s). The clock was not its cause.
- **Code 122 unchanged**: the first and only connection to the game server
  at 134.9 s (80 s after the login), refused at 138.3 s.

**The panic also happens on the bench.** The real engine's offline
title-screen run of Phase 10 (`build/p10/engine-nx2like/gx.log`: placeholder
cookie, unreachable game server) has the same three lines at the same
point, 0.07 s apart. So it reproduces without the console, a login or the
game server, and can be found on the bench. Whether the refused cookie is a
consequence of the panic is the next question once its cause is known.

## The panic's cause, found on the bench (2026-12-05)

**gx answered `rt_sigaction`, `rt_sigprocmask` and `sigaltstack` with 0 and
wrote nothing back.** A program that asks for the old action reads its own
uninitialised buffer instead. Box64's `sigaction()` converts its native
`struct sigaction` back for the x86 program, so the engine's Python read
stack garbage as "the current handler" of a signal. With the recompiler's
stack layout that garbage made it raise at the first download and panic.
The interpreter and plain Linux left different garbage there (Linux's
kernel always writes the old action), which is why neither panicked.

How it was found (offline bench runs, `--network none`, placeholder
cookie; logs under `build/diag/`, not committed):

- Recompiled code below the engine (Box64's bridges) or the engine's own
  code was enough to panic; Box64's own test mode found no mistranslation
  in either.
- Box64's rolling call log made the panic go away (3 of 3). Taking the log
  apart, a bare 768 bytes of extra stack before each native call did too.
  A canary there saw no writes, so nothing overflowed: something read
  uninitialised stack.
- Zeroing the 4 KB below the stack pointer before each native call: no
  panic. Filling it with 0xA5: panic. Doing it for one hash bucket of
  function names at a time (4, then 16 buckets), then by name: **only
  `sigaction`** matters.
- `gx/gsys.c`: `case 134: case 135: case 132: return 0;`.

Fix: gx patch 0022 keeps each signal's action (arm64 layout: handler,
flags, restorer, 8-byte mask), each thread's mask and alternate stack, and
gives back the old values as Linux does. A new thread starts with its
creator's mask, and `execve` resets handled signals to the default and
keeps ignored ones (`runtime/ext/gexec.c`). Signals are still never
delivered (C9). New bench test `tests/bench/signals.c` (13 checks, plain
and nx2-like: `PASS`).

The real engine, offline, nx2-like, recompiler on, the rootfs's own Box64:
**no panic**, 120 s past `downloading stream`. Only the offline name lookup
error remains, which plain Linux shows too.

Whether code 122 (the refused cookie) followed from the panic is still
open: only a console run with a real login can tell.

## Next run (the signal fix)

Handheld, one login, from Toy Story: Retro Roundup! as before.

1. On the Mac, on this branch once it is merged (`main`): `make nro`
   (ends with two `sha256` lines). Note `git rev-parse --short=12 HEAD`.
2. On the console, open Sphaira with its FTP server on (port 5000). On the Mac:

   ```bash
   make deploy-play
   ```

3. Close Sphaira and **close the game**. Start it again holding R,
   start **Toontown-Rewritten-NX (unofficial)**, log in as before and let the game
   start. Wait at the title screen for two minutes, then try to go on to
   the game (the Play button).
4. Close it as before, start the game holding R, open Sphaira with its FTP server on, and on
   the Mac: `make logs`.
5. Tell me in the chat what you saw: the title screen, whether a panic
   or error dialog appeared, and any code number.

What the log should show: `downloading stream …/api/status` with **no**
`Handling Python exception` or `Entering Panic` after it. If code 122
also goes away, the panic was its cause; if 122 stays, the cookie is the
next thing to find.

## Run 5 (2026-12-05, handheld): the signal fix

Build `4327ebc4bbf2` (`main` after #58: gx patch 0022), NRO sha256
`c4b0a4ad…`, rootfs `a2b1bfee…`, uploaded with `make deploy-play` over
Sphaira's FTP server. The owner's account, one login, two minutes at the
title, then Play. Log `build/console-logs/20261205-212526/runtime.log`
from its line 23615 (not committed). `tools/scan-logs.sh`: `nothing found
in 5 file(s)`.

| s | What |
|---|---|
| 37.8 | `clock: … the console is 58.1 s behind the server` (slow again) |
| 43.5 | `Login successful!`; the handoff |
| 77.7–85.3 | the engine's NTP: `successfully synced: 58163.076ms` (the same offset) |
| 82.9 | `downloading stream https://toontownrewritten.com/api/status`: **no `Handling Python exception`, no `Entering Panic`**, none in the whole run |
| 88.1 | the status page's connection, normal |
| 85–237 | the title screen, idle (the two minutes) |
| 237.8 | Play: `tcp 19: to <game server>:7198`, TLS, `Successfully connected` |
| 241.2 | **code 122**: `The accounts database rejected your playcookie`; 194 s after the login, its first use |
| 246.2 | `Exiting cleanly`, exit 19 |

Verdict:

- **The panic is fixed on the console.** Its first console run without it.
  The engine sat at the title for two and a half minutes and went on to
  the game server when asked.
- **Code 122 is not the panic's consequence.** It is unchanged without it.
  The game server takes the connection and refuses the cookie 1.6 s later.
- Neither the clock nor the cookie's age explains it on its own: run 4
  had the clock right and was refused 80 s after the login; run 3, 47 s.
  The console's clock is 58 s slow again in this run (the owner may want
  "Synchronize Clock via Internet" on).

Next: the cookie's path from the launcher to the engine, on the bench
with the fake API: what the launcher hands over, what reaches the
engine's environment, byte for byte, and what the engine sends the game
server with it (the fake API's cookie, never a real one).

## The cookie's path, checked on the bench (2026-12-07)

What can be checked without a real login:

- **The launcher logs in once.** Run 5's connections: one to the login
  API (`tcp 2`), then the patcher's mirror list (`tcp 4`, `www`) and its
  manifest (`tcp 6`, `cdn`), as upstream's `__check_update` does. No
  second login replaces the cookie.
- **The adapter does not touch the cookie.** It registers it as a secret
  (`nx2_secrets.register`), which changes only what the log sinks write
  (`host/platform/log.c`, the redactor); the value goes from upstream's
  `os.environ['TTR_PLAYCOOKIE']` to `os.execve(box64, …, env)` unchanged
  (`guest/adapter/nx2_shims.py`, `_handoff`).
- **It arrives byte for byte.** `tests/engine` (bench, plain and nx2-like)
  already has the x86-64 stand-in engine, started through gx, `execve`
  and our Box64, send the fake API's cookie to a stub game server, which
  compares it with what the API issued. The real engine reads the same
  environment: it logs `Using gameServer from launcher:` with the right
  name.
- **The cookie does not expire in under a minute.** Phase 2's logged-in
  reference run with the interpreter (stock Box64 on Linux, the same
  launcher) reached the game server minutes after its login, was accepted,
  and even reconnected later. The console's were refused 47 s, 80 s and
  194 s after their logins.
- **The real engine's own connection could not be observed.** On the bench
  (offline, a stand-in TLS server on the guest's `10.0.2.2`, a fake cookie,
  "press any key" scripted) it connects, then refuses the stand-in's
  certificate (`14 SSL invalid server certificate`): it checks the game
  server's certificate itself. Working around that check is out of scope,
  so what the engine sends with the cookie stays unseen.

What separates the run that worked (Phase 2: Linux, stock Box64) from the
ones that did not (the console: gx, LKL, our Box64 with its recompiler) is
then the runtime, and the bench has the same runtime. **Next: one logged-in
bench run, by the owner** (`docs/hardware/phase-09-bench-run.md`,
`make bench-play`, nx2-like). If the bench gets code 122 too, the cause is
in our runtime and can be split there (plain against nx2-like, the
recompiler against the interpreter) without the console. If the bench is
accepted, the cause is on the console's side (its network path or its
start), and the next console run is aimed at that.

## The engine's syscalls against gx's own answers (2026-12-07)

The owner skipped the logged-in bench run. Instead: the real engine on the
bench (offline, nx2-like, `gx-bench -t`), to its title screen and a
scripted key press, 80 s, about a million syscalls, 64 distinct. Failures:
only `openat` and `faccessat` with `ENOENT` (216, files that are not
there) and `readlinkat` with `ENOENT` or `EINVAL` (23 each). No `ENOSYS`.

Most calls go to LKL, a real kernel. gx answers these itself, and none is
of patch 0022's kind (success with nothing written): `getpid` (100),
`gettid`, `set_tid_address`, `set_robust_list`, `rseq` (`ENOSYS`, as
glibc expects without it), `futex`, `clone`, `prlimit64` (the stack
limit), `getrandom` (from the host), `sched_*`, `ptrace(PTRACE_TRACEME)`
(LKL: 0, once at 4.5 s). What differs from a PC is real kernel values:
`sysinfo` says 252 MB of memory (LKL's), `uname` is LKL's (Box64 shows
the engine `x86_64`).

So the runtime has no second wrong answer of the kind that caused the
panic, up to the title. What the engine sends with the cookie, and why the
server refuses it, still needs a logged-in run to split: the Mac bench
(`docs/hardware/phase-09-bench-run.md`) or the console.

## The logged-in bench run (2026-12-07, the owner's Mac)

`make bench-play`, nx2-like, the recompiler on, the same root image as
run 5 (`a2b1bfee…`). The owner's account, one login. Log
`build/bench-play/logs/gx.log` (not committed). `tools/scan-logs.sh`: one
finding, the username in `data/ui.log` (the Mac window logged what it
sent; fixed in #61). No password, cookie or token anywhere.

| s | What |
|---|---|
| 42.4 | `clock: … the console is 0.2 s ahead of the server` (the Mac's clock is right) |
| 43.6 | `Login successful!`; the handoff |
| 69.6 | the engine's first frame (26 s after the handoff) |
| 70.9 | the game server: `tcp 11`, TLS, `Successfully connected` at 71.0 |
| 72.0 | the engine's NTP: `successfully synced: -6.090ms` |
| 72.1 | **code 122**: `The accounts database rejected your playcookie`; 28 s after the login |
| 84.7 | `Exiting cleanly`, exit 19 |

**The bench refuses the cookie as the console does.** So the cause is not
the console (its network, its clock, its start time): it is in what the
bench and the console share. Ruled out on the way: the clock (right here),
the cookie's age (28 s), the panic (none).

What they share, against the reference run that was accepted on
2026-11-24 (Phase 2: Linux, stock Box64, the same launcher): gx and LKL,
our Box64 (patches, recompiler), the adapter and the guest environment.
And the date: something on TTR's side may have changed since then.

**Next: the Phase 2 reference run again, today** (`make human-run
MODE=dynarec`, `docs/recon/human-run.md`: Linux, stock Box64, the
unmodified launcher, no gx), one login. Accepted: the cause is in our
runtime, and the bench splits it further (plain against nx2-like, the
interpreter against the recompiler), one login each. Refused too: the
cause is outside the runtime (the launcher's login, or TTR's side).

## The reference run again (2026-12-07): accepted

`make human-run MODE=dynarec` (`docs/recon/human-run.md`): Linux in the
bench container, stock Box64 v0.4.4 with its recompiler, the unmodified
launcher, no gx. The owner's account, one login. Files in
`build/human-run/dynarec/` (not committed; the cookie and the token
redacted, 3 places). The engine's log: `Successfully connected`,
`Successful login: [REDACTED-LOGIN-TOKEN]`, `AvatarChooser.enter`,
`Exiting cleanly`.

**So TTR's side and the launcher's login are fine, and the refusal comes
from our runtime** (gx and LKL, our Box64, the adapter, nx2-like mode),
on the bench as on the console.

What was compared, without a value ever shown:

- **The cookie reaches the engine whole.** gx logs the size of `execve`'s
  strings: 553 bytes in every run (console and bench). Less the path, the
  arguments, the 16 other variables (389 bytes, listed on the bench) and
  `TTR_GAMESERVER` (53), `TTR_PLAYCOOKIE` holds 45 characters; the bench's
  cookie test passes 43 through gx, `execve` and Box64 byte for byte.
- **Nothing else uses it first.** The bench run's connections: the login
  API, the mirror list, the manifest, the engine's NTP and status page, and
  one connection to the game server.
- **The engine's own messages match** up to the refusal (fonts, display,
  the DC file, connect method). One difference: its NTP sync succeeds
  under gx (`-6.090ms`) and fails in the container (`Servname not supported
  for ai_socktype`, then "retrying sync in 15 minutes").

**What differs, and where this stops.** Phase 2's Linux trace
(`build/recon-run/strace-trace-ok/`, not committed) shows an engine thread,
about 4 s in, listing `/proc` and reading `/sys/class/dmi/id/product_uuid`
(EACCES there), `/sys/class/dmi/id/bios_vendor` (read), `/etc/machine-id`
and `/var/lib/dbus/machine-id` (absent): the machine's identity. Under gx
those answers come from LKL (no DMI, a `/proc` of kernel threads that does
not list the engine's own process). Whether that is why the game server
refuses the cookie is not shown. Finding out means studying what the
client checks and reports about the machine, and making gx answer those
questions differently would change the identity the game reports to TTR.
Both sit with gate G8 and the project's rule against working around the
client's checks: **stopped for the owner's decision**.

Splits that do not touch it, one login each, if wanted: `make bench-play`
with the interpreter (the recompiler off) and with `MODE=plain`. If both
still get code 122, the cause is in what gx and LKL answer, not in Box64's
translation.

## The bench in plain mode (2026-12-07): refused

`make bench-play MODE=plain` (no nx2-like limits: no budgets, no staged
JIT's rules, no card modes; the recompiler still on). The owner's account,
one login. Log `build/bench-play/logs/gx.log` (not committed).

| s | What |
|---|---|
| 26.2 | `clock: … the console is 0.1 s behind the server` |
| 27.2 | `Login successful!`; the handoff (`envc 18, 553 bytes of strings`, as every run) |
| 51.9 | the engine's first frame |
| 54.0 | the engine's NTP: `successfully synced: -10.117ms` |
| 173.7 | the game server: connected at 173.8 |
| 174.4 | **code 122**, `The accounts database rejected your playcookie`; 147 s after the login |

**The console's limits are not the cause.** What is left between this run
and the accepted reference run: gx and LKL (what they answer the engine),
our Box64 (its patches and the recompiler on gx), the adapter's
environment. The one split left that does not touch the machine's identity
is the interpreter (the recompiler off).

## The bench with the recompiler off (2026-12-07): refused

`make bench-play BOX64=interpreter` (nx2-like mode, Box64's interpreter
only: the engine's environment shows `BOX64_RCFILE=/etc/box64-interpreter.box64rc`
and `BOX64_DYNAREC=0`). The owner's account. Log
`build/bench-play-interp-20261207/logs/gx.log` (not committed; the secrets
scan: `nothing found in 5 file(s)`). It holds two sessions, one login each.

| Session | Login | Handoff | First frame | Game server | Code 122 |
|---|---|---|---|---|---|
| 1 | 10.4 s | `envc 19, 597 bytes of strings` | — | connected at 5886.2 s (the title left idle for 95 minutes) | **5936.7 s** |
| 2 | 14.1 s | `envc 19, 597 bytes of strings` | 152.9 s | connected at 183.9 s | **229.3 s**, 215 s after the login |

(19 variables and 597 bytes: the 18 and 553 of every earlier run plus
`BOX64_RCFILE`, 44 bytes.) Session 1's cookie was 95 minutes old when used,
so only session 2 counts as evidence; it is refused like every run.

**Box64's recompiler is not the cause.** With the nx2-like limits ruled out
by the plain-mode run, what is left between our runtime and the accepted
reference run:

1. **what gx and LKL answer the engine**, the machine identity among it
   (`/proc`, DMI, machine-id): gate G8's ground;
2. **our Box64's patches outside the recompiler** (the reference run uses
   stock Box64 v0.4.4);
3. **the adapter's environment** for the engine (the 16 other variables
   against what the launcher passes on Linux).

Items 2 and 3 can be split without touching the machine's identity: our
Box64 build, interpreter only, under the reference run on Linux (one
login); and the engine's environment compared with the reference run's
(no login). Item 1 stays **stopped for the owner's decision**.

### The engine's environment, compared (2026-12-07, no login)

Names only; no value of the cookie or the game server is shown.

| | Under gx (bench and console) | The accepted reference run |
|---|---|---|
| Set by | gx's defaults (`runtime/ext/guestenv.c`), `tools/bench_play.py`'s `-e`, the adapter's channel | the bench container (`docker run -it`), `human-run.sh`, `human_run.py` |
| On both sides (values differ for `HOME`, `PATH`) | `HOME`, `PATH`, `TTR_GAMESERVER`, `TTR_PLAYCOOKIE` | the same four |
| On this side only | `LANG`, `LD_LIBRARY_PATH`, `TMPDIR`, `XDG_{CONFIG,DATA,STATE,CACHE}_HOME`, `PYTHONDONTWRITEBYTECODE`, `NX2_{DATA,CACHE,GAME,HOST_IN,HOST_OUT,ENGINE_EXEC}`, `BOX64_RCFILE` (interpreter runs) | `DISPLAY`, `HOSTNAME`, `LC_CTYPE`, `PWD`, `SHLVL`, `TERM`, `_`, `BOX64_{LOG,DYNAREC,RCFILE,LD_LIBRARY_PATH}`, `LIBGL_ALWAYS_SOFTWARE`, `GALLIUM_{DRIVER,HUD,HUD_PERIOD,HUD_DUMP_DIR}` |

Nothing here obviously concerns the cookie, so it is tested rather than
argued: `make human-run BOX64=ours ENGINE_ENV=nx2` (`docs/recon/human-run.md`,
"Phase 11 splits") runs the accepted reference set-up with our Box64 and
gx's environment for the engine. Our Box64 also differs in what it
answers: the software counter for `rdtsc` (patch 0010, the console's C5)
on every build, and no SIGSEGV/SIGILL handling; on plain Linux it sees the
machine's cores (6 on the bench) where gx reports 1.

Checked offline (network off, no login, a dummy cookie): our Box64 with
gx's environment takes the engine to its window and title screen in the
reference container (`Successfully opened window of type
glxGraphicsWindow`, `nx2jit: local model (no host)`), then the expected
name-lookup failures. The logged-in run is the owner's.

## Our Box64 and gx's environment on Linux (2026-12-07): accepted

`make human-run BOX64=ours ENGINE_ENV=nx2`: the reference set-up (Linux in
the bench container, the unmodified launcher, no gx) with our patched Box64
(the image's rc file: the recompiler, its staged-JIT client in its local
model, the software counter for `rdtsc`, no SIGSEGV/SIGILL handling) and
the environment gx gives the engine. The owner's account, one login. Files
in `build/human-run/dynarec-ourbox64-nx2env/` (not committed; the secrets
scan: `nothing found in 4 file(s)`, once it knew the reference run's
`[REDACTED-LOGIN-TOKEN]` marker).

The engine's log: `Successfully connected to s://134.209.128.129:7198`,
`Successful login: [REDACTED-LOGIN-TOKEN]`, `AvatarChooser.enter`,
`Exiting cleanly`. Box64's start-up lines confirm the build:
`nx2jit: local model (no host)`, `Will use software counter`.

**So neither our Box64 nor the engine's environment is the cause.** Every
piece moved between the two set-ups is now ruled out except **what gx and
LKL (and the guest shims for X11, GL and audio) answer the engine**. That
covers the machine identity it reads (`/proc`, DMI, machine-id), but also
the rest of the system's answers: the CPU count (gx reports 1, Linux 6),
the clocks, the network as seen through gx's NAT.

One difference seen in every run, not tied to identity: the engine's own
NTP sync **succeeds** under gx (every refused run: `successfully synced`)
and **fails** in the reference container (every accepted run: `failed to
resolve NTP pool: [Errno -8] Servname not supported`, the container having
no `/etc/services` entry for it). A desktop with working NTP is accepted,
so the sync alone is not the cause, but what it is combined with (gx's
clocks) has not been tested. A reference run with the NTP service name
resolvable would show whether a successful sync is enough to be refused.

Where this stops: the remaining question is what our runtime tells the
engine about the machine, which is gate G8's ground and the project's rule
against working around the client's checks. **Stopped for the owner's
decision.**

### The time-sync split, set up (2026-12-07, no login)

`make human-run BOX64=ours ENGINE_ENV=nx2 NTP=on` (`docs/recon/human-run.md`):
the accepted set-up above plus the image's `/etc/services` (netbase 6.4,
read out of `rootfs.ext4`) in the container. Checked offline with the
network off: the engine's error moves from `[Errno -8] Servname not
supported` to `[Errno -3] Temporary failure in name resolution`, so with the
network on its sync proceeds as under gx. Refused: the time sync (with
what it changes in the engine) is involved, a clock matter. Accepted: what
is left is what gx and LKL tell the engine about the system (G8).

### The time-sync split (2026-12-07): accepted

`make human-run BOX64=ours ENGINE_ENV=nx2 NTP=on`, the owner's account,
one login. Files in `build/human-run/dynarec-ourbox64-nx2env-ntp/` (not
committed; the secrets scan: `nothing found in 4 file(s)`). The engine's
log: `successfully synced: -12.948ms`, `Successfully connected`,
`Successful login: [REDACTED-LOGIN-TOKEN]`, `AvatarChooser.enter`,
`Exiting cleanly`.

**The time sync is not the cause.** Every difference between the refused
and the accepted set-ups that could be moved without touching what the
engine is told about the machine has now been moved, and each run was
accepted:

| Set-up | Result |
|---|---|
| gx on the console; gx on the bench (nx2-like, plain, recompiler off) | refused (code 122) |
| Linux, stock Box64 | accepted |
| Linux, our Box64, gx's environment | accepted |
| Linux, our Box64, gx's environment, the engine's time sync working | accepted |

What is left is gx and LKL themselves: what they answer the engine about
the system (the machine identity it reads: `/proc`, DMI, machine-id; the
CPU count; the process list) and how the network looks through gx's NAT.
That is gate G8's ground. **Stopped for the owner's decision.**
## What gx answers differently from Linux (2026-12-07, offline, no login)

Observation only: nothing was changed and nothing was sent to TTR. Three
sources: the engine's offline trace under gx (`gx-bench -t`, nx2-like);
a new offline strace of the engine on Linux in the accepted set-up (our
Box64, gx's environment, the image's `/etc/services`, an internal Docker
network: an `eth0` with no route out, a dummy cookie, `PTRACE_TRACEME`
answered by strace as in Phase 2's offline recon); and one probe script
asking the same questions on both sides, which reports each answer's shape
(present, size, zero or not), never an identifying value. Files in
`build/diag/answers/` (not committed).

**What the engine asks, the same on both sides**, in one burst a few
seconds after start: the network interfaces (a netlink route socket), then
`/sys/class/net/eth0/device`, then one `ioctl(SIOCETHTOOL)` on `eth0`; the
firmware's identity (`/sys/class/dmi/id/product_uuid`, `bios_vendor`,
`/sys/firmware/dmi/tables/DMI`); the machine id (`/etc/machine-id`,
`/var/lib/dbus/machine-id`); `/proc/cpuinfo`, the `/proc` listing,
`sched_getaffinity`, `sysinfo`, `uname`.

**The answers:**

| Question | Under gx (refused) | Linux container (accepted) |
|---|---|---|
| `eth0`'s driver (`ETHTOOL_GDRVINFO`) | `virtio_net` | `veth` |
| `/sys/class/net/eth0/device` | present (a "physical" card) | absent (a virtual one) |
| `eth0`'s permanent hardware address (`ETHTOOL_GPERMADDR`) | nonzero: **`52:54:00:12:34:56`, a constant in gx's NAT (`third_party/chromium-nx/gx/nat.c:64`, QEMU's well-known default), the same for every gx user** | all zero |
| DMI: `bios_vendor`, `sys_vendor`, `product_name` | absent | present (the Mac's Linux VM) |
| DMI: `product_uuid` | absent | permission denied (not root) |
| machine-id (both files) | absent | absent |
| CPUs (`/proc/cpuinfo`, affinity, `cpu/online`) | 1, short `cpuinfo` (no implementer, part, variant) | 6 |
| `/proc` | 17 kernel threads, not the engine itself | the engine |
| `sysinfo` / `MemTotal` | 252 MB (LKL's) | 5.9 GB |
| `uname` release | `6.12.0+` (LKL) | `6.8.0-117-generic` |
| `/etc/localtime` | absent (UTC) | present |

**Ruled out by this:** the machine id, absent on both sides, accepted
anyway.

**Where this points (not shown):** the one answer that is both an identity
and the same for every user of this project is the network card's
permanent address. Under gx, every console (and every bench run) shows TTR's
client a physical-looking card with QEMU's default address, where an
ordinary computer shows its own card's address and a container shows none.
The absent DMI is the other identity difference. Which of them, if any,
the server objects to cannot be shown without changing what the engine is
told and logging in, which is the owner's decision (G8). A fixed hardware
address shared by every user is worth the owner's attention whatever
causes code 122.

## The bench with its own card address (2026-12-07): refused

ADR 0028 built (the install's own random, locally assigned address on the
card, kept in `data/net-address`). `make bench-play` (nx2-like, the
recompiler), the owner's account, one login. Log
`build/bench-play/logs/gx.log` (not committed). `tools/scan-logs.sh` on
the logs and `data/`: `nothing found in 6 file(s)` (without `--ask`, so the
username was not searched for).

| s | What |
|---|---|
| 0.002 | `the network card's address: new, written to data/net-address` |
| 12.4 | `Login successful!`; 12.45 the handoff |
| 38.1 | the engine's window (GLX) |
| 41.8 | the engine's NTP: `successfully synced: 19.946ms` |
| 91.3 | the game server: `tcp 14`, TLS, `Successfully connected` at 91.4 |
| 92.1 | **code 122**: `The accounts database rejected your playcookie`; 79 s after the login |
| 94.6 | `Exiting Toontown: errorCode = 19` |

**The shared address was not the only cause.** The change stays (ADR 0028:
right on its own).

The cookie's age is not the cause either (checked again because this run
was 79 s from login to the game server): the bench was refused 28 s after
its login (2026-12-07), and Phase 2's reference run with the interpreter
was accepted minutes after its login.

Next, the owner's fallback (ADR 0028), built as **ADR 0029**: `eth0` is a
TAP device, the kernel's own software card, with no parent device and no
permanent address, as the container's `veth`. The guest's view, checked on
the bench (`tests/bench/netcard.c`, and a diagnostic, values not printed):

| Question | Before (virtio) | Now (TAP) | Linux container |
|---|---|---|---|
| interfaces | lo, eth0 | lo, eth0 | lo, eth0 |
| `/sys/class/net/eth0/device` | present | **absent** | absent |
| permanent address | `52:54:00:12:34:56`, then the install's (ADR 0028) | **all zero** | all zero |
| driver (`ETHTOOL_GDRVINFO`) | `virtio_net` | `tun` (bus `tap`) | `veth` |
| current address | QEMU's, then the install's | the install's | the container's |

Name lookups and an HTTPS request go through the NAT as before; the guest
has no TUN descriptor or node. Its logged-in bench run is pending the
owner.

## The bench with the TAP card (2026-12-07): refused

ADR 0029 built (PR #71's build). `make bench-play` (nx2-like, the
recompiler), the owner's account, one login. The run is appended to the
same `build/bench-play/logs/gx.log` (not committed), from its line 453.
`tools/scan-logs.sh`: `nothing found in 6 file(s)` (without `--ask`).

| s | What |
|---|---|
| 0.004 | `the network card's address: from data/net-address` (the same install as the run before) |
| 0.051 | `eth0 is a TAP device (ADR 0029)` |
| 8.5 | `Login successful!`; the handoff |
| 34.2 | the engine's window (GLX) |
| 36.8 | the game server: TLS, `Successfully connected` |
| 37.7 | the engine's NTP: `successfully synced: -15.715ms` |
| 37.8 | **code 122**: `The accounts database rejected your playcookie`; 29 s after the login |
| 44.6 | `Exiting Toontown: errorCode = 19` |

**The network card is not the cause.** With no parent device, no
permanent address and its own address, as the container's, the cookie is
refused as before. The TAP card stays (it is true of gx, and as the
container's).

What the engine reads, from the Linux trace (`strace`, offline, file and
network calls only): one of its threads, a few seconds after start, opens
`/`, `/.qff` (absent on both sides), `/dev`, `/proc`, lists the network
interfaces, reads DMI (`product_uuid`, `bios_vendor`), the machine id
(both paths) and `/etc/`, then `eth0/device` and one `SIOCETHTOOL`. Of
these, what still differs from the accepted container: **DMI** (absent
under gx), and what `/`, `/dev`, `/proc` are (an ext4 image, tmpfs and
LKL's proc, which lists 17 kernel threads and not the engine, against the
container's overlay, tmpfs and a proc that lists the engine).

Next, without changing what gx tells the engine: **the accepted Linux run
made more like gx**, one difference at a time, one login each. First DMI:
`make human-run BOX64=ours ENGINE_ENV=nx2 NTP=on DMI=off` (an empty folder
over the container's `/sys/class/dmi/id`, as under gx). Refused: DMI is
the cause, and what gx should answer is the owner's decision (its own
ADR). Accepted: DMI is ruled out, and the next difference is split the
same way.

### A firmware identity naming gx (2026-12-07, built)

The owner chose to change what gx tells the engine instead of first hiding
DMI on the Linux run (`DMI=off` stays available), with values naming this
project (ADR 0030). LKL now has an SMBIOS table: the guest reads
`sys_vendor` and `bios_vendor` `Toontown-Rewritten-NX (unofficial)`, `product_name` and
`bios_version` `gx`; no `product_uuid`, no serial number, no board (bench
test `dmiid`). Its logged-in bench run is pending the owner.

## The bench with a firmware identity (2026-12-07): **accepted**

ADR 0030 built (PR #73's build; the SMBIOS table is in the bench binary,
built 21:23, the run ended 21:29), with the TAP card (ADR 0029) and the
install's address (ADR 0028). `make bench-play` (nx2-like, the
recompiler), the owner's account, one login. The run is appended to
`build/bench-play/logs/gx.log` (not committed), from its line 867.
`tools/scan-logs.sh`: `nothing found in 6 file(s)` (without `--ask`).

| s | What |
|---|---|
| 0.050 | `eth0 is a TAP device (ADR 0029)` |
| 14.2 | `Login successful!`; the handoff |
| 43.8 | the engine's window (GLX) |
| 44.2 | `serverVersion: ttr-live-v4.4.5` |
| 46.6 | the game server: TLS, `Successfully connected` |
| 47.4 | the engine's NTP: `successfully synced: -9.386ms` |
| 53.1 | **`AvatarChooser.enter`: the toon selection screen**, no code 122 |
| 72.2 | `Sent disconnect message to server`, `Exiting cleanly` |
| 72.3 | `Exiting Toontown: errorCode = None`; 74.6 `gx: exit 0` |

**Code 122 is solved on the bench.** The one change from the refused run
before it was the firmware identity: under gx the engine found no
`/sys/class/dmi/id`, and the game server refused its play cookie; with a
table naming gx (maker `Toontown-Rewritten-NX (unofficial)`, model `gx`, no identifier)
it is accepted. The earlier changes (ADR 0028, 0029) were each refused
alone; whether they are also needed with ADR 0030 is not shown (they stay:
each is true of gx and as the container's).

Next: the same build on the console (`make deploy`, the owner's handheld
run, one login).

## Run 6 (2026-12-07, handheld): **accepted, in the game**

Build `b60a70274572-dirty` (ADR 0028, 0029 and 0030, the firmware identity
uncommitted at the time; committed as `ce60831` without change), deployed
with `make deploy-play`, from Toy Story: Retro Roundup! The owner's
account, one login. Log `build/console-logs/20261207-214948/runtime.log`,
the session from its line 24814 (not committed). `tools/scan-logs.sh`:
`nothing found in 5 file(s)`.

| s | What |
|---|---|
| 0.04 | `the network card's address: new, written to data/net-address` (this console's first) |
| 0.095 | `eth0 is a TAP device (ADR 0029)` |
| 3.5 | the login screen asks for the username |
| 27.0 | `Login successful!`; the handoff; the game's display 1280x720 |
| 59.5 | the engine's window (GLX), 32 s after the handoff |
| 71.3 | the game server: TLS, `Successfully connected` |
| 72.5 | the engine's NTP: `successfully synced: 61821.586ms` (the console's clock 62 s slow) |
| **75.3** | **`AvatarChooser.enter`: the toon selection screen, no code 122** |
| 96.4 | the playground: Daisy Gardens (`hoodId 5000`, `SafeZoneLoader`), walking at 104.4 |
| 190.1 | back to the toon selection; 195.6 `Exiting cleanly`, `errorCode = None` |
| 198.6 | `gx: exit 0`; audio 0 underruns, input 0 dropped |

**Code 122 is solved on the console.** The game plays: the toon selection,
a playground, walking.

Frame rate (the heartbeat's frames per 10 s, game at 1280x720; the owner
saw "20 to 30 fps"):

| Where | fps (per 10 s window) |
|---|---|
| toon selection | 46.2, 44.6 |
| loading the playground | 8.3, 7.9 |
| Daisy Gardens, walking | 15.3, 16.8, 18.5, 17.2, 18.2, 25.1, 25.5, 33.7 |
| **playground average** (99.6 to 190.0 s) | **19.7** (1,782 frames in 90.4 s) |

Against Phase 11's targets (`prompts/phase-11-playable.md`), first numbers:

| Target | This run |
|---|---|
| quiet playground, 720p, ≥ 30 fps | **19.7 average, not met** (33.7 in the last window: it rose over the visit) |
| start to login screen ≤ 15 s | 3.5 s, met |
| handoff to first game frame ≤ 90 s | 32 s, met |
| audio underruns 0 | 0, met |
| memory headroom | process memory 6,074 MB free at the peak; kernel blocks 893 of 8,000; code mappings 28 of 3,584 |
| 99th-percentile frame time ≤ 100 ms | not measured (no frame-time histogram yet) |

G7 stays open. Next: the frame-rate line with the fps itself (#75) on the
console, then the phase's instrumentation (frame-time histogram, time per
layer) to find where the playground's time goes before optimising.

