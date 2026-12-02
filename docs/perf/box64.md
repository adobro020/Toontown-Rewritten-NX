# Box64 on gx: measurements (Phase 7)

Bench: Apple M4 Mac, docker/bench-arm64 (native arm64, no qemu-user), six
processors. The benchmark is ours: `tests/guest/x86_64/bench.c`, four fixed
workloads each checked against its known result (a wrong answer fails, it
does not score): a table CRC-32 (integer, loads), a Mandelbrot set
(doubles), a heap sort (branches, memory) and a recursive Fibonacci (calls
and returns). The score is the geometric mean of the four rates, scaled so
that one second per part gives 1000; higher is faster. Built for x86-64 in
docker/ref-amd64 (GCC 12, `-O2`) and, for the native line, for aarch64 in
the bench (`-ffp-contract=off`, so the Mandelbrot count is the same on
both). Source of every number: `make box64-perf`
(`tests/bench/box64-perf.sh`, `build/perf/box64.txt`), three rounds, the
median.

## Scores (2026-12-02, Box64 `5b67616` = v0.4.4 + `box64/patches`)

| Run | Score | vs native | vs stock interpreter |
|---|---|---|---|
| native aarch64 | 22,682 | 1 | — |
| stock Box64 v0.4.4, recompiler on (`BOX64_DYNAREC=1`) | 16,221 | 0.72 | 39.9× |
| stock Box64 v0.4.4, interpreter (`BOX64_DYNAREC=0`) | **406.7** | 1/56 | 1 |
| ours (interpreter build, patches), on Linux in the container | 403.3 | 1/56 | −0.8% |
| **ours on gx, plain** | **403.5** | 1/56 | **−0.8%** |
| **ours on gx, nx2-like** | **406.5** | 1/56 | **−0.0%** |

Rounds: native 22,682 / 22,857 / 20,114; stock dynarec 16,206 / 16,353 /
16,221; stock interpreter 406.7 / 409.5 / 401.9; ours on Linux 403.3 /
393.6 / 406.5; ours on gx plain 406.0 / 395.6 / 403.5; nx2-like 410.2 /
406.5 / 393.4.

**Criterion: our interpreter build on gx within 15% of stock Box64's
interpreter on the same container — met: −0.8% (plain), −0.0% (nx2-like),**
inside the run-to-run spread (about 4%). gx adds nothing measurable to
emulated work: the interpreter makes no syscalls in its loop, and gx's
cost is per syscall and per mapping.

## Per part (one run each)

| Part | native | stock dynarec | stock interpreter | ours on gx (plain) |
|---|---|---|---|---|
| crc | 0.057 s | 0.072 s | 1.636 s | 1.556 s |
| mandel | 0.071 s | 0.151 s | 4.721 s | 4.948 s |
| sort | 0.062 s | 0.063 s | 1.804 s | 1.788 s |
| calls | 0.022–0.040 s | 0.020 s | 2.677 s | 2.831 s |

The interpreter is 30–120 times slower than native, the most on floating
point (Mandelbrot: x87/SSE emulated per instruction) and calls. That is the
gap Phase 10's recompiler (G6: at least ten times the interpreter) is for.

## Start-up and memory

- Box64's start to the x86 program's first line: 61 ms for `hello` in
  nx2-like (`gx: running /usr/bin/box64` at 0.088 s, `hello from x86-64`
  at 0.149 s), 67 ms as a program of the list: mapping Box64 itself (17 MB
  of code read and its `svc`s patched), the wrapped native libraries, and
  `/proc/self/maps` read again after each library Box64 loads (gx writes it
  from the page table; nx2-like's hole of 95 million pages is walked a word
  at a time). The whole list of 15 programs: about 20 s on the bench, 11 s
  of it the benchmark and 5 s the allocator test.
- Budgets (nx2-like, every run of `tests/bench/box64.sh`): kernel blocks at
  most 82 of 8,000, code mappings at most 10 of 512 (Box64, ld.so, libc,
  libm, libresolv, libpthread, libdl, librt, libutil: one code segment and
  its veneer pool each, some sharing), image pool at most 43 MB of 512,
  data at most 199 MB (the `alloc` test's 110 MB live and its 64 MB
  mapping).
- The image: `/usr/bin/box64` 19.1 MB (stripped), the x86-64 libstdc++ and
  libgcc_s 2.7 MB, our tests 1.1 MB; the root image 178 MB (was 150).

## Console (2026-12-01, handheld, build `aa1848d5761a`)

| Part | console | bench (nx2-like, same list) | ratio |
|---|---|---|---|
| crc | 7.342 s | 1.552 s | 4.7× |
| mandel | 23.705 s | 4.860 s | 4.9× |
| sort | 8.202 s | 1.831 s | 4.5× |
| calls | 11.593 s | 2.772 s | 4.2× |
| **score** | **88.2** | 402.0 | 4.6× |

The console's six cores (Cortex-A78C) run Box64's interpreter about 4.6
times slower than the M4, evenly across the parts. Against the M4's native
score (22,682) that is about 1/250. The allocator test took 24.0 s there
(5.0 s on the bench), and the whole list 82 s. A 300 ms `usleep` in the
`time` test measured 0.473 s on the console (0.347 s on the bench).
`docs/hardware/phase-07-20261201-handheld.md`.
