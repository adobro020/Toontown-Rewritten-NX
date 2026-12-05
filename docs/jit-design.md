# Box64's recompiler on kaiHEN's staged JIT (Phase 10)

Written 2026-12-03, before the code (phase prompt step 1), and kept current
as the port lands. Read at: Box64 v0.4.4 (`2f130fab`, the pinned submodule,
plus `box64/patches/`); kaiHEN `3695f36` (`libkaihen/JIT.md`,
`libkaihen/source/jit.c`, `include/kaihen.h`, `kaihen/protocol.h`);
libounce `7270a6a` (`nx/include/switch/kernel/jit.h`,
`nx/include/switch/arm/cache.h`). Decision record: ADR 0025. Numbers from
Phase 1: `docs/STATUS.md` "Budgets from Phase 1" item 3 and
`docs/hardware/probe-summary.md`.

Names used below: **X** is the execute mapping RO made (read and execute,
never writable by this process), **S** is the staging buffer (ours, read and
write, *not* an alias of X), **publish** is RO copying bytes from S into X.

## 1. The rules, and what each one forces

| Rule (JIT.md, Phase 1) | What it forces here |
|---|---|
| X ≠ S, and S is not an alias | every byte the recompiler writes goes to S; X is only ever read (fetched) by the CPU |
| code runs only once published (an IPC to RO); `kaihenJitPublishRanges` sends sparse ranges in one request | a block is unreachable until its bytes are published; publish once per finished block (§4) |
| 512 live JIT mappings per RO session (3584 for this program of a shared 4096 from kaiHEN 20261201.1, ADR 0027), shared with gx's code mappings (2 per native library) | a few large regions, never one per block or per Box64 "chunk" (§2) |
| staging costs as much memory again | regions are sized from what the engine needs, created on demand (§2) |
| publish invalidates the instruction cache of the calling thread only; other threads must synchronise and invalidate before entering new code | a publish epoch and a guard on every jump between blocks (§5) |
| a block must not be modified while another thread executes it | published code is never modified: no in-place patching at all (§6) |
| no fault is delivered (C1, C8) | no write-protection of x86 pages, no SIGSEGV-based self-modifying-code detection, no SIGILL tricks; a guest fault ends the process (§7, §8) |
| generated code must not read `cntvct_el0` (C4) | RDTSC uses Box64's software counter; the fallback emits `cntpct_el0` (§9) |
| W^X: never writable and executable (C2) | Box64 never asks the host for `PROT_EXEC`; its code memory comes from nx2jit only (§3) |

## 2. Regions

- **Size and count.** A region is one `jitCreate` (console) or one bench
  region (§11): 64 MiB of X plus 64 MiB of S. The first is made when the
  recompiler first needs memory; more are made when one is full, **at most
  4** (`BOX64_NX2JIT_REGIONS`, 1–16). Stock Box64 used 32.5 MiB of code
  cache for the engine up to its title screen (Phase 2:
  `docs/recon/engine-91bff107.md`, 41 `rwxp` mappings), so one region covers
  the title and two or three cover play; the run's log says how many. The
  prompt's cap (≤ 16 mappings) is enforced by nx2jit itself.
- **Why few and large.** Phase 1: 256 MB regions create in 13 ms; only about
  270 small scattered regions could live at once (the kernel refused), and
  RO's 512 records are shared with gx's two per library (the engine's run
  uses 27, `docs/perf/engine.md`). Four regions leave the budget almost
  untouched. kaiHEN 20261201.1 raises RO's records to 3584 for us (ADR
  0027); the region count and size are **not** raised for that: the
  kernel's limit on small scattered regions (about 270) and the heap's
  room for staging are what bound more regions, and only a measurement of
  the engine's code cache would justify a change (§13).
- **Where the memory comes from.** On the console, `jitCreate` takes the
  locked backing and the staging buffer from the host heap H (ADR 0010:
  2 GiB). Two regions cost 256 MiB of H. That is inside H's "rest" today and
  is re-measured in Phase 11 with the GPU's share; the region size is one
  setting.
- **Fixed offset.** Within a region, `X = S + delta`, one `delta` per
  region. Relative addressing (branches, `ADR`, `LDR` literal) emitted at
  `S + o` is therefore correct when it runs at `X + o`: the distance is the
  same. Only absolute code addresses need translating (§3, audit
  category A).

## 3. Allocation inside regions: Box64 lives in S

Box64's dynarec allocator (`custommem.c` `AllocDynarecMap()`) carves its
"chunks" (128 KiB for a library's first, 2 MiB after) out of `mmap(RWX)`
and keeps its allocator headers (`blockmark_t`), each block's back-pointer,
the code, its constant table (`table64`), the `jmpnext` stub and the
metadata (`dynablock_t`, `instsize`, `arch`, `callret`, `sep`, relocations)
side by side in it.

The port keeps all of that **in S**, unchanged, and changes only where a
chunk comes from: `nx2jit_chunk_alloc()` hands out 64 KiB-aligned chunks of
S from the regions (first fit; chunks come back on `DelMmaplist`, i.e. when
a library is unloaded). So:

- every read and write Box64's C code makes goes to S, ordinary memory;
- `dynablock_t.block` and `dynablock_t.jmpnext`, the two **code pointers**
  that are jumped to, hold **X** addresses (`nx2jit_x()`); `actual_block`
  (the allocation) stays an S address;
- what the CPU must fetch or read from X is published: the back-pointer
  word before the code (the code reads it with `LDR` literal), the code,
  `table64` (read by `LDR` literal) and `jmpnext` (code + two data words).
  That is one contiguous range per block, `[actual_block, jmpnext end)`.
  The metadata after it is never read through X and is not published.

## 4. When to publish

**Per block, at the end of `FillBlock64()`** (and of `CreateEmptyBlock()`
and `create_updateflags()`), where upstream calls `ClearCache()`; then the
block is put in the jump table (`addJumpTableIfDefault64()`), never before.
One `nx2jit` publish = one host call = one RO request of one range.

Measured on the console (Phase 1): 0.024 ms for a 4 KB range, 0.55 ms for
1 MB, about 0.37 ms per MB in a full publish. A typical block is 0.2–4 KB:
about 0.03 ms each. A cold start translating 100,000 blocks would spend
about 3 s publishing, which is small beside the translation itself;
batching is in §13 (tuning), to be done only if the bench and console
statistics (`nx2jit: publishes N, bytes B, time T`) show it is worth it.
The bench injects the console's latency (§11) so the bench's numbers carry
the cost.

## 5. Threads: the publish epoch

A **global epoch** `E` counts publishes. The host keeps a **journal** of the
last 4,096 published ranges with their epochs. Each thread has a **seen
epoch** `T` (host side: per host thread; Box64 side: mirrored in its
`x64emu_t`).

- **Publish** (the translating thread, under Box64's `mutex_dyndump`):
  host call → RO copies S to X and cleans the data cache → the host
  invalidates the range on this thread → `E += 1` with release order →
  journal entry → the caller's `T = E`. Only *after* that does Box64 store
  the block's X address in the jump table (a release store).
- **Sync** (`nx2jit_sync()`, any thread): read `E` (acquire); if `T < E`,
  invalidate the instruction cache over every journal range with epoch in
  `(T, E]` (or over each region's used part when the journal has wrapped),
  `dsb ish; isb`, then `T = E`. A host call; only taken when `T ≠ E`.
- **Where a thread enters generated code**, and how each path syncs:

| Path | Where | How it syncs |
|---|---|---|
| from C: `EmuRun()` → `native_prolog()` | `dynarec.c` | `nx2jit_sync()` before `native_prolog()` |
| from C: the linker `LinkNext()`/`LinkNextInvalid()`, returning an address that `arm64_next` branches to | `dynarec.c`, `arm64_next.S` | `nx2jit_sync()` before returning |
| block to block through the jump table (every `jump_to_next`, every indirect jump, `ret` without call/ret prediction) | generated code | **the guard**, below |
| a block's own relative branches | generated code | none needed: same code, already entered |
| return into a block after a C helper or a wrapped call | generated code | none needed: the thread is returning into code it entered |
| `jmpnext` stubs (blocks that must be tested, dirty marks) | generated code → `arm64_next` → `LinkNext()` | through the linker |
| call/ret prediction (`BOX64_DYNAREC_CALLRET`), secondary entry points (`SEP`) | generated code | **turned off** (§6) |

- **The guard**, emitted in `jump_to_next()` (`dynarec_arm64_helper.c`)
  between loading the target from the jump table and branching to it:

  ```
  ldar  x2, [slot]               // the target, with acquire (was ldr)
  ldr   w3, [xEmu, #nx2_epoch]   // T, this thread's seen epoch
  ldr   x4, =&nx2jit_epoch       // table64 literal
  ldr   w4, [x4]                 // E
  cmp   w3, w4
  b.ne  → arm64_next             // behind: through the linker, which syncs
  blr   x2
  ```

  Why it is sound: the publisher's order is publish → `E++` → store the
  target in the slot (release). A thread that reads the *new* target with
  acquire then reads an `E` at least as new as that publish; if its own `T`
  is behind, it goes through the linker (fixed, old code), which syncs and
  returns the block. A thread that reads the *old* target branches to old
  code, which it may run. The guard is in the **jumping** block, which the
  thread has already entered, so the guard itself is never stale code.
  The linker path (`arm64_next`) expects the x86 address in `x1` and the
  return address in `x30`, which the jump sequence already sets.
- **Cost**: four instructions and two loads per jump between blocks, plus
  `ldar` for `ldr`. Measured in §12.
- **The bench checks it** (§11): in nx2-like mode every block's entry
  compares the block's publish epoch with the thread's seen epoch and
  reports an entry without invalidation as a violation. That check is in
  the *entered* block, independent of the guard in the jumping one, so a
  path that skips the guard (one this table missed) is caught.

## 6. Invalidation, reuse, and no patching of published code

Upstream writes into emitted code at run time in two ways, both gone:

- **`ARCH_NOP` → `ARCH_UDF` patching** of call/ret landing points and
  self-loops, so that a return into a dirty block traps with SIGILL
  (`dynablock.c` `InvalidDynablock()`, `MarkDynablock()`,
  `DBGetBlock()`, `dynarec_native.c` `FillBlock64()`,
  `signals.c`). It writes into code another thread may execute, and needs
  a delivered SIGILL. **Disposition:** call/ret prediction is forced off
  (`BOX64_DYNAREC_CALLRET=0`, so no landing points are emitted), `SEP` off,
  and under NX2JIT the patching code is compiled out; self-loops are
  emitted the upstream way for architectures without `ARCH_NOP` (the block
  becomes "always test" instead), see §7.
- **The dynacache** (`MmaplistAddBlock()`, `ApplyRelocs()`) maps files
  `RWX` and relocates code in place: **off** (`BOX64_DYNACACHE=0`, forced
  under NX2JIT). §14 evaluates it.

What remains mutable is data, in S: the jump table (separate memory,
`box64_jmptbl*`), `dynablock_t` fields (`done`, `gone`, `hash`, `in_used`,
`tick`, ...), the allocator headers. Marking a block dirty only changes
its jump-table entry (to `jmpnext`, through the linker): data.

**Reuse.** A freed block's memory can be reused for a new block, whose
publish then rewrites X under a thread that might still be inside the old
one (the rule "do not modify a block another thread executes"). Upstream
has the same window and narrows it by deferring frees (`db_zombie`, a ring
of `DB_ZOMBIE_SIZE`). Under §7's policy blocks are freed only when (a) the
x86 range is unmapped or made non-executable, (b) an always-tested block's
source changed, (c) a block build is cancelled before publish. In (a) and
(b) a thread still inside the old block is already running code for bytes
that no longer exist. The ring is kept, and the multi-threaded stress
(§12) exercises (b) and (c). Purging (`BOX64_DYNAREC_PURGE`) stays off.

Because anonymous code is tested on every entry instead of
write-protected, case (b) happens far more often than upstream: in the
stress, threads failed CRC checks and freed blocks constantly. Two races
upstream rarely meets became crashes (`InvalidDynablock()` on a block
already freed and reused): `LinkNextInvalid()` and `DBGetBlock()` used a
block taken from the jump table before taking the lock. Patch 0011 looks
the block up again under the lock and starts over if it changed or is
`gone`, and the zombie ring is 2048 entries under NX2JIT (upstream 256),
so a freed block's memory is reused much later. The same patch fixes an
upstream bug the ring's heavier use exposed: `FlushZombieDynablocks()` (at
exit) read through entries that `DeferFreeDynablockClearRange()` had
cleared when their chunk went first; the `smc` test, which frees code
buffers, then faulted at exit (address 8) after printing its results.

## 7. Self-modifying code without faults

Upstream finds modified x86 code by write-protecting every page it
translated (`protectDB()`), catching the write fault (SIGSEGV), marking
the page's blocks dirty and lifting the protection. Under C1 the first such
write would end the process. Box64 already has the other half of what is
needed: pages marked **`PROT_NEVERCLEAN`** produce blocks that are
**always tested** (with `ARCH_CRC_INLINE` on arm64: the block checks a CRC
of its x86 bytes on entry, `checkCRC()`, and goes to
`LinkNextInvalid()` on a mismatch); upstream uses it for large-page hosts
where a page mixes code and data, and for `BOX64_DYNAREC_DIRTY=2`.

The policy (Box64 patch, `custommem.c`):

- **Nothing is ever write-protected**: `protectDB()`,
  `protectDBJumpTable()`, `updateProtection()`, `unprotectDB()`,
  `neverprotectDB()` and `refreshProtection()` keep `memprot` up to date
  but never take `PROT_WRITE` from the host (and never give it
  `PROT_EXEC`, §8).
- **File-backed x86 text is immutable**: pages of an x86 ELF's executable
  segments (`MEM_ELF`) and of file mappings are marked `PROT_DYNAREC` as if
  protected; their blocks are never tested.
- **Anonymous executable memory is always tested**: any other page gets
  `PROT_NEVERCLEAN` when a block is built from it; its blocks check their
  CRC on every entry (the existing mechanism, not a new one).
- **Limits, documented:** (1) a guest write to file-backed text is not
  noticed: the old translation keeps running (TTREngine does not do this:
  Phase 2 saw no such writes, and Box64's own patching of a guest, e.g.
  `core.c`'s "heroic", is not ours); (2) a self-loop inside an
  always-tested block jumps back without re-entering, so a change made by
  another thread while one spins in it is seen at the next entry (upstream
  needs `ARCH_UDF` + SIGILL for this); (3) hot pages (written while
  executing) are never detected, because detection is in the SIGSEGV
  handler; such pages are always tested anyway.

Phase 2's recon: up to the title screen the engine created **no** x86 code
at run time (no anonymous executable memory but Box64's own bridges). The
in-game answer comes from this phase's engine run (`nx2jit: tested blocks`
in the statistics).

## 8. Guest faults

There is no SIGSEGV, SIGBUS, SIGILL or SIGFPE (C1, C8), exactly as for the
interpreter (Phase 7): a guest null dereference, a bad jump, an x86
`ud2` that reaches the host as a fault, ends the process; on the bench gx
prints the fault and the image offset. Settings that would *create* faults
stay off: `BOX64_DYNAREC_ALIGNED_ATOMICS=0` (unaligned `LOCK` operations
are handled in code, not by SIGBUS), `BOX64_DYNAREC_DIV0=0` (an x86 divide
by zero gives 0 instead of `#DE`; the interpreter raises it as an emulated
signal that nothing delivers either). `FillBlock64()`'s `SigSetJmp`
recovery from a fault while *reading* x86 code cannot happen; pass 0 stops
at a page without read and execute in `memprot`, which is what protects it.
`os/hostext_linux.c` probes CPU features with SIGILL only on RV64; on arm64
it reads `AT_HWCAP` (no fault).

## 9. System registers in generated code

| Emitted | Where | Disposition |
|---|---|---|
| `mrs cntvct_el0` (RDTSC, RDTSCP) | `dynarec_arm64_0f.c` cases `0x31` and `0x01/0xF9` | **changed**: under NX2JIT `computeRDTSC()` (`core.c`) selects the software counter (`box64_rdtsc = 1`: a call into Box64's C code, which gx serves), so no counter register is emitted on the normal path; where the hardware path is still emitted it is `mrs cntpct_el0` (C4: the virtual counter kills the process; libounce reads the physical one). The software counter is needed because the bench's VM traps `cntpct_el0` at EL0 (the x64-time test died with SIGILL), while the console allows it. The bench's nx2-like publish checks every published range for `cntvct_el0` |
| `mrs rndr` (RDRAND, RDSEED) | `dynarec_arm64_0f.c` `0xC7` | **not needed**: emitted only when `cpuext.rndr`; the console's Cortex-A78C has no FEAT_RNG (`AT_HWCAP2`), the C fallback runs |
| `mrs/msr nzcv`, `fpcr`, `fpsr` | flags and rounding everywhere | **not needed**: EL0 registers, no trap |
| `mrs ctr_el0` | `ClearCache()` (C, not emitted) | **moved**: `ClearCache()` is not called under NX2JIT; publish and sync invalidate |
| `mrs cntvct_el0` | `os/freq_linux.c` `readCycleCounter()` (C, in Box64's image) | **not needed**: gx rewrites it when it loads Box64 (gx patch 0003) |

## 10. The audit (phase prompt step 3)

Every site in Box64 v0.4.4's arm64 backend and its common code, with its
disposition. "changed" = the patch series edits it; "moved" = the datum
now lives in S (data) instead of X; "not needed" = with the reason.
Patches: §15.

### A. Addresses derived from the emit pointer

| File | Function | What | Disposition |
|---|---|---|---|
| `dynarec/dynarec_native.c` | `FillBlock64()` | `block->block = p` (code start, the entry point) | **changed**: X address |
| same | same | `block->jmpnext = next + 8` | **changed**: X address |
| same | same | `helper.native_start`, `helper.tablestart`, `helper.jmp_next`, `helper.block` (emit cursor) | **not needed**: S addresses used only as differences (relative branches, `LDR` literal to `table64`, `CBNZ` to `jmp_next`): equal in X |
| same | same | secondary-entry back-pointers `*(dynablock_t**)(block->block + nat_offs - 8)` | **changed**: written through S (`actual_block`), SEP off anyway |
| same | `CreateEmptyBlock()` | `block->block = block->jmpnext = p` | **changed**: X |
| `dynarec/arm64/updateflags_arm64.c` | `create_updateflags()` | code pointer kept in the constant table (`const_updateflags`) and jumped to | **changed**: X |
| `dynarec/arm64/dynarec_arm64_jmpnext.c` | `CreateJmpNext()` | `LDR` literal + `BR` to the word after the stub | **not needed**: relative |
| `dynarec/arm64/dynarec_arm64_helper.c` | `jump_to_next()`, `indirect_lookup()`, `jump_to_epilog*()`, `ret_to_next()` | jump-table slot addresses (data), `native_epilog`/`native_next` (Box64's own text) | **not needed**: absolute, but not code in a region |
| same | `doEnterBlock()`, `doLeaveBlock()`, `checkCRC()` | `LDR` literal of the back-pointer at `-(native_size + 8)` | **not needed**: relative; the back-pointer holds the S address of `dynablock_t` (data) and is published with the block |
| `dynarec/arm64/dynarec_arm64_pass*.h`, `_00.c`, `_0f.c`, `_f20f.c` | `CALLRET_RET`, `GETMARK`/`epilog` offsets, conditional jumps | relative offsets; call/ret return address by `ADR` | **not needed**: relative (`ADR` gives the X address at run time); call/ret off |
| `dynarec/dynacache_reloc.c` | `AddRelocTable64*()` | relocations recorded for the cache | **not needed**: dynacache off |
| `dynarec/dynarec.c` | `EmuRun()` | `native_prolog(emu, jblock)` with `jblock = block->block (+ sep)` | **not needed**: `block->block` is X (above) |
| same | `LinkNext()`, `LinkNextInvalid()` | return `block->block (+ sep)` to `arm64_next`, which branches | **not needed** for the address (X); **changed** for the sync (§5) |
| same | `LinkNext()` (trace) | `FindDynablockFromNativeAddress(x2 - 4)`, `x2` = return address in X | **changed** via `FindDynablockFromNativeAddress()` |
| `custommem.c` | `FindDynablockFromNativeAddress()` | looks a native PC up in `rbt_dynmem` (keyed by S) | **changed**: an X address is turned into S first |
| `dynarec/dynablock.c` | `getX64Address()`, `getX64AddressInst()`, `getX64InstAddress()` | compare a native PC with `db->block` (X) and `db->actual_block + size` (S) | **changed**: compares within X |
| `custommem.c` | `addJumpTableIfDefault64()`, `setJumpTableIfRef64()`, `setJumpTableDefaultRef64()`, `protectDBJumpTable()` | store `block`, `jmpnext` (X) | **not needed**: they store what `dynablock_t` holds (X); ordering: after publish (§5) |
| `dynarec/dynablock.c` | `MarkDynablock()`, `InvalidDynablock()`, `FreeDynablock()` | jump-table changes to `jmpnext` / default | **not needed**: data |
| `libtools/signals.c`, `signal32.c` | `my_sigactionhandler_oldcode()`, `my_box64signalhandler()` | native PC → block | **not needed**: never run (C1, C8) |
| `dynarec/arm64/dynarec_arm64_functions.c`, `dynarec/gdbjit*` | dump, perf map, GDB JIT | print `native_start + offset` | **not needed**: debugging output (S addresses in a dump are labelled as such) |

### B. Writes into emitted code or its inline data at run time

| File | Function | What | Disposition |
|---|---|---|---|
| `dynarec/dynablock.c` | `InvalidDynablock()` | `ARCH_UDF` over call/ret landing points + `ClearCache` | **changed**: compiled out under NX2JIT (call/ret off: no landing points) |
| same | `MarkDynablock()` | same, on dirty | **changed**: same |
| same | `DBGetBlock()` | `ARCH_NOP` back over landing points when a tested block validates | **changed**: same |
| `dynarec/dynarec_native.c` | `FillBlock64()` (end) | `ARCH_UDF` over landing points of an always-tested block | **changed**: same |
| same | `CALLRET_LOOP` (`dynarec_native_pass.c`) | a `NOP` at self-loops to turn into `UDF` | **changed**: not emitted; self-loops follow the non-`ARCH_NOP` path (`always_test`) |
| `libtools/signals.c` | `my_box64signalhandler()` | `ARCH_NOP` → `UDF` | **not needed**: never runs |
| `dynarec/dynarec_native.c` | `FillBlock64()` | back-pointer word, `jmpnext` stub and its two data words, `table64` | **not needed**: written once, in S, before the block is published |
| `dynarec/dynacache_reloc.c` | `ApplyRelocs()` | patches loaded cached code | **not needed**: dynacache off (§14) |
| `custommem.c` | `MmaplistAddBlock_internal()` | `ClearCache` of relocated cached blocks | **not needed**: dynacache off |
| `dynarec/arm64/dynarec_arm64_helper.c` | `doEnterBlock()`/`doLeaveBlock()` | `in_used`, `tick` written by generated code | **moved** (already): `dynablock_t` is in S (data) |
| `custommem.c` | allocator (`allocBlock()`, `freeBlock()`, `expandBlock()`) | headers between blocks | **moved** (already): in S, never read through X |

### C. Memory protection and the fault handler

| File | Function | What | Disposition |
|---|---|---|---|
| `custommem.c` | `AllocDynarecMap()` | `mmap(RWX)` (and a disabled `MAP_HUGETLB` try) for a chunk | **changed**: `nx2jit_chunk_alloc()` (S) |
| same | `FreeDynarecMap()`, `DelMmaplist()` | free / `munmap` of chunks | **changed**: `nx2jit_chunk_free()` |
| same | `box32_dynarec_mmap()` | `mmap(RWX)` for 32-bit | **not needed**: BOX32 not built |
| same | `MmaplistAddBlock()`, `MmaplistAddCompressedBlock()` | `mmap(RWX)` of cache files | **not needed**: dynacache off |
| same | `protectDB()`, `protectDBJumpTable()` | `mprotect(~PROT_WRITE)` of x86 pages | **changed**: §7 policy, no `mprotect` |
| same | `unprotectDB()`, `neverprotectDB()` | give `PROT_WRITE` back | **changed**: nothing to give back; table only |
| same | `updateProtection()` | `mprotect(prot & ~PROT_WRITE)` when a protected page changes | **changed**: never removes write; `HOST_PROT` |
| same | `refreshProtection()` | re-applies `memprot` | **changed**: `HOST_PROT` drops exec |
| same | `CheckHotPage()`, `isInHotPage()` | hot-page detection, called from the SIGSEGV handler | **not needed**: never fed (no fault), returns "not hot" |
| `core.c` | `initialize()` ("heroic" patch) | `mprotect(RWX)` | **not needed**: only for that program; `HOST_PROT` (patch 0001) |
| `elfs/elfloader.c` | `AllocLoadElfMemory()`, `PatchLoadedDynamicSection()` | `mprotect` of x86 segments | **changed**: `HOST_PROT` now drops exec in NX2JIT builds too |
| `wrapped/wrappedlibc.c` | `my_mprotect()`, `my_mmap64()` | the program's protections | **changed**: same; `memprot` keeps the program's view |
| `tools/bridge.c` | `NewBridge()` | bridges `RWX` (x86 code Box64 emulates) | **changed**: `HOST_PROT` (bridges are x86, never host code) |
| `os/os_linux.c` | `InternalMmap()` | every mapping | **changed**: `HOST_PROT` |
| `libtools/signals.c` | `init_signal_helper()`, `my_box64signalhandler()` | SIGSEGV/SIGBUS/SIGILL handlers, dirty marking, `FillBlock` long jump | **not needed**: `rt_sigaction` does nothing under gx (C8); nothing depends on them any more (§7, §8) |
| `os/hostext_linux.c` | `rv64Detect()` | SIGILL probing | **not needed**: RV64 only |

### D. System registers read by emitted code

See §9.

## 11. The bench model of the rules (`runtime/host/bench_jit.c`)

What the bench JIT layer does, so a run on the Mac obeys what the console
enforces, loudly:

- **A region** is a memfd: X = its read-and-execute view; a second,
  read-and-write view kept inside the layer plays RO's alias and is never
  given out; S = a separate anonymous mapping (not an alias). A guest store
  to X faults: in nx2-like mode the fault handler names it ("nx2jit: a
  write to an execute mapping") and the run ends (C1/C2).
- **Publish** copies the ranges from S to RO's view, invalidates them on the
  calling thread, checks them for `cntvct_el0` (C4), bumps the epoch, and
  in nx2-like mode **waits the console's latency** (Phase 1: 0.024 ms per
  call + 0.37 ms per MB; `GX_JIT_LATENCY=0` turns it off).
- **Mapping cap**: each region counts as one code mapping in gx's budget
  (`budget.h`), so regions and native libraries share RO's records as on
  the console: 512 by default, the strictest kaiHEN supported, or 3584
  with `GX_KAIHEN_PROTOCOL=14` (kaiHEN 20261201.1; `runtime/ext/rolimit.h`,
  ADR 0027); nx2jit itself refuses a 17th region.
- **Per-thread tracking**: the layer records each thread's seen epoch; the
  guest's entry check (§5) reports an entry without invalidation through a
  host call; the count is in every run's summary line
  (`nx2jit: ... violations 0`) and a violation ends an nx2-like run.
- **Statistics** at exit and in the heartbeat: regions, used and staging
  bytes, publishes, bytes published, publish time, syncs, ranges
  invalidated by syncs, journal wraps, violations.

## 12. Verification (phase prompt step 6)

- `BOX64_DYNAREC_TEST=1` (each x86 instruction run by both the recompiler
  and the interpreter, registers and memory compared) over the Phase 7
  programs, in nx2-like mode: no divergence line.
  **Found (2026-12-03):** stock Box64 v0.4.4 itself, on Linux without the
  staged JIT, diverges in the same places and as many times: the
  benchmark (768,000 lines: XMM registers the recompiler leaves stale where
  the interpreter writes them; the benchmark's results still check) and
  suite tests 16, 17, 22, 30, 31 (the MXCSR and x87 exception flags the
  recompiler does not track). Programs that rewrite code or share memory
  across threads (smc, jitstress, the suite's thread tests) also race with
  the comparison itself. `tests/bench/box64.sh` therefore checks each log
  against stock's count and reports the racing ones; any other divergence,
  or a different count, fails.
- Box64's own suite (`tests/bench/box64.sh`) with the recompiler: at least
  the 30 of 34 that pass under the interpreter.
- An eight-thread stress (`tests/guest/x86_64/jitstress.c`): threads that
  run, generate x86 code in anonymous memory and rewrite it, call into
  freshly loaded libraries, for ten minutes (a shorter run in CI).
- Self-modifying x86-64 code in anonymous memory: must run correctly.
  In file-backed text: documented unsupported, the test shows the old code
  running (it asserts the documented behaviour, so a change is noticed).
- The Phase 7 benchmark (`make box64-perf`): recompiler vs interpreter on
  gx, nx2-like; the target is ≥ 10× (stock: 39.9× on the bench).
- The interpreter profile's whole suite, unchanged.
- Every run: `nx2jit` violations 0, regions ≤ 16, code mappings (regions +
  libraries) reported against RO's records (512 on the bench by default),
  staging bytes reported.

## 13. Tuning (step 7)

Measured, not guessed, once the above passes: publish batching (several
blocks per request at dispatcher boundaries), region size and count,
`BOX64_DYNAREC_CALLRET=1` (it brings back the reuse window of §6 for
return addresses; only with numbers), `BOX64_DYNAREC_STRONGMEM`,
`BOX64_DYNAREC_BIGBLOCK`, `BOX64_DYNAREC_WAIT`. Results in
`docs/perf/box64.md`.

## 14. The translation cache (step 8, stretch)

Box64's dynacache saves translated blocks per x86 file and maps them back
at the next start, relocating them (`ApplyRelocs()`): the code would be
*written after load*, which the staged model allows if the file is read
into S, relocated there with the region's X addresses and published. It
needs every absolute code address in a block to be a relocation entry
(category A above suggests the arm64 backend records them, `need_reloc`)
and the guest's x86 load addresses stable (the engine is PIE; gx chooses
the address). Evaluated after the rest; not built unless the audit of
`dynacache.c` shows it is safe.

**Evaluation (2026-12-03): not built in Phase 10.** What the code at
v0.4.4 shows: relocations are recorded only for blocks of files that need
them (`helper.need_reloc = IsAddrNeedReloc(addr)`, `FillBlock64()`), as
four kinds (`dynacache_reloc.c`: `AddRelocTable64Const`, `…RetEndBlock`,
`…Addr`, `…JmpTbl`), and `ApplyRelocs()` patches a block in place after
mapping the cache file `RWX` (`MmaplistAddBlock()`). For the staged JIT the
file would be read into S instead, relocated there with each block's X
address as the base, and published once per chunk; nothing in the format
stops that. What makes it not worth building now:

- the cache also records each block's `memprot` view and hash of its x86
  bytes; under §7's policy anonymous code is never cached (always tested),
  and file-backed text is what the cache covers, so the policy and the
  cache agree, but every record would need re-checking against the
  NEVERCLEAN rule when loaded;
- the files go in `cache/` on the SD card: the engine's translated code is
  tens of megabytes, written on the console's FAT card at every new
  translation (§13: the engine's start with the recompiler is measured
  first, and the cache is only worth it if start-up is the problem);
- correctness has no second check on the console: a stale or mis-relocated
  block is a silent wrong jump (C1).

Phase 11 revisits it with the console's start-up time for the engine in
hand (the checklist records it).

## 15. The patch series (box64/patches/)

| # | Subject |
|---|---|
| 0004 | Build: `NX2JIT` option; `HOST_PROT` also drops exec in NX2JIT builds |
| 0005 | nx2jit client: regions, chunks, publish, sync, statistics (`src/os/nx2jit.c`) |
| 0006 | Dynarec memory from nx2jit; X code pointers, S data; publish per block |
| 0007 | No write-protection: file-backed text immutable, anonymous code always tested |
| 0008 | The thread protocol: the guard in `jump_to_next`, syncs in the dispatcher, the bench entry check |
| 0009 | No in-place patching: call/ret and SEP off, `ARCH_UDF` writes and the dynacache compiled out |
| 0010 | RDTSC: the software counter in NX2JIT builds; `cntpct_el0` for the emitted fallback |
| 0011 | Look a block up again under the lock before invalidating or validating it; a 2048-entry zombie ring; the exit's flush skips cleared ring entries |

Each states its `Why:` and `Upstream:` (`box64/series.sh check`).
