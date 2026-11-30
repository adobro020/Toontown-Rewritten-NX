# 0010 — Host heap H, and the budgets the nx2-like bench enforces

Date: 2026-11-29. Status: accepted (Phase 3). Inputs: Phase 1 budgets
(`docs/STATUS.md`), `docs/hardware/probe-summary.md`, Chromium NX `8652bc7`
`gx/host_nx.c`.

## Context

On the console the game process has 9,152 MiB. hbloader's heap takes almost
all of it; `__libnx_initheap` gives back all but H, and gx maps the guest's
data with `svcMapPhysicalMemory` out of what was given back (C5). Phase 1
measured 8,512 MiB of guest data with H = 512 MiB. Chromium NX keeps
H = 3 GiB: Zink and NVK, a 1 GiB pool of heap pages behind the image window,
192 MiB of LKL kernel memory, thread stacks, the video decoder.

H has to hold: LKL's memory (`mem=`: tmpfs, sockets, page cache), the pool
behind native images (code and data of aarch64 programs and libraries:
CPython, its extensions, Box64 and the native libraries it wraps), host
thread stacks (Zink wants ≥ 4 MB), the GUI, and the GPU driver, whose
allocations come out of the heap (Chromium NX's comment on Switch 1
textures; OunceVK's Vulkan heap is reported as 9.5 GB but backed from the
process's memory). TTREngine itself is x86-64 and therefore guest data
(decision 4), not image pool.

## Decision

**H = 2 GiB**, split as a starting budget:

| Part | Size | Why |
|---|---|---|
| LKL kernel memory | 256 MiB | Chromium NX ran a browser in 192 MiB with its cache dropped when short; the game's files are on hostfs, the launcher's downloads are streamed to the card |
| Image pool | 512 MiB | CPython + `cryptography` + `requests` + Box64 + wrapped libraries are well under 200 MiB of code and data; Chromium NX's 1 GiB pool served a 300 MB browser |
| GPU driver, textures, GUI | ~1 GiB | TTR is a 2000s-era engine; Phase 8/11 measure and may move this |
| Host stacks, libraries, rest | ~256 MiB | 96 threads × ≤ 2 MiB worst case is below this only because most host threads are small |

The guest's data then gets about **6,976 MiB** (8,512 − 1,536). Phases 8
and 11 re-measure; changing H is one constant (`TTR_HOST_HEAP` in the
console host) and this table.

**What the nx2-like bench enforces** (`make test-nx2like`; the host layer
`runtime/host/bench.c` with `GX_NX2LIKE=1`), as refusals where the console
refuses and as loud aborts where the console would end the process:

| # | Rule on the bench | On violation |
|---|---|---|
| C1 | Any fault in guest code | abort: `nx2like: C1 ...` with the address (the console ends silently) |
| C2 | Memory writable and executable at once, by `mmap` or `mprotect` | abort: `nx2like: C2 ...` |
| C2 | Code outside the image window (anonymous data made executable) | refused (`-EACCES`/`-ENOMEM`) as on the console, logged once |
| C2 | Live code mappings (what the console asks RO's `MapJitCode` for: one per executable run of the image window) | abort above **512** (measured for gx on the console, 2026-11-29: RO refused the 513th; first set to Phase 1's 270, see below) |
| C3 | `host_shared_new()` | always refused (as `svcCreateSharedMemory` is absent); a second simultaneous view of one shared file aborts: `nx2like: C3 ...` |
| C4 | Code made executable that still reads `cntvct_el0` | abort: `nx2like: C4 ...`; gx's loader patches it to `cntpct_el0` in file-backed code in this mode, as on the console |
| C5 | Image window 1,280 MiB, pool 512 MiB, data 6,976 MiB committed | refused (`-ENOMEM`), as on the console |
| C6 | Kernel memory blocks over the arena, counting the unmapped gaps between mappings (adjacent mappings with the same state merge, as the probe saw for `svcMapPhysicalMemory`) | abort above **8,000** |
| C8 | Signals | never delivered (gx's own behaviour; `kill`/`tgkill` end the process) |

Every run prints its peaks: kernel blocks, code mappings, committed data,
image pool use.

The console host uses the same limits: 8,000 blocks counted with
`svcQueryMemory` over the whole address space (gaps included, unlike
Chromium NX's 8,500 mapped blocks), the code mapping count from its own
table, and prints the same peaks.

## Consequences

- 6,976 MiB of guest data is comfortably above what TTREngine used under
  Box64 on Linux (Phase 2), so the budget has room for Box64's dynarec
  cache later.
- The block model on the bench is an approximation of Horizon's block
  manager: it is checked against the console's `svcQueryMemory` count in
  the Phase 3 hardware run, and corrected if the two disagree.
- The code-mapping cap was first 270 (Phase 1's scattered 4 KB JIT regions,
  refused by the kernel). The Phase 3 console run measured gx's own: 252
  mapped libraries made 512 code mappings and RO refused the next one
  (`0x416`), with kernel blocks at only 1,216: RO's per-session table is the
  limit for gx's contiguous mappings, not the kernel. The cap is 512, and it
  is shared with the dynarec's JIT regions (Phase 10), which go through the
  same RO session (`docs/hardware/phase-03-20261129-handheld.md`).

**Update (Phase 4, 2026-11-29).** gx's arena is 512 GB on both hosts (the
stack and alias regions were 392 GB apart in one launch). Its page table is
128 MB of the NRO's bss, 64 MB more than before, taken from the process's
memory before the heap is given back: the guest's data shrinks by about
that much. nx2-like's data window is now the arena's top 128 GB.
