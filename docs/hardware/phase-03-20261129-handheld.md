# Phase 3 hardware run — 2026-11-29, handheld

The owner's console, handheld, firmware 23.0.1, kaiHEN 20261117.1 (as in
Phase 1), started fresh from hbmenu. Build `734044c7f4d5`
(`Toontown-Rewritten-NX.nro` 8,687,672 bytes, `rootfs.ext4` 16,778,240 bytes, uploaded with
`make deploy` in 3 s). Log: `docs/hardware/runs/20261129-phase03-handheld/runtime.log`
(2,832 lines, SHA-256 `fb3e0ebf…5136`), pulled with `make logs`; read in full
and compared with the bench's run of the same list (`make bench`,
`make test-nx2like` at the same commit: 14/14 and 19/19). Docked: not run
(the owner's decision, STATUS question 18).

## Verdict

**Passed: `tests done: 11 passed, 0 failed, of 11`** in 19.3 s, in one
process (`runlist.c`), every program started in place of the last. The
Phase 3 hardware criterion is met: hello, threads, timers, network, `dl`,
the x86-64 data test and the `execve` test pass, with peak kernel blocks and
code mappings printed after every program and under the budgets (blocks
1,216 at most against 8,000; code mappings 8 at most outside `jitcount`).

| Test | Console | Bench (same commit) |
|---|---|---|
| hello | PASS, `processors: 6 online` | PASS (1 processor on the bench: `-c` not given) |
| threads | PASS, `counter 160000, timedwait 200 ms` | same |
| timers | PASS; 1 / 4 / 16 ms asked → 1.00–1.21 / 4.00–4.17 / 16.00–16.17 ms on average; clock resolution 1 ns | 1.0–1.5 / 4.0–5.0 / 16.0–17.7 ms (10 ms resolution) |
| dl | PASS | same |
| x86data | PASS: `identical` ×3 (`298f410743e60f97`); placed in the data region (`0x30…`), the fixed-in-reservation one in the image window (issue #13) | same |
| bridge | PASS: ABI 1, six pings, `password=[REDACTED]` in the log, `info: host 2` | same, `host 1` |
| ptrace | PASS: **`ptrace(PTRACE_TRACEME) = 0`** | 0 |
| mounts | PASS: wrote and read back a file in `cache/` through hostfs, guest hostfs mount refused (EPERM); **but `0 entries listed`** (finding 2) | 3 entries |
| execve | PASS: 199 in-place execs, every thread stop clean (`stop-threads end rc=0` ×199), `B round 100: NX2_TEST_COOKIE present, 1 thread`, **`difference 0 KB`** (10,464 KB both); 12.96 s | 0 KB; 10,444 KB |
| netconnect | PASS: DNS 75.9 ms (2 addresses), TCP connect to port 443 in 21.7 ms | PASS |
| jitcount | PASS, the measurement of STATUS question 15 (below) | 1,000 of 1,000 (no limit on the PC) |

## Numbers

- **Memory.** At start: guest data `127 GB of addresses, 6959 MB of
  memory` (ADR 0010 estimated 6,976 MiB with H = 2 GiB); images
  `1146 MB of addresses, 512 MB of memory` (the stack region's largest free
  run less 640 MB for stacks); heap 2,049 MB. The `execve` test committed
  272 MB at most; process memory free stayed at 6,951 MB from the second
  program on.
- **Kernel blocks** (`svcQueryMemory` over the whole address space, gaps
  counted): 149 before the first program, 184–290 for ordinary programs,
  1,216 at the height of `jitcount`, 195 at the end.
- **Code mappings (STATUS question 15): 512, refused by RO.** `jitcount`
  mapped the code segment of a small library again and again; each mapping
  costs two code mappings (code and veneer pool), as on the bench. At 252
  mappings gx had 512 live code mappings, and RO refused the next
  (`protection 5 … failed (0x416)`, the guest got `ENOMEM`). The kernel did
  not refuse first (blocks 1,216 of ~10,400; no `0xce01`), unlike Phase 1's
  scattered 4 KB JIT regions at ~270. **gx's limit is RO's per-session table,
  512 mappings, shared with any JIT region on the same session.** At two per
  library that is about 250 libraries for a guest, less the dynarec's
  regions later. The nx2-like bench's cap is now 512 (was 270).
- **Time.** Mapping files: 421 MB read in 1,136 ms; patching code 1,320 ms
  (49 ms of it opening and closing 420 veneer pools). 199 execs in 13 s
  (about 65 ms each, with 256 MB touched every other one).
- **Counter reads rewritten: 0** (nothing in these programs reads
  `cntvct_el0`; glibc uses the syscall here).

## Findings

1. **RO's refusal leaves one code mapping behind.** After the refused
   mapping gx logged `unmap of 0x5545f3c000 failed (0xd401)`; after
   `jitcount` gave everything back there were 8 code mappings and 209
   blocks against 7 and 205 before. The process carried on normally. The
   error path of `image_protect()` (data to code: `svcUnmapMemory`, then
   `MapJitCode` refused, then the page is neither) is upstream's code.
   adobro020/Toontown-Rewritten-NX#15.
2. **hostfs on the console listed 0 entries** in `/mnt/cache` right after a
   file was written and read back there (the bench lists `.`, `..` and the
   file). The test only counts; whether `opendir` failed or the listing is
   empty is not in the log. The launcher's patcher lists its install
   folder (Phase 5), so this needs a look. Issue, with a bench-side
   check first (it may be `hostfs_nx.c`'s `read_dir`, whose path building
   the compiler warns about): #16.
3. **20 KB stays committed after each `gmem_reset()`** on the console
   (`20 KB still committed` ×199; 0 on the bench). It does not grow (round
   100 equals round 1), so it is not a leak across execs; what it is is not
   known yet: #17.
4. **Fresh memory was not cleared once** (`gx: fresh memory is not cleared:
   cleared here`, in `threads`): `svcMapPhysicalMemory` returned a page that
   was not zero, and gx (upstream's check) cleared it. The memory is the
   process's own (given back by the heap), so nothing leaks between
   programs on the console, but the check must stay.
5. Kernel messages at start (`lkl_pci … failed with error -1`, `unable to
   open an initial console`) are harmless: there is no PCI and no `/dev/console`.
