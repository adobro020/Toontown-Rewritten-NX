# Phase 7 hardware run — 2026-12-01, handheld

**Result: `tests done: 15 passed, 0 failed, of 15`**. All 15 of our x86-64
test programs ran under Box64 (interpreter only) on gx on the console, in
one process. The benchmark scored **88.2**. **G5 passes on hardware.**

The owner's console, handheld (the owner's standing decision: no docked
runs), firmware 23.0.1, kaiHEN 20261117.1, started fresh from hbmenu.

- **Build:** `aa1848d5761a`, the tree merged into `main` as `0d8d07b`.
  `Toontown-Rewritten-NX.nro` SHA-256 `a31cbfdf…ac1aef`; `rootfs.ext4` `e9eeb74b…7af037`,
  the image `make bench`, `make test-nx2like` and `make box64-perf` used.
- **Upload:** `make deploy-box64`, 211,898,447 bytes in 19 s. The first
  try was refused because OunceShell's FTP was not open yet; nothing was
  written.
- **Echo server:** `make box64-console` on the Mac's Wi-Fi address, port
  28795. Its line for the console: `echo: <console> sent and got back
  1048576 bytes`.
- **On screen:** "The launcher has stopped (tests done: 15 passed, 0
  failed, of 15)." The owner read it out; the log has the same line.

Log: `docs/hardware/runs/20261201-phase07-handheld/runtime.log`. It is
this run's 792 lines of the pulled file, which also holds earlier phases'
runs. The Mac's address is replaced by `<mac-address>`; the SHA-256 of the
unmasked extract is `42f0ae15…`. I read it in full and compared it with
the bench's nx2-like run of the same list
(`build/bench/logs/box64-nx2like/list.log`, same image).

## Verdict, step by step

| Step | Console | Bench, nx2-like |
|---|---|---|
| start | `Toontown-Rewritten-NX (unofficial) Phase 7 build aa1848d5761a: 6 cores`; `gx: /mnt/data/nx2-test/list.txt chose /etc/console-x86_64.txt`; `gx: 15 programs in /etc/console-x86_64.txt`. The choice of list from the card works on hostfs_nx | `-L auto`, the same lines |
| Box64 | every program: `[BOX64] Running on Unknown CPU with 6 cores`, the wrapped libraries, one `clone(0x4111) asks for a process` (lscpu, refused cleanly; 15 in all) | same |
| hello, hello-static | PASS, 154 ms each | 67, 105 ms |
| sysinfo | `6 processor(s) online, affinity 6, /proc/cpuinfo: 6 processor line(s)`; `/proc/self/exe -> /opt/Toontown-Rewritten-NX/tests/x86_64/sysinfo`; `/proc/self/maps has 43 line(s)`, the first `00001000-1a87e00000 ---p … [gx host]`. The console's arena starts at 106 GB, where the kernel put the stack region; gx's synthesised map works there too | 44 lines, arena at 4 GB |
| threads | PASS, 341 ms (`8 threads x 20000 locked increments = 160000`) | 146 ms |
| fp | PASS, 154 ms (double, SSE to SSSE3, MXCSR, x87) | 116 ms |
| alloc | PASS, **24.0 s** (`100000 operations, at most 2561 blocks and 110220 KB live`) | 5.0 s |
| jmp | PASS, 154 ms (`mask restored: yes`) | 127 ms |
| time | PASS, 828 ms. `rdtsc 2.00 GHz`; **`sleep of 0.3 s measured 0.473 s`**. The check allows up to 2 s; finding 2 below | 0.347 s |
| signals | PASS, 1,360 ms; `handler ran 0 time(s)`: nothing delivered (C8) and nothing waited for one | same |
| ptrace | **`ptrace(PTRACE_TRACEME) = 0, errno 0`**. STATUS question 6 is answered on the console: the engine's check passes, with nothing in gx or Box64 answering for it | 0 |
| dlopen | PASS, 183 ms: an x86-64 library loaded, called, called back, closed | 136 ms |
| cxx | PASS, 342 ms: exceptions through 21 frames and across threads, `std::thread` ×6, `std::async`, with Box64's x86-64 libstdc++ and libgcc_s | 157 ms |
| files | PASS, 875 ms: `4 MB written and read back in /mnt/game, 2000 random pieces`. The card's `game/` folder; the test's own folder was removed again | 299 ms |
| sockets | PASS, 1,820 ms: loopback TCP and UDP, then **`1 MB echoed by <mac-address>:28795 through the NAT`** over Wi-Fi | 294 ms |
| bench | PASS, 51.1 s. **`bench: crc 7.342 s, mandel 23.705 s, sort 8.202 s, calls 11.593 s`, `bench: score 88.2`** | 402.0 |
| verdict | `tests done: 15 passed, 0 failed, of 15`, 82.1 s from start; the UI showed it ("The launcher has stopped (tests done: …)") | 15 of 15, about 20 s |
| C2, C3, C4 | `reads of the virtual counter made reads of the physical one: 0`; `0 pieces of shared memory at most`; no RO refusal, no executable-memory request in the log | counters 0 |
| budgets | kernel blocks at most **347 of 8,000**; code mappings at most **10 of 512**; image pool at least 487 MB free of 512; guest memory 230 MB committed at most; process memory at least 6,862 MB free | 82 blocks, 10 mappings |
| rule 4 | no `[REDACTED]` in this run, no secret (there are none in this list) | same |
| UI | frame times p50 16.7 ms, p95 16.9 ms over 7,444 frames; `ui: quit` at 124 s (+ or Quit, the same action) | — |

## Findings

1. **The end-of-run report appears twice, 5 s apart.** At 82.08 s the
   last program's `exit_group` ran `host_exit()`: budgets, `tests done`,
   `gx: exit 0`, `STAGE finished`. At 87.07 s `host_exit()` ran again and
   printed the same budgets, mapped-file and memory lines and `gx: exit
   0`. There was no second `tests done`, because the list was already
   over. Nothing else happened in between, and every result was recorded
   before the first. None of the earlier console runs (Phases 3–6) shows
   it. On the bench it cannot show, because the bench's `host_exit()` ends
   the process at the first call. Something on the console calls
   `host_exit()` a second time after the list is done, probably a guest
   thread or a path of gx's that ends 5 s after `exit_group`
   (`GX_EXEC_STOP_NS` is 5 s). Harmless in this run. Not explained yet;
   not filed as an issue (the owner's decision, 2026-12-01). If it is
   looked into, a bench test comes first: a host that does not leave at
   the first `host_exit()`, as the console does.
2. **A 0.3 s sleep took 0.473 s.** The `time` test sleeps 300 ms with
   `usleep` (Box64 → native glibc → `clock_nanosleep` → the kernel library)
   and measured 173 ms extra; the bench overshoots by 47 ms. The check
   allows it. It matters for the engine's frame pacing and heartbeats
   (STATUS question 10). Phase 3's `timers` test passed on the console
   with its own tolerances. Worth measuring in Phase 8 or 9, before the
   engine depends on it.
3. **The console runs the interpreter about 4.6× slower than the bench's
   M4.** Score 88.2 against 402, and `alloc` 24.0 s against 5.0 s, the
   same ratio across parts (crc 4.7×, mandel 4.9×, sort 4.5×, calls
   4.2×). Natively the M4 scored 22,682, so the console's interpreter is
   about 1/250 of native M4 speed. Phase 2's interpreter-only run on the
   M4 already missed a heartbeat once. The engine under this interpreter
   on the console will be slow; Phase 10's recompiler is what G6 measures.

## Not checked here

- **Docked:** not run (the owner's standing decision). Nothing in this list
  depends on the mode.
- **Box64's own suite:** bench only, as the phase prompt says.
- **The game:** no TTR files were involved. The engine under Box64 on the
  console is Phase 9's.
