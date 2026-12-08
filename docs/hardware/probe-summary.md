# Probe summary — Phase 1, 2026-11-29

The owner's console, **handheld**, firmware **23.0.1**, kaiHEN **20261117.1**
(HEN protocol 7, no plugins), started from `ounce-hbloader` inside a game's
process. Builds: `probe.nro` at `6a79fdd6b600` (session 1) and
`1245e9ac9526` (session 2); `probe-memory.nro` at `1245e9ac9526`
(session 3) and `18534168cb85` (session 4).

- Merged results: `docs/hardware/probe-20261129-handheld.json` (the latest
  result of each probe; sessions 1, 2, 4).
- Raw logs per session: `docs/hardware/runs/`.
- Not run, by the owner's decision: **docked mode** (STATUS question 14) and
  the **three destructive probes**. C1, C2's write-and-execute request and C4
  therefore rest on Chromium NX's evidence, not on a run here.

The probe writes an automatic verdict next to each result. Where this table
disagrees with it, the table is the reading of the numbers and says why.

## Constraints C1–C9

| # | Constraint (ARCHITECTURE.md) | Expected | Measured | Verdict |
|---|---|---|---|---|
| C1 | No fault reaches the homebrew; a fault ends the process silently | the process ends | not run (destructive probe skipped). Chromium NX `host_nx.c`: "a read of an unmapped page on purpose ended it" | **not measured here**; stands on Chromium NX |
| C2 | No code-mapping syscalls; executable memory only through RO's JIT; never writable and executable; RO keeps ≤ 512 mappings | JIT works through RO; ~512 regions | syscalls hinted by the loader: `0x1`–`0x29`, `0x2c`–`0x2d`, `0x32`–`0x36`, so not `0x4b`/`0x4c` (code memory) or `0x73`/`0x77`/`0x78` (process code mapping). `jitCreate` gave a separate RW staging buffer every time. Code returning 42 ran from 1, 16, 64 and 256 MB regions and from a second thread (42, then 43 after a range republish). **Live 4 KB regions: 270**, then `0xce01` (kernel OutOfResource) in sessions 1 and 2; their RX addresses spread over the whole 512 GB address space. W+X request not run | **changed**: confirmed except the count. The practical limit is about 270 small scattered regions, not 512 (see "JIT", below) |
| C3 | No shared memory | `svcCreateSharedMemory` (0x50) unavailable | 0x50 is not in the hinted syscalls; not called | **consistent**, not tested |
| C4 | `mrs cntvct_el0` kills the process | the process ends | not run (destructive probe skipped). libounce reads `cntpct_el0` only (`arm/counter.h`) | **not measured here**; stands on Chromium NX |
| C5 | Guest data in the alias region (128 GB) via `svcMapPhysicalMemory`; images in the 2 GB stack region | memory available once the heap is given back | alias region `0x2000000000` (128 GiB), stack region `0x80000000` (2 GiB), address space 512 GiB. Process total 9,152 MiB (9,596,567,552 bytes); loader heap 9,063–9,078 MiB. With that heap: 0 MiB mappable (`0x10801` LimitReached). With all but 512 MiB given back (8,566 MiB): **8,512 MiB** mapped in 64 MiB steps in 0.6 s, then `0x10801`; 58 MiB left; one memory block for the whole mapping | **confirmed**, with numbers |
| C6 | About ten thousand memory records, then the kernel stops serving the process | refusal or SD failure around 10,000 | **refused with `0xce01` OutOfResource at about 10,460 blocks in all** (5,238 mapped pieces plus their unmapped gaps). The process's system resource (2 MB) grew about 195 bytes per block and ran out exactly there. A clean refusal: the SD card answered at every check and afterwards. The probe's automatic "fail" counted only mapped blocks (5,238) against 8,000–12,500 | **confirmed**: the limit is about 10,400 blocks counting gaps, set by the process's 2 MB system resource. It ended in a refusal, not a hang |
| C7 | `clone` for threads only, no fork/exec | (gx property) | n/a on this probe | n/a |
| C8 | Signals not delivered | (gx property) | n/a on this probe | n/a |
| C9 | Once the heap is taken, the process cannot return to hbmenu | the memory build ends the process | the memory build ended through `leave()` both times; returning was not tried | **consistent**, not tested |

## What else was measured

| Area | Measured | Reading |
|---|---|---|
| CPU | core mask `0x3f`: **6 cores**; 200 M xorshift steps in 545 ms on each core, alone and all six at once; 299 free threads; tick 31.25 MHz | six independent cores for host and guest threads |
| JIT costs | `jitCreate` 0.15 / 0.9 / 3.5 / 13.2 ms for 1 / 16 / 64 / 256 MB; full publish 0.43 / 5.7 / 24 / 94 ms (about 0.37 ms per MB); `kaihenJitPublishRanges` median 0.024 ms (4 KB), 0.063 ms (64 KB), 0.55 ms (1 MB) | a dynarec publishing blocks by range is cheap; a full publish of a large region is not |
| Graphics | EGL 1.4 (Mesa), 2 configs (RGBA8, with and without D24S8). A context with no attributes, or for 2.1, comes back **GL 4.6 Core**. Asking for a **compatibility profile** (3.3) gives **GL 4.6 (Compatibility Profile)**, 297 extensions, and the fixed-function triangle drew (centre pixel 255,0,0). Core 4.3: 4.6 core, 218 extensions. GLES 3.2, 155 extensions. Renderer `zink Vulkan 1.4 (Switch 2 GPU (NVK model 0x808))`, max texture 16,384. Vulkan 1.4, one 9.5 GB heap | desktop GL with fixed-function is there, but **only when the compatibility profile is asked for**. gl4es is not needed for the API (decision 7; Phase 8 confirms with the engine) |
| Network | nifm: connected (type 1, status 4). DNS 107–144 ms, 3 addresses. TCP connect to port 443: 17–20 ms; nothing sent | sockets work from the homebrew process |
| Keyboard applet | text and password modes opened and returned (the length only was recorded) | the login UI's path works |
| Input | pad (handheld style), touch: seen. Joy-Con 2 mouse: one device found, the owner slid it, but every sample read x = y = 0. No USB keyboard or mouse attached | Joy-Con mouse reading is an open question for Phase 8 |
| Audio | audout 48 kHz stereo s16; one second played; **heard by the owner** | audio out works |
| Storage | SD card 253 GB, 252 GB free. 64 MB: write 262 MB/s, read 440 MB/s. 2,000 small files: 4.7 ms each to create, 1.4 ms to remove | creating many small files is slow: matters for the patcher and the rootfs |
| Lifecycle | HOME and sleep: the program was paused 17.4 s and 25.9 s and carried on; no applet hook call, no resume message; the counter runs through the pause | the app must cope with long silent pauses (network heartbeats, STATUS question 10) |
| Display | 1920 × 1080 reported in handheld | |
| Deploy loop | `make deploy` 17.9 MB in 2.3 s; `make logs` in 0.6 s (OunceShell FTP) | well inside 60 s |

## JIT: why 270

The kernel refused the 271st 4 KB region with `0xce01` OutOfResource; RO's
own limit (512) was not reached. Each region's RX address was chosen at
random over the 512 GB address space, and each needs its own page tables.
In session 4, the same 2 MB system resource paid about 195 bytes per memory
block until it ran out. That suggests, without proof, that scattered
regions spend the pool on page tables at several kilobytes each. kaiHEN's
`JIT.md` already warns that "kernel mapping and available memory limits can
be lower" than 512. Not measured: how many mappings gx's image loader can
make (it calls RO's `MapJitCode` directly, at addresses it chooses inside
its window, without RO's alias). That belongs to Phase 3's bench and its
first console run.

## The shared budget

The system resource counter is a high-water mark for the **game process**,
not for one program. Sessions 1–3 ran in one process and it read full from
session 2 on; the new process of session 4 started at about 320 KB. hbmenu,
OunceShell and anything started before `Toontown-Rewritten-NX.nro` share that 2 MB pool
with it. Starting the app first after a fresh game launch leaves the most.
