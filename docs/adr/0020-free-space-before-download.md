# 0020 — Free space is checked before the download

Date: 2026-12-02. Status: accepted (Phase 9). Inputs: work item 4 of
`prompts/phase-09-first-boot.md`, `docs/recon/engine-91bff107.md` (sizes),
the pinned launcher's `patcher.py`.

## Context

A start with too little free space must be refused by the launcher UI before
the download. TTR's manifest gives hashes and no sizes, so the space an
update needs is not known in advance. The patcher stages each compressed
file in a temporary folder inside the install folder and decompresses it
there, so a first install needs more than its final size (about 0.68 GB).

## Decision

The adapter's Patcher subclass, in the wrapped download worker (where the
list of files is known, before any byte is written), compares the card's
free space (`statvfs`, which hostfs answers from the fs service) with a
bound (`nx2_shims.space_needed`):

- a first install (no TTREngine): 1.5 GB;
- an update: twice the present size of the files it replaces (a new file
  counts 128 MB), at least 256 MB, never more than a first install.

Less free space: a `status` of severity `error` with both sizes in words,
and `result failed`; nothing is downloaded and the adapter goes on.
`NX2_SPACE_CHECK=0` turns it off for tests of a card that fills during the
download, a path that stays handled (Phase 5).

## Consequences

The bound is a guess with a margin. It may refuse an update that would have
fit; the message says how much to free. The first real install (Phase 9's
hardware run) gives the numbers to tune it.
