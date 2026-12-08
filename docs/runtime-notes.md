# Runtime notes: gx and LKL as this project uses them

Read at Chromium NX `8652bc7` (v0.2.0) and LKL `d0f76a7` (Linux 6.12),
2026-11-29, Phase 3. Line numbers are upstream's at that commit. How the
files are taken and changed: ADR 0008. Budgets: ADR 0010. execve: ADR 0009.

## 1. Pieces

```
host layer      runtime/host/bench.c (PC) | runtime/host/nx.c (Switch 2)
                memory (host_reserve/commit/protect/decommit), threads, locks,
                time, random, log, network device, root disk, hostfs, bridge
gx core         gelf.c  loads ELF programs        gmem.c  the guest's memory
                gsys.c  what a syscall becomes    tramp.S svc -> host, frames
                nat.c   NAT from LKL's network to host sockets
ours            runtime/ext: gexec.c (execve), budget.c (bench model of the
                console's limits), hostpipes.c, runlist.c; host/bridge
LKL             Linux 6.12 as a library: VFS (ext4 root read-only, tmpfs,
                hostfs), sockets, pipes, epoll, timers; one virtual CPU
guest           aarch64 Linux programs and their glibc from the root image
```

The core calls the platform only through the `host_*` functions of `gx.h`
(plus ours in `runtime/ext/gxext.h`); the guest only through `svc #0` and
the hostcall (`GX_SYS_HOST_SYMBOL`, `GX_SYS_HOSTCALL`).

## 2. How a guest is loaded

`gx_exec()` → `gx_load()` (patch 0001; `gelf.c`):

1. `gelf_load()` opens the program through LKL, accepts only ELF64
   `EM_AARCH64` `ET_DYN` with ≤ 64 program headers, reserves the span of
   its `PT_LOAD`s with `gmem_reserve_image()` (an image: span + veneer
   pool), and maps each segment `MAP_FIXED` from the file through
   `gmem_mmap()`. The `.bss` tail is an anonymous mapping.
2. The interpreter (`PT_INTERP`, ld.so) is loaded the same way.
3. The break gets its own 256 MB reservation (`gmem_set_brk()`).
4. An 8 MB stack is mapped; argv, envp, the platform string, 16 random
   bytes (from `host_random()` since patch 0001; upstream pushed a
   constant) and the auxiliary vector (`AT_PHDR … AT_EXECFN`, `AT_HWCAP` from
   the host, `AT_HWCAP` bit 11 `CPUID` cleared so glibc does not read ID
   registers) are pushed.
5. A zeroed `gx_frame` below the stack resumes at ld.so's entry
   (`gx_enter_frame()`), which records the thread's host stack and thread
   pointer: every later syscall switches back to them.

ld.so then maps libc and the program's libraries itself, as guest code, with
`mmap`; gx sees only mappings.

## 3. How syscalls are routed

Every executable file mapping of an aarch64 ELF is scanned word by word
(`gmem.c` `patch_syscalls()`): each `svc #0` (`0xD4000001`) becomes a branch
to a 32-byte veneer in the image's pool, which pushes x16/x17 and jumps to
`gx_svc_trampoline` (`tramp.S`). The trampoline saves the whole guest state
(x0–x30, NZCV, FPCR, FPSR, q0–q31, TPIDR_EL0) in a `gx_frame` on the guest
stack, finds the guest thread by its TPIDR_EL0 in `gx_tp_tab` (a thread that
has not set one is the main thread), switches to that thread's host stack and
thread pointer, and calls `gx_do_syscall()`. The result goes to x0 and the
frame is resumed.

`gsys.c` `dispatch()` then:

- checks guest buffers of `read`, `write`, `pread64`, `pwrite64`, `recvfrom`,
  `sendto`, `prlimit64`, `clock_gettime` against gmem's page states (the
  kernel has no MMU to fault): `-EFAULT`;
- handles itself: memory (`mmap`, `munmap`, `mprotect`, `brk`, `madvise`,
  `mremap` → `-ENOMEM`), threads (`clone` for threads only, `clone3` →
  `-ENOSYS`, `exit`, `exit_group`, `set_tid_address`, `gettid`, `getpid` =
  100, `getppid` = 1, `set_robust_list`, `rseq` → `-ENOSYS`), `futex`
  (host condition variables, no kernel futex), scheduling (affinity, policy,
  priorities mapped to host priorities), signals (`rt_sigaction`,
  `rt_sigprocmask`, `sigaltstack` → 0, nothing done; `kill`, `tkill`,
  `tgkill` end the process), `readlinkat("/proc/self/exe")`,
  `memfd_create` (an unlinked file of the memory filesystem), `ftruncate`
  (grow by writing the last byte), `fcntl` seals → 0, `getrandom` (the
  host's), `clock_gettime`/`gettimeofday` (host clock plus a measured
  offset, no kernel call), stdio (fds 0–2: `write`/`writev` to fds 1 and 2
  go to `host_console_write()`; `fstat`, `ioctl`, `close` of 0–2 are faked
  as a tty), `openat` flag translation;
- and since Phase 3: `execve` (221, patch 0005 → `runtime/ext/gexec.c`) and
  `mount` of type `hostfs` → `-EPERM` (patch 0010);
- passes everything else to `lkl_syscall()`.

Guest libraries that need the host (EGL in Chromium NX; `libnx2host.so`
here) get a host function's address with `GX_SYS_HOST_SYMBOL` and call it
through `gx_hostcall`, which runs it on the thread's host stack with the
guest's arguments as they are (same calling convention). The host function
must not call back into the guest.

## 4. Memory on each host

gmem keeps one byte of state per 4 KB page of one reserved arena
(`page_state[]`, static: 64 MB for the 256 GB arena both our hosts use) and
gives the host two windows: data (anonymous memory) and images (files mapped
with their code, and code). Anonymous data is committed in 1 MB units and is
always readable and writable for the host whatever the guest's protection
(no signals, so a protection is only ever a fault; and fewer records for the
kernel, C6). Since patch 0002 only aarch64 ELF files are images; any other
file is data.

| | PC bench, plain | PC bench, nx2-like | Switch 2 |
|---|---|---|---|
| arena | 256 GB `mmap(PROT_NONE, NORESERVE)` | same | the largest free run of the stack region (images) to the end of the alias region (data); what lies between is a hole (`host_reserved_hole`) |
| data | anywhere | after the image window, 1 GB gap | alias region, `svcMapPhysicalMemory` (fresh, zeroed), `svcSetMemoryPermission` for R/none; never executable (refused) |
| images | anywhere | first 1,280 MB | ≤ 1,280 MB of the stack region (640 MB left for thread stacks), pages of a 512 MB heap pool (ours; upstream 1 GB): data by `svcMapMemory`, code by RO `MapJitCode` (65010), back to data by `UnmapJitCode` (65011) + `svcMapMemory` |
| writable and executable | made so by turns on faults (`gmem_fault`) | refused, run aborted (C2) | refused (`gx_refuse_wx`, patch 0006); upstream left the turns, which need faults the console never delivers |
| shared memory | `memfd` views | none (C3); a second view at once aborts | none: every view is the one copy |
| commit refused when | never | pool, data, blocks or code over the console's numbers | pool empty, `0x10801`, more than 8,000 blocks (ours; upstream 8,500 mapped) |

**Code mappings (STATUS question 15).** On the console each executable run
made in the image window is one `MapJitCode`. A library costs two: its code
segment, and the veneer pool `add_image()` commits read/execute at once
(bench: `jitcount 1000` made 2,007; hello alone needs 6–7). On the console
(2026-11-29) 252 libraries made 512 code mappings and RO refused the next
(`0x416`), before the kernel did (1,216 blocks): **gx's limit is RO's 512 per
session**, shared with any JIT region on the same session (Phase 10's
dynarec). That is about 250 libraries for a guest; CPython with its
extensions and `cryptography` must fit in it (Phase 4 counts). The nx2-like
cap is 512.

**The bench's block model** (`runtime/ext/budget.c`): one state byte per
page (mapped or not, protection, window); blocks are the runs of equal
state, gaps included; neighbours with the same state merge (as
`svcMapPhysicalMemory` did in the probe). Peaks per test are in each log's
`budgets at exit` line. The console counts with `svcQueryMemory` over the
whole address space instead; the two are compared in the hardware run.

## 5. What each `__SWITCH2__` block of upstream does

`gmem.c`: line 254/322/760 — the `cntvct_el0` → `cntpct_el0` rewrite in
loaded code and its count (C4). Patch 0003 makes it `gx_patch_counter`, set
on the Switch 2 and in nx2-like mode. `gsys.c`, `gelf.c`, `tramp.S`,
`nat.c`, `hostfs_nx.c`: none.

`host_nx.c`:

| Line | What | In `runtime/host/nx.c` |
|---|---|---|
| 80 | V8 `--jitless`: no fault ever reaches gx, so no memory writable and executable by turns | n/a (browser); the reason is our `gx_refuse_wx` |
| 148 | Thread stacks 4 MB main, 2 MB others: Zink's shader compiler overflows smaller ones, silently | kept |
| 169 | Use every core of `InfoType_CoreMask` (6), not three | kept |
| 384 | newlib's stderr to the log (OunceVK's EGL messages) | not needed yet (no GL) |
| 492 | RO's `MapJitCode`/`UnmapJitCode` on hbloader's `ldr:ro` session instead of the code-memory syscalls the game process lacks | kept |
| 662, 828 | Switch 1 only: one window, code memory by `svcMapProcessCodeMemory` | left out |
| 1018–1457 (the `#else`) | The Switch 2 guest memory of §4 | copied as it is, numbers marked |
| 1531 | No shared memory; `HOST_HEAP` 3 GiB | none; H = 2 GiB (ADR 0010) |
| 1571 | `__libnx_initheap`: keep H, give the rest of the heap back for the alias region | kept (always, not only "browser mode") |
| 1752 | Library threads without a stack size get 1 MB, on any core (`--wrap=__syscall_thread_create`) | left out until a library makes threads (Phase 8, GL) |
| 1803 | `abort`/`assert`/`exit` wrappers that log the caller first | left out; stage markers cover Phase 3 |
| 2127–2828 | EGL/GL: no crop or turn, console vs GPU frame registration, `glGetInternalformativ` | Phase 8 |
| 3704–4571 | 1080p handheld, Joy-Con 2 mouse, pointer painter, touch scale | Phases 6/8 |
| 5195, 5504, 5595, 5625, 5694, 5775, 5844 | log lines, a beacon thread, `images_reserve()` before any thread (thread stacks land anywhere in the stack region), EGL debug env, `-c3` → all cores, no restart into the launcher (the title is the game) | `images_reserve()` first: kept; the rest n/a |

## 6. Things found in Phase 3

- **ptrace (STATUS question 6).** `ptrace(PTRACE_TRACEME)` from an aarch64
  guest returns **0** through gx and LKL on the bench, plain and nx2-like
  (`tests/bench/ptrace.c`). Through Box64 with an x86-64 program: Phase 7.
- **Mount points must be in the image.** The root is mounted read-only;
  without `/tmp` the stdio placeholders are not made and the guest's first
  `open` is fd 0, which gsys fakes as a tty: ld.so then took `libc.so.6`
  for the program (both with zero device and inode). The bench now refuses
  to start without them.
- **Mount options are a page.** `copy_mount_options()` copies 4 KB; with no
  MMU nothing stops it at the end of a short string: the host passes options
  in a page of its own. A guest's `mount` with options near the end of a
  mapping would fault in the host (open item below).
- **A reused thread slot kept its LKL task id**, so execve's interrupt went
  to a dead task: `do_clone()` now clears it (in patch 0005).
- **hostfs over the Mac's shared folder** (virtiofs) hung removing a file
  just written; not investigated (the bench tests use a folder inside the
  container; the console's is the SD card).

## 7. Syscall gaps (Phase 2's 77, the Box64 process to the title screen)

"gx": handled in `gsys.c`; "LKL": passed to the kernel (generic Linux
semantics, no MMU); "bench" marks the ones a Phase 3 bench test exercises.

| Syscalls | Where | Notes |
|---|---|---|
| `futex` (bench), `clone` threads (bench), `set_tid_address`, `set_robust_list`, `gettid`, `getpid`, `getppid`, `sched_getaffinity`, `sched_setscheduler` | gx | `getpid` is always 100 |
| `mmap`, `munmap`, `mprotect`, `brk`, `madvise` (bench) | gx | **`mmap` RWX anonymous (48 in Phase 2, Box64's bridges and dynarec)**: refused on the console (C2) → Phase 7 must give Box64 W^X memory (gap G-1) |
| `rt_sigaction`, `rt_sigprocmask` | gx | no-ops (C8); `rt_sigreturn` never needed (nothing delivered) |
| `clock_gettime` (bench), `clock_nanosleep` (bench), `ppoll` (bench), `getrandom` | gx / LKL | |
| `read`, `write`, `writev`, `lseek`, `pread64`, `openat`, `close`, `newfstatat`, `fcntl`, `ioctl`, `readlinkat`, `faccessat`, `faccessat2`, `getcwd`, `getdents64` (bench), `dup`, `dup3`, `pipe2` (bench), `umask`, `mkdirat`, `unlinkat` (bench), `symlinkat`, `renameat`, `utimensat`, `ftruncate`, `fdatasync` | LKL (fds 0–2 partly gx) | |
| `socket`, `connect` (bench), `recvmsg`, `recvfrom`, `sendmsg`, `sendto`, `shutdown`, `setsockopt`, `getpeername` | LKL + NAT | X11's `recvmsg` goes away with the X11 shim (Phase 8) |
| `uname`, `prctl`, `sysinfo`, `prlimit64` (partly gx), `getuid`, `geteuid`, `getgid`, `getegid`, `sched_get_priority_min/max`, `inotify_init1`, `inotify_add_watch` | LKL | |
| `ptrace` | LKL | 0 on the bench (above) |
| `memfd_create` | gx | |
| `personality` | LKL | fails in Phase 2 too; harmless |
| `execve` | **gx since Phase 3** (bench) | in place (ADR 0009) |
| `clone(CLONE_VM\|CLONE_VFORK)`, `wait4` | gx: `-ENOSYS`; LKL: `-ECHILD` | **Box64 runs `sh -c lscpu`** (popen) at start-up: must fail cleanly or be patched in Phase 7 (gap G-2) |
| `shmget`, `shmat`, `shmctl`, `shmdt` | LKL (SysV IPC, no MMU) | Mesa's MIT-SHM on the bench only; gone with the GL shim (C3) |

Implemented or stubbed now: `execve`; `mount` of hostfs refused. Not cheap,
left as gaps for the phases that need them (filed 2026-11-29):

- **G-1** (adobro020/Toontown-Rewritten-NX#10) Box64's RWX anonymous mappings (bridges in the interpreter build,
  code cache in the dynarec): Phase 7 / 10.
- **G-2** (adobro020/Toontown-Rewritten-NX#11) Box64's `vfork` + `execve` of `sh -c lscpu`: Phase 7.
- **G-3** (adobro020/Toontown-Rewritten-NX#12) A guest `mount` whose options string ends near the end of a
  mapping would make the kernel read past it (no MMU): copy options into a
  page in gsys before passing them on.
- **G-4** (adobro020/Toontown-Rewritten-NX#13) An x86-64 file mapped `MAP_FIXED` into a small `PROT_NONE`
  reservation lands in the image window (gmem puts such reservations there
  for ld.so); it is data there (pool memory, not a code mapping), logged.
  Box64's loader will show whether it matters (Phase 7).
- **G-5** (adobro020/Toontown-Rewritten-NX#14) `#!` scripts in `execve` return `ENOEXEC`; nothing needs them yet.

## 8. Found in Phase 4 (CPython on gx)

- **hostfs: a folder made by `mkdir` was "not found"** until the next start.
  The kernel's `hostfs_mkdir()` and `hostfs_symlink()` leave the new name
  negative, and with Chromium NX's names kept (no
  `simple_dentry_operations`) a negative name stays. The guest's HOME, a
  download folder, the patcher's install folders: all affected, on the bench
  and the console. `runtime/lkl/hostfs-names.patch` gives the folder its
  inode (as `hostfs_create()` does) and drops the link's name. Bench test:
  `mounts` (a folder made, a file in it, listed, removed; a link).
- **hostfs_nx: no folder could be listed on the console** (issue #16). The
  kernel opens a folder with `open_file()` too, and `hfs_open()` answered with
  `fsFsOpenFile`, which Horizon refuses for folders, so `opendir()` failed. The
  bench's host half (`hostfs_user.c`) uses `open(2)` and never showed it.
  Patch 0012: a folder gets a descriptor that is no slot (close and fsync do
  nothing). **Not yet run on the console**; the bench cannot run
  `hostfs_nx.c` (it needs Horizon's fs calls).
- **`gmem_reset()` read shared files from memory it had given back.** A
  POSIX semaphore left mapped at exit (tqdm's `multiprocessing.RLock`: every
  tqdm user, the launcher's patcher included) made the next program of a
  list, or the program after an `execve`, fault inside gmem's lock (the bench
  hung for ever; the console would end silently, C1). Patch 0011 takes every
  view down and writes back and closes every shared file before the pages
  go. Bench tests: `semexit` in the C list; the Python list in one process.
- **DNS lookups of both families took 5 s.** glibc asks A and AAAA at once on
  one socket; `nat.c` keeps one question per flow and drops the second answer
  as the other resolver's. `options single-request` in the image's
  `resolv.conf` (60 ms now). A fix in `nat.c` (match answers by the DNS id)
  would be upstream's to take.
- **Breadcrumbs** around each step of starting the next program
  (`STAGE next stop-threads|close-fds|reset`), so a hang or fault there
  names its step (C1).
- Nothing in CPython, its standard library or the launcher's packages asked
  for memory writable and executable: nx2-like mode, which aborts on it,
  passes the whole suite. `import ctypes` makes a callback object at import;
  libffi made it without RWX memory. Calling into Python from C through a
  closure is not tested.
- **The arena is 512 GB** (was 256): the stack and alias regions move with
  every launch, and one launch put them 392 GB apart (Phase 4 console run,
  "no guest address space"). 512 GB is the whole 39-bit address space; the
  page table costs 128 MB of bss. nx2-like gives the widest layout (data in
  the arena's top 128 GB, a hole of about 380 GB). `gmem_reset()` walks the
  page table of the whole window, holes included: about 60 ms on the bench.

## 9. Added in Phase 5 (the launcher adapter)

- **`gx-bench -P`**: the bench's stdin is relayed to the guest's fd 3 and
  every line the guest writes to fd 4 goes to the bench's stdout, so
  `tools/drive.py` drives the adapter in the guest root from the container.
- **A test list's program may have a protocol script and its own
  variables** (`runlist.c`: `<name> [@<script>] [NAME=VALUE...] <path>
  ...`). The host's scripted driver (`protodrive.c`, both hosts) answers the
  adapter by the script and logs each step; the console's test build has no
  other driver. A list entry's variable replaces the default one of the same
  name: glibc's `getenv` takes the first of two, Python's `os.environ` the
  last, so a duplicate would mean two different values in one program.
- **The end of a program is judged after its last line on fd 4**
  (`hostpipes_drain`): the stub engine writes its report and exits at once,
  and the program's result was judged before the pipe's reader had passed
  the line on (the bench's first run of the console's list failed on it).
- **fd 4 lines are up to 16 KB** (the reader's line buffer was 1 KB).
- **`cache/tmp` is emptied before the first program** (`cachetmp.c`, issue
  #21), through the kernel's calls, so the bench (hostfs over a host folder)
  and the console (hostfs_nx) run the same code. The bench's rehearsal
  leaves a file and a folder there and checks they are gone.
- **`sys.secret`** (bridge `sys` version 2): the guest registers a value
  with the host log's filter; the table holds 64 values (was 32).
- **The filter and protocol lines**: a prompt label ending in
  `password:` followed by the JSON's closing quote read as a key and its
  value, and the rest of the line was hidden (issue #23's kind). Labels drop
  the terminal's colon; the bench fails on any `[REDACTED]` in a host log
  of the adapter or of the guest's Python tests.

## 10. Added in Phase 6 (the login UI)

- **`@ui` in a test list** (`runlist.c`'s script word): the login UI
  (`host/gui/nx/gui_nx.c`) is the host side of the protocol for that program
  instead of `protodrive.c`. The pipe reader passes fd 4's lines to the UI's
  inbound queue; the UI's lines go through an outbound queue to a sender
  thread (`ui_sender`, an LKL host thread like the reader), because a write
  into LKL's pipe can wait for the kernel and the UI must not.
- **The UI runs on its own thread** with an 8 MB stack at priority 0x2C (the
  guest's threads are 0x3B), and calls `appletMainLoop()` itself; the main
  thread waits for it. After the handoff the UI is gone; the main thread
  waits for the list to end, logs the result and leaves (C9), so the console
  returns to the HOME menu by itself.
- **No text console in this build** (`consoleInit` and the GPU cannot be used
  at once): the text console comes up only if the display could not start.
- **`fail_run`** also tells the UI, which shows "The launcher stopped".
- The console's `/etc/console.txt` is now Phase 6's list
  (`tests/gui/lists/console.txt`); Phase 5's scripted list is
  `/etc/console-flow.txt`; the bench's rehearsal (`bench-drive.txt`) is
  unchanged. The bench also runs the UI headless against the adapter under
  gx (`tests/gui/test_flow.py` in `tests/bench/adapter.sh`).

## 11. Added in Phase 7 (Box64, interpreter only)

Box64 itself: `docs/box64-notes.md`. What the runtime changed for it, each
with a bench test (`tests/bench/box64.sh`, `tests/guest/x86_64/`):

- **Patch 0013: argv and envp strings in Linux's order.** `gx_load()`
  pushed each string below the one before; Linux copies them upwards, one
  after the other (file name at the top, then the environment, then the
  arguments). Box64 moves argv[1...] over argv[0] with one copy from argv[1]
  to the end of the last argument: it ran off the top of the stack.
- **Patch 0014: a `PROT_NONE` reservation with `MAP_NORESERVE` is data.**
  Small no-access reservations go with the native images (upstream's rule:
  that is how ld.so reserves a library's span). Box64 reserves every x86-64
  image's span that way, with `MAP_NORESERVE`, which ld.so never sets: the
  x86 files now go in the data window, not the image pool (issue #13; on the
  console the pool is 512 MB and TTREngine alone is 48 MB).
- **Patch 0015: `/proc/self/maps` and `/proc/cpuinfo` made by gx.** The
  kernel without an MMU had an empty map and one processor. The map is
  written from gmem's page table when opened: the guest's mappings with
  their protection (the break as `[heap]`), and as taken (`---p`)
  everything the guest may not have: below and above the arena (`[gx
  host]`), the hole (`[gx hole]`), the free part of the image window when
  it is apart from the data's (`[gx images]`). Runs of equal pages are one
  line; the console's hole (about 95 million pages) is walked a word at a
  time. `/proc/cpuinfo` has one arm64 entry per processor announced by
  `gx_set_cpus()` (BogoMIPS from `cntfrq_el0`, Features from `AT_HWCAP`).
  Both are files of the memory file system, so reads, seeks and close are
  the kernel's. Box64 reads the map at start and after every library; with
  it, it knows there is nothing below 4 GB and no longer asks gx for any.
- **The bench's arena from 4 GB up** (`runtime/host/bench.c`,
  `BENCH_ARENA_HINT`). Left to the kernel, the 512 GB reservation went to
  the top of the 48-bit space (0xf0f0...), where no console address ever
  is (all below 2^39) and above x86-64's canonical user half (2^47).
- **Constraint counters** (bench host): every run's log has `gx:
  constraints at exit: asked for memory writable and executable N, code
  among data N, shared memory N`, counted in both modes (nx2-like also
  refuses or aborts). Phase 7's criterion is zeros in nx2-like.
- **The console's test list may be chosen on the card**
  (`runlist_choose()` in `runtime/ext/runlist.c`, both hosts):
  `data/nx2-test/list.txt` naming `x86_64` runs `/etc/console-x86_64.txt`
  instead of `/etc/console.txt`. Names are 1-32 of `[a-z0-9_-]`; anything
  else is logged and the default runs (`tests/unit/c/test_runlist_choose.c`).
  The bench takes `-L auto` for the same choice.
- **Six processors on the bench** for Box64's tests (`-c 6`, as the console
  announces its cores); the other suites keep the default of one.

The Phase 3 gap table (§7), as Phase 7 leaves it:

| Gap | Issue | State |
|---|---|---|
| G-1 Box64's RWX memory | #10 | **solved for the interpreter**: Box64 patch 0001 asks the host for no executable memory at all; nx2-like counts 0 requests in 49 runs. The recompiler's need (Phase 10) remains |
| G-2 `sh -c lscpu` | #11 | **fails cleanly, no change**: `clone(CLONE_VM\|CLONE_VFORK)` → `-ENOSYS`, `popen()` returns NULL, Box64 falls back; one log line per start |
| G-3 mount options read a whole page | #12 | not touched (Box64 mounts nothing) |
| G-4 x86 file `MAP_FIXED` in the image window | #13 | **solved**: patch 0014 (Box64's reservations are data) |
| G-5 `#!` scripts in `execve` | #14 | not touched (nothing needs them) |

ptrace (STATUS question 6): through Box64 an x86-64 program's
`ptrace(PTRACE_TRACEME)` returns **0**, a second call `EPERM` ("already
traced"), as on Linux (`tests/guest/x86_64/ptrace.c`, both modes).
