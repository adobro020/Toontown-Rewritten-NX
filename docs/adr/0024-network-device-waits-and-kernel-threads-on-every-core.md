# 0024 — The network device waits for the kernel; the kernel's threads on every core

Date: 2026-12-03 (Phase 9). Status: accepted, pending the console run.

## Context

Four console runs stopped the game's download and the login screen at once
(`docs/hardware/phase-09-20261202-handheld.md`). Run 4, against the fake
API, showed every host thread waiting but LKL's virtio-net `poll_thread`,
running inside `nat_poll()` at priority 0x2C on core 0. All the kernel's
threads, the login UI's and the main thread were on core 0 (mask 0x1) at
0x2C. Horizon does not share a core between threads of one priority (only
0x3B is time-sliced). `nat_poll()` said "RX" at once whenever frames were
queued, even when the kernel's receive ring was full and it took none; the
kernel thread that refills the ring was on core 0 behind the poll thread.

## Options

1. Make the poll thread wait when the kernel takes nothing (gx patch).
2. Let the kernel's threads run on every core (Chromium NX does:
   `free_cores()`), so one busy thread cannot hold the others.
3. Lower the poll thread's priority to 0x3B (time-sliced). It would still
   spin, using a core, and a lower priority adds latency to every frame.
4. Give the UI its own core. Does not stop the kernel's livelock.

## Decision

1 and 2. Patch 0019: when the kernel took no frame since the last "RX",
`nat_poll()` sleeps 1 ms and tries again; the heartbeat counts these waits.
`runtime/host/nx.c` sets each kernel thread's core mask to all our cores,
keeping its preferred core, as Chromium NX does. The UI's thread keeps its
core (its Phase 6 frame times were measured there).

## Consequences

- No busy loop at 0x2C in the network path; a full ring costs up to 1 ms
  of latency before frames move again.
- Kernel work spreads over the cores; the login UI no longer shares core 0
  with every kernel thread.
- `tests/unit/test_nat_c.py` checks the wait on the Mac with the real
  `nat.c`; the bench cannot show the livelock (Linux time-slices).
