# Switch 1, first console run (2026-12-08, handheld)

Build: `15bf12d3a3be` (`build/nx/Toontown-Rewritten-NX.nro`, built on the
owner's Mac with their private icon), `rootfs.ext4` `838222fd…`. Atmosphère,
the Homebrew Menu in a game's place. Log pulled read-only over the console's
FTP server (the SD card at `/`, not `/sdmc:` as on Sphaira); kept on the
Mac, not committed (it names the account).

ADR 0032 said the Switch 1 build had never run on a console. This is the
first run, and it went much further than the bench could promise.

## Sessions

1. Four starts without `rootfs.ext4` in the folder: the login screen drew
   (`OpenGL ES 3.2 Mesa 20.1.0-rc3, NV120`, 1280x720, 16.7 ms frames), then
   "launcher stopped": `gx: no sdmc:/switch/Toontown-Rewritten-NX/rootfs.ext4`.
   The owner's setup, not the build; the screen should name the missing
   file.
2. With `rootfs.ext4`:

| Time | What happened |
|---|---|
| 0.6 s | Guest memory: one pool of 2032 MB from the heap, 47 GB of addresses in 6 runs; host heap 0 MB kept (`HOST_HEAP` 0) |
| 1.5 s | The login screen; CPython and the launcher run on the A57 |
| 6.4 s | The news: TTR's latest post, live |
| 26.9 s | First login refused: the password was mistyped (the launcher's own answer) |
| 44.4 s | Second login accepted; 21 files to download |
| 44–331 s | The game's 21 files downloaded and patched |
| 331 s | The handoff: `execve` into Box64 and `TTREngine` |
| 410 s | The game's GL context (79 s of engine start-up on the A57) |
| 410–487 s | The game drew 822 frames, 2–10 fps while loading, with audio and no underruns; it reached `localAvatarPlayGame` (the toon entering the playground) |
| 487.7 s | `gx: the kernel is short of memory records (8001)`: a 4 KB guest mmap refused, Box64 "Out of memory allocating 376 bytes", SIGABRT, exit 134 |

## Verdict

**Fails at the playground: kernel memory records.** Not memory: the guest had
731 MB committed of a 2032 MB pool, 1341 MB still free. The records (the
kernel's memory blocks, gx's cap 8,000, the limit measured on the Switch 2)
grew from about 600 during the launcher to 865 at the handoff, 2,300 while
the engine started, then about 1,000 per 10 s while the game loaded:
4,634, 5,112, 6,335, 7,409, 7,981. The Switch 2 build peaks at 1,173 in the
same game (`build/console-logs/20261208-021*`).

Why: the Switch 1's memory model (ADR 0032, Chromium NX's) maps every guest
commit as code memory from a pool of the heap. Each commit takes pool pages
wherever they are free, so the pool's side and the guest's side both split
into a block per piece, and every permission change splits again. The
Switch 2's `svcMapPhysicalMemory` has no pool side to split.

Next (not done): keep the records down on the Switch 1, by committing in
large aligned chunks each backed by one contiguous piece of the pool, so
neighbouring commits merge on both sides. Raising the cap instead needs the
Switch 1's real limit, which nothing here has measured; exhausting the
kernel's records can take down more than this process.

Also seen, all working on a Switch 1 for the first time: Mesa's GL for the
login screen and the game, the staged JIT over libnx code memory (one 64 MB
region, 65,215 publishes, 0 violations), the counter rewrite (3 reads),
audio, the network (TLS to TTR, the download), the console's FTP pull.

## Second run: build `086f602` (ADR 0033), through a 39-bit forwarder

The forwarder gave 232 GB of addresses (`0x434e800000`–`0x7fff000000`,
the first run had 47 GB under 64 GB) and the same 3 cores. Logged in,
handoff at 67 s, the game's GL context at 150 s, 935 frames, then the same
end at 227.6 s: `short of memory records (8001)`, signal 6, exit 134.

| | First run (`15bf12d`) | Second run (`086f602`) |
|---|---|---|
| Records at the handoff | 865 | 770 |
| After the engine started | 2,332 | 2,349 |
| While the game loaded | about +1,000 per 10 s | about +1,000 per 10 s |
| At the end | 7,981 | 8,001 |

ADR 0033 (data left read and write) changed nothing measurable: the
records do not come from protection changes to data. About 590 MB of new
guest memory came with about 7,000 records, some 3,500 mappings averaging
170 KB, where gx commits data by the megabyte. Build `a733949` logs, every
10 s, the records by region and memory type and the memory calls by size,
for the next run to say which calls make them.

## Third run: build `a733949` (the records logged)

The same end at 226.4 s (`short of memory records (8001)`, exit 134), with
721 MB committed at most. At the end the 10 s report said: 7,884 records in
the window, 4,348 of them under 64 KB, 107 elsewhere, 0 in the pool; by
type `0x9` (code memory, mapped) 3,543 and `0x5` (the heap behind it,
borrowed) 4,181. Map calls per 10 s near the end, under 64 KB / under 1 MB
/ more:

| Time | Map | Unmap | Data made read and write | Remap |
|---|---|---|---|---|
| 187 s | 0/216/0 | 0/205/0 | 0 | 0 |
| 197 s | 0/128/23 | 0/107/19 | 0 | 0 |
| 207 s | 413/179/11 | 0/64/16 | 0 | 0 |
| 218 s | 342/229/42 | 0/130/37 | 0 | 0 |
| 226 s | 284/190/19 | 0/66/19 | 0 | 0 |

Small maps, hundreds per 10 s, never unmapped: each a code mapping of its
own, two records the kernel never merges. Not protection changes (ADR 0033
made none, and none were asked). ADR 0034 maps data by the
256 KB granule and keeps unused pages as spares; next run pending.

## Fourth run: ADR 0034 (granules), build `d195122-dirty`

Built a few minutes before commit `599a6c0`, from the same `nx.c`.
**The game played: 673 s, exit 0**, ended by the owner from the toon
chooser ("Normal exit"), 0 audio underruns.

| Time | What happened |
|---|---|
| 42.7 s | Handoff to Box64 and `TTREngine` |
| 126 s | The game's GL context (GL 4.3 compatibility, Mesa 20.1.0-rc3, NV120) |
| 178 s | Toon chooser |
| 221 s | Daisy's Garden playground (`localAvatarPlayGame` loaded) |
| 270–577 s | A street (zone 5102) and back to the playground, twice; a battle |
| 667 s | Back to the toon chooser, disconnect, normal exit |

Records (all the kernel's, gaps counted): about 2,000 after the engine
started, 6,177 at 309 s, then flat between 6,600 and 6,800 while playing;
**the peak 6,807 of gx's 8,000**. By type at the peak: `0x9` (mapped code
memory) about 1,980, down from 3,543 at the third run's end; `0x5` (the heap
behind it) about 4,600, of which about 2,050 borrowed. Spares 10–18 MB. Map
calls under 64 KB fell from hundreds per 10 s to a handful.

Frame rate: 4,741 frames in 547 s of game, about 8.7 fps on average,
0.3–17 while loading or walking, 49 at most; Phase 11's targets are not met.

What remains: the margin is about 1,200 records, and most of the records
are now the heap's side: the free gaps of the pool between borrowed pieces
are records of their own. A longer session or a busier zone may still reach
the cap. Next: keep the pool's free pages in fewer runs (pieces of the pool
for a granule taken next to each other, freed granules given back whole).
