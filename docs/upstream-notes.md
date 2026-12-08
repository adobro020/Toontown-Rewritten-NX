# Upstream notes

Every upstream this project depends on or reads, with the exact commit, its
licence and the date it was pinned, and what we relied on from it. Before
using an upstream API, read it at the pinned commit and add a line here
(CLAUDE.md, "Knowledge you should distrust").

## Submodules (`third_party/`, checked by `git submodule status`)

| Path | Upstream | Tag | Commit | Commit date | Licence | Pinned |
|---|---|---|---|---|---|---|
| `third_party/chromium-nx` | shodowlo/chromium-nx | v0.2.0 | `8652bc7fdf3f26989377cf8e07c51fb3bf057a2e` | 2026-11-19 | GPL-2.0 (`LICENSE`) | 2026-11-24 |
| `third_party/box64` | ptitSeb/box64 | v0.4.4 | `2f130fab1d6e1a4ee8a71dc60cfdfcc839ad192a` | release 2026-08-02 | MIT (`LICENSE`) | 2026-11-24 |
| `third_party/Simple-TTR-Launcher` | mike406/Simple-TTR-Launcher | 4.0 | `af80b26bbf06cbd9d25c53b225003bd310c00252` | 2026-08-16 (release 2026-08-17) | MIT (`LICENSE`) | 2026-11-24 |

Why these versions:

- **Chromium NX v0.2.0** is the release that added Switch 2 support (tested
  by its author on firmware 23.0.1 with kaiHEN 20261117.1). `main` is 3
  commits ahead, adding only a logo.
- **Box64 v0.4.4** is the latest GitHub *release*. A newer tag `v0.4.5-1`
  exists without a release; not used.
- **Launcher 4.0** is the latest release. `master` is 5 commits ahead
  (README edit, patch progress display, formatting, removal of a mirrors
  parameter, 2026-09-10..13). Revisit in Phase 2 when the contract tests are
  written: the progress display change touches the `tqdm` path the adapter
  replaces.
- The launcher pin is also recorded in `third_party/launcher.pin`; the guard
  rails fail if the gitlink, the pin file or the checked-out tree disagree.

## Devkit packages (installed in `docker/ounce-devkit`)

Installed from GitHub release assets, SHA-256 checked (ADR 0002).

| Package | Release | SHA-256 of `.pkg.tar.zst` | Source commit | Licence |
|---|---|---|---|---|
| libounce | ouncebrew/libounce 20261117.1 | `74336b088305dabb4c12a6060cb7fbf38936e137a0f2b2abc86413b561264810` | `7270a6acee972acf628c482e577b53c7e6f02e76` | ISC (`LICENSE.md`, `LICENSES/`) |
| ouncevk | ouncebrew/ouncevk 20261117.1 | `061dd6a172255e272c5258578745533db043aff05e8b321d8a86850fd702ffeb` | `06d7dbdf8346325a171c117bf29414724f10a8b2` | MIT + others (Mesa, `licenses/`) |
| libkaihen | ouncebrew/kaihen 20261201.1 (`libkaihen-20261201.1-1-any.pkg.tar.zst`; pinned 2026-12-05, Phase 11) | `6daf0e3d1930119f7e5d72a5de664e0fdee90d5267bc9feebcc47f8e41147552` | `605b6ba6066fb38fa6f451a872113ab4632a59fc` | ISC (`libkaihen/LICENSE`); rest of kaiHEN GPL-2.0 |

The same hashes are in `docker/ounce-devkit/Dockerfile`. These are the releases
listed in ouncebrew/pacman `sources` at `6f73dae534b91d16458ef1b8c60c86505824572e`
(2026-11-17), i.e. what `[ounce]` served on 2026-11-24. Note: the `20261117.1`
tags are annotated; `git ls-remote` shows tag-object ids (`c9c9217…`,
`ac78e56…`, `28a6785…`), the commits above are what they point to.

Newer upstream tags exist and are **not** used yet: ouncevk 20261118,
20261120, 20261123, 20261123.1; libounce 20261123, 20261125, 20261127.
Bump deliberately, with a re-probe (Phase 1), never implicitly.

libkaihen alone moved to 20261201.1 on 2026-12-05 (Phase 11, ADR 0027;
the libkaihen 20261117.1 package was
`9b53139a92ca8b7b1d3c4249a5f7a0987f089f7a9b74e6193889eef9df820606`, source
`3695f36`). Its tag is annotated (tag object `3a0c92e…`); the commit above
is what it points to. The package's `.PKGINFO` says `depend = libounce`
with no version, and `make probe` and `make nro` build and link with
libounce 20261117.1, so libounce and OunceVK were left where they were
(kaiHEN's own release zip is built with libounce 20261127-1 and OunceVK
20261123.1-1; that matters only to programs that load `libounce.so.1`
from the card, and ours links libounce statically). The package's
`kaihen.h` and `kaihen/protocol.h` are byte-identical to the tag's.

## Base images

| Image | Digest (multi-arch index) | Platforms | Used by |
|---|---|---|---|
| `devkitpro/devkita64:20260219` | `sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282` | linux/amd64, linux/arm64 | ounce-devkit |
| `debian:12` | `sha256:1d04200c2ece1d4d75a2a6f8e11ebce7d86a2ae28b34bb2c9cbb3ee9f4953e75` | amd64, arm64/v8, … | bench-arm64 (arm64), ref-amd64 (amd64) |

Debian packages come from `snapshot.debian.org` at `20261120T000000Z`.
The devkitA64 image already contains devkitA64 r29.2-1, devkita64-cmake
1.1.3-1, switch-cmake 1.5.2-1, switch-tools 1.13.1-1, dkp-toolchain-vars
1.0.5-1, switch-zlib 1.3.1-1 and libnx 4.12.0-1 (checked with `dkp-pacman -Q`
in the container on 2026-11-24), so libounce's dependencies are satisfied
without touching devkitPro's rolling repositories.

## Reference clones (`third_party/reference/`, gitignored, `make reference`)

| Name | Upstream | Commit | Date | Licence |
|---|---|---|---|---|
| ounce-devkit | ouncebrew/ounce-devkit (main) | `5e957599bd498643d82e5470aec80da67a12685d` | 2026-11-17 | MIT |
| ounce-pacman | ouncebrew/pacman (main) | `6f73dae534b91d16458ef1b8c60c86505824572e` | 2026-11-17 | MIT |
| kaihen | ouncebrew/kaihen 20261201.1 | `605b6ba6066fb38fa6f451a872113ab4632a59fc` | 2026-12-01 | GPL-2.0-only; `libkaihen/` ISC |
| libounce | ouncebrew/libounce 20261117.1 | `7270a6acee972acf628c482e577b53c7e6f02e76` | 2026-11-17 | ISC |
| ounce-examples | ouncebrew/ounce-examples (main) | `3856a475f0f31e58241cec8985a12838e746d96d` | 2026-11-19 | public domain mark (README) |
| ouncevk (FULL=1) | ouncebrew/ouncevk 20261117.1 | `06d7dbdf8346325a171c117bf29414724f10a8b2` | 2026-11-17 | MIT + others |

## CI tools

| Tool | Version | Pin |
|---|---|---|
| actions/checkout | v7.0.1 | `3d3c42e5aac5ba805825da76410c181273ba90b1` |
| actions/setup-python | v7.1.0 | `6d4fd22b20465ccc0f7354476588e8df7c9ca0e0` |
| actions/upload-artifact | v7.0.2 | `cf430e030ddbb5b0abf93d22962f4752f3646cd9` |
| actions/cache | v6.1.0 | `55cc8345863c7cc4c66a329aec7e433d2d1c52a9` (Phase 3: the LKL builds) |
| gitleaks linux x64 | 8.30.1 | tarball SHA-256 `551f6fc83ea457d62a0d98237cbad105af8d557003051f41f3e7ca7b3f2470eb` |

## What was relied on, per phase

### Phase 0 (2026-11-24)

- ounce-devkit `Dockerfile` and `install.sh` at `5e95759`: base image
  `devkitpro/devkita64:20260219`; the packages `libounce ouncevk libkaihen`;
  the `[ounce]` signing key fingerprint `DFEAE7FA965D1E6C0D41D4D75DB9FDBFA4A4DE29`
  (not used by our Dockerfile, which checks SHA-256 instead). `install.sh`
  also installs `glslang-tools` via apt; we omit it until Vulkan shaders are
  needed (Phase 6).
- ounce-devkit `README.md`: libnx Makefiles switch to
  `include $(DEVKITPRO)/libounce/switch2_rules`; `-lnx` links libounce.
- ouncebrew/pacman `README.md` and `sources` at `6f73dae`: `[ounce]` serves
  exactly one release per package; packages are attached to each library's
  GitHub release.
- ounce-examples `templates/application/Makefile` and
  `graphics/printing/hello-world/source/main.c` at `3856a47`: the libounce
  console API (`consoleInit`, `padConfigureInput`, `padInitializeDefault`,
  `padUpdate`, `padGetButtonsDown`, `appletMainLoop`, `consoleUpdate`,
  `consoleExit`) and `ARCH := $(SWITCH2_CPU) -mtp=soft -fPIE`. The hello
  program built with these, unchanged, under `-Werror`.

### Phase 2 (2026-11-24)

New upstreams read or used:

| Name | Upstream | Version / commit | Licence | Used for |
|---|---|---|---|---|
| TTR API docs | ToontownRewritten/api-doc (master) | `e18126c7909964f33d0da3d8b5b66e4b577f65f9` (2025-09-19) | none stated | `login.md`: the fake API's login responses |
| python-build-standalone | astral-sh/python-build-standalone | release `20261110`, `cpython-3.12.16+20261110-aarch64-unknown-linux-gnu-install_only.tar.gz`, SHA-256 `4792f81750282597fb2a3389fe18b945ed2ba6aad5e45ad406d122c58cb33081` | PSF + others (in tarball) | CPython 3.12 in `docker/bench-arm64` (ADR 0006) |
| PyPI packages | see `tests/requirements.txt` | bsdiff4 1.4.4, cryptography 50.0.2, keyring 25.7.0, pwinput 1.0.3, requests 2.34.2, tqdm 4.70.1, urllib3 2.8.0, pytest 9.2.0, … | various (BSD/MIT/Apache) | launcher contract tests; launcher on the bench |

What was relied on:

- **Simple TTR Launcher `af80b26` (4.0)**: read in full (`main.py`,
  `launcher.py`, `patcher.py`, `encrypt.py`, `helper.py`). Everything the
  adapter depends on is in `docs/recon/launcher-contract.md` with line
  numbers. `master` (5 commits ahead, 2026-09-10..13) rewrites formatting in
  every module, changes the patch progress display and drops the `mirrors`
  parameter of the download helpers; not adopted (see STATUS open question 4).
  *Phase 5:* what the launcher adapter substitutes or calls, and every prompt
  text it maps, is now data in `guest/adapter/nx2_contract.py` (16 functions
  with their signatures, 10 module-level imports, 9 calls, 14 prompts, 7
  texts). `python3 tools/check_sttrl_contract.py --pin` checks them against
  the source with `ast` and the files against the pin, blob by blob; CI runs
  it, and it is the first thing to run when bumping the submodule. The pinned
  tree hash is `third_party/launcher.tree` (`7bd127e…`), checked by the guard
  rails. Found reading it for Phase 5: `Launcher.toggle_account_storage()`
  saves storage *on* before it asks for the master password (a cancel there
  would leave storage on unencrypted: the adapter turns it back off); the
  patcher stages downloads in a `TemporaryDirectory` inside the install
  directory, not `TMPDIR`; an `OSError` other than `FileNotFoundError` from a
  download (a full card) escapes `check_update` and `prepare_login`.
- **api-doc `login.md` at `e18126c`**: the four responses, the
  partial-request fields `appToken`/`authToken`, the queued-request field
  `queueToken`, all values strings, the manifest path appended to
  `https://cdn.toontownrewritten.com`. The document's example of a follow-up
  delayed response omits `queueToken`; the launcher reads it on every
  delayed response, so the fake always sends it.
- **The mirrors endpoint** (`https://www.toontownrewritten.com/api/mirrors`) is
  not in api-doc; its shape (JSON list of base URLs) comes from `patcher.py`
  (`__get_mirrors`, `urljoin(mirror, name)`).
- **Box64 `2f130fa` (v0.4.4)**: `docs/COMPILE.md` (generic ARM64:
  `-D ARM_DYNAREC=ON`, `CMAKE_BUILD_TYPE=RelWithDebInfo`), `CMakeLists.txt`
  (`ARM64` option, install rules: `box64.box64rc` to `/etc`, x86-64 helper
  libraries to `/usr/lib/box64-x86_64-linux-gnu`), `docs/USAGE.md`
  (`BOX64_RCFILE`, `BOX64_LD_LIBRARY_PATH`, `BOX64_LOG`, `BOX64_DYNAREC`).
  Observed: `BOX64_LOG=1` prints the number of environment variables and the
  `BOX64_*` ones only, never other values. The version banner shows the
  superproject's commit because the git call runs in our build directory
  (ADR 0006).
- **Chromium NX `8652bc7` (v0.2.0) `gx/gsys.c`**: there is no `ptrace`
  case; syscalls gx does not handle fall through to
  `return lkl_syscall(nr, params);` (line 693), so the engine's
  `PTRACE_TRACEME` would be answered by LKL. LKL's answer is untested
  (STATUS open question 6).
- **Mesa (Debian bookworm snapshot `20261120T000000Z`)**: `GALLIUM_HUD=fps`
  with `GALLIUM_HUD_DUMP_DIR` writes one frames-per-second value per period
  to a file, used for frame rates under llvmpipe.

### Phase 1 (2026-11-29)

No new upstreams; all read at the pins above (devkit packages
`20261117.1`; reference clones from `make reference`). What the probe and
the log library rely on:

- **kaiHEN `3695f36` `libkaihen/JIT.md`**: `-lkaihen` names the provider
  object `kaihen-jit.o` (in the devkit, `libkaihen.a` is the linker script
  `INPUT(kaihen-jit.o)`); `jitCreate` allocates locked backing, a stable RX
  address and a separate RW staging buffer that is not an alias of RX;
  `jitTransitionToWritable` only changes publication state;
  `jitTransitionToExecutable` sends the whole staging buffer to RO (65014)
  and invalidates the calling thread's RX range; `kaihenJitPublishRanges`
  coalesces ranges and publishes them in one request (65015); staging costs
  about the region's size again in memory; RO records at most 512 live
  mappings per `ldr:ro` session; a thread entering new code must
  synchronise with the publisher and invalidate its own range; do not
  modify a block another thread executes; stop readers before `jitClose`.
- **kaiHEN `libkaihen/include/kaihen.h`, `kaihen/protocol.h`**:
  `kaihenGetRoSession` (the `ldr:ro` override from hbloader, not owned),
  `kaihenOpenHomebrewSession`, `henGetStatus` (`HenStatus`: process id,
  `protocol_version`, `initialization_result`), `henGetPluginCount`,
  `henGetPluginName`; `HEN_PROTOCOL_VERSION` 7; `KaihenJitRange`.
  `libkaihen/source/jit.c`: the four `__nx_jit_*` hooks and
  `kaihenJitPublishRanges` (fails with `LibnxError_JitUnavailable` when the
  region has no separate staging). `hen/README.md`: the homebrew
  interface's commands and that `set:sys` is reachable through HEN.
- **libounce `7270a6a`**: `nx/source/kernel/jit.c` (the Switch 2 path picks
  the environment's mapping when the `__nx_jit_map_code`/`unmap_code` hooks
  are linked, and the alias path when the alias hooks are too; staging is
  `rw_addr != src_addr`); `include/switch/kernel/jit.h` notes;
  `include/switch/arm/counter.h` (`armGetSystemTick` reads `cntpct_el0`;
  the Switch 2 tick is 31.25 MHz, `armTicksToNs` = ×32);
  `include/switch2/memory/heap.h` (`heapGetTotalSize`, `heapGetFreeSize`:
  mimalloc's view of the loader's heap); `nx/source/runtime/init.c`
  (`__libnx_initheap` is weak and runs before the allocator takes the heap);
  `nx/source/runtime/hosversion.c` (hbloader passes 20.0.0 until startup
  learns the version); `include/switch/kernel/svc.h` (`InfoType` values up
  to 38, `svcMapPhysicalMemory`, `svcSetMemoryPermission`);
  `include/switch2/services/nmouse.h` (`hidInitializeNmouse(NULL, 0, w, h,
  HidNmousePointerType_Default)`, `hidGetAllNmouseHandles`,
  `hidGetNmouseStates`; the `SetNmouseButtonConfig*` calls are not used);
  `include/switch/services/applet.h` (operation mode, focus handling modes,
  hook types, `appletGetDefaultDisplayResolution`);
  `switch2_rules`/`switch2_cpu.mk` (`-D__SWITCH2__`, `-mcpu=cortex-a78c+crypto`).
- **OunceVK 20261117.1 package** (as installed in the devkit image):
  `libEGL.a` is `INPUT(-louncevk-gl -lstdc++ -lm)`, `libvulkan.a` is
  `INPUT(-louncevk -lstdc++ -lm)`; `libouncevk-gl.a` defines the EGL, GL
  (including `glBegin`, `glVertex2f`), GLES and Vulkan entry points, so the
  probe links `-lEGL` alone. `pkgconfig/glapi.pc`, `libdrm_nouveau.pc`:
  empty compatibility libraries.
- **ounce-examples `3856a47`**: `jit/source/main.c` (Jit API sequence);
  `graphics/opengl/README.md` (the console and the GPU cannot be used at
  once) and `simple_triangle/source/main.cpp` (EGL set-up on
  `nwindowGetDefault()`, `EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR`);
  `audio/playtone/source/main.c` (audout sequence, 48 kHz stereo s16,
  0x1000-aligned buffers); `templates/application/Makefile` (the probe's
  Makefile).
- **Chromium NX `8652bc7` (v0.2.0) `gx/host_nx.c`**: under `__SWITCH2__`,
  the guest data lives in the alias region via `svcMapPhysicalMemory`, the
  loader's heap is cut to `HOST_HEAP` in `__libnx_initheap` so the rest is
  unclaimed (C5); a program that did that cannot return to hbmenu and ends
  with `leave()` (ISelfController command 0, then `svcExitProcess`) (C9);
  `report_kernel_use()` counts the kernel's memory blocks with
  `svcQueryMemory` over the ASLR region and gx refuses memory past 8,500
  blocks (C6); `cores_init()` takes every core of `InfoType_CoreMask` on
  Switch 2; Zink's shader compiler needs large thread stacks (2–4 MB) and
  an overflow is a silent fault; the log is flushed per line and `fsync`ed.

### Phase 3 (2026-11-29)

New upstream, built, not in git:

| Name | Upstream | Commit | Date | Licence | Used for |
|---|---|---|---|---|---|
| LKL | lkl/linux (master) | `d0f76a77e8c2ca68bd7d96190b8da09040eab072` | 2026-09-28 | GPL-2.0 | the kernel gx runs on (`runtime/lkl/pin.env`); Linux 6.12 (`Makefile`: 6 / 12 / 0) |

Why that commit: Chromium NX's build scripts clone LKL without a commit
(`gx/build-lkl.sh`, `scripts/build-lkl.sh`); `d0f76a7` was master on
2026-11-19, the day v0.2.0 was released, and still is (`git ls-remote`).

What was relied on:

- **Chromium NX `8652bc7`**: read in full `gx/gx.h`, `gmem.c`, `gelf.c`,
  `gsys.c`, `tramp.S`, `host_posix.c`, `guest/hostlib.c`, `tests/*.c`,
  `build-lkl.sh`, `build-pc.sh`, `build-nx.sh`, `tests/run-switch2-like.sh`,
  `lkl/hostfs/*`, `lkl/virtio-defer.c`; the Switch 2 parts of `host_nx.c`
  (memory, RO, heap, threads, priorities, disk, network, `leave()`, `main`);
  `hostfs_nx.c` (paths, init, ops); `nro/source/nx_host.c` (LKL host ops on
  libnx). What each `__SWITCH2__` block does: `docs/runtime-notes.md` §5.
  Build flags, the LKL host library files compiled into the NRO, the
  `objcopy` of `lkl.o` (`.rodata` writable) and `--wrap=lkl_syscall` come
  from `build-nx.sh` (`SWITCH2=1`); `-lounce_core` (not `-lnx`) because
  libounce's start gives the whole heap to mimalloc and the pool behind the
  images, from `memalign`, found nothing (its comment).
- **LKL `d0f76a7`**: `arch/lkl/kernel/syscalls.c` (host tasks are kernel
  threads cloned from `host0` with `CLONE_VM|CLONE_FS|CLONE_FILES|
  CLONE_THREAD|CLONE_SIGHAND`, created on a thread's first `lkl_syscall`,
  freed by the TLS destructor `del_host_task`; `run_syscall` has no signal
  delivery); `kernel/signal.c` `sig_task_ignored`, `complete_signal`
  (a kernel thread drops `SIG_KTHREAD_KERNEL`, a `SIG_DFL` fatal signal
  becomes `SIGKILL` for the whole group, a handler set makes it only wake
  an interruptible sleep: ADR 0009); `kernel/fork.c` `kernel_thread`
  (`PF_KTHREAD`); `fs/namespace.c` `copy_mount_options` (a whole page);
  `fs/hostfs/hostfs_user.c` (UML's userspace half, compiled for the bench);
  `include/uapi/asm-generic/signal.h` (`struct sigaction` without a
  restorer); `tools/lkl/Makefile` targets `liblkl.a` and `lib/lkl.o`.
- **e2fsprogs 1.47.0** (Debian 12): `E2FSPROGS_FAKE_TIME` is not applied to
  the inodes `mke2fs -d` makes nor to backup superblocks; `debugfs ssv`/`sif`
  set them; `sparse_super2` with `num_backup_sb=0` leaves out the backups.
- **libounce `7270a6a`**: `switch2_cpu.mk` (`SWITCH2_CPU`), `switch.specs`,
  `libounce_core.a` present in the devkit image.

### Phase 4 (2026-11-29)

New pins (all in `rootfs/`, checked by hash at build time):

| What | Pin | Licence | Where |
|---|---|---|---|
| python-build-standalone | release `20261110`, CPython 3.12.16, `aarch64-unknown-linux-gnu-install_only_stripped`, SHA-256 `b6a41def…5aab` from the release's `SHA256SUMS` | PSF-2.0 and the bundled libraries' | `rootfs/pins.env` |
| Debian | bookworm, snapshot.debian.org `20261120T000000Z` (as the bench), 9 packages | per package | `rootfs/debian-packages.lock` |
| PyPI wheels | 18, versions as `tests/requirements.txt` plus Linux's `jeepney 0.9.0`, `SecretStorage 3.5.0` | per package (`THIRD_PARTY.md`) | `rootfs/requirements.lock` |
| setuptools (builds pwinput) | 84.2.1 | MIT | `rootfs/build-requirements.lock` |
| ToontownRewritten/api-doc | `e18126c` (as Phase 2): `population.md` for the one live GET | none stated | `tests/guest/python/t_live.py` |

What was relied on:

- **python-build-standalone 20261110**: the stripped install has one static
  interpreter (`readelf -d bin/python3.12`: no `libpython` needed; it needs
  `libpthread`, `libdl`, `libutil`, `libm`, `librt`, `libgcc_s`, `libc`), 3
  extension files in `lib-dynload` (`_crypt`, `_dbm`, `_tkinter`), the rest
  built in; OpenSSL 3.5.9 linked in; `ssl.get_default_verify_paths()` looks
  in `/etc/ssl` (`cert.pem`, `certs/`). Relocatable: run in place by chroot
  in the build.
- **mmdebstrap 1.3.5** (Debian 12): `--variant=extract` downloads the
  `--include` packages and their dependencies and unpacks them without
  maintainer scripts; `--mode=root` needs `unshare`, which Docker refuses;
  `--mode=chrootless` works for an extract; with `--skip=cleanup/apt/cache`
  the `.deb` files stay in the target's `var/cache/apt/archives`; setup and
  customize hooks did not run for this variant (so the cache is read from the
  target afterwards); `--keyring` checks the snapshot's signatures.
- **CPython 3.12 `compileall`**: `-j 0` needs `/dev/shm` (multiprocessing).
  The two modules the compiling interpreter had itself loaded through `site`
  (`sitecustomize`, `nx2_runtime`) came out different from run to run, all
  others the same; with `-S` all are the same. Likely cause, not verified:
  marshal's reference flags (`FLAG_REF`) follow reference counts. `--invalidation-mode unchecked-hash`
  pycs are never checked against the source.
- **pip 26.3** (PBS's): `--require-hashes` with `--find-links` for the
  locally built pwinput wheel; `pip download --no-binary=pwinput` for the
  sdist.
- **LKL `d0f76a7` `fs/hostfs/hostfs_kern.c`**: `hostfs_open()` is the open of
  `hostfs_dir_fops` too (a folder is opened with `open_file()`);
  `hostfs_mkdir()` and `hostfs_symlink()` do not instantiate the dentry,
  `hostfs_create()` and `hostfs_mknod()` do (`hostfs_iget()` +
  `d_instantiate()`); with Chromium NX's names kept (no
  `simple_dentry_operations`) a negative dentry stays.
- **Chromium NX `8652bc7` `gx/nat.c`**: `udp_input`/`udp_host_event` keep one
  DNS question per guest UDP flow (`f->asked`); a second answer on the flow
  is taken for the other resolver's and dropped. `gx/gmem.c`: shared files
  (`map_shared`, `close_shared`, `retire_shared`, `keep_unshared`, chunks on
  the bench, one copy at `s->addr` without the host's shared memory).
- **glibc 2.36**: `sem_open` maps a file of `/dev/shm` shared; resolver
  option `single-request` (A then AAAA).
- **tqdm 4.70.1**: `tqdm.std` makes a `multiprocessing.RLock` (a POSIX
  semaphore); `thread_map` and `tqdm.auto` import nothing that starts a
  process. **keyring 25.7.0**: `get_keyring()` with no backend configured
  probes its macOS backend through `ctypes.util.find_library`, which runs
  `ldconfig` and `ld` (refused on gx; harmless, but our tests and adapter
  choose the backend explicitly).

### Phase 6 (2026-11-30)

New upstreams, vendored into `host/gui/` (THIRD_PARTY.md), fetched once with
`curl` from `raw.githubusercontent.com` at these commits:

| Name | Upstream | Commit | Files (SHA-256) |
|---|---|---|---|
| stb | nothings/stb | `6b5799bae8a1fe3792691ef4b72ae26434c3e799` (HEAD on 2026-11-30) | `stb_truetype.h` `428cfe93…ec5f`, `stb_image_write.h` `5d89edc8…f9b`, `LICENSE` `eb36e45c…01af` |
| QR Code generator | nayuki/QR-Code-generator | v1.8.0, `720f62bddb7226106071d4728c292cb1df519ceb` | `c/qrcodegen.c` `300eff07…3814`, `c/qrcodegen.h` `e82df4bf…b569` |
| Atkinson Hyperlegible | google/fonts `ofl/atkinsonhyperlegible/` | `3be84ecb1cb6f259e6766badc72d86fcb28f5232` | `-Regular.ttf` `7fb917c8…7669`, `-Bold.ttf` `5a3b0c8c…b92f`, `OFL.txt` `f32d22b3…c143` |

What the console build of the UI relies on (libounce and OunceVK
20261117.1, as installed in `docker/ounce-devkit`; read in the image's
headers):

- **OunceVK installs under `portlibs/switch2/`** (`include/EGL`, `include/GLES3`,
  `lib/libEGL.a` = `INPUT(-louncevk-gl -lstdc++ -lm)`, `libGLESv2.a`,
  `libglapi.a`, `libdrm_nouveau.a`); devkitPro's own Mesa is in
  `portlibs/switch/` and must come after it (libounce's `switch2_rules`
  orders them so for Makefile builds; `runtime/build-nx.sh` now does too:
  with `switch` first the link failed on `_glapi_tls_Context`).
- **libounce `include/switch/applets/swkbd.h`**: `swkbdCreate`,
  `swkbdConfigMakePresetPassword` / `…Default` (`…UserName` read and not
  used: it disables `@`, `%` and `\`),
  `swkbdConfigSetHeaderText`, `swkbdConfigSetGuideText`,
  `swkbdConfigSetStringLenMax` (inline), `swkbdShow` (blocks; fails when the
  user cancels), `swkbdClose`.
- **`include/switch/services/hid.h`**: `hidInitializeTouchScreen`,
  `hidGetTouchScreenStates` (`HidTouchState.x`, `.y`: the coordinate range on
  Switch 2 is not documented there; see ADR 0013); `HidNpadButton_StickL*`
  pseudo-buttons; `padConfigureInput`, `padInitializeDefault`, `padUpdate`,
  `padGetButtonsDown`, `padGetButtons`.
- **`include/switch/services/applet.h`**: `appletHook` with
  `AppletHookType_OnOperationMode`, `_OnPerformanceMode`, `_OnResume`;
  `appletGetOperationMode`; `appletGetDefaultDisplayResolution`.
- **`include/switch/services/set.h`**: `setsysInitialize`,
  `setsysGetColorSetId` (`ColorSetId_Light` 0, `ColorSetId_Dark` 1),
  `setsysExit` (read only; the setter is never called, rule 6).
- **`include/switch/services/fs.h`**: `fsFsGetFreeSpace`;
  `fsdevGetDeviceFileSystem("sdmc")`.
- **`nwindowGetDefault`, `nwindowSetDimensions`** before the EGL window
  surface (Phase 1's probe made the surface without setting dimensions).
- **newlib `mallinfo()`** (`uordblks`): the host heap in use, for the
  handover's report (the NRO links `libounce_core`, newlib's allocator over
  the heap `__libnx_initheap` keeps).
- **The SDL2 portlib** (`switch-sdl2 2.28.5-4`, already in the devkitA64
  base image): a window + GL context + swap program compiles and links with
  libounce, `portlibs/switch/lib/libEGL.a`, `-lglapi -ldrm_nouveau` (16 MB
  ELF). Its undefined symbols include `swkbdInline*` (no password mode),
  `appletMainLoop`, `padUpdate`, `hidGetTouchScreenStates`. Not used (ADR
  0013); not run on the console.
- **stb_truetype**: `stbtt_InitFont`, `stbtt_ScaleForMappingEmToPixels`,
  `stbtt_GetCodepointHMetrics`, `stbtt_GetCodepointBitmapBox`,
  `stbtt_MakeCodepointBitmap`, `stbtt_GetFontVMetrics`; no kerning used.
  **stb_image_write**: `stbi_write_png`, `stbi_write_force_png_filter = 0`
  (rows filtered "none": the tests read them with zlib alone).
  **qrcodegen**: `qrcodegen_encodeText` (ECC medium), `qrcodegen_getSize`,
  `qrcodegen_getModule`.

### Phase 7 (2026-12-01)

No new upstreams; Box64 is the pinned `2f130fa` (v0.4.4), Chromium NX
`8652bc7`. What the interpreter build on gx relies on (details with line
numbers in `docs/box64-notes.md`):

- **Box64 `CMakeLists.txt`**: `ARM_DYNAREC=OFF`, `NOLOADADDR=ON` (no
  `-Ttext-segment`, line 1364; Debian's GCC then links a PIE);
  `git rev-parse --short HEAD` run from the build folder for the banner
  (line 1311: we set `GIT_DIR` to the patched tree); `tests/CMakeLists.txt`
  (the suite's 34 tests, their environment and arguments).
- **`docs/USAGE.md`** (the rc file's sections): "Configuration files"
  (`/etc/box64.box64rc`, rc over environment), `BOX64_LOG`,
  `BOX64_NOBANNER`, `BOX64_DYNAREC`, `BOX64_NOSIGSEGV`, `BOX64_NOSIGILL`,
  `BOX64_LD_LIBRARY_PATH`; `BOX64_SYNC_ROUNDING`, `BOX64_AVX` (two tests).
- **`docs/COMPILE.md`** line 391: the x86-64 libraries go in
  `/usr/lib/box64-x86_64-linux-gnu` (also `core.c` `addLibPaths()` line 523).
- **`src/os/sysinfo.c` `readCpuinfo()`**: `/proc/cpuinfo`, then
  `popen("lscpu")`, which fails cleanly under gx (issue #11).
- **`src/custommem.c`**: `loadProtectionFromMap()` reads `/proc/self/maps`
  at start and after each library (`box64_mapclean`, reset in
  `librarian.c` line 336); `box_mmap()`'s `MAP_32BIT` handling and its two
  `MAP_FIXED` retries; `InternalMmap()` (`os/os_linux.c`) is a raw
  `syscall(__NR_mmap)`.
- **`src/tools/bridge.c` `NewBrick()`**: bridges RWX with `MAP_32BIT`
  (0c27b82ff, for mono's near calls).
- **`src/libtools/signals.c` `init_signal_helper()`**: SIGSEGV, SIGBUS,
  SIGILL, SIGABRT handlers; nothing waits for a signal.
- **`src/core.c` `initialize()`**: moves argv[1...] over argv[0] in one
  copy (Linux's string layout assumed: gx patch 0013).
- **Chromium NX `gx/gelf.c`, `gx/gmem.c`, `gx/gsys.c`**: argv strings were
  pushed downward; `find_free_anonymous()` put small `PROT_NONE`
  reservations in the image window (`LIBRARY_RESERVATION_MAX`, 64 MB);
  `openat` passes `/proc` to LKL, whose `/proc/self/maps` is empty without
  an MMU and whose `/proc/cpuinfo` has one processor. gx patches 0013-0015.
- **`actions/download-artifact`** v8.0.2, commit
  `9000827ccba6bdab643e8b6fd33ac0654aef8333` (`gh api
  repos/actions/download-artifact/git/ref/tags/v8.0.2`), for CI's hand-over
  of the x86-64 test programs.


### Phase 8 (2026-12-01)

What the shims and the console's services rest on, read at these commits:

- **Box64 v0.4.4 (`2f130fa`)**, `src/library_list.h`: `libOpenGL.so.0` and
  `libGL.so.1` are both the `libgl` wrapper, which opens the native
  `libGL.so.1` (`wrappedlibgl.c` `libglName`, `BOX64_LIBGL` overriding);
  `libGLX.so.0` the `libglx` wrapper (native `libGLX.so.0`); `libX11.so.6`,
  `libXext`, `libXrandr`, `libXcursor`, `libXi`, `libxcb`, `libXau`,
  `libXdmcp`, `libXrender`, `libXfixes`, `libasound.so.2` and
  `libopenal.so.1` are wrapped by name. `wrappedlibx11.c`: `CUSTOM_INIT`
  dereferences `dlsym(lib, "_XLockMutex_fn")` and `"_XUnlockMutex_fn"`
  (they must exist); `my_XOpenDisplay` reads the `Display`'s `free_funcs`,
  `lock_fns`, `resource_alloc`, `synchandler`, `idlist_alloc`,
  `savedsynchandler` (left NULL: nothing bridged); `my_XCreateWindow` reads
  `resource_alloc`; `my_XCreateIC`/`XSetICValues`/`XSetIMValues`/
  `XVaCreateNestedList` call the native function with the pairs as varargs.
  `NEEDED_LIBS` of the X wrappers (`wrappedlibxext.c` line 390 and the
  others): the libraries loaded beside them (so ours exist, empty).
  `wrappedlibgl.c` `getGLProcAddress()`: the native `glXGetProcAddress` is
  asked first, then Box64's signature table by name (with `ARB`, `EXT`).
- **Chromium NX v0.2.0 (`8652bc7`)**: `gx/guest/hostlib.c` (the five-
  instruction stub through `gx_hostcall`, spare stubs for
  `eglGetProcAddress`), `gx/guest/asound.c` (the ALSA shim we widened),
  `gx/tramp.S` `gx_hostcall` (x0-x8, v0-v7 and eight words of stack pass
  through; the thread's host stack and `tpidr_el0`; `gx_hostcall_tracing`),
  `gx/gsys.c` (`GX_SYS_HOST_SYMBOL`, `GX_SYS_HOSTCALL`, `hostcall_missing`).
- **OpenAL Soft `openal-soft-1.19.1` (`6761218e51699f46bf25c377e65b3e9ea5e434b9`)**,
  `Alc/backends/alsa.c`: `alsa_load()` refuses the backend if one of
  `ALSA_FUNCS` is missing; `ALCplaybackAlsa_reset()` (memory-mapped access
  first, then read-write; format and channel tests; `set_rate_near`;
  buffer time before period time); `ALCplaybackAlsa_mixerNoMMapProc()`
  (avail above periods × period resets; `snd_pcm_wait`; `snd_pcm_writei`
  with `-EAGAIN`); `probe_devices()` (`snd_card_next`). Debian's
  `libopenal1` 1:1.19.1-2 and `libsndio7.0` 1.9.0-0.3+b2: `readelf -d`
  (`libsndio.so.7`: `BIND_NOW`, needs `libasound.so.2`), `nm -D` of the 47
  ALSA functions it binds.
- **libounce** (the devkit image `toontown-rewritten-nx/ounce-devkit:10ca52e25689`):
  `switch2/services/nmouse.h` (`hidInitializeNmouse`,
  `hidGetMergedNmouseHandle`, `hidGetNmouseStatesWithDelta`; flags bit 1:
  the sensor tracked), `display/native_window.h`
  (`nwindowSetModeDimensions`: separate handheld and docked sizes, applied
  when `appletMainLoop` handles the operation-mode message;
  `nwindowSetDimensions` not with buffers registered), `services/audout.h`
  (`audoutAppendAudioOutBuffer`, `audoutWaitPlayFinish`), `services/hid.h`
  (`HidKeyboardState`, `hidKeyboardStateGetKey`, `HidMouseState`,
  `HidTouchScreenState`), `runtime/pad.h` (`padGetStickPos`).
- **gl4es** (`https://github.com/ptitSeb/gl4es`,
  `8b1a3da5d2331d0f88b70be25963182d46eed857`, 2026-11-11), for ADR 0015's
  comparison only (not used): exported names (`AliasExport`, `gl4es_*`
  definitions) and `src/gl/wrap/glstub.c` (functions that do nothing).
- **Mesa 22.3.6 (Debian 12)** on the bench: `EGL_PLATFORM_SURFACELESS_MESA`
  with llvmpipe gives "4.5 (Compatibility Profile)" for a 3.3
  compatibility request.

### Phase 9 (2026-12-02)

What the game's start on the card, the pointer and the bench's live view
rest on:

- **Box64 v0.4.4 (`2f130fa`)**, `src/core.c` line 1261: `FileExist(argv[0],
  IS_FILE|IS_EXECUTABLE)` refuses a program whose mode has no execute bit
  ("is not an executable file"): why the card's files show mode 0755
  (`runtime/ext/cardfs.h`, ADR 0018). `src/library_list.h`: `libXcursor.so.1`
  is wrapped by name, so the engine's `dlopen("libXcursor.so.1")` reaches
  our shim's exports. `src/wrapped/wrappedlibxcursor_private.h`:
  `XcursorXcFile*` were plain `GO` entries, so an `XcursorFile`'s x86-64
  callbacks reached native code (patch 0003 makes them `GOM` with a
  native file whose callbacks use `RunFunctionFmt`, `src/tools/callback.c`;
  `wrappercallback.h` gives `my->` the native functions).
- **Chromium NX v0.2.0 (`8652bc7`)**, `gx/hostfs_nx.c` (every stat answered
  with fixed modes, chmod ignored: gx patch 0016 takes the modes from
  `cardfs.h`) and `gx/nat.c` (the first outbound connection, where gx patch
  0017 tells the host: the last-session record's "network" stage).
  For the stalled downloads on the console (gx patch 0018): `gx/gsys.c`
  `gx_report_threads()` and `report_thread()` (each guest thread's current
  syscall in `nr`/`args`, idle threads skipped) and
  `gx_report_kernel_memory()` (reads `/proc/meminfo` through LKL);
  `gx/hostfs_nx.c` `hostfs_nx_report()` (calls and time per kind of host
  call, every 10 s) and its one `lock` around every `fsFileWrite`;
  `gx/host_nx.c` lines 5489–5491 (the browser's watchdog calls the thread,
  syscall-cost and hostfs reports every 10 s: Toontown-Rewritten-NX's heartbeat now does
  the same); `gx/nat.c` (`struct tcp_conn`: `buf_len` is what came from
  the host and the guest has not acked, `guest_window` its last window).
  For the heartbeat's host threads (after console run 3, 2026-12-03):
  `gx/host_nx.c` `know_thread()`/`forget_thread()` (every thread by its
  handle), `report_where()` (pause with `svcSetThreadActivity`, read with
  `svcGetThreadContext3`, let go before logging; frames walked through
  `svcQueryMemory`), `report_address()` (offsets from `_start`, for
  `Toontown-Rewritten-NX.elf`), `kernel_probe()` (the kernel asked on a thread of its
  own: "a kernel that has stopped never answers") and
  `create_kernel_thread()` (wraps `lkl_host_ops.thread_create`; upstream
  also gives those threads every core with `free_cores()`, "a start that
  hung now and then … the kernel's threads and ours were all tied to one
  core": **not** done here yet, see the Phase 9 hardware record);
  `nro/source/nx_host.c` (kernel threads made at priority 0x2C on core -2,
  `NX_THREAD_CORE`; timers at 0x20, told to `gx_know_thread()`, a weak
  symbol; `nx_thread_join()` closes the handle). libounce's
  `switch/kernel/svc.h`: `InfoType_ThreadTickCount` takes a core number
  (`TickCountInfo_Core0`–`3`) or `TickCountInfo_Total`; on the console the
  per-core form read 0 for every thread (run 4), so the heartbeat reads the
  total. For gx patch 0019: LKL's `tools/lkl/lib/virtio_net.c`
  `poll_thread()` (as built in `build/nx/lkl/`) calls the device's `poll`
  in a loop and, on `LKL_DEV_NET_POLL_RX`, `virtio_process_queue()`, which
  hands frames over only into receive buffers the kernel has posted; it
  never waits itself. Chromium NX's `gx/host_nx.c` `free_cores()` and
  `create_kernel_thread()`: `svcSetThreadCoreMask(handle, -3, cores)` on
  every kernel thread.
- **The engine itself (TTREngine, build `91bff107`)**, as recorded in
  `docs/recon/engine-91bff107.md`: it opens `libXcursor.so.1` at run time
  and loads its cursor through `XcursorXcFileLoadImages`,
  `XcursorImagesLoadCursor`, `XcursorImagesDestroy` and `XDefineCursor`
  (Panda3D's `x11GraphicsWindow` path; Panda3D's source was **not** read at
  a pinned commit: the calls come from the engine's behaviour under Box64
  and its log line "cursor changing will not work" when they were missing);
  it writes `logs/` beside itself and logs `Successful login: <token>`
  there and on stdout (ADR 0018, ADR 0019).
- **stb_image_write** (`host/gui/third_party/stb/stb_image_write.h`, the
  vendored copy already used by the GUI's PNG output):
  `stbi_write_jpg_to_func` and `stbi_flip_vertically_on_write`, for the
  bench's live view only (`runtime/host/bench_jpeg.c`).
- **libnx/libounce** (`toontown-rewritten-nx/ounce-devkit:10ca52e25689`):
  `appletMainLoop()` returns false when the system asks the app to exit
  (HOME's close, the power menu): `runtime/host/nx.c` records the session
  as closed by the system then (`SESSION_EXIT_CLOSED`).

### Phase 10 (2026-12-03)

- **kaiHEN `3695f36` `libkaihen/JIT.md`, `libkaihen/source/jit.c`,
  `libkaihen/include/kaihen.h`** (the console's half,
  `runtime/host/nx_jit.c`): `jitCreate` gives locked backing and a staging
  buffer separate from the execute mapping (`jitGetRwAddr() !=
  jitGetRxAddr()` is checked and anything else refused, C2);
  `jitTransitionToExecutable` publishes the whole staging buffer once
  (65014) and invalidates it on the calling thread, after which
  `kaihenJitPublishRanges(jit, ranges, n)` (`KaihenJitRange { offset,
  size }`) merges adjacent ranges, sends their staged bytes (65015), RO
  copies them through its own alias and cleans the data cache, and the
  calling thread's instruction cache is invalidated; other threads
  invalidate for themselves (`armICacheInvalidate`). Rule relied on: do
  not modify a block another thread executes (JIT.md), which is why freed
  blocks go through Box64's zombie ring before their memory is reused
  (`docs/jit-design.md` §6).
- **libounce `7270a6a`** `nx/source/kernel/jit.c`, `include/switch/kernel/jit.h`:
  `jitCreate`, `jitTransitionToWritable`, `jitTransitionToExecutable`,
  `jitGetRwAddr`, `jitGetRxAddr`, `jitClose`; `armICacheInvalidate`
  (`arm/cache.h`).
- **Phase 1's probe numbers** (`docs/hardware/`, kaiHEN 20261117.1):
  0.024 ms per publish request plus 0.37 ms per MB; the bench's nx2-like
  mode waits that long per publish (`runtime/host/bench_jit.c`).
- **Box64 v0.4.4 (`5b67616` with our series), read at that commit** for
  the recompiler port (patches 0004–0011, `docs/jit-design.md` §10's
  audit): `custommem.c` (`AllocDynarecMap`, `FreeDynarecMap`,
  `DelMmaplist`, `protectDB`, `protectDBJumpTable`, `unprotectDB`,
  `neverprotectDB`, `updateProtection`, `refreshProtection`,
  `FindDynablockFromNativeAddress`, `IsAddrElfOrFileMapped`),
  `dynarec/dynarec_native.c` (`FillBlock64`, `CreateEmptyBlock`),
  `dynarec/dynarec_native_pass.c` (`always_test`, `CALLRET_LOOP`),
  `dynarec/dynablock.c` (`InvalidDynablock`, `MarkDynablock`,
  `DBGetBlock`, `getX64Address`), `dynarec/dynarec.c` (`LinkNext`,
  `LinkNextInvalid`, `EmuRun`), `dynarec/arm64/dynarec_arm64_helper.c`
  (`jump_to_next`, `ret_to_next`, `indirect_lookup`, `checkCRC`),
  `dynarec/arm64/arm64_emitter.h` (`MEMAX_gen`, for `LDAR`),
  `dynarec/arm64/updateflags_arm64.c`, `dynarec/arm64/dynarec_arm64_0f.c`
  (RDTSC, RDTSCP, RDRAND), `core.c` (`computeRDTSC`), `tools/env.c`
  (`applyCustomRules`, `pushNewEntry`: where an rc file's settings land),
  `include/box64context.h` (`DB_ZOMBIE_SIZE`), and upstream's
  `CMakeLists.txt` test environment (`BOX64_DYNAREC_FASTNAN`,
  `FASTROUND`, `X87DOUBLE`, `CALLRET` for tests 16, 17, 22, 30–32).

### Phase 11: kaiHEN 20261201.1 (2026-12-05)

Read with `gh api` at kaiHEN `605b6ba6066fb38fa6f451a872113ab4632a59fc`
(tag 20261201.1, 2026-12-01) against `3695f36` (20261117.1), plus the
`ro/source/session.h` and `libkaihen/include/kaihen/protocol.h` of every
tag between (ADR 0027):

- **`libkaihen/JIT.md`**: "RO records up to 4096 live JIT mappings, shared
  by its `ldr:ro` client sessions" (was 512 per initialized session); the
  record limit is RO's, the kernel's and memory can be lower. New
  "Images" section: `kaihenMapJitImage` (private command 65017) maps one
  span of heap pages as a single RO mapping with each listed range R, RW
  or RX (unlisted pages R, never RWX); the caller cleans the source's data
  cache before and invalidates the code after; `kaihenUnmapJitImage`
  unmaps it (65011), hbloader's 65012 releases it. The rest of JIT.md
  (staging, publish, other threads invalidate) is unchanged.
- **`ro/source/session.h`, `session.cpp`**: `RoMaxJit = 4096`, one table
  `g_jit[RoMaxJit]` for every client context ("only homebrew sends the
  JIT commands"); `RoMaxJitPerClient = RoMaxJit - 512` = **3584**, checked
  in `findFreeJitMapping()`: a client past 3584, or a full table, gets
  `RoResult_OutOfAddressSpace` (`0x416`, `ro/source/results.h`), as the
  513th mapping did before. `mapJitCode` (65010) and `mapJitImage` (65017)
  each take one record; `MapJitAlias` (65013) reuses its mapping's record,
  so a `jitCreate` region is one record. `mapJitImage` sets permissions
  once (`setImagePermissions`); there is no command to change them later,
  and `unmapJitCode` unmaps a record only whole.
- **Which release has the table** (`session.h` per tag): 512 in 20261117.1,
  20261123, 20261127, 20261127.1, 20261128, 20261128.1; 4096/3584 in
  20261201 and 20261201.1. **HEN protocol** (`HEN_PROTOCOL_VERSION`):
  7 up to 20261127.1, 13 in 20261128, 20261128.1 and 20261201, **14** in
  20261201.1. So protocol ≥ 14 is the first that proves the larger table;
  20261201 cannot be told from 20261128.x and is treated as 512
  (`runtime/ext/rolimit.h`).
- **Does it apply to our JIT?** Yes. An NRO's code mappings go through the
  `ldr:ro` session hbloader hands it as an override (`kaihenGetRoSession`,
  unchanged), which is one client context; gx's `RO_MAP_JIT_CODE` and
  libounce's `jitCreate` both use it. Sharing changes the budget in one
  way: the 4096 are one pool, so our share is 3584 at most and less if
  other clients (a game module attached with `AttachProcess`, other
  homebrew) hold more than 512. RO still refuses cleanly in that case.
- **`libkaihen/include/kaihen.h`, `kaihen/protocol.h`**: `HenStatus`
  (`process_id`, `protocol_version`, `initialization_result`) and
  `kaihenOpenHomebrewSession`/`henGetStatus` unchanged in layout and use
  (moved to `protocol.h` and below the new plugin functions);
  `KaihenRoCommand_MapJitImage = 65017`, `KaihenJitImageRange { u64
  offset, size; u32 permission, reserved; }` (24 bytes);
  `KAIHEN_RESULT_UNKNOWN_COMMAND` (`0x1ba0a`) for a command an older RO
  lacks, which releases up to 20261129 answered with libnx's BadInput.
  `RO_MAP_JIT_CODE`/`RO_UNMAP_JIT_CODE` (65010/65011) and their arguments
  are unchanged, so gx's direct calls in `runtime/host/nx.c` stand.
- **`libkaihen/source/jit.c`**: byte-identical to `3695f36` (the provider
  the console's staged JIT uses, `runtime/host/nx_jit.c`).
- **`ro/source/mapping.cpp`**: the address search for NRO loads no longer
  stops after 256 memory blocks, and RO applies IPS patches to NROs it
  loads (`roApplyNroPatches`, for mods). Neither touches the JIT commands.
- **`ro/README.md`**, release notes of 20261201 and 20261201.1: the rest
  of the release is LayeredFS for games, `ro:dmnt` game memory access for
  cheat plugins, `ldr:ro` `WriteCode` and `AttachProcess`, HEN's FS process
  handle (protocol 14), a settings file, hbmenu's netloader change. **Not
  used, and not to be used by this project** (CLAUDE.md rules 6 and 7).
  The notes ask to restart the console before starting this release if
  another kaiHEN build has run since the last restart (LayeredFS installs
  once per boot); the hardware checklist repeats it.
