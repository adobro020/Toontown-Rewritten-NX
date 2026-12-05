# 0027 — kaiHEN 20261201.1: RO's JIT records follow the console; images stay as they are

Date: 2026-12-05. Status: accepted (Phase 11 side task). Inputs: kaiHEN
`605b6ba` (20261201.1) against `3695f36` (20261117.1): `libkaihen/JIT.md`,
`libkaihen/include/kaihen.h`, `kaihen/protocol.h`, `ro/source/session.h`,
`session.cpp`, `mapping.cpp` (`docs/upstream-notes.md`, "Phase 11: kaiHEN
20261201.1"); ADR 0010 (the console's budgets); STATUS question 15.

## Context

C2's cap was RO's 512 JIT records per `ldr:ro` session, shared by gx's code
mappings (two per native library) and the staged-JIT regions. kaiHEN
20261201 replaced it with one 4096-record table for all RO clients, of
which one client may hold 3584 (`RoMaxJitPerClient`), and added
`kaihenMapJitImage` (65017): one heap span mapped as one RO record, each
range R, RW or RX. Our NRO is one client (hbloader's session). The console
may still run an older kaiHEN, and the app cannot ask RO for its table
size. Today's use is far from either cap: the engine's run peaks at 27–28
code mappings, the recompiler at one 64 MB region per program.

## Options

1. **Keep 512 everywhere.** Correct on every kaiHEN, wastes nothing today,
   but the console log and the docs would understate what a current
   console gives, and gx's table (1,024) would cut a 20261201.1 console
   short of RO's 3584.
2. **Learn the limit at start from HEN's protocol version** (≥ 14 means
   20261201.1 or later: 3584; anything else or no answer: 512), size gx's
   table for RO's whole 4096, report the limit, let RO refuse as before.
   The bench models 512 by default and 3584 on request.
3. **Probe RO**: send a 65017 with bad arguments and tell an unknown
   command from a refused one. Distinguishes 20261201 too, but depends on
   error codes that changed between releases (BadInput before 20261129),
   for one release's gain.
4. **Map each native library with `kaihenMapJitImage`** (code and data as
   one record): see below.

## Decision

**Option 2.** `runtime/ext/rolimit.h` holds the rule; `runtime/host/nx.c`
asks HEN once when it opens RO's session (a stage marker around it, C1)
and logs the result; its table of RO mappings is 4096, so RO or the
kernel refuses first, as STATUS question 15 decided. 20261201 (protocol
13) is treated as 512: safe, and its own notes point users to 20261201.1.
The bench's nx2-like mode keeps 512 by default, so whatever passes it runs
on the oldest supported console; `GX_KAIHEN_PROTOCOL=14` models the new
one. **Box64's region count is not raised** (default 4, hard cap 16): the
records were never what bounded it (the kernel refused small scattered
regions at about 270 in Phase 1, and staging costs heap); a change needs a
measured code-cache shortfall first.

**`kaihenMapJitImage` is not adopted for gx's library loading.** It would
save about one RO record per library (the engine: about 14 of 27), which
neither cap needs. Against it: gx sees a library as a sequence of `mmap`s
and `mprotect`s from `ld.so`, not an image with a known layout; RO sets an
image's permissions once and unmaps it only whole, so `ld.so`'s RELRO
`mprotect` after relocation would mean unmapping and remapping the whole
image (its data briefly unreachable, C1); data pages would become code
memory, which `image_protect()` (data ↔ code by `svcMapMemory` and
`MapJitCode`) does not handle; kernel blocks (C6) stay the same, one per
permission run; it needs 20261201+ and so a second path for older
consoles; and none of it runs on the bench, whose host has no RO. Revisit
if code mappings, not kernel blocks, ever become the limit.

## Consequences

- The console log says which kaiHEN protocol it found and RO's limit; the
  budgets line reads "code mappings N (at most P of L)".
- Unit test `tests/unit/test_rolimit_c.py`; bench `tests/bench/run.sh`
  nx2like: `jitcount-ro512` (the 513th mapping ends the run, C2) and
  `jitcount-ro3584` (1,000 libraries, 2,000 mappings, pass).
- The root image carries `jitcount` and a `jitlimit` list (`make
  deploy-jitlimit`) so the owner can measure RO's limit on the console
  after updating kaiHEN (`docs/hardware/kaihen-20261201-checklist.md`);
  the probe's `jit.region_count` is judged against the learned limit.
  Hardware results are pending.
- If a later kaiHEN changes the table without a protocol bump, the worst
  case is a wrong number in the log: RO's refusal is still handled.
