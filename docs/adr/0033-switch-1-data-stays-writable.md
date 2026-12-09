# 0033 — On the Switch 1, guest data stays read and write

Date: 2026-12-08. Status: **accepted** (the owner's go-ahead of 2026-12-08:
"fix it here"). The second console run showed it did not reduce the
records; ADR 0034 addresses their cause. It stays: it costs nothing.
Inputs: the Switch 1's first console run
(`docs/hardware/switch1-20261208-handheld.md`), the Switch 2's run of the
same game the same day, `gmem.c`'s note on DATA_UNIT, ADR 0025, ADR 0032.

## Context

The Switch 1 build reached the playground, then gx refused memory: the
kernel's records of the process were at 7,981 of gx's cap of 8,000, with
731 MB of guest memory committed and 1.3 GB of the pool free. The records
grew by about 1,000 every 10 s while the game loaded. The Switch 2 build
peaks at 1,173 in the same game.

On the Switch 1 every guest page is code memory (ADR 0032), and Horizon
never merges the records of a code-memory mapping with its neighbours
(`gmem.c`, DATA_UNIT). A protection change to part of a mapping cuts it in
pieces, and they stay cut when the protection comes back. Allocators make
memory inaccessible and accessible again all the time (trimming, guard
pages, arenas growing). The Switch 2 maps the same data either as physical
memory, whose records the kernel merges again, or, in the window of
images, as memory that keeps no protection but read and write
(`image_protect()`).

## Options

1. **Leave data read and write on the Switch 1 whatever the guest asks**
   (chosen): what the Switch 2 already does in its window of images.
2. Raise the cap: the Switch 1's real limit is unmeasured, and running the
   kernel out of records can take more than this process down.
3. Commit in larger pieces: fewer records per megabyte, but not fewer
   splits; the growth came while little new memory was committed.

## Decision

Option 1, in `set_protection()` (`runtime/host/nx.c`, Switch 1 only): a
data page asked to be read-only or inaccessible is left read and write, and
no call is made. Code pages and data made executable are handled as
before. gx keeps the guest's protection in its own table (`page_state`).

## Consequences

- Nothing the guest relies on is lost: a fault ends the process without a
  word (C1) and signals are not delivered (C9), so a protected page only
  ever turned a guest bug into a silent end; Box64 write-protects nothing
  (ADR 0025).
- A guest bug that writes to memory it made read-only or inaccessible is
  not stopped on the Switch 1, as it is not in the Switch 2's window of
  images.
- Not testable on the bench (its memory is Linux's); the next Switch 1
  console run shows whether the records stay near the Switch 2's.
