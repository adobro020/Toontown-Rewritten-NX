# Phase 10 on the console: the recompiler, session 1 (2026-12-03, handheld)

Build `f0abc3d21871` (NRO `923d2b7d…`, root `e884617b…`; the banner still
said "Phase 8 build", a stale label). Firmware 23.0.1, kaiHEN 20261117.1,
as before. Uploaded with `make deploy-box64` (224 MB in 20 s), list
`x86_64` (17 programs), echo server on the Mac over Wi-Fi. Two runs a few
minutes apart; logs `build/console-logs/20261203-224053/` (run 1) and
`20261203-224345/` (run 2), not committed (the card's `runtime.log` holds
every earlier phase's runs too). Session 2 (the engine) was skipped by the
owner's decision; Phase 11.

## Verdict

**G6 passed on the console.** Box64's recompiler on kaiHEN's staged JIT
runs our x86-64 programs and the benchmark on the hardware, within every
budget, with no violation, no refusal and no fault. **Benchmark 3,188.8 and
3,195.5: 36 times Phase 7's interpreter (88.2)**; the criterion was 882.

| | Run 1 | Run 2 |
|---|---|---|
| Programs | 16 of 17 (`x64-sockets` failed, below) | **17 of 17** |
| Benchmark score | 3,195.5 | 3,188.8 |
| The whole list | 44.7 s | 22.3 s (run 1 lost 24 s in the sockets test) |
| Publishes (all programs) | 96,009 (26,670 KB, 3,136 ms) | 93,982 (26,095 KB, 3,112 ms) |
| Violations | 0 | 0 |
| Kernel blocks, code mappings (peak) | 408 of 8,000, 12 of 512 | 407 of 8,000, 12 of 512 |

## What the log shows

- **The staged JIT works as designed on the hardware.** In each program:
  `[BOX64] Dynarec for ARM64`, then the host's `nx2jit: region 1: 64 MB,
  staging …, execute …` (kaiHEN's `jitCreate` gave a separate staging
  buffer and the first publish succeeded). One 64 MB region per program was
  always enough; 17 made over the list, each given back at the next
  program. No `jitCreate` or `kaihenJitPublishRanges` failure, no RO
  refusal, no `0xce01`, no `gx: fault`.
- **Publish cost on the console: 33 µs per publish on average** (3,112 ms
  for 93,982 publishes, 278 bytes each on average), against the bench
  model's 24 µs plus 0.37 ms/MB (Phase 1's probe). Most of them are
  jitstress and smc, which write code all the time.
- **Self-modifying code** (`smc`): in-place, W^X, 1,024 functions, the loop,
  and another thread rewriting a function while this one calls it
  (1,099,661 calls, 97 changes seen, last value right); 5,670 blocks built
  as always-tested. The documented limit (file-backed writable text) behaves
  as documented.
- **Eight-thread stress** (`jitstress`, 10 s): 408,382 calls, 84,844
  functions written, 24 library cycles, every result right; 85,243
  always-tested blocks.
- **Benchmark parts** (run 2 against Phase 7's console run):

  | Part | Interpreter (Phase 7) | Recompiler | Speed-up |
  |---|---|---|---|
  | crc | 7.342 s | 0.230 s | 32× |
  | mandel | 23.705 s | 0.729 s | 33× |
  | sort | 8.202 s | 0.237 s | 35× |
  | calls | 11.593 s | 0.244 s | 48× |
  | **score** | **88.2** | **3,188.8** | **36×** |

  The bench's recompiler score in the same mode (nx2-like, final build):
  12,805 in the suite run, 8,256 in `make box64-perf` on a slower day: the
  console's cores run it about 3 to 4 times slower than the M4, as with the
  interpreter (4.6×).
- **Everything else as in Phase 7**: 6 processors, ptrace(TRACEME) = 0,
  4 MB through `game/` on the card, signals never needed.

## Run 1's failure: the TCP echo stalled

`x64-sockets` sent about 360 KB each way through gx's NAT to the Mac, then
the connection went quiet: the heartbeat at 30 s showed `0 B buffered,
0 unacked, window 65535, idle 8339 ms`, the guest's only thread in `ppoll`
for 8.3 s; the test gave up after 24 s and the Mac saw a reset. Run 2, same
build and server, passed (`1 MB echoed`, 2.75 s), as Phase 7 did on the
console and the bench does. Not explained; it matters for the game, which
holds a TCP connection to TTR's server for the whole session: issue #50
(Phase 11: a TCP soak on the bench, repeated echoes in Phase 11's first
console session).

## Afterwards

`data/nx2-test/list.txt` (`x86_64`) and `echo.txt` are still on the card:
while `list.txt` says `x86_64`, the app runs this list instead of the login.
`make deploy-play` replaces it with `play` for Phase 11's first game run.
