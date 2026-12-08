# Box64 notes: the build on gx (Phase 7: the interpreter; Phase 10: the recompiler)

Read at Box64 v0.4.4 (`2f130fab1d6e1a4ee8a71dc60cfdfcc839ad192a`, the
pinned submodule), 2026-12-01. File names are under
`third_party/box64/src/`; line numbers are upstream's at that commit. How
we build it: `box64/build.sh`; our patches: `box64/patches/` (§5); the
runtime's side: `docs/runtime-notes.md` §11; numbers: `docs/perf/box64.md`.

## 1. Build

| Option | Value | Why |
|---|---|---|
| `ARM64` | ON | generic ARMv8: no board profile's tuning, which the bench's Apple cores and the console's Cortex-A78C would run differently |
| `ARM_DYNAREC` | ON (Phase 10; OFF in Phase 7) | the ARM64 recompiler. Phase 7 built without it (no executable memory at all, C2); the interpreter is still in the same binary and is a profile now (`/etc/box64-interpreter.box64rc`, `BOX64_RCFILE`) |
| `NX2JIT` | ON (Phase 10) | our option (patch 0004): the recompiler's code goes into kaiHEN's staged JIT regions through the host bridge (`docs/jit-design.md`, ADR 0025); Box64 never asks for `PROT_EXEC` and never `mprotect`s |
| `NOLOADADDR` | ON | no `-Ttext-segment` (`CMakeLists.txt` line 1364): Debian's GCC then links a PIE, `ET_DYN`, the only kind gx's loader accepts (`gelf.c`); gx places it in its image window |
| `STATICBUILD` | not used | marked "not working" upstream; Box64 must `dlopen` the native libraries it wraps through glibc's `ld.so` |
| `CMAKE_BUILD_TYPE` | RelWithDebInfo | `-O2 -g`; the image gets a `strip --strip-all` copy (19.5 MB), the bench keeps the symbols for fault reports |

Reproducible: `SOURCE_DATE_EPOCH` is the tag's commit time (the banner's
`__DATE__`), and `GIT_DIR` points Box64's `git rev-parse` (its banner's
commit, `CMakeLists.txt` line 1311) at the patched tree, whose commits have
fixed authors and dates: the banner reads `Box64 v0.4.4 5b67616 built on
Aug  2 2026 09:31:59` whatever the day. The image's
`/usr/share/doc/box64/VERSION` records it with the patch list.

## 2. Start-up path (what runs before the first x86 instruction)

1. `main.c` `main()` → `core.c` `initialize()` (line 812).
2. `init_malloc_hook()`, `init_auxval()`; `LoadEnvVariables()` and
   `InitializeEnvFiles()` (`tools/env.c`): the environment, then
   `/etc/box64.box64rc` (rc overrides the environment; USAGE.md
   "Configuration files").
3. `os/sysinfo.c` `InitializeSystemInfo()` → `readCpuinfo()`: reads
   `/sys/devices/system/cpu/cpu*/cpufreq/cpuinfo_max_freq`, then
   `/proc/cpuinfo` ("processor", "model name", "BogoMIPS", "CPU MHz"
   lines), then, when a name, a count or a frequency is still missing,
   **`popen("lscpu")`** (line 116). The results are cached in the
   environment (`BOX64_SYSINFO_*`, line 177) for child processes.
4. `computeRDTSC()` (`core.c` line 168): this build has no `ARM64` define in
   that file's path and uses a software counter from `clock_gettime`
   ("Will use software counter measured at 1.0 GHz emulating 2.0 GHz"). No
   `cntvct_el0` read happens (C4); `os/freq_linux.c` has one in
   `readCycleCounter()`, which gx's loader would rewrite to `cntpct_el0` on
   the console anyway.
5. `NewBox64Context()` (`box64context.c`) → `init_custommem_helper()`
   (`custommem.c` line 3095): `loadProtectionFromMap()` reads
   **`/proc/self/maps`** (§3), `reserveHighMem()` (off unless
   `BOX64_RESERVE_HIGH`); `init_signal_helper()` (§6); the first bridge
   (`tools/bridge.c` `NewBridge()`, §4).
6. `addLibPaths()` (line 409): `BOX64_LD_LIBRARY_PATH`, then
   `/usr/lib/box64-x86_64-linux-gnu` if present (line 523).
7. A 64 KB `mmap` hint at 0xb0000 for VGA text memory (line 1318): gx
   places it elsewhere and Box64 says "could not allocate text video
   memory" and goes on (nothing of ours uses it).
   The program: `LoadAndCheckElfHeader()`, `CalcLoadAddr()`,
   `AllocLoadElfMemory()` (`elfs/elfloader.c`, §4); then the argv shuffle
   (`core.c` line 1468: argv[1...] moved over argv[0] in one copy, which
   assumes Linux's stack layout of the strings: gx patch 0013),
   `prctl(PR_SET_NAME)`, `CalcStackSize()`, `NewX64Emu()`,
   `SetupInitialStack()`.
8. `LoadNeededLibs()` (`librarian/librarian.c`): each needed library is
   either **wrapped** (`wrapped/wrapped*.c`, a native library opened with
   `dlopen(MAPNAME, RTLD_LAZY|RTLD_GLOBAL)` in `wrapped/wrappedlib_init.h`
   line 177, its functions reached through bridges) or **emulated** (an
   x86-64 ELF found on `box64_ld_lib`, loaded like the program).
   `AddNeededLib()` sets `box64_mapclean = 0` (line 336), so the next
   address search reads `/proc/self/maps` again.
9. `RelocateElf()`, `RelocateElfPlt()`, `RunDeferredElfInit()`; `emulate()`
   → `DynaRun()` → `x64run.c` `Run()`, the interpreter.

Box64 wraps for an x86-64 program: `libc.so.6`, `ld-linux-x86-64.so.2`,
`libpthread.so.0`, `libdl.so.2`, `libutil.so.1`, `libresolv.so.2`,
`librt.so.1`, `libbsd.so.0`, `libm.so.6` (seen in every run's log); it
emulates `libstdc++.so.6` and `libgcc_s.so.1` (its own GCC 14 copies,
`x64lib/`, installed in `/usr/lib/box64-x86_64-linux-gnu`). `libbsd.so.0`
is not in the guest's root: Box64 logs it as wrapped and carries on (the
wrapper's functions are looked up lazily; none of our programs calls one).

## 3. The memory manager and the address space

- **Its picture** (`custommem.c`): `mapallmem`, a red-black tree
  (`include/rbtree.h`) of what is taken; `memprot`, the protection of every
  page as the x86 program asked for it (what the emulated program sees,
  independent of the host's protection).
- **`loadProtectionFromMap()`** (line 2735): every line of
  `/proc/self/maps` becomes `MEM_EXTERNAL` in `mapallmem`; a line with
  `[heap]` sets the break; any address above `0x7fff00000000` sets
  `have48bits`, otherwise a non-fixed `mmap` hint at that address probes
  it. It runs at start and again after each library loaded
  (`box64_mapclean`).
- **Finding free ranges**: `find47bitBlock()`, `find47bitBlockNearHint()`,
  `find31bitBlockNearHint()`, `find47bitBlockElf()` (lines 2855–2955) walk
  `mapallmem` from a hint (`HIGH`, `MEDIUM`, `LOWEST`, 0x100000000 for a
  main program). Their result is used as a **hint** (`box_mmap()` line
  3275, `AllocLoadElfMemory()` line 269), except in two retry paths of
  `box_mmap()` (lines 3305 and 3316: after a `MAP_32BIT` request was
  answered above 4 GB, and for Wine), which turn a range believed free into
  **`MAP_FIXED`**.
- What gx does with that: a hint is ignored (gx places every non-fixed
  mapping itself, `gmem.c` `do_mmap()`); `MAP_FIXED` replaces whatever is
  there. With the empty `/proc/self/maps` of a kernel without an MMU,
  Box64 believed the whole address space free, gx's native mappings and
  the host's memory included. gx patch 0015 writes the file from its page
  table (`docs/runtime-notes.md` §11): the guest's mappings, and as
  taken everything the guest may not have. Box64 then knows there is
  nothing below 4 GB, and asks gx for none.
- **`MAP_32BIT`**: `box_mmap()` clears the flag and searches below 2 GB
  itself; when nothing is free there it returns what the host gave
  (above 4 GB). The engine asks for none (Phase 2's trace, G1).
- **`MAP_NORESERVE`**: Box64's reservation of an ELF's span
  (`elfloader.c` line 269, `PROT_NONE`) — gx patch 0014 keeps such
  reservations with the data (they were put with native images).
- **`MAP_FIXED_NOREPLACE`**: Box64 never sets it itself; an x86 program's
  goes through to gx, which honours it (`EEXIST`).
- **High memory reservation** (`reserveHighMem()`, line 3088): off on
  64-bit unless `BOX64_RESERVE_HIGH=1`. Not set.
- **Executable memory**: bridges `PROT_READ|WRITE|EXEC` (`tools/bridge.c`
  line 56), x86 ELF segments with their `PF_X`, and every
  `mprotect(PROT_EXEC)` of the program, passed to the host as asked. An
  interpreter never executes any of it: Box64 patch 0001 asks the host
  without `PROT_EXEC` and keeps it in `memprot`.

## 4. The x86-64 image

`AllocLoadElfMemory()` (`elfs/elfloader.c` line 241): a `PROT_NONE |
MAP_NORESERVE` reservation of the span at a hint (`find47bitBlockElf()`;
`BOX64_LOAD_ADDR` overrides it for a PIE), then each `PT_LOAD` with
`MAP_FIXED` inside it, from the file, and the `.bss` part anonymous. gx
maps the file as data (it is not aarch64 code, patch 0002) and since patch
0014 in the data window. For a **PIE** any base works (the engine:
`ET_DYN`, G1). A **non-PIE** program (`ET_EXEC`) wants its own addresses
(0x400000): gx has nothing below 4 GB (the bench's arena starts there; the
console's regions are where the kernel put them), Box64 warns "cannot
create memory map (@0x400000 ...)" and loads it elsewhere, and the program
works only if it never uses an absolute address (Box64's tests 11 and 19
fail, 35 passes; §7). Our static test is built `-static-pie`.

Deferred `mprotect()` of read-only segments (line 450) and the RELRO
changes in relocation (lines 1664–1696) go through `HOST_PROT()` (patch
0001).

## 5. Our patches (`box64/patches/`, applied by `box64/series.sh`)

| # | What | Why | Upstream |
|---|---|---|---|
| 0001 | `HOST_PROT()`: an interpreter build never asks the host for `PROT_EXEC` (`include/os.h`; `InternalMmap()`, `my_mprotect()`, the ELF loader's and `custommem.c`'s `mprotect()`s) | bridges were RWX and every x86 `PF_X` segment executable: the console refuses both (C2); nx2-like aborts on the first | could be offered as it is: no change to recompiler builds |
| 0002 | `NewBrick()`: when `MAP_32BIT` finds nothing, bricks go anywhere, and `MAP_32BIT` is not asked again | with no memory below 2 GB Box64 went on with a NULL brick and crashed at the first bridge (seen before patch 0015 of gx made the map truthful; still the right answer on any such host) | could be offered as it is |
| 0003 | libXcursor's `XcursorXcFile*` functions (Phase 9): the library gets a native `XcursorFile` whose `read`, `write` and `seek` run the program's x86-64 callbacks through `RunFunctionFmt` | the plain wrapper let the native library call x86-64 code as aarch64: Panda3D loads TTR's cursor this way, so the engine would fault when it set its pointer (the `cursor` display test did) | could be offered as it is (the generated types file regenerated upstream) |

| 0004–0011 | the recompiler on the staged JIT (Phase 10): the `NX2JIT` option; the `nx2jit` client (regions, chunks, publish, sync); code memory from the regions with X code pointers and S data; no write-protection (file-backed text immutable, anonymous code always tested); the thread protocol (epoch guard, syncs, the bench's entry check); no in-place patching of published code; RDTSC from the software counter; blocks looked up again under the lock, a 2048-entry zombie ring, and the exit's flush of the ring skipping cleared entries | `docs/jit-design.md` §15 and each patch's `Why:` | 0011's re-check and NULL check could be offered as they are (upstream has both bugs, rarer there); the rest are specific to a staged JIT |

`box64/series.sh check` (and `make series-check`) applies all eleven to a clean
copy of the tag and refuses a patch without its `Why:` paragraph and
`Upstream:` line.

## 6. Signals (C1, C8)

- **Set-up** (`libtools/signals.c` `init_signal_helper()`, line 1757):
  `sigaction()` for SIGSEGV, SIGBUS, SIGILL and SIGABRT with Box64's
  `my_box64signalhandler`, `SA_SIGINFO|SA_RESTART|SA_NODEFER`. Under gx
  `rt_sigaction` returns 0 and does nothing (C8): the handlers are never
  installed, so never called. A fault in Box64 or in emulated code ends
  the process (C1); on the bench gx prints the fault and the image
  offset, as in its own tests.
- **The x86 program's handlers**: `my_sigaction()` /
  `my_syscall_rt_sigaction()` record them in `context->signals[]`; they run
  only if Box64's own handler or `my_raise`/`kill` delivers to them. None
  of that happens under gx: `kill`, `tkill` and `tgkill` end the process
  (gx), and nothing is delivered. `BOX64_NOSIGSEGV=1`, `BOX64_NOSIGILL=1`
  (`core.c` line 455, the rc file): Box64 does not even record the
  program's handlers for these two.
- **Nothing in start-up waits for a signal**: no `sigsuspend`,
  `sigwait`, `pause`, `alarm`, `setitimer` or `timer_create` in Box64's
  core (`grep` over `src/` without `wrapped/` and `dynarec/`); its only
  `kill()` is `-k` (kill all instances), not used. Threads end through
  `pthread_exit`/return, not signals.
- **Where a signal would have been needed**: SIGSEGV for the recompiler's
  self-modifying-code detection (Phase 10, not this build), and an x86
  program's own `raise()`/`kill()` (ends the process here; Box64's test 21,
  §7). The engine's 2,512 `rt_sigaction(SIGINT, ...)` calls in 75 s (Phase
  2) cost a syscall each and do nothing. **The interpreter needs no
  delivered signal**: gate G5's condition holds (§8).

## 7. Threads, the C library, and the rest of the audit

- **Threads**: `libtools/threads.c` `my_pthread_create()` (line 618) makes
  a native thread with a stack it maps itself (`MAP_PRIVATE|MAP_ANONYMOUS|
  MAP_GROWSDOWN`, line 638; gx ignores `MAP_GROWSDOWN` and commits the whole
  stack in 1 MB units) and a new `x64emu_t`; `pthread_routine()` (line 306)
  runs the x86 start routine in it. The native glibc's `clone()` with
  `CLONE_VM|CLONE_THREAD|CLONE_SETTLS` is what gx implements (C7).
- **`vfork` + `execve` of `sh -c lscpu`** (issue #11): `popen()` →
  `posix_spawn()` → `clone(CLONE_VM|CLONE_VFORK)`, which gx answers
  `-ENOSYS` ("asks for a process, which is not supported", once per Box64
  start); `popen()` returns NULL and `readCpuinfo()` falls back (`fallback:`,
  line 156). **It fails cleanly; no patch.** What Box64 still lacks then is a
  CPU name ("Unknown CPU", in its emulated cpuid brand string) and a
  frequency (1 GHz assumed, software rdtsc).
- Each call of the prompt's audit list, as an x86-64 program sees it
  (`tests/guest/x86_64/sysinfo.c`, both modes):

| Call or file | Served by | What the program gets |
|---|---|---|
| `/proc/cpuinfo` | Box64 (`my_open()` builds its own from `box64_sysinfo`) over gx's (patch 0015: one arm64 entry per announced processor) | 6 processors, "Unknown CPU" |
| `sysconf(_SC_NPROCESSORS_ONLN)`, `sched_getaffinity` | native glibc → `/sys/devices/system/cpu/online` (gx's tmpfs, `gx_set_cpus()`); gx | 6 (the console's cores; `-c 6` on the bench) |
| `/proc/self/exe` | Box64 (`my_open()`/`my_readlink`, the x86 program's path) | `/opt/Toontown-Rewritten-NX/tests/x86_64/sysinfo` |
| `/proc/self/cmdline` | Box64 (`shm_open` of `box64_tmpcmdline`: a file in LKL's `/dev/shm` tmpfs, not shared memory) | the x86 command line |
| `/proc/self/maps` | Box64 (rewrites the native map with the x86 images' names) over gx's (patch 0015) | the guest's address space |
| `prctl(PR_SET_NAME/GET_NAME)` | LKL | works |
| `personality(0xffffffff)` | LKL | 0, as on Linux |
| `membarrier(QUERY)` | LKL | a mask (543), as on Linux |
| `rseq` | gx: `-ENOSYS` | glibc carries on without it |
| `ptrace(PTRACE_TRACEME)` | LKL | **0** (the second call `EPERM`, as on Linux): STATUS question 6 |
| `timerfd`, `eventfd`, `epoll` | LKL | work |
| `timer_create(SIGEV_NONE)` | LKL | works; a timer that notifies by signal would never be delivered |
| `getrlimit`, `getrusage`, `uname` | LKL | work; `uname -m` says `x86_64` (Box64) |

## 8. Results (gate G5)

See `docs/STATUS.md` (Phase 7) for the commands and their output, and
`docs/perf/box64.md` for the benchmark. In short, on the bench, plain and
nx2-like: every program of `tests/guest/x86_64/lists/console.txt` passes,
one process each and the list in one process; Box64's own suite passes 30
of 34, the other 4 classified (§9); no request for memory writable and
executable, code among data or shared memory; kernel blocks and code
mappings far under budget.

## 9. Box64's own test suite, classified

`third_party/box64/tests/CMakeLists.txt`: 34 x86-64 programs whose stdout
is compared with `refNN.txt` (`tests/bench/box64.sh`, both modes).

| Test | Result | Class |
|---|---|---|
| 05 maths1, 08 pi | pass with the line breaks taken out | the host log cuts lines at 1 KB and ends the last with a newline; the output is otherwise byte for byte the reference |
| 09 fork | output differs (the child's line missing) | **needs fork** (C7): expected |
| 11 tlsData, 19 backtrace | emulated SIGSEGV, abort | **needs a fixed address outside the guest's memory**: non-PIE (`ET_EXEC` at 0x400000), loaded elsewhere, absolute addresses wrong (§4): expected on this platform |
| 21 longjumpInSignals | fault (`0xdeadbeef`), process ends | **needs a signal delivered** (C1, C8): expected |
| 35 xsave_xrstor | pass | non-PIE too, but uses no absolute address |
| the other 27 | pass | — |

No failure is "unknown". 13 contexts (`getcontext`/`swapcontext`) passes:
Box64 emulates it without signals.

## 10. What later phases inherit

- The engine (Phase 9) needs more wrapped native libraries in the root
  (X11, GLVND, OpenAL become our shims in Phase 8) and an x86-64
  `libatomic.so.1` for its bundled `libopenal.so.1` (Box64 has none in
  `x64lib`; Debian's `libatomic1` for amd64, or wrapping).
- `BOX64_LOG=1` puts about 15 lines per start in the host log; the engine
  will add its libraries' lines.
- The recompiler (Phase 10) changes §3's last item: it needs executable
  memory, through kaiHEN's staged JIT. `HOST_PROT()` still drops
  `PROT_EXEC` in `NX2JIT` builds (patch 0004): only the regions are
  executable, and only through the host.
- **Found in Phase 10, not fixed here**: Box64 v0.4.4's x86-64 library
  loader crashes when threads `dlopen` and `dlclose` at the same time
  (`IsSameLib`, `librarian/library.c`), with the interpreter as well as the
  recompiler. The stress test serializes its library cycles; the engine
  loads its libraries from one thread. Filed as an upstream issue.
