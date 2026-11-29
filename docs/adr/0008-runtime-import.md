# 0008 — The runtime: upstream files plus a patch series, our hosts, a native bench

Date: 2026-11-29. Status: accepted (Phase 3).

## Context

gx (Chromium NX `8652bc7`) is about 20,000 lines, most of them the browser:
a Wayland compositor, the overlay, Chromium's debugging pipe, video, the
launcher and updater. Phase 3 needs the core (`gmem.c`, `gelf.c`, `gsys.c`,
`tramp.S`), the NAT, hostfs, the LKL glue, and the platform services of the
two hosts. CLAUDE.md asks for upstream changes as a patch series with a
reason each, so they can be rebased and offered upstream. Upstream's bench
runs under qemu-user on a PC; this Mac's bench container is arm64.

## Options

1. Copy the files into `runtime/` and edit them in place. Simple, but every
   upstream bump is a manual merge and nothing says which line is ours.
2. A fork of Chromium NX as the submodule. Rebasing a fork is a patch series
   with extra steps, and the browser stays in the tree.
3. **The submodule as it is, a list of the files used
   (`runtime/upstream-files.txt`), and `runtime/patches/` applied at build
   time** (`runtime/series.sh apply|export|check`); the two host layers,
   which are mostly the browser, as files of our own derived from upstream's;
   this project's additions as new files (`runtime/ext/`).

## Decision

Option 3.

- **Core files** stay byte-identical in the submodule. Patches (ten in
  Phase 3) each carry a "Why:" paragraph: `gx_load()` for execve and a real
  `AT_RANDOM`; files that are not aarch64 code mapped as data; the counter
  rewrite as a flag; `gmem_reset()`; execve's thread handling; violation
  hooks; `gx_current`; no file at the SD card's root (`nx_host.c`);
  hostfs's files in our folder; no hostfs mount by the guest.
- **Hosts** are ours, derived: `runtime/host/bench.c` from `host_posix.c`,
  `runtime/host/nx.c` from `host_nx.c` (its Switch 2 memory code copied as
  it is but for marked numbers). Each says in its header what was kept and
  left out. `THIRD_PARTY.md` has the provenance per file.
- **Ours** in `runtime/ext/` (execve, bench budgets, host pipes, the test
  list), `host/bridge/`, `guest/shims/`.
- **LKL** at `lkl/linux` `d0f76a7`, the master commit on the day Chromium
  NX v0.2.0 shipped (its scripts clone without a commit), Linux 6.12, with
  upstream's options plus HOSTFS on both targets, the config recorded and
  checked (`runtime/lkl/`). Trees live in a Docker volume; only results
  reach `build/`.
- **The bench runs natively**: `docker/bench-arm64` is arm64 on Apple
  silicon and on GitHub's arm64 runners, so `gx-bench` and its guests run
  as they are, without qemu-user. Upstream's qemu path is not used.
- **Stdio** (work item 7): fds 1 and 2 stay gx's (`host_console_write()`),
  now to the host log through the redaction filter, a line at a time per
  descriptor. fds 0, 3 and 4 can be kernel pipes to the host
  (`runtime/ext/hostpipes.c`); the guest is told `NX2_HOST_IN=3`,
  `NX2_HOST_OUT=4`. The host's ends are not close-on-exec, so they survive
  the guest's execve; guest and host share one descriptor table (LKL host
  tasks are `CLONE_FILES`).
- **One process, several programs** (work item 8): a test list
  (`runtime/ext/runlist.c`) runs each program in place of the last from
  `host_exit()`, with execve's second half. The bench runs the console's
  list this way too, so that path is tested before the console sees it.

## Consequences

- Bumping Chromium NX is: move the submodule, `make series-check`, fix the
  patches that no longer apply, rerun the suites.
- `runtime/series.sh apply build/runtime/src` gives a git tree with one
  commit per patch to work in; `export` writes the series back.
- The bench is not upstream's: it cannot run the browser, and it has no
  qemu step to differ from the console by. The nx2-like mode (ADR 0010) is
  what makes it console-like.
