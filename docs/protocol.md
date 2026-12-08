# Launcher protocol, version 1

How the host (the native login UI, `host/gui/`, from Phase 6; `tools/drive.py`
and the console's scripted driver in tests) drives the launcher adapter
(`guest/adapter/nx2_launcher.py`), which runs the unmodified Simple TTR
Launcher. Everything the launcher would show or ask on a terminal crosses
this protocol instead, and so does the game start.

## Transport

- Two descriptors the host gives the guest, named in its environment:
  `NX2_HOST_IN` (host → guest; 3 on gx) and `NX2_HOST_OUT` (guest → host; 4
  on gx). On gx they are kernel pipes whose other ends the host holds
  (`runtime/ext/hostpipes.c`). Neither is close-on-exec: the program started
  by `execve` inherits both.
- UTF-8 JSON, **one object per line**, `\n`-terminated. The guest writes
  compact JSON (`","` and `":"` with no spaces). A line is at most **16 KB**
  (the host's pipe reader's line buffer); the guest cuts texts at 4 KB.
- Every message has `type`. Unknown fields are ignored by both sides. A line
  the guest cannot parse, an answer to an id it did not ask, or an unknown
  type, is reported with a `status` of severity `warn` and otherwise ignored.
- The host closing its end (EOF on `NX2_HOST_IN`) means nobody is left to
  answer: the adapter exits 0.

## Guest → host

| type | fields | meaning |
|---|---|---|
| `hello` | `protocol` (1), `adapter` (version), `build` (`debug`/`release`), `test_redirect` (bool) | first line, before the launcher's modules are imported |
| `accounts` | `accounts`: `[{number, username}]` | stored accounts (never passwords); after start and after every command |
| `settings` | `stored_accounts`, `install_dir`, `accounts` (count), `writable` (setting names the host may set) | after start, after every command, and for `get_settings` |
| `ready` | — | waiting for a command |
| `prompt` | `id`, `kind`, `purpose`, `label`, `context`, kind's bounds, optional `error`, `options` | an answer is needed (below) |
| `status` | `text`, `severity` (`info`/`warn`/`error`), `source` (`launcher`/`adapter`) | a line the launcher printed, with its wording, or the adapter's own |
| `progress` | `stage` (`download`/`decompress`), `file`, `done`, `total`, `label` | patcher progress, at most every 0.25 s per file, plus the first and last |
| `plan` | `stage` (`download`), `files` | the patcher is about to download this many files (adapter 0.6.0) |
| `stage` | `stage` (`login`) | the login API said yes (after ToonGuard, 2FA and the queue): the launcher checks for updates next. For the host's last-session record (ADR 0019); no screen changes (Phase 9) |
| `queue` | `position`, `eta` (integers, the API's values; `null` if absent), or `done: true` | the login API answered `delayed` (before upstream prints its position), or answered something else after being delayed (adapter 0.6.0) |
| `link` | `url` | the launcher asked to open a web page (only its text menu does; not offered) |
| `news` | `title`, `author`, `date`, `body` (plain text from the post's HTML, at most 3,500 characters), `source` (`cache`/`live`) | the game's latest news post for the login screen (ADR 0031): from a thread of the adapter's own, so **at any time**, before or after `ready`; the cached post first, then the live one. A host treats it as passive. `NX2_NEWS=0` turns it off (tests that count connections) |
| `handoff` | `id`, `engine`, `cwd`, `exec`, `interpreter` (runtime counters) | the game is about to start; wait for the host's answer |
| `result` | `command`, `outcome` (`ok`/`failed`/`cancelled`) | a command ended (a `play` that started the game never sends it) |
| `fatal` | `text` | the adapter cannot go on; it exits 1 after this line |
| `engine` | `gameserver_set`, `playvar_set`, `cwd`, `argc`, `argv0`, `argv1`, `runtime` | **tests only**: the stub engine started by the handoff reports (`tests/stub-engine`) |

Status texts are upstream's `print` output with the blank lines a terminal
needs stripped, never parsed for logic. **Text from the API (banners) is
passed through verbatim**: a login banner reaches the host as the text of a
`status` and, when a prompt follows it, in that prompt's `context`.

### Prompts

`kind` and its bounds:

| kind | bounds | answer `value` |
|---|---|---|
| `text` | `max_length` (256) | a string without a newline |
| `secret` | `max_length` (256) | a string; the UI masks the input. The answer is registered with the redaction filters before anything else sees it |
| `choice` | `min`, `max`; `options` `[{value, label}]` when they are accounts | an integer in `[min, max]` |
| `confirm` | `min` 0, `max` 1 | `true`/`false` (or 1/0) |

`context` is a list of strings: the launcher's lines printed since the last
prompt (the login UI also accepts one string).

`purpose` is a stable key from `guest/adapter/nx2_contract.py` (the UI
chooses its screen by it, never by `label`): `username`, `password`,
`token` (2FA or ToonGuard), `new_password`, `master_password` (asked only
once, at start, to move accounts saved by a build with a master password:
ADR 0026),
`new_master_password`, `account`, `confirm_create_dir`,
`confirm_remove_encryption`, `confirm_keyring`, `install_path`; `unknown`
for a prompt not in the contract (the drift check prevents that). `label` is
upstream's prompt text without its trailing colon. `context` holds the
launcher's lines printed since the last prompt (for example the banner
before a token prompt).

`plan` and `queue` (adapter 0.6.0, Phase 6) carry as numbers what upstream
prints as text or not at all, so the UI never parses a status line. The
protocol stays version 1: they are new types, which a host that does not know
them ignores (the scripted drivers pass them over while they wait). An answer out of bounds is refused: the same prompt
comes again with `error` (upstream's "Invalid choice. Try again.").

## Host → guest

| type | fields | meaning |
|---|---|---|
| `answer` | `id`, and `value` or `cancel: true` | to a prompt or the handoff |
| `command` | `command`, its fields | when the guest is `ready` |

Commands:

| command | fields | what runs |
|---|---|---|
| `play` | optional `account` (1-based) | `Launcher.prepare_login()`: stored account (asks `account` if more than one and none given; the password comes from the account file, ADR 0026) or typed `username`/`password`; then 2FA/ToonGuard, the queue, the patcher, the handoff |
| `add_account` | — | `Launcher.add_account()`: `username`, `password`, saved to the account file through the keyring (ADR 0026) |
| `change_password` | — | `Launcher.change_account()` |
| `remove_account` | — | `Launcher.remove_account()` |
| `get_settings` | — | sends `settings` |
| `set_setting` | `name`, `value` | only `use-stored-accounts` (bool); no question. Refused: `use-password-encryption`, `use-os-keyring`, `ttr-dir`, `display-logging` |
| `quit` | — | exit 0 |

**Cancel.** `cancel: true` on a prompt that upstream itself can cancel ("…
or 0 to cancel") answers `0`, upstream's own path; on any other prompt it
unwinds the command (`Cancelled`, a `BaseException` the launcher's `except
Exception` blocks cannot swallow). Either way the command's `result` is
`cancelled`, and nothing the launcher would have done after that prompt
happens (no request, no settings write, no game start).

## The game start

1. The launcher calls `subprocess.Popen` (or `run`) for
   `<install dir>/TTREngine` with `cwd=<install dir>` after putting
   `TTR_GAMESERVER` and `TTR_PLAYCOOKIE` in the process environment.
2. The adapter checks the path is `TTREngine` in the install directory, the
   working directory is that directory, and the exec target is a program of
   the read-only image (never a file under `data/`, `game/` or `cache/`).
3. It sends `handoff` (no secret: paths and the runtime's counters) and waits.
4. The host answers `value: true` to go ahead (or `cancel`: `result`
   `cancelled`). The console's UI answers as soon as its loading screen is
   up and keeps the screen until the game asks for it (ADR 0031).
5. The adapter changes to the install directory and calls
   `os.execve(<exec>, [<exec>, <engine>], environ)`: the engine replaces the
   interpreter in place (ADR 0009). The cookie is in that environment and
   nowhere else.

`<exec>` is `NX2_ENGINE_EXEC` (default `/usr/bin/box64`, the image's Box64,
Phase 9; tests use `/opt/Toontown-Rewritten-NX/tests/stub-engine`).

Before the patcher's first download the adapter compares the SD card's free
space with a bound (`nx2_shims.space_needed`: 1.5 GB for a first install,
twice the replaced files' size for an update; ADR 0020) and refuses with a
`status` of severity `error` and `result` `failed` when there is less
(Phase 9). `NX2_SPACE_CHECK=0` turns the check off for tests of a card that
fills up during the download.

## Secrets (rule 4)

Registered with the guest's filter (`nx2_secrets`) and, on gx, the host log's
(`sys.secret`, `guest/shims/nx2host.h`) the moment the adapter holds them:
answers to `secret` prompts; the form values the launcher sends (`password`,
`appToken`, `authToken`, `queueToken`); every value the login API returns
under `cookie`, `responseToken` and `queueToken` (before the launcher reads
the answer); every password `Encrypt.decrypt` returns. Everything the guest
writes (protocol lines, its log on stdout and stderr) passes the filter. The
host never logs what it sends (it may hold an answer to a secret prompt);
`tools/drive.py` writes `[REDACTED]` for those in its transcript.

## Test redirection

Debug builds only: `nx2_testhooks.py` is not in a release image
(`tools/stage_adapter.py --build release`), and a release adapter ignores
the flag. The flag is `--test-redirect <config>`; the adapter's first log
line says which build it is and whether the redirect is on, off or ignored:

```
nx2-adapter: adapter 0.6.0, protocol 1, debug build, TEST REDIRECT ON: --test-redirect /mnt/data/nx2-test/redirect.json
nx2-adapter: adapter 0.6.0, protocol 1, release build, test redirect IGNORED (release build): --test-redirect …
```

`hello.test_redirect` says the same to the host. The config sends TTR's host
names on port 443 to the fake server (`tools/fake_ttr_api`) at the socket
layer, refuses every other destination, trusts only the fake's CA, and can
refuse the first connections (network down), scale the launcher's waits,
and empty an install directory inside `cache/` (the console's fresh install).
