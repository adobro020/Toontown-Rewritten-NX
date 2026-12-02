# 0014 — Box64 on gx: an interpreter build, two patches, a truthful address map

Date: 2026-12-01. Status: accepted (Phase 7). Inputs:
`prompts/phase-07-box64-interpreter.md`, `docs/box64-notes.md`,
`docs/runtime-notes.md` §7 and §11, issues #10-#13, ADR 0010 (budgets).

## Context

Box64 v0.4.4 must run x86-64 Linux programs as a guest of gx with no
signals (C1, C8), no memory writable and executable or executable outside
RO (C2), no shared memory (C3) and gx's own idea of the address space (one
arena, nothing below 4 GB on the bench, nothing where the console put
other regions). Out of the box, under gx, it crashed before the first x86
instruction: bridges asked RWX memory below 2 GB, the argv shuffle assumed
Linux's string layout, and it read an empty `/proc/self/maps` and then
believed the whole address space free.

The prompt's rule: fix in the runtime where the behaviour is ordinary
Linux, in a Box64 patch where it is a policy choice.

## Options and decisions

1. **Build**: generic `ARM64`, `ARM_DYNAREC=OFF`, `NOLOADADDR=ON` (a PIE gx
   places), RelWithDebInfo, reproducible (`SOURCE_DATE_EPOCH`, `GIT_DIR`).
   The patched tree is made by `box64/series.sh` from the tag, not edited in
   the submodule (as for gx, ADR 0008). Not `STATICBUILD` (upstream: not
   working; Box64 must `dlopen` native libraries).
2. **Executable memory: a Box64 patch** (0001, `HOST_PROT()`), not a gx
   rule. An interpreter never runs x86 code on the host CPU, so it never
   needs the host's `PROT_EXEC`; Box64's own table keeps what the program
   asked. Alternatives: gx could strip `PROT_EXEC` from anonymous memory
   silently (it cannot tell x86 data from a native JIT's code, and would
   lie to native programs), or make RWX work by turns (needs faults, C1).
   The patch is a policy of the build and offered upstream as such.
3. **Bridges below 2 GB: accept refusal** (Box64 patch 0002), not invent
   low memory. Nothing in the console's address space is below 4 GB for
   us; Box64's MAP_32BIT bricks exist for x86 JITs' near calls, which the
   engine does not do (Phase 2: no x86 code made at run time).
4. **argv layout: the runtime** (gx patch 0013). Linux's layout is ordinary
   Linux behaviour; any program that edits its arguments in place relies
   on it.
5. **`/proc/self/maps` and `/proc/cpuinfo`: the runtime synthesises them**
   (gx patch 0015), from its page table and its processor count. The
   alternative, a Box64 patch that never reads the map, would leave Box64
   placing `MAP_FIXED` mappings blind; a truthful map is what Linux gives
   and what the prompt asks for. Everything the guest may not have is
   listed as taken, so a program that searches for free ranges finds only
   the guest's own.
6. **x86 images with the data, not the image pool** (gx patch 0014): a
   `PROT_NONE` reservation with `MAP_NORESERVE` goes to the data window.
   ld.so never sets that flag, Box64 always does; the alternative (a Box64
   patch reserving with `PROT_READ|PROT_WRITE`) would commit the gaps for
   nothing and tie Box64 to gx's placement rule.
7. **`sh -c lscpu`: no change.** It fails cleanly (`-ENOSYS` from gx's
   `clone`, `popen()` returns NULL, Box64 falls back); patching it out
   would only save one log line.
8. **Settings** in `/etc/box64.box64rc` (`box64/box64rc`): log level 1 (the
   start-up lines are the breadcrumbs of C1), no banner, recompiler off,
   no SIGSEGV/SIGILL handling, the x86 library path. Each line cites
   USAGE.md.
9. **x86-64 libraries**: Box64's bundled `libstdc++.so.6` and
   `libgcc_s.so.1` (GCC 14), as its docs say; its other bundled libraries
   are left out. The GPL's source obligation for a release is recorded in
   `THIRD_PARTY.md` (Phase 12).
10. **Tests**: our own x86-64 programs (`tests/guest/x86_64/`, built in
    `docker/ref-amd64`; CI builds them in an x86-64 job and hands them to the
    arm64 job), the console's list in one process, and Box64's own suite
    with every non-pass classified (`tests/bench/box64.sh`).

## Consequences

- G5's question is answered on the bench: the interpreter needs no
  delivered signal; everything it needed from gx was ordinary Linux
  behaviour or a policy of the build.
- Box64's suite has four expected non-passes on this platform: fork (C7),
  a delivered signal (C1/C8), and two non-PIE executables that need
  addresses below 4 GB. The engine needs none of these (G1, Phase 2).
- The recompiler (Phase 10) needs executable memory through kaiHEN's
  staged JIT; patch 0001 is identity for that build, and patch 0002's
  fallback stays.
- Every guest now sees the synthesised `/proc/self/maps` and
  `/proc/cpuinfo` (CPython included); the Python and adapter suites run
  with them (`make bench`, `make test-nx2like`).
