# Phase 9 hardware runs — 2026-12-02, handheld (the download stops)

**Result: failed at the download four times; fixed and passed with the fake API (run 5b).** The first two runs logged in with the
owner's account on the console, started the launcher's own download of the
game, and stopped after about 40 MB. The game was never reached. The cause
is not known yet; the next build logs what is needed to find it (below).

The owner's console, handheld (the standing decision: no docked runs),
firmware 23.0.1, kaiHEN 20261117.1. The bench rehearsal was skipped (the
owner's decision): these are the first runs with a login.

- **Build:** `974a963a8a29` plus uncommitted docs (the log says
  `974a963a8a29-dirty`), the tree of PR #40 with "Keep the game's log" on by
  default. `Toontown-Rewritten-NX.nro` SHA-256 `6daf145b…`; `rootfs.ext4` `da53d496…`.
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

## Run 3, with the logging build (`e2d661dd87dc` + PR #41's changes)

`Toontown-Rewritten-NX.nro` `3a3eb217…`; uploaded with `make deploy-play`
(216,432,701 bytes in 20 s); one login, accepted at 59.9 s; the update
screen at 60.66 s; the last progress line at **61.74 s, about 21 MB**. The
key scan found nothing; the log is not committed (the owner's `--ask` scan
was not run).

The heartbeat at 70.1 s, the last one:

| Part | What it said | Reading |
|---|---|---|
| `ui:` | 99 frames in 10 s (about 1.6 s of drawing), free space slowest 0 ms, none waiting | the screen stopped at about 61.7 s, **not** in the free-space call |
| `gx: card:` | 84 writes, 20 MB, slowest 12 ms, none waiting | **the card is not stuck** |
| `gx: hostfs in 10 s` | write 5,505 calls, 551 ms | the card kept up |
| `gx: nat:` | busy (its lock is held) | inconclusive: the device's poll thread holds that lock except while it waits |
| threads | the four download threads in `read` on their sockets (3) and `write` (1, 64 KB to fd 13), each for **8.36 s**; the main thread in `futex` | every guest thread stopped inside the kernel at the same moment |
| `gx: kernel memory:` | **never printed**: the heartbeat hung in its one call into the kernel, and no heartbeat came after | **the kernel's processor was not given back** |

**Reading.** At about 61.7 s, the kernel (LKL) stopped serving anyone, and
the login screen stopped drawing, at the same moment; the card and the
free-space call are cleared. In this runtime every syscall, and the
kernel's own threads, run at priority 0x2C, which Horizon does **not**
time-slice; the login UI's thread is 0x2C too (`GUI_PRIO`), the guest's
0x3B is. A thread at 0x2C that keeps running (a loop, or a spin waiting
for a thread of lower priority on its core) would freeze the UI if it
shares its core, and hold the kernel's only processor. This fits all three
runs but is **not shown yet**: the heartbeat does not say which host
thread is running.

## What the next build logs (2026-12-03)

The heartbeat (`runtime/host/nx.c`), every 10 s, after the parts above:

- `gx: host threads in N ms`: each host thread that used the processor
  (the kernel's threads, the timers, gx's and the guest's, the UI, its
  storage thread, audio, input, the watchdog, the probe), how many ms on
  each core, its priority and core. A thread that used 5 s or more of the
  10 is also shown **where it is** (its pc, lr and up to ten callers, as
  offsets in `build/nx/Toontown-Rewritten-NX.elf` for `addr2line`, or in a guest image).
- The kernel's memory report is asked on a thread of its own (`probe`):
  the heartbeat says `the kernel answered in N ms`, or `the kernel has not
  answered for N ms`. After 15 s without an answer, every thread is shown
  where it is, once a minute at most.
- The watchdog runs at 0x2B, above the kernel's threads and the UI (0x2C),
  so one of them that keeps a core cannot silence it.

**A lead, not a finding:** Chromium NX gives the kernel's threads every core
(`free_cores()` in its `host_nx.c`) after a start that "hung now and then"
with all of them tied to one core. Toontown-Rewritten-NX leaves them where `nx_host.c`
makes them, core -2 at 0x2C, the core and priority of the login UI's thread,
and Horizon does not time-slice 0x2C. The Phase 6 console run with the UI
downloaded one 200 MB file without a stop; the real download is 21 files,
four at a time.

## Next run: the same download from the fake API (no TTR account)

`make download-console` serves 500 MB in 21 files (16 to 32 MB each); the
launcher downloads them four at a time into `cache/nx2-test/game` (emptied
first; `game/` is not touched). Checked on the Mac (2026-12-03): the
unmodified launcher downloaded and checked all 21 files of a 42 MB set
against it, four at a time.

1. Mac, terminal 1: `make download-console ADVERTISE=<the Mac's IP>`;
   leave it running (the first start makes the 500 MB set, about a minute).
2. Console: hbmenu, OunceShell (FTP screen). Mac, terminal 2: `make
   deploy-gui` (the NRO, the image, the fake's address and CA, and
   `list.txt` saying `gui`).
3. Close OunceShell and the game; start the game holding R, hbmenu, Toontown-Rewritten-NX.
4. Log in with any name and password (the fake accepts the first try).
5. Watch the update screen. If it stops, wait **two minutes** (the heartbeat
   needs 15 s to call the kernel stuck, then writes where every thread is),
   note the time and the MB shown, then HOME and close the game.
6. If it does not stop, it ends at the stub engine's handoff: note that.
7. OunceShell again; Mac: `make logs`. Before the next real login, `make
   deploy-play` sets `list.txt` back to `play`.

## Run 4, the fake API's download (2026-12-03, build `84677213a498`)

`make download-console` (500 MB in 21 files) and `make deploy-gui`
(216,437,663 bytes in 19 s); one login with fake details, accepted at
26.3 s. **Reproduced without the owner's account:** the four downloads
started at 26.5 s, the last progress line was at **27.26 s (about 15 MB)**,
then nothing, to the end of the log at 221 s. The key scan found nothing.

What the heartbeat said:

- **The kernel never answered again** (`has not answered for 10014 ms` at
  40 s … `191550 ms` at 221 s). The heartbeat itself kept going (0x2B).
- **Every host thread but one was waiting** (in
  `svcWaitProcessWideKeyAtomic` or `svcWaitSynchronization`). The one that
  was not, at 50 s, 110 s and 171 s, is LKL's virtio-net `poll_thread`
  (`virtio_net.c:148`), each time inside `nat_poll` (`tcp_timers`,
  `tcp_output`, `queue_slot`), never in a wait: it **runs without stopping**.
- **It is a kernel thread: priority 0x2C, core 0, mask 0x1**, as are all
  the kernel's threads, the login UI's thread and the main thread. Horizon
  does not time-slice 0x2C: on core 0, nothing else at 0x2C runs.
- The UI drew 0 frames in most 10 s windows after 30 s; one free-space call
  took 60,495 ms. The four download threads sat in `read` (syscall 63).
- The per-core CPU counts were 0 for every thread, including during the
  download: `InfoType_ThreadTickCount` with a core number does not count on
  this console. The next build should read the total (`-1`), as gx's own
  report does.

**Cause (from the code, consistent with every run).** `poll_thread` loops:
`nat_poll` returns "RX" at once whenever the NAT has frames queued for the
kernel, and `virtio_process_queue` can hand them over only if the kernel has
posted receive buffers. With four fast downloads the receive ring fills; the
kernel would refill it on one of its own threads, all on core 0 at 0x2C,
behind `poll_thread`, which never waits. So the ring is never refilled,
`poll_thread` spins forever, and core 0's other threads (the kernel, the
UI) never run again: a livelock. One download at a time (Phases 5 and 6)
never filled the ring.

## The fix (2026-12-03)

- **gx patch 0019** (`gx/nat.c`): when frames wait for the kernel and it
  took none since the last "RX", `nat_poll()` sleeps 1 ms and tries once
  more, instead of answering at once; the heartbeat's `nat:` line counts
  these waits. Unit test `tests/unit/test_nat_c.py`: the real `nat.c`, a
  kernel that takes nothing, 50 polls must take 45 ms or more (on the code
  without 0019 they took 0.01 ms and the test fails).
- **The kernel's threads may run on any core** (`runtime/host/nx.c`,
  `create_kernel_thread()`, as Chromium NX does), not all on core 0 with the
  login UI.
- **The heartbeat reads each thread's total CPU time.** The total has also
  read at most 1% on the console so far (gx's own report): treat it as a
  hint. The "where every thread is" report found the spinning thread.

## Runs 5a and 5b, the fix on the console (2026-12-03, build `0cac3d0c8af9`)

`make deploy-gui` (216,437,663 bytes in 19 s); the fake API restarted (its
one scripted login was used by run 4).

- **5a, two starts: did not reach the login.** Run 4's freeze had left
  `data/launcher/launcher.json` empty (0 bytes, written at 17:42, during
  the freeze), and the unmodified launcher refuses it: `Badly formatted
  launcher.json file … Expecting value: line 1 column 1` at 2.0 s, then
  the UI's fatal screen. Run 1 had left the same. The empty file was
  deleted over FTP with the owner's approval.
- **5b: passed.** Login at 15.7 s; the 500 MB in 21 files, four at a time,
  from 15.8 s to the handoff at **64.2 s** (about 10 MB/s over Wi-Fi); the
  launcher's SHA-1 checks, then the stub engine: `TTR_GAMESERVER present,
  TTR_PLAYCOOKIE present`, `TEST adapter-ui PASS (exit 0, 64571 ms)`, `tests
  done: 1 passed, 0 failed, of 1`; the app closed to HOME (C9). Fake API:
  `27 requests served; big files asked 21 time(s); login done: True;
  unexpected: none`.
- **The fix at work:** `3228 waits for a full ring` by 60 s (patch 0019:
  each one a 1 ms sleep where the old code spun); 500,627 KB in; the
  kernel answered every heartbeat (66 to 119 ms).
- **The login UI never stalled:** `frame times on the update screen: 2882
  frames, p50 16.7 ms, p95 18.4 ms, max 23.7 ms` (Phase 6's bar: p95 under
  20 ms).
- **The total CPU counter works:** each download thread about 5 s in 10 s
  (only the per-core form read 0).
- The key scan (`tools/scan-logs.sh`) found nothing.

## Pending

- ~~An empty `launcher.json` left by a crash stops every later start~~:
  the adapter now removes a `launcher.json` that holds only blanks or NULs
  before the launcher reads it, starts from its first-run settings and
  says so on screen (a warning); test
  `tests/adapter/test_scenarios.py::test_empty_settings_left_by_a_crash`
  (empty and 225 zeros; both fail without the change).
- The real login and the engine on the console: **skipped by the owner's
  decision (2026-12-03)**, left to Phase 10's engine run. The console has
  build `e83d6b8be710` and `list.txt` saying `play` (uploaded, not run).
