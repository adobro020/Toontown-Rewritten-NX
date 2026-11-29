# 2026-11-29, session 4: handheld, memory build, commit 18534168cb85

The session's lines from `logs/probe.log` and `logs/probe-results.jsonl`
(pulled with `make logs`, read in full, no secrets). First probe run in a
freshly started game process (session 3 ended the previous one).

- `memory.physical_giveback`: again **8,512 MB** mapped (0.6 s), then
  `0x10801` LimitReached; identical to session 3.
- `memory.records`: **5,216 pieces of 64 KB** mapped with 64 KB gaps, then
  `0xce01` (kernel OutOfResource): a clean refusal, no hang; the SD card
  answered at every check and after everything was given back. At that
  point the process had **5,238 mapped blocks and about 10,460 blocks in
  all** (each piece is a mapped block plus an unmapped gap: 10,030 at the
  5,000-piece check). The process's system resource grew linearly, about
  390 bytes per piece (about 195 bytes per block), from 352,256 to
  2,088,960 of 2,097,152 bytes: the refusal is that 2 MB pool running out.
  Mapping stayed fast to the end (about 0.07 ms per piece).
- The system-resource counter is a high-water mark for the game process,
  not for one program: it read 1 MB at session 1's start, 2,088,960 from
  session 2 on (sessions 1-3 ran in one game process, after session 1's
  JIT region count), and 323,584 at the start of this session in a new
  process. Programs started from hbmenu share it.
