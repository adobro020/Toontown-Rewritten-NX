# 0011 — The guest's root file system and environment

Date: 2026-11-29. Status: accepted (Phase 4). Inputs: `prompts/phase-04-python-guest.md`,
ADR 0006 (the bench's CPython), ADR 0010 (budgets), Phase 3's console run.

## Context

The guest needs an aarch64 Linux root with CPython ≥ 3.12 (the launcher's
nested f-strings), `cryptography`, `requests`, `bsdiff4`, `keyring`,
`pwinput` and `tqdm`, mounted read-only from one image on the SD card. It must
fit gx's limits: about 250 mapped libraries (RO's 512 code mappings, two per
library), no memory writable and executable (C2), no processes (C7), and a
kernel library of 256 MB that holds tmpfs.

## Options and decisions

1. **CPython: python-build-standalone 3.12.16 (release 20261110), the
   stripped `install_only` build**, SHA-256 from the release's `SHA256SUMS`.
   Debian 12 has only 3.11; trixie's 3.13 would mean a second base; building
   CPython ourselves adds a toolchain to keep reproducible. The PBS build
   links its standard-library extensions, OpenSSL, libffi, zlib, bz2 and xz
   into one static interpreter (3 extension files left, none used), which is
   what work item 3 asks: the launcher's imports map **14 libraries** (7 of
   them glibc's, then libgcc_s, the interpreter and 5 extensions), 19 code
   mappings of 512. It is the same release the bench container already runs
   (ADR 0006).
2. **Debian base: `mmdebstrap --variant=extract --mode=chrootless`** of
   `libc6 libgcc-s1 zlib1g libbz2-1.0 ca-certificates` (and what they pull:
   9 packages) from the bench's snapshot date. No maintainer scripts run and
   nothing installs in the guest: no apt, dpkg, shell or coreutils in the
   image. The CA bundle is concatenated the way `update-ca-certificates`
   would. Docker refuses `unshare`, so root mode is out; chrootless needs no
   privileges for an extract.
3. **Wheels from a lock with hashes** (`rootfs/requirements.lock`, made by
   `rootfs/lock.sh` with `tests/requirements.txt` as constraints, so the guest,
   the Mac and the bench run the same versions), installed by the image's own
   interpreter in a chroot of the image with `--require-hashes
   --only-binary=:all: --no-deps`. **pwinput has no wheel**: its sdist
   (hash-pinned) is built to a wheel in the container with a hash-pinned
   setuptools and no build isolation; the wheel is the same bytes every time
   and its hash is in the lock like the others. CPython's own pip is removed.
4. **Bytecode at build time, `unchecked-hash`**, compiled with `-S`: without
   it, the two modules the compiler had itself loaded through `site` came
   out different from build to build. The root is read-only;
   `PYTHONDONTWRITEBYTECODE=1` keeps the guest from writing `.pyc` to the card.
5. **Reproducible image** (`tools/mkext4.sh`): every time set to the pinned
   `SOURCE_DATE_EPOCH`, fixed UUID and hash seed, no journal, no backup
   superblocks, size from the files' apparent sizes. Two builds on this Mac:
   the same SHA-256. Across machines: compare CI's printed hash.
6. **Environment** (`runtime/ext/guestenv.c`, both hosts): `TMPDIR` on
   `cache/` (downloads are staged through `tempfile`; tmpfs would eat the
   kernel's 256 MB), `HOME` and `XDG_*` on `data/`, `LANG=C.UTF-8`. The host
   makes those folders after mounting the card's.
7. **DNS: `/etc/resolv.conf` names the NAT's resolver (10.0.2.3)**, which
   forwards to the DNS servers of the console's network settings (nifm) or
   the bench's; the file never changes when the console's network does, and
   the read-only root stays read-only. `options single-request`: the NAT keeps
   one question per socket, and glibc's parallel A + AAAA lost the second
   answer (5 s per lookup; 60 ms now). Clock: the host sets the kernel's from
   the console's at start; `getrandom` is the host's (both since Phase 3).
8. **No processes, loudly** (`guest/adapter/nx2_runtime.py`, installed by
   `sitecustomize` in every guest interpreter): `os.system`, `os.popen`,
   `os.fork`, `posix_spawn`, `os.spawn*` and `subprocess.Popen` raise
   `ProcessesUnsupported` (an `OSError`, `ENOSYS`, naming C7). Stock CPython
   already fails fast on gx, but `os.system` returns 127 silently.
   `os.execve` stays: it starts the game (ADR 0009).
9. **Keyring** (`guest/adapter/nx2_keyring.py`): one file on `data/`, a Fernet
   token of all entries, the key derived with Argon2id from a secret the UI
   supplies, with the launcher's own parameters; names are encrypted too; no
   plaintext mode. The key stays in memory for the session.

## Consequences

- The image is 150 MiB (budget 300). Its Python parts can be bumped by
  editing `rootfs/requirements.in` + `make rootfs-lock`; the Debian set is
  locked in `rootfs/debian-packages.lock` and a change fails the build until
  accepted (`UPDATE_LOCK=1`).
- `ctypes` imports and makes a callback object on gx without memory that is
  writable and executable (nx2-like passes), but calling C back into Python
  through a libffi closure is untested; our code uses no callbacks.
- PBS's bundled libraries' licence texts are not yet collected into the
  image: needed before a release (Phase 12, `THIRD_PARTY.md`).
