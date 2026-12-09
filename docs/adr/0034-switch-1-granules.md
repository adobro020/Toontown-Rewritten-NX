# 0034 — On the Switch 1, guest data is mapped by the 256 KB granule

Date: 2026-12-08. Status: **accepted** (the owner's go-ahead of 2026-12-08:
"fix it here"). The fourth Switch 1 run played 673 s with at most 6,807
records (`docs/hardware/switch1-20261208-handheld.md`).
Inputs: the Switch 1's third console run, build `a733949`
(`docs/hardware/switch1-20261208-handheld.md`), ADR 0032, ADR 0033.

## Context

The Switch 1 ran out of the kernel's records at the playground three runs
in a row, with 1.3 GB of the pool free. ADR 0033 (no protection changes to
data) changed nothing. The third run logged the records and the calls every
10 s. At the end there were 7,884 records in the guest's window, 4,348 of
them under 64 KB: 3,543 of the mapped code memory (type `0x9`) and 4,181 of
the heap behind it (`0x5`, borrowed). There were bursts of 284 to 646 map
calls under 64 KB per 10 s, none of them ever unmapped, with no protection
changes to data and no remaps. On the Switch 1 every guest map is a code
mapping (ADR 0032), and the kernel never merges code mappings: each map call
costs two records, however small. gx commits data by the megabyte only when
the megabyte is untouched (`gmem.c`, DATA_UNIT); allocators that fill a
megabyte a few pages at a time map it in hundreds of calls.

## Options

1. **Map the aligned 256 KB granule around what is asked, and keep the
   pages nobody asked for as mapped spares** (chosen).
2. Raise gx's cap of 8,000: the Switch 1's real limit is unmeasured, and
   running the kernel out of records can take down more than this process.
3. Commit whole megabytes in gx: a change to Chromium NX's `gmem.c`, and
   for every console, when only the Switch 1 needs it.

## Decision

Option 1, in `runtime/host/nx.c` (Switch 1 only):

- A data commit (anything not executable) maps whatever is unmapped of the
  64-page granules around it, within the free run of the window, in one
  call per piece of the pool. Every page is read and write. The pages
  asked for are taken from these spares.
- Data let go becomes a spare again; a granule is unmapped when nothing in
  it is in use. A spare that held data is zeroed when it is handed out.
- Code commits unmap the spares under them first, then map as before.
- When the pool is short (less than an eighth free, or a map fails), only
  what is asked is mapped, and on a failure all the spares are given back.
- The 10 s report adds the spares' size.

## Consequences

- Records: about one pair per granule in use, where it was one pair per
  call. In `tests/unit/test_nx1_memory_c.py`, which runs this code against
  a model of the kernel, an allocator-like churn ends with 68 records for
  72 granules; the code before mapped 43,000 times for the same work.
- Memory: up to 252 KB of spares per granule in use count against the pool.
  The pool short rule bounds them.
- Code that lands in the middle of a granule cuts it, and refilling the
  hole costs records again; images are the only code commits seen.
- The same test caught a bug from ADR 0033: when data that was already
  read and write was asked to be read-only, `set_protection()` returned an
  uninitialized result (devkitA64's GCC did not warn; clang does).
- On the console: the game played; the mapped side fell from 3,543
  records to about 1,980, and the heap's side (about 4,600) is now most of
  the 6,807 at the peak.
