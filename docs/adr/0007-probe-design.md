# 0007 — Hardware probe: two builds, results as JSON lines, records in small pieces

Date: 2026-11-29. Status: accepted (Phase 1).

## Context

Phase 1 measures C1–C9 on the owner's console. Three facts shape the probe:
a fault ends the process silently (C1), so every result must already be on
the card when the next step starts; the guest memory gx will get is what
`svcMapPhysicalMemory` maps *after* the loader's heap is shrunk, and a
program that shrinks it can never return to hbmenu (C9, Chromium NX
`__libnx_initheap`); and the logs come back over OunceShell's FTP, another
NRO, so a probe run that ends the game process costs the owner a relaunch.

## Options

1. One NRO that always gives the heap back (like gx). Every run ends the
   game: slow loop, and the "heap as the loader gives it" numbers are lost.
2. One NRO that decides at run time. Not possible: the heap is claimed by
   the allocator before `main` (libounce `init.c`, `_mallocInitialize`).
3. Two builds from one source: `probe.nro` (returns to hbmenu) and
   `probe-memory.nro` (`-DPROBE_GIVEBACK`, gives all but 512 MB back in
   `__libnx_initheap`, ends the process with Chromium NX's `leave()`).

## Decision

Option 3. Results are appended one JSON object per line to
`logs/probe-results.jsonl` and synced after each probe; `logs/probe-report.json`
is rewritten at the end of each set; `tools/probe_report.py` merges the lines
into the committed `docs/hardware/probe-YYYYMMDD-<mode>.json` and checks
that every probe id in the sources has a verdict.

The memory-record probe maps 64 KB pieces with 64 KB gaps, not 1 MB pieces
as the phase prompt says: 12,000 pieces of 1 MB need 12 GB, more than the
console has, while the quantity under test is the number of kernel records,
not bytes. It stops at a refusal, at 12,000 pieces, or when a small SD-card
write fails, then gives every piece back before recording. (A stop at 95 %
of the process's system resource was dropped after the first console run:
that counter read 99.6 % before the probe began and never moved, so it
stopped the probe at once and measured nothing.)

## Consequences

- The owner runs the memory build once per mode and relaunches the game
  after each run (checklist).
- `probe.nro` is 16.8 MB (OunceVK's GL and Vulkan are linked in), above the
  5 MB of the deploy-time criterion; the deploy timing is recorded with the
  real size.
- The record probe can still make the console stop answering if the limit
  is not where it is expected; the checklist says what to do (hold POWER).
