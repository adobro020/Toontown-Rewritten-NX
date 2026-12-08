# Phase 11 checklist — play test, one-hour soak, sleep, Wi-Fi loss, forced kill

One handheld sitting, about 1½ hours, most of it the soak. It covers what
Phase 11 still needs from the console (`prompts/phase-11-playable.md`,
acceptance criteria), except frame-rate work (set aside by the owner,
2026-12-07) and dock/undock (this console is only played handheld; the
owner's decision, recorded in `docs/STATUS.md`).

The build has the frame-rate line (`av: … fps`) every 10 s, so every part
of the session is measured in the log.

## Before you start

- Charge the console, and keep it **on power during the soak**.
- **Turn auto-sleep off** for the sitting (System Settings → Sleep Mode →
  Auto-Sleep: Never). Turn it back on afterwards.
- Turn the console on **ten minutes before** step 2, so it is warm for the
  frame-rate numbers (the phase's rule, so runs compare).
- The usual: homebrew can brick a console (kaiHEN's authors say so; this
  build reads and writes only `sdmc:/switch/Toontown-Rewritten-NX/`); a console used for
  homebrew may lose Nintendo's online services; logging in uses your real
  TTR account, your choice. Do not update the console's firmware without
  checking kaiHEN's supported versions.
- Keep a note (phone or paper) of the **time** at each step: the log has
  the console's seconds, and your times let me match them.

## 1. Upload (Mac)

On the console, open Sphaira with its FTP server on. Tell me in the chat,
and I run `make deploy-play`. Then close Sphaira and **close the game**
(HOME, then close).

## 2. Play test (about 20 minutes)

Start Toy Story: Retro Roundup! holding **R**, start **Toontown-Rewritten-NX
(unofficial)**. The first screen is the new login screen (ADR 0031): check,
and note, each of these:

| # | Check | Note |
|---|---|---|
| L1 | The news board shows a post (title, date, text); the television says "Starting the launcher…", then "Ready." | news shown? how long until Ready |
| L2 | Type your username and password into the form (Remember Me on), press **GO** | the login goes through on the same screen; queue or update lines on the television |
| L3 | After "Starting the game…" the television fills with log lines and an amber "Box64: … blocks" line that grows, until the game's own screen appears | no black screen? how long the lines ran |
| L4 | Next start (step 4 or 6 restarts the app): your username and dots are already in the form; GO alone logs in | prefilled? |

Then pick your toon and, noting the time at each:

| # | Do | Note |
|---|---|---|
| 2a | In a **quiet playground**, stand still for **60 s** | fps feel; anything wrong on screen |
| 2b | Walk around the playground for a minute | stutter? |
| 2c | Go out to a **street**, walk where other toons or Cogs are | fps feel |
| 2d | Fight **one Cog battle** to the end | fps feel, gags animate, sound |
| 2e | Ride the **trolley** and play one game | fps feel, controls |
| 2f | **Fish** at a pond: a few casts | fps feel |
| 2g | Anything else you like (shops, a friend's toon nearby) | — |

For each: **pass** (playable), or **fail** with what went wrong (a crash,
a freeze, missing sound, a control that does not work, too slow to play).

## 3. Soak (one hour)

Stay logged in for **one hour** from the end of step 2, in the game, on
power. Play normally, or leave the toon in a playground, but **move the
stick at least every 4 minutes**: the game logs you out after 5 minutes
idle (its own `inactivity-timeout`), which would end the soak early. Note
the time you start and stop, and whether the game ever froze, slowed down
over time, or closed.

## 4. Sleep and wake

Still in the game: press the **power button** (sleep), wait **30 s**,
press it again (wake). Note what you see: the game carrying on, a
disconnect message (which), a black screen, the app gone. If the game is
still running, carry on; if not, start it again as in step 2 (a second
login is fine) and get back into a playground.

## 5. Wi-Fi loss

In the game: switch on **airplane mode** (HOME → the quick settings →
Airplane Mode; or turn your router off), wait **30 s**, return to the game
(HOME → the game) or turn the router back on. Note what you see: a
disconnect message (which), a freeze, the app gone. Turn airplane mode
off.

## 6. Forced kill

If the game is not running, start it and log in again. In the game,
press **HOME**, then **close the game** (Toy Story: Retro Roundup!) while
Toontown-Rewritten-NX runs: the app is killed with no chance to tidy up.

Start it again holding R, **Toontown-Rewritten-NX (unofficial)**: the first screen
should be **The last session**, saying it ended early, with **Save a
report**. Press it, wait for the line saying where the report went, press
**Continue**, then quit with **+** on the Play screen.

## 7. Send back

Start the game holding R, open Sphaira with its FTP server on, and say
"log" in the chat (I run `make logs`). Also send:

- the table from step 2 with pass or fail and notes;
- your times for each step;
- what you saw at steps 4, 5 and 6;
- the notes for L1–L4 (a phone photo of the login screen and of the
  loading lines helps; **cover the username** if you take one).

## What I check in the logs

- The login screen: `ui: <- news (live)`, `ui: login from the form`, the
  answers sent `(secret, from the form)`, and no password, typed or saved,
  anywhere (`tools/scan-logs.sh`).
- The loading screen: `ui: handoff answered; the loading screen stays up`,
  then `gl: the game asks for the screen`, `ui: released`, and the host
  heap before and after; the time between them is what the screen covered.

- The frame rate (`av: … fps`) in each part of step 2, against the
  targets (quiet playground 30, busy places and battle, trolley, fishing
  24).
- Soak: committed memory, kernel blocks (memory records) and code mappings
  in the first and last 15 minutes of the hour, within 3%.
- Sleep, Wi-Fi loss: what the runtime and the game logged, written up as
  the defined outcome.
- The report (`logs/report-N.txt`): no password, cookie or token
  (`tools/scan-logs.sh`), and under 1 MB.
