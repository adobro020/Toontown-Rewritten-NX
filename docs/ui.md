# The login interface (Phase 6)

The native login UI in `host/gui/` is the host side of the launcher protocol
(`docs/protocol.md`). It chooses every screen from the protocol's structured
fields (`type`, `kind`, `purpose`, `outcome`), never from the wording of a
status line. Upstream's texts (status lines, banners, prompt labels) are shown
as they come. Design decisions: ADR 0013.

## Rules every screen follows

- **Reachable three ways.** Every action has an on-screen button: D-pad + A
  reach it, touch reaches it, and B does what the screen's "Back" or
  "Cancel" button does (its hint in the footer is a touch target too). B
  never quits where there is anything else to do (a quit cannot return to
  hbmenu, C9): on the notice, starting and home screens "Quit" is a button
  (and + on home and starting); only "The launcher stopped" quits with B.
- **Secrets are never drawn.** A `secret` prompt opens the system keyboard
  in password mode; the UI draws neither the value nor its length, sends it
  at once, and wipes every copy (the keyboard's buffer, the answer line once
  written). Nothing the user types into a secret prompt reaches a log.
- **Legible handheld.** At 1080p body text is 32 px, the smallest text 28 px;
  every text colour pair has a contrast ratio of at least 4.5:1 (checked by
  `make gui-test`). At 720p everything scales by 2/3.
- **Plain words, one hint bar.** The bottom bar reads "(A) Select (B) Back"
  ("Cancel" where B cancels a prompt, "OK" on an error, nothing where B does
  nothing; "Please wait. HOME still works." on the working screens); no
  jargon.
- **Never blocked by the guest.** Messages cross queues; after 300 ms with
  no message on a busy screen a spinner shows beside the last status line.

## Screens

| # | Screen | Shown when | Content | Actions |
|---|---|---|---|---|
| 1 | **First-run notice** (`notice`) | the app starts and `data/ui.json` has not recorded this notice's version as accepted | unofficial, not affiliated with Nintendo, Disney or the Toontown Rewritten team; what is stored on the SD card (`sdmc:/switch/ttr-nx2/`: settings, saved accounts in a scrambled file that anyone with the card could read (ADR 0026), the game, logs without secrets); its version is 2 (`UI_NOTICE_VERSION`); console risks (homebrew can brick a console; it may lose access to online services); account risk (TTR may not support unofficial platforms) | "I understand" (recorded once), "Quit" |
| 2 | **Starting** (`starting`) | before `ready` | "Starting the launcher…", spinner, status lines | "Quit" |
| 3 | **Home** (`home`) | `ready`, no command running | header "TTR NX2 (unofficial)"; stored accounts (`accounts`) as "Play as <name>" rows when `settings.stored_accounts`; else "Log in"; the last command's final status line as a note | Play as… / Log in (`play`), "Add account" (`add_account`), "Settings", "Quit" |
| 4 | **Type a value** (`prompt`) | `prompt` of kind `text` or `secret` | a title and one plain sentence per `purpose` (below), upstream's `label`, the prompt's `context` lines verbatim, its `error` in the danger colour | "Type …" opens the system keyboard (password mode for `secret`); "Cancel" (`cancel: true`). Cancelling the keyboard returns here; nothing is sent |
| 5 | **Master password** | `purpose` `master_password`, asked only once, at start, after an update from a build with one (ADR 0026) | screen 4 with the explanation: the last time, the accounts move to the account file | as 4 |
| 6 | **Security code** | `purpose` `token` | screen 4 with the launcher's lines verbatim in a "From the launcher" box (`context`: the API's banner among them) | as 4 |
| 7 | **Choose an account** (`choice`) | `prompt` of kind `choice` | upstream's label; one row per `options` entry (or the numbers `min`…`max`) | a row answers its value; "Cancel" |
| 8 | **Confirm** (`confirm`) | `prompt` of kind `confirm` | upstream's label and context | "Yes" (`true`), "No" (`false`), B cancels |
| 9 | **Working** (`busy`) | a command runs and no other screen applies | "Logging in", "Adding the account", … by command; the last eight status lines (warnings and errors coloured); spinner after 300 ms of silence | "Cancel" is not offered (the protocol cannot cancel a running request); HOME works |
| 10 | **Queue** (`queue`) | `queue` message | position (large), estimated wait from the API's `eta`, status lines | as 9 |
| 11 | **Update** (`update`) | `progress` messages | stage (downloading / unpacking), current file name and its bar, files done of `plan.files` and a total bar, speed (MB/s, from `done` over time), free space on the SD card | as 9 |
| 12 | **Settings** (`settings`) | "Settings" on home | save accounts on this console (on/off, `set_setting`), stored accounts (count; "Change a password" `change_password`, "Remove an account" `remove_account`), how saved passwords are kept (a scrambled file, readable by anyone with the card: ADR 0026), game log (on/off, on by default; recorded in `data/ui.json`; from Phase 9 the engine's own output reaches the log only when on, through the redaction filter: ADR 0019), storage use (data, game, cache, logs; counted on a worker thread), licences, about | each row; "Back" |
| 13 | **Licences** (`licences`) | from settings | every component, its licence and where its text is | scroll; "Back" |
| 14 | **About / link** (`link`) | "About" in settings, or a `link` message | the address as text and as a QR code (there is no browser); version and build | "Back" |
| 15 | **Error** (`error`) | `result` with `outcome` `failed` | "That did not work", then upstream's own lines from that command (the status lines since it started, verbatim) | "OK" → home |
| 16 | **Launcher stopped** (`fatal`) | `fatal`, or the guest's pipe closed | upstream's or the adapter's text | "Quit" (the process ends, C9) |
| 17 | **Starting the game** (`handoff`) | `handoff` | "Starting the game…" | none: the UI releases its fonts, textures, GL context and window surface, logs the memory freed, then answers the handoff. The UI never runs again in this process |
| 18 | **The last session** (`last-session`, Phase 9, ADR 0019) | at start, after the notice, when the previous session did not end cleanly: it stopped silently (a fault, C1), the system closed the app while the game ran (HOME's close, the power menu), or the game exited with a code other than 0 | how far it got, in words ("The last session stopped without a word after the game showed its first frame (build …). The console may have run out of memory, …"), and what a report holds: that session's log with passwords, tokens and the play cookie removed, kept on the console in `/switch/ttr-nx2/logs/` until shared | "Save a report" (writes `logs/report-N.txt`, then shows its name; once), "Continue" → starting |
| — | Keyboard (Mac mock only) | text or secret prompt on the Mac | stands in for the system keyboard: masks password mode | Enter / Escape |

Purposes and their words (screen 4): `username` "Type the username of your game
account."; `password` "Type the password for <username>." (the username the
user just typed, never a secret); `new_password` "Type the new password for this
account."; `token` "Your account asked for a security code. Type the code to
continue."; `master_password` "Type your master password one last time. Saved
accounts no longer need one: they move to the app's account file."; `new_master_password` "Your saved accounts are encrypted on the SD
card with this password. Choose one you can remember: it cannot be recovered.";
`install_path` "Type the folder for the game files."; `quit`, `unknown` and any
other: upstream's label alone.

## Flow

```
start ─▶ notice (first run only) ─▶ last session (after an unclean end only) ─▶ starting ─(ready)─▶ home
home ─ Play/Log in ─▶ busy ⇄ prompt screens (4–8) ⇄ queue ⇄ update ─(handoff)─▶ starting the game ─▶ (game)
home ─ Add account ─▶ prompt screens ─(result ok)─▶ home with "Account has been added." as the note
home ─ Settings ─▶ settings ─▶ change / remove (prompt screens) ─(result)─▶ settings
any command ─(result failed)─▶ error ─OK─▶ home     ─(result cancelled)─▶ the screen the command started from
any prompt ─ B / Cancel ─▶ answer cancel ─(result cancelled)─▶ back
anything ─(fatal / pipe closed)─▶ launcher stopped ─Quit─▶ the process ends
a link message ─▶ link screen ─Back─▶ the screen before it
```

A network drop is upstream's: it prints its own error and retries
(`Retrying...`); the command ends `failed`, the error screen shows upstream's
lines, OK returns home.

## Lifecycle

- **HOME and sleep** stop the whole process (Phase 1: 17–26 s, no message).
  On resume the UI redraws everything; its state is plain memory and survives.
  Time jumps are expected: the spinner and the speed use the monotonic clock
  and treat a long gap as a pause, not as slowness.
- **Dock and undock** change the operation mode; the UI keeps its state and
  its 1920×1080 framebuffer (the system scales it for the TV) and redraws. The
  owner runs hardware tests handheld only, so this path is checked on the Mac
  mock build (a key switches 1080p ↔ 720p mid-flow) and not on the console.
- **Light and dark** follow the console's colour setting, read once at start
  (`setsysGetColorSetId`, read only); dark if it cannot be read.

## Protocol additions (adapter 0.6.0, protocol 1, additive)

Phase 6 needed two facts protocol 1 did not carry; both are new message
types, ignored by any host that does not know them:

| type | fields | from |
|---|---|---|
| `queue` | `position`, `eta` (seconds, the API's values) | the login API's `delayed` answer, as the adapter's `requests` wrapper sees it (before upstream prints "You are queued in position …") |
| `plan` | `stage` (`download`), `files` (count) | upstream's patcher as it starts its downloads (`Patcher.__download_worker`'s `download_info`) |

**No master password** since ADR 0026 (the owner's decision): saved
passwords are in a scrambled file on the card, and the settings screen and
the notice say that anyone with the card could read them.

## Tests (`make gui-test`, in `make test`)

Scenario files (`host/gui/scenarios/*.scn`) play the guest's side of the
protocol through the mock bridge, press buttons or touch, type into the mock
keyboard, assert the screen, focus, keyboard mode and every line the UI sent,
and write PNGs compared with `host/gui/golden/` (per-pixel tolerance 8 of 255,
at most 0.1 % of pixels off). Every screen above has a golden image in dark,
a set in light, and a set at 720p. `tests/gui/` also runs the UI headless
against the real adapter and the fake TTR API (login to handoff with the
controller only, and with touch only), and searches every UI log and
transcript for every secret it typed.
