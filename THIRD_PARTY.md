# Third-party components

Kept current with every dependency change (CLAUDE.md rule 9). Exact commits
are in `docs/upstream-notes.md`. "Shipped" means its code or binaries end up
in a release zip.

## In the repository (git submodules, `third_party/`)

| Component | Upstream | Licence | Version | Shipped | Use |
|---|---|---|---|---|---|
| Chromium NX (gx, LKL glue) | https://github.com/shodowlo/chromium-nx | GPL-2.0 | v0.2.0 | yes, from Phase 3 | in-process Linux runtime |
| Box64 | https://github.com/ptitSeb/box64 | MIT | v0.4.4 | yes, from Phase 7 (in `rootfs.ext4`, with our patch series `box64/patches/`) | x86-64 emulator for TTREngine |
| Simple TTR Launcher | https://github.com/mike406/Simple-TTR-Launcher | MIT | 4.0 | yes, unmodified, from Phase 5 | login and patching |

## Linux, and files taken from upstreams into this repository (Phase 3)

| Component | Upstream | Licence | Version | Shipped | Where, and how |
|---|---|---|---|---|---|
| LKL (Linux as a library) | https://github.com/lkl/linux | GPL-2.0 | `d0f76a7` (Linux 6.12) | yes: `lkl-nro.o` in `Toontown-Rewritten-NX.nro` | built by `runtime/lkl/build.sh` at `runtime/lkl/pin.env`, config recorded in `runtime/lkl/config-{bench,nx}`; not in git |
| hostfs glue for LKL | Chromium NX `gx/lkl/hostfs/` (`8652bc7`) | GPL-2.0 | v0.2.0 | yes (in the kernel) | copied as it is to `runtime/lkl/hostfs/` |
| UML hostfs, userspace half | the LKL tree, `fs/hostfs/hostfs_user.c` | GPL-2.0 | as LKL | no (bench only) | compiled for the bench by `runtime/host/hostfs_posix.c`, which renames its functions |
| gx core and console glue | Chromium NX `gx/*.c`, `gx/guest/hostlib.c`, `gx/lkl/*`, `gx/nx/endian.h`, `nro/source/nx_host.c` (`runtime/upstream-files.txt`) | GPL-2.0 | v0.2.0 (`8652bc7`) | yes | taken from the submodule at build time, then `runtime/patches/` (12 patches, ADR 0008) |
| UML hostfs, kernel half | the LKL tree, `fs/hostfs/hostfs_kern.c` | GPL-2.0 | as LKL | yes (in the kernel) | changed by `runtime/lkl/build.sh`: names kept (Chromium NX) and `runtime/lkl/hostfs-names.patch` (Phase 4: mkdir and symlink) |
| Bench host layer | Chromium NX `gx/host_posix.c` | GPL-2.0 | v0.2.0 | no (bench only) | derived: `runtime/host/bench.c` (the browser's parts left out, ours added; header says what) |
| Console host layer | Chromium NX `gx/host_nx.c` | GPL-2.0 | v0.2.0 | yes | derived: `runtime/host/nx.c`; its Switch 2 guest-memory code copied as it is but for the numbers marked |
| Upstream test programs | Chromium NX `gx/tests/{hello,threads,timers,dl,net}.c` | GPL-2.0 | v0.2.0 | yes (in the Phase 3 test `rootfs.ext4`) | built as they are |
| glibc (`ld-linux-aarch64.so.1`, `libc.so.6`, `libm.so.6`) | Debian 12 snapshot 2026-11-20 | LGPL-2.1+ | 2.36 | yes (in the Phase 3 test `rootfs.ext4`) | copied from the bench image; source: Debian `glibc` 2.36 at the snapshot |
| CA certificates | Debian 12 `ca-certificates` | MPL-2.0 (data) | bookworm | yes (test root) | `/etc/ca-certificates.crt` |

## The login UI's vendored code and assets (Phase 6, `host/gui/`; shipped in `Toontown-Rewritten-NX.nro`)

Fetched once at the pinned commits (SHA-256 in `docs/upstream-notes.md`),
committed as they are, licences beside them. Asset audit: these two font
files are the only assets; the UI has **no images and no sounds**. Every
shape on screen (buttons, the button hints' circles with a letter, the
spinner, bars, the QR code) is drawn by `host/gui/tk_*.c`. Nothing is
derived from Nintendo, Disney or Toontown Rewritten artwork (rule 8).

| Component | Upstream | Licence | Version | Where, and how |
|---|---|---|---|---|
| Atkinson Hyperlegible (Regular, Bold) | https://github.com/google/fonts `ofl/atkinsonhyperlegible/` (Braille Institute of America) | SIL OFL 1.1 (`host/gui/assets/fonts/OFL.txt`) | google/fonts `3be84ec` | `host/gui/assets/fonts/*.ttf`, unmodified; compiled into the NRO as arrays (`host/gui/tools/embed.py`). Not renamed and not modified, so the Reserved Font Name clause does not apply |
| stb_truetype | https://github.com/nothings/stb | public domain or MIT (`host/gui/third_party/stb/LICENSE`) | `6b5799b` | `host/gui/third_party/stb/stb_truetype.h`, unmodified (`tk_stb.c` compiles it) |
| stb_image_write | https://github.com/nothings/stb | public domain or MIT | `6b5799b` | `host/gui/third_party/stb/stb_image_write.h`, unmodified; the Mac mock and CI only (PNG screenshots): **not in the NRO** |
| QR Code generator (C) | https://github.com/nayuki/QR-Code-generator | MIT (in the file header) | v1.8.0 (`720f62b`) | `host/gui/third_party/qrcodegen/qrcodegen.{c,h}`, unmodified |
| SDL2 | Homebrew `sdl2` 2.32.8 on the Mac | Zlib | 2.32.8 | the Mac mock's window only (`host/gui/mock/mac_sdl.c`): **not shipped**, not in CI |

## In the guest's root, `rootfs.ext4` (Phase 4, `make rootfs`; shipped)

Every version is pinned in `rootfs/` and checked by hash at build time.

| Component | Upstream | Licence | Version | Where, and how |
|---|---|---|---|---|
| CPython (python-build-standalone, `install_only_stripped`, aarch64-unknown-linux-gnu) | https://github.com/astral-sh/python-build-standalone | PSF-2.0; the libraries linked into it (OpenSSL Apache-2.0, libffi MIT, zlib, bzip2, xz, SQLite, mpdecimal, expat, libuuid, ncurses, libedit) under their own | 3.12.16, release 20261110 | `/opt/python`, SHA-256 in `rootfs/pins.env`; its test suite, IDLE, tkinter, Tcl/Tk, headers, static library and pip removed (`rootfs/build.sh`). **Open (Phase 12):** collect the bundled libraries' licence texts into the image |
| Debian 12 packages: `libc6` (glibc, LGPL-2.1+), `libgcc-s1` and `gcc-12-base` (GPL-3 with the runtime exception), `zlib1g` (Zlib), `libbz2-1.0` (BSD-style), `libssl3` and `openssl` (Apache-2.0), `ca-certificates` (MPL-2.0 data; GPL-2+ scripts), `debconf` (BSD-2-Clause) | snapshot.debian.org 2026-11-20, bookworm | as listed; each package's `/usr/share/doc/<package>/copyright` is in the image | `rootfs/debian-packages.lock` (version and .deb SHA-256 of each) | extracted with mmdebstrap (no maintainer scripts); source: Debian's at the snapshot |
| bsdiff4 | https://github.com/ilanschnell/bsdiff4 | BSD | 1.4.4 | wheel (manylinux aarch64) |
| certifi | https://github.com/certifi/python-certifi | MPL-2.0 | 2026.11.20 | wheel |
| cffi | https://github.com/python-cffi/cffi | MIT-0 (bundles libffi, MIT) | 2.1.1 | wheel |
| charset-normalizer | https://github.com/jawah/charset_normalizer | MIT | 3.5.3 | wheel |
| cryptography | https://github.com/pyca/cryptography | Apache-2.0 OR BSD-3-Clause (bundles OpenSSL, Apache-2.0) | 50.0.2 | wheel (manylinux_2_34 aarch64) |
| idna | https://github.com/kjd/idna | BSD-3-Clause | 3.20 | wheel |
| jaraco.classes, jaraco.context, jaraco.functools | https://github.com/jaraco | MIT | 3.4.0, 6.1.2, 4.6.0 | wheels |
| jeepney | https://gitlab.com/takluyver/jeepney | MIT | 0.9.0 | wheel (keyring's Linux dependency) |
| keyring | https://github.com/jaraco/keyring | MIT | 25.7.0 | wheel |
| more-itertools | https://github.com/more-itertools/more-itertools | MIT | 11.2.1 | wheel |
| pwinput | https://github.com/asweigart/pwinput | MIT | 1.0.3 | **built from its sdist** in the container (no wheel on PyPI): `rootfs/wheels.sh`, sdist and setuptools hashes in `rootfs/build-requirements.lock` |
| pycparser | https://github.com/eliben/pycparser | BSD-3-Clause | 3.12 | wheel |
| requests | https://github.com/psf/requests | Apache-2.0 | 2.34.2 | wheel |
| SecretStorage | https://github.com/mitya57/secretstorage | BSD-3-Clause | 3.5.0 | wheel (keyring's Linux dependency) |
| tqdm | https://github.com/tqdm/tqdm | MPL-2.0 AND MIT | 4.70.1 | wheel |
| urllib3 | https://github.com/urllib3/urllib3 | MIT | 2.8.0 | wheel |
| Simple TTR Launcher | (above) | MIT | 4.0 (`af80b26`) | its `.py` files, `LICENSE` and `requirements.txt` copied unmodified to `/opt/Toontown-Rewritten-NX/launcher/` |
| Box64 (Phase 7) | https://github.com/ptitSeb/box64 | MIT (`/usr/share/doc/box64/copyright`) | v0.4.4 (`2f130fa`) with `box64/patches/` | `/usr/bin/box64`: built from the submodule by `box64/build.sh` (generic ARM64, recompiler off, PIE), `strip --strip-all`; its build and patch list in `/usr/share/doc/box64/VERSION`; `/etc/box64.box64rc` is ours (`box64/box64rc`) |
| x86-64 `libstdc++.so.6`, `libgcc_s.so.1` (Phase 7) | GCC 14 runtime, as bundled in Box64's `x64lib/` at v0.4.4 | GPL-3.0-or-later WITH GCC-exception-3.1 (the exception's text: `/usr/share/doc/libgcc-s1/copyright` in the image) | GLIBCXX_3.4.34 / GCC_14.0.0 | `/usr/lib/box64-x86_64-linux-gnu/`, copied from Box64's install. Box64's other bundled x86-64 libraries (old libssl, libcrypto, mbedtls, libpng12, libunwind) are not installed. **Open (Phase 12):** these are binaries under the GPL: a release must offer their corresponding source (GCC 14's), or take Debian's amd64 `libstdc++6`/`libgcc-s1` from the snapshot instead, whose source Debian keeps |
| Our x86-64 test programs (Phase 7) | this repository (`tests/guest/x86_64/`) | GPL-2.0-only | — | `/opt/Toontown-Rewritten-NX/tests/x86_64/`, built in `docker/ref-amd64` (Debian 12 x86-64, GCC 12; the static one links Debian's glibc, LGPL-2.1+) |
| OpenAL Soft (Phase 8) | Debian 12 `libopenal1`, `libopenal-data` (https://github.com/kcat/openal-soft) | LGPL-2.0-or-later | 1:1.19.1-2 | `/usr/lib/aarch64-linux-gnu/libopenal.so.1`, unmodified, a shared library Box64 wraps the engine's `libopenal.so.1` to (ADR 0016); our `/etc/openal/alsoft.conf` (`guest/shims/alsa/alsoft.conf`); source: Debian's at the snapshot |
| OpenAL Soft's dependencies (Phase 8) | Debian 12 `libsndio7.0` (ISC), `libbsd0` (BSD-3-Clause and others), `libmd0` (BSD-2/3-Clause, ISC, public domain), `libasound2-data` (LGPL-2.1+, configuration files only) | as listed; `/usr/share/doc/<package>/copyright` in the image | bookworm, `rootfs/debian-packages.lock` | extracted with the base. `libasound2`'s library is **not** shipped: our `libasound.so.2` replaces it (below) |
| Our shim libraries (Phase 8) | this repository (`guest/shims/`) | GPL-2.0-only | — | `/usr/lib/aarch64-linux-gnu/`: `libX11.so.6` and the X extension libraries, `libGL.so.1` (and `libGLX.so.0`, `libOpenGL.so.0`, `libGL.so` as links), `libasound.so.2` (`guest/shims/build.sh`). `gl/thunks.h` follows Chromium NX `gx/guest/hostlib.c` and `alsa/asound.c` Chromium NX `gx/guest/asound.c` (both GPL-2.0, v0.2.0 `8652bc7`). Built against Debian 12's X11, GL, EGL headers (MIT/X11 and Khronos licences; headers, not shipped) |
| Our x86-64 display, input and audio tests (Phase 8) | this repository (`tests/guest/x86_64/display/`) | GPL-2.0-only | — | `/opt/Toontown-Rewritten-NX/tests/x86_64/`, linked at build time against Debian 12 amd64's GLVND (`libOpenGL`, `libGLX`), `libX11` and `libopenal` (none of which is shipped: under Box64 they get our shims and OpenAL Soft). The bench host links Mesa's EGL (Debian 12, MIT) for the bench only |

## Build tools (containers, not shipped)

| Component | Source | Licence | Version | Use |
|---|---|---|---|---|
| devkitA64, switch-tools, libnx deps | `devkitpro/devkita64` image | GPL (toolchain), mixed | image 20260219, devkitA64 r29.2-1 | NRO toolchain |
| libounce | https://github.com/ouncebrew/libounce | ISC (see its `LICENSE.md`, `LICENSES/`) | 20261117.1 | links into the NRO: shipped from the first release |
| OunceVK | https://github.com/ouncebrew/ouncevk | MIT and others (Mesa; see its `licenses/`) | 20261117.1 | linked into probe.nro from Phase 1 (EGL, GL, Vulkan); into Toontown-Rewritten-NX.nro from Phase 6: shipped |
| libkaihen | https://github.com/ouncebrew/kaihen (`libkaihen/`) | ISC | 20261201.1 (20261117.1 until Phase 11) | linked from Phase 1: shipped |
| libnx (Switch 1 build) | https://github.com/switchbrew/libnx | ISC | 4.12.0-1 (in the devkitA64 image) | links into the Switch 1 NRO (`build/nx1/`, ADR 0032): shipped with it |
| Mesa for the Switch (`switch-mesa`: EGL, GLES, glapi; nouveau) | devkitPro's port of https://gitlab.freedesktop.org/mesa/mesa | MIT and others (Mesa's) | 20.1.0-5 (in the devkitA64 image) | links into the Switch 1 NRO: shipped with it |
| libdrm_nouveau (`switch-libdrm_nouveau`) | devkitPro's port of libdrm | MIT | 1.0.1-2 (in the devkitA64 image) | links into the Switch 1 NRO: shipped with it |
| qemu-user (`qemu-aarch64 -cpu cortex-a57`) | Debian 12 `qemu-user`, snapshot 2026-11-20 | GPL-2.0 | bookworm | `docker/bench-nx1` only, for `make test-nx1like`: **not shipped** |
| ounce-devkit | https://github.com/ouncebrew/ounce-devkit | MIT | main @ 5e95759 | Dockerfile followed |
| Debian 12 | `debian:12` image + snapshot.debian.org 2026-11-20 | various DFSG | bookworm | bench and reference containers; the kernel build's host tools on top of the devkit (`docker/lkl-nx`) |
| mmdebstrap | Debian 12 package | MIT | 1.3.5 | extracts the guest root's Debian base (Phase 4) |
| setuptools | PyPI, `rootfs/build-requirements.lock` | MIT | 84.2.1 | builds pwinput's wheel (not shipped) |
| gitleaks | https://github.com/gitleaks/gitleaks | MIT | 8.30.1 | secret scanning in hook and CI |
| CPython (python-build-standalone) | https://github.com/astral-sh/python-build-standalone | PSF-2.0 and others (in the tarball) | 3.12.16, release 20261110 | launcher on the arm64 bench (Phase 2) |
| Python packages for tests | PyPI, pinned in `tests/requirements.txt` | MIT / BSD / Apache-2.0 (each package) | see file | launcher contract tests, bench launcher |
| Mesa, Xvfb, strace, x11vnc, OpenAL Soft and X11 libraries | Debian 12 snapshot (above) | MIT / GPL-2.0 / LGPL | bookworm | reference runs of TTREngine (Phase 2) |

## Read for reference only (`third_party/reference/`, not in git, not shipped)

kaiHEN (GPL-2.0-only; `libkaihen/` ISC), ounce-examples (public domain mark),
ouncebrew/pacman (MIT). `tests/toolchain/hello/Makefile` is derived from
ounce-examples' application template (public domain mark).

## Not included

Toontown Rewritten game files, data and artwork. They are downloaded on the
user's device by the launcher and are never in this repository, CI or
releases.
