# Phase 9 hardware runs — 2026-12-02, handheld (the download stops)

**Result: failed at the download, twice.** Both runs logged in with the
owner's account on the console, started the launcher's own download of the
game, and stopped after about 40 MB. The game was never reached. The cause
is not known yet; the next build logs what is needed to find it (below).

The owner's console, handheld (the standing decision: no docked runs),
firmware 23.0.1, kaiHEN 20261117.1. The bench rehearsal was skipped (the
owner's decision): these are the first runs with a login.

- **Build:** `974a963a8a29` plus uncommitted docs (the log says
  `974a963a8a29-dirty`), the tree of PR #40 with "Keep the game's log" on by
  default. `ttr-nx2.nro` SHA-256 `6daf145b…`; `rootfs.ext4` `da53d496…`.
- **Upload:** `make deploy-play`, 216,428,605 bytes in 20 s.
- **Logs:** pulled with `make logs`; `tools/scan-logs.sh` (the key scan)
  found nothing in either pull. The owner's own `--ask` scan was not run, so
  the logs are **not** committed. The first run's pulled copy was deleted
  at the owner's request (with a reset of the card: `launcher.json`,
  `last-session.json`, `ui.json`, and the first run's lines of
  `runtime.log`); what is said of it below was read before.

## What the logs show

| | Run 1 | Run 2 (after the reset) |
|---|---|---|
| Login | accepted (stage `login` at 49.5 s) | accepted (81.2 s) |
| Free-space check before the download | 247.8 GB free, 1.6 GB needed: passed | the same |
| Download | 21 files planned, four at a time, about 10 MB/s | the same, about 18 MB/s |
| Last progress line | 51.9 s, about **35 MB** in all | 84.0 s, about **45.5 MB** |
| After that | only the 10 s heartbeat, to 120 s; then the log ends | heartbeat to 100 s; the log ends |
| Session record | "stopped silently after login" | `"ended": false` after `login` |
| The login UI | its `ui: frames` line (every 5 s while it runs) **never comes again after `ui: screen update`** (50.06 s) | the same (81.89 s) |

- **Both runs stop the same way:** the UI's last line is its switch to the
  update screen, and all four downloads stop about two seconds later, at
  once. The UI's queue from the guest never blocks (`host/gui/gq.h`), so a
  stopped screen alone does not stop the downloads.
- **The update screen asks the card for its free space at once**
  (`host/gui/ui.c`, `host_free` in `host/gui/nx/gui_nx.c`:
  `fsFsGetFreeSpace` on the UI's thread), while the four downloads write to
  the same card through `hostfs_nx`. A call to the card that does not come
  back would stop the screen and, behind it, every write. **This is a lead,
  not a finding:** that call has been there since Phase 6, whose console
  runs downloaded only small test files.
- **Writes do reach the card:** after run 2 the staging folder held the
  four `.bz2` files at exactly the logged progress (9,437,184 bytes for
  `phase_10.mf`, …), and `launcher.json` was whole (225 bytes). An earlier
  guess, that the kernel's cache never wrote to the card, is wrong.
- **Run 1 left `launcher.json` empty** (0 bytes): every later start ended
  at once with the launcher's "Badly formatted launcher.json file" (three
  starts). Whether a silent end can always do this is an open question.
- **How the runs ended is not known:** the logs end without an exit line
  or a HOME close; the owner may have closed the app.

## What the next build logs (gx patch 0018, `runtime/host/nx.c`)

Every 10 s, after the budgets, each part flushed before the next:

- `ui:` frames drawn since the last report, the slowest free-space call,
  and a free-space call that has not come back (with how long);
- `gx: card:` writes, MB and flushes so far, the slowest, and a write or
  flush that has not come back (its size, the file's name, how long);
  `gx: hostfs in 10 s`: gx's own count of each kind of call;
- `gx: nat:` KB in and out, frames each way, and each open connection's
  buffered bytes, unacked bytes and window;
- `gx: … syscalls so far`: each busy thread, and each that has waited 5 s
  or more in one syscall, with the syscall, its first arguments and how
  long;
- `gx: kernel memory:` with Dirty and Writeback.

## Pending

- The next console run with this build (one login), then this record's
  verdict on the cause.
