# CPython 3.12 on gx: measurements (Phase 4)

Bench: Apple silicon Mac, docker/bench-arm64 (native arm64, no qemu-user),
gx-bench with one processor told to the guest (no `-c`). Commit `82365f6`,
image `rootfs.ext4` SHA-256 `6ec4f24faea614ad78078333c90232b110f79be9877f5c1a1c498d92fbb33ee0`.
Source of every number: `tests/bench/python.sh` (`summary.txt` and the
`METRIC` lines of `build/bench/logs/python-<mode>/`), run by `make bench`
and `make test-nx2like`. Console: the handheld run of 2026-11-29
(`docs/hardware/phase-04-20261129-handheld.md`, same image), 6 cores; the
third attempt's numbers agree with the first's within a few percent.

## Start-up (work item 6)

| | plain | nx2-like | console |
|---|---|---|---|
| interpreter start (`gx: running`, or `TEST py-imports begin` in a list) to "imports done" | 0.32 s alone, 0.31 s in the list | 0.41 s alone, 0.28 s in the list | **1.90 s** (criterion: under 8 s) |
| of which in the interpreter (first line of the script to "imports done") | 0.23 s | 0.30 s | 1.42 s |
| the same imports natively in the container (no gx) | 0.07 s | — | — |

"Imports done" covers the 23 modules the launcher imports (read from its
source: `bsdiff4`, `cryptography.fernet`, `cryptography...argon2`, `keyring`,
`requests`, `tqdm.auto`, `concurrent.futures`, …) and the launcher's own
`helper`, `encrypt`, `patcher`, `launcher`. The difference to native is gx
loading 14 libraries (mapping, the `svc` scan and patch of 9 MB of
interpreter code: about 4 ms) and syscalls through LKL. No lazy imports were
needed in our code.

## Native code (work item 3, constraint C2)

Console: the same 14 libraries, code mappings 18, at most 19; 12 counter
reads rewritten (C4).

Shared objects mapped as code for the launcher's imports: **14**
(python3.12; glibc's `ld-linux-aarch64.so.1`, `libc`, `libm`, `libpthread`,
`libdl`, `libutil`, `librt`; `libgcc_s`; extensions `_cffi_backend`,
`bsdiff4/core`, `charset_normalizer/cd` and `md`,
`cryptography/.../_rust.abi3`), plus our `libnx2host.so` when the bridge is
used: 15. **Code mappings: 18, at most 19 of 512** (nx2-like and plain): 96%
left for the dynarec and Box64's libraries (criterion: at least 50%).
python-build-standalone links the standard library's extensions into the
interpreter; only 3 extension files remain in `lib-dynload`, none loaded.

## Memory

| | plain | nx2-like |
|---|---|---|
| guest data after the imports (bridge's `committed`) | 74 MB | 74 MB |
| image pool, py-imports (at most) | — | 37 MB of 512 |
| kernel blocks, py-imports (at most) | 85 | 85 of 8,000 |
| largest data peak: py-patch (100 MB decompressed in memory) | — | 277 MB of 6,976 |

## Cryptography (the launcher's encrypt.py)

| | plain | nx2-like | native (container) |
|---|---|---|---|
| Argon2id, t=3, m=64 MiB, p=4, 32 bytes (known answer matches) | 0.118 s | 0.107 s (warm 0.083 s) | 0.058 s |
| guest memory during it, above before | +67 MB | +67 MB | — |
| kernel memory (MemFree) before → after | 237 → 237 MB | 237 → 237 MB | — |
| **console**: Argon2id 0.113 s (warm 0.110 s), +75 MB, kernel 229 → 229 MB | | | |

Argon2id's 64 MiB is guest data (alias region on the console), not the
kernel's: tmpfs and the page cache are untouched. Twice native here probably
because the bench told the guest of one processor (the console's runs see 6).

## Files and the patcher's work (`cache/` through hostfs)

| | plain | nx2-like | native |
|---|---|---|---|
| SHA-1 of the 50 MB compressed fixture, read from `cache/` | — | 1,289 MiB/s | — |
| bz2 decompression of 100 MiB, whole (as `patcher.py`), written to `cache/` | 38 MiB/s (2.62 s) | 40 MiB/s (2.52 s) | 41 MiB/s (2.44 s) |
| bz2, streamed | — | 42 MiB/s | — |
| SHA-1 of the 100 MiB result | — | 2,684 MiB/s | 2,892 MiB/s |
| bsdiff: diff of 4 MiB / patch in place | — | 0.49 s / 0.013 s | — |

Native code runs at native speed under gx; what costs is the way in and out
(syscalls, hostfs). **Console:** SHA-1 of the compressed file read from the
card 151 MiB/s; bz2 7.1 MiB/s (14.0 s for 100 MiB), streamed 7.1 MiB/s;
SHA-1 567 MiB/s; bsdiff diff 1.94 s, patch 0.07 s. About 5× the bench's time
for the same work.

## Network (through gx's NAT)

| | nx2-like |
|---|---|
| TLS handshake + GET by hand, fake API (`ssl`) | 24 ms |
| requests GET, fake API | 66 ms |
| eight downloads at once (`thread_map`, 260 KB in all) | 1.09 s |
| DNS for a public name, both families, before / after `options single-request` | 5,010 ms / 60 ms |
| console: handshake + GET by hand / requests GET | 47 ms / 45 ms |
| console: eight downloads at once | 8 of 8 in 0.25 s (third attempt; the first lost one to the Mac's fake API, fixed) |
| the one live GET of `/api/population` (TTR; one run with `TTR_LIVE=1`, at the commit before the DNS fix) | HTTP 200, 166 ms |

The eight downloads take about 1 s for 260 KB: most of it is eight TLS
handshakes through the NAT on one guest processor; not looked into further
(the patcher's real downloads are few and large).

## Keyring backend

Three passwords stored (one Argon2id derivation, then three encrypted
writes to `data/`): 0.09 s. A new backend opening the file: 0.08 s.
