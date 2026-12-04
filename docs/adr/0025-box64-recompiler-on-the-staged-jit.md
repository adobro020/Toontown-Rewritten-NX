# 0025 — Box64's recompiler on the staged JIT

Date: 2026-12-03 (Phase 10). Status: accepted; G6 open until the evidence
exists. The design, the audit and the numbers: `docs/jit-design.md`.

## Context

Box64's arm64 recompiler writes code into `mmap(RWX)` memory, patches code
in place, and finds self-modified x86 code by write-protecting pages and
catching SIGSEGV. kaiHEN gives executable memory only as RO's mapping (X),
filled by publishing a separate staging buffer (S); the publishing thread's
instruction cache alone is invalidated; no fault is delivered (C1); a block
must not change while another thread runs it; RO keeps 512 mappings for
the whole process.

## Options

1. **Box64 lives in S; code pointers are X** (`X = S + delta` per region):
   the allocator, metadata and every C access stay in ordinary memory;
   only entry points stored for jumping are translated; one range per block
   is published.
2. Box64 lives in X, writes translated to S: every write to a block's
   metadata, the allocator's headers and `dynablock_t` fields (written at
   run time by generated code, `in_used`) would need translating or moving.
   Many more sites.
3. Keep upstream's mapping per chunk: one RO mapping per 2 MiB chunk would
   exhaust the 512 (the engine used 41 chunks at its title screen alone).
4. Thread protocol: (a) a publish epoch with a guard in every jump between
   blocks; (b) deferred linking until every thread has passed the
   dispatcher (a thread blocked in a call never passes it, and returns
   into code that then jumps unguarded); (c) one translating thread that
   stops the others to publish (the prompt's fallback).

## Decision

Option 1, a few 64 MiB regions created on demand (at most 4, cap 16);
publish per block where upstream flushed the cache; protocol 4a; nothing
ever write-protected: file-backed x86 text is immutable, anonymous
executable memory is always tested by Box64's existing `PROT_NEVERCLEAN`
mechanism; call/ret prediction, secondary entry points, in-place `UDF`
patching and the dynacache off; `cntpct_el0` for RDTSC. All as Box64
patches 0004–0010 under a build option `NX2JIT`. The bench reproduces X, S,
the copy, the console's latency, the mapping cap and a per-thread check of
entries.

## Consequences

- A guard of four instructions on every jump between blocks; publishing
  costs about 0.03 ms per block on the console (Phase 1's numbers).
- Staging doubles the code cache's memory, taken from the host heap H:
  128 MiB per region pair. Phase 11 re-budgets H if play needs more.
- Writes to file-backed x86 text are not detected (documented; the engine
  does none up to its title). A self-loop in always-tested code sees a
  change at its next entry, not at once.
- One Box64 binary serves both profiles: `BOX64_DYNAREC=0` is the
  interpreter (Phase 7's), `1` the recompiler.
- If the bench or console shows the protocol unsound or too slow, 4c is the
  fallback, with the owner.
