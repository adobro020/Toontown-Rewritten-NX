# 0032 — A Switch 1 build beside the Switch 2's

Date: 2026-12-07. Status: **accepted** (the owner's request of 2026-12-07:
"make two nros: one runs on switch 1 … and one on switch 2"; no console
testing for the Switch 1, only the Mac and Docker with changed settings).
Inputs: Chromium NX v0.2.0 `gx/build-nx.sh` and `gx/host_nx.c` (both
consoles; the Switch 1 path without `__SWITCH2__`), libnx's `jit.c` in the
pinned devkitPro image, the Switch 2 build as it is (ADR 0010, 0025, 0027).

## Context

Everything so far targets the Switch 2 under kaiHEN: libounce, OunceVK,
libkaihen, RO's `MapJitCode` for every code mapping, `svcMapPhysicalMemory`
for the guest's data, the A78C's instructions. The owner wants the same app
on a Switch 1 (Atmosphère, the Homebrew loader in an application's place).
Chromium NX, which this runtime comes from, builds for both consoles and
runs its browser on the Switch 1, so its Switch 1 path is the reference.

## Options

1. **One host source, `__SWITCH2__` where they differ** (chosen). The
   Switch 1 build is `runtime/build-nx.sh` with `SWITCH=1`: libnx and
   devkitPro's Mesa from the same `lkl-nx` image, `-march=armv8-a+crc+crypto
   -mtune=cortex-a57`, the same LKL object and the same `rootfs.ext4`.
2. A second host file copied from Chromium NX's `host_nx.c`: twice the code
   to keep, the bridge, log, session and UI glue duplicated.
3. The Switch 2's memory model on the Switch 1 too: needs
   `svcMapPhysicalMemory`, which needs a system resource the Homebrew
   loader's process may not have; nothing here can check that without a
   console.

## Decision

Option 1. What differs, and only that:

- **Guest memory** (`runtime/host/nx.c`): Chromium NX's Switch 1 model:
  every guest page is code memory (`svcMapProcessCodeMemory`) from one pool
  of the heap, at most 2032 MB (newlib's malloc refuses 2 GB at once), in
  the window of the address space with the most free addresses; the heap is
  kept whole. W+X stays refused and `cntvct_el0` reads stay rewritten, as
  on the Switch 2 (`gx_refuse_wx`, `gx_patch_counter`), so the guest runs
  the same code on both and no fault handler is needed.
- **Staged JIT** (`runtime/host/nx_jit.c`): libnx's `jitCreate` over code
  memory (two live aliases), behind a staging buffer of our own; a publish
  copies the ranges through the writable alias, cleans the data cache and
  invalidates the instruction cache, which is what kaiHEN's RO does. A Jit
  that would flip one mapping's protection is refused (C1).
- **Input and display** (`runtime/host/nx_av.c`): no Nmouse (no Joy-Con 2,
  not in libnx); one window size for both modes (1280x720, scaled when
  docked).
- **The guest is unchanged.** gx tells it HWCAP `0xfb` on both consoles
  (fp, asimd, aes, pmull, sha1, sha2, crc32: no LSE atomics), which is
  exactly the A57's set, so glibc, libgcc's atomics, CPython and Box64's
  recompiler choose ARMv8.0 code on both.

Checks without a console:

- `make nro1` builds `build/nx/Toontown-Rewritten-NX.nro` and runs
  `tools/check_a57.py` over the program and the LKL object: no LSE atomics,
  nothing of ARMv8.1 or later, no FP16 arithmetic, no SVE. (On the Switch 2
  build it finds 1,486 such instructions, from OunceVK: the check works.)
- `make test-nx1like` runs the bench's gx, Python and Box64 suites in
  nx2-like mode under `qemu-aarch64 -cpu cortex-a57` (`docker/bench-nx1`,
  `tests/bench/gx-a57.sh`), with the Switch 1's memory budget
  (`GX_CONSOLE=1` in `runtime/host/bench.c`) and three cores: an
  instruction the A57 lacks, anywhere (Box64's generated code included), is
  SIGILL there.

Results on the Mac (2026-12-07/08, build of this ADR's commit):

| Check | Result |
|---|---|
| `tools/check_a57.py`, Switch 1 program and LKL | 2,187,472 and 1,073,542 instructions, none an A57 lacks |
| the same, Switch 2 program (control) | 1,486 found (LSE, `ldapr`; OunceVK's code) |
| `run.sh nx1like` (gx's tests, the list, C1-C4 and C6 violations) | 25 passed, 0 failed |
| `python.sh nx1like` (the launcher's Python, crypto, TLS, patching) | 10 passed, 0 failed |
| `box64.sh nx1like`, recompiler | 21 passed, 0 failed; staged JIT: 51 runs, 0 violations |
| `box64.sh nx1like`, interpreter | 18 passed; `x64-bench` and the list that holds it killed by the VM's out-of-memory killer: qemu itself at 5.7 GB, the guest's committed memory at most 198 MB. A limit of the emulator on a 6 GB VM, not of the A57; not in `make test-nx1like` |

Two things found on the way were the test setup's, not the Switch 1's:
the Argon2id known answer was computed from strings the rename changed, and
qemu ran Box64's recompiled code from stale translations until the bench
JIT told it to drop them (`GX_QEMU_TB_FLUSH`, `runtime/host/bench_jit.c`).

## Consequences

- Two NROs from one tree, each with its own name and SD folder (the
  owner's decision of 2026-12-08): `build/nx/Toontown-Rewritten-NX.nro` in
  `sdmc:/switch/Toontown-Rewritten-NX/` on the Switch 1,
  `build/nx2/Toontown-Rewritten-NX2.nro` in
  `sdmc:/switch/Toontown-Rewritten-NX2/` on the Switch 2. The build passes
  the name to the host code as `APP_NAME`; the deploy tools take `SWITCH=1`
  for the Switch 1's folder (the Switch 2's is the default).
- The Switch 1 build has **never run on a Switch 1**. Unknown until it
  does: Mesa's GL for the login screen and the game's frames, the heap the
  Homebrew loader hands over in an application's place (the build needs
  that, not applet mode's few hundred MB), the frame rate on an A57 at
  1 GHz, the kernel's records under the code-memory model.
- Phase 11's frame-rate targets are the Switch 2's; nothing is promised
  for the Switch 1.
- The Switch 2's constraints are kept on the Switch 1 although it has
  fewer: one guest code path, at the cost of nothing the guest needs.
