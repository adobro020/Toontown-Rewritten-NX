# Phase 4 hardware run — 2026-11-29, handheld

**Result: `tests done: 9 passed, 0 failed, of 9` on the third attempt** (build
`da00f68669b5`, the same root image): G4 passed. The first attempt (below)
had 8 of 9, the failure in the test's server on the Mac; the second stopped
at start (the arena, below). Each was fixed with a test first.

The owner's console, handheld, firmware 23.0.1, kaiHEN 20261117.1, started
fresh from hbmenu. Build `5e49e1df8046` (`Toontown-Rewritten-NX.nro` SHA-256 `2d1bf707…1136`,
`rootfs.ext4` `6ec4f24f…3ee0`, the image `make bench` and `make test-nx2like`
passed with), uploaded with `make deploy-python` (216,135,272 bytes in 21 s)
with the fake API's config and CA and the 50 MB fixture. Fake API on the
Mac's Wi-Fi address (`make fake-api-console`), **live TTR request off**.
Log: `docs/hardware/runs/20261129-phase04-handheld/runtime.log` (this run's
487 lines of the pulled file, which also held Phase 3's run; SHA-256
`16bfadb3…7a08`), read in full and compared with the bench's nx2-like run of
the same list.

## Verdict

**`tests done: 8 passed, 1 failed, of 9`** in 42.4 s, in one process.
`py-downloads` failed: one of the eight TLS connections at once got
`ConnectionResetError: [Errno 104] Connection reset by peer` in the
handshake. **The cause is the test's server on the Mac, not the console**:
the fake API counted 9 requests served (2 from `py-ssl`, so 7 of the 8
downloads went through), and on the Mac alone, over loopback, the same
server reset 2 of 8, 10 of 16 and 26 of 32 connections made at once.
`socketserver`'s listen backlog is 5; Linux drops connections past it and the
client tries again (the bench never saw it), macOS resets them. Fixed in
`tools/fake_ttr_api/server.py` (backlog 128), with a macOS-tier test first
(`tests/unit/test_fake_api_concurrency.py`: 32 at once; failed before, passes
now). Nothing on the console changes; **a re-run is needed** for the
criterion "all guest tests PASS on the console" (only the fake API's config
and CA need uploading again, 2 KB).

Everything else G4 asks ran on the console: CPython 3.12.16 with
`cryptography` 50 and `requests` 2.34, the launcher's 23 imports and its own
four modules, TLS with the certificate checked (and refused when it should
be), Fernet and Argon2id with the launcher's parameters, HTTPS downloads
through the NAT (7 of 8 at once), and the patcher's SHA-1, bz2 and bsdiff
work on the SD card.

| Test | Console | Bench, nx2-like (same image) |
|---|---|---|
| py-imports | PASS: 23 modules + the launcher's 4; **1.90 s from `TEST py-imports begin` to "imports done"** (1.42 s inside the interpreter); code mappings 18, at most 19 of 512; kernel blocks 327 | PASS: 0.28 s in the list |
| py-noproc | PASS: 7 calls raise `ProcessesUnsupported` at once; `webbrowser.open` False; stock `subprocess` ENOSYS, stock `os.system` 127 | PASS |
| py-files | PASS: TMPDIR, HOME, XDG on the card; 16 MiB temp file; JSON replaced atomically; **folders listed: `/mnt/data/nx2-test: 4 entries`, `/mnt/cache: 5 entries`, files told from folders** (issue #16 fixed by patch 0012; a folder made is usable at once: the hostfs patch) | PASS |
| py-crypto | PASS: Argon2id known answer in 0.113 s (warm 0.110 s), +75 MB guest memory, kernel free 229 → 229 MB | PASS: 0.107 s, +67 MB |
| py-keyring | PASS: set three 0.139 s, open 0.119 s; no password or user name in the file | PASS |
| py-ssl | PASS: TLSv1.3 handshake + GET 47 ms, requests 45 ms; refused: system store, certifi's store, not-yet-valid certificate, wrong name; console clock 45 s behind the Mac (limit 120 s) | PASS |
| py-downloads | **FAIL**: one connection reset by the Mac's server (above) | PASS |
| py-patch | PASS: SHA-1 of the 50 MB file read from the card 151 MiB/s; bz2 of 100 MiB **7.1 MiB/s (14.0 s)**, streamed 7.1 MiB/s; SHA-1 567 MiB/s; bsdiff diff 1.94 s, patch in place 0.07 s | PASS: bz2 40 MiB/s |
| py-live | PASS with `SKIP` (live request not allowed for this run) | same |

## Numbers

- **Start-up:** the first interpreter, cold: 1.90 s to "imports done"
  (criterion: under 8 s). Mapping and patching the 9 MB interpreter: 15 +
  6 ms; each later program in the list starts in about 0.5 s.
- **Memory:** guest data 6,959 MB at start, at most 334 MB committed (the
  patch test); image pool 474 MB free of 512 at worst; process memory
  6,914–6,942 MB free between programs.
- **Kernel blocks:** 145 before the first program, at most 403 (the
  downloads), against 8,000.
- **Counter reads rewritten** (`cntvct_el0` → `cntpct_el0`, C4): 12, in the
  wheels' or the interpreter's code; nothing faulted.
- **Shared memory:** `no shared memory for a file of 4 KB: its mappings will
  all be at one address` (tqdm's semaphore, C3), and the next program's
  reset went through (`STAGE next reset end rc=0` after every program:
  patch 0011 on the console).

## Findings

1. **The fake API reset connections past a backlog of 5 on macOS** (above):
   fixed, test added, re-run needed.
2. **The log filter hid one check's result**: `check: Fernet refuses a
   changed token: [REDACTED]` (the word "token" followed by a value). The
   test passed (a failed check prints a `FAIL` line, which runlist would have
   counted); the check's wording should change so that the line shows (next
   image).
3. **The patch work is about 5× slower than on the bench** (bz2 7 MiB/s
   against 40): one core of the console against the Mac's. A full TTR update
   of a few hundred MB of compressed files would take minutes; Phase 5 should
   show progress, and the patcher's thread pool helps only with downloads.
4. Known from Phase 3: `fresh memory is not cleared: cleared here` once
   (upstream's check), the kernel's start messages.

## Second attempt: no guest address space

After the fake API's fix the owner started the same build again (only the
fake API's config and CA uploaded, 1,757 bytes). It stopped before the first
program (`runs/20261129-phase04-handheld/runtime-attempt2.log`, 13 lines):

```
gx: the stack and alias regions are 392 GB apart, more than the arena's 256 GB
gx: no guest address space: the tests cannot run
```

The stack region (programs and libraries) and the alias region (data) move
with every launch; the three earlier runs got layouts that fit gx's 256 GB
arena (the first Phase 4 run: data at about 99 GB, programs at about
268 GB). With about 127 GB of alias region, the gap alone was about 265 GB,
so no choice inside 256 GB could have fitted. Fixed in `da00f68`: a 512 GB
arena on both hosts (the whole 39-bit address space; gmem's page table is
128 MB of the NRO's bss instead of 64), the console logs every launch's
layout, and nx2-like now takes the widest layout the console can give
(programs at 0 GB, data at 384–512 GB, a hole between): `make
test-nx2like` 20 + 10 passed with it. Resets cost about 60 ms on the bench
now (14 before: the page table of the whole window is walked). New NRO
`298393c6…dce3`; the root is unchanged.

## Third attempt: 9 of 9

Build `da00f68669b5` (`Toontown-Rewritten-NX.nro` `298393c6…dce3`, 512 GB arena; only the
NRO uploaded, 8,691,768 bytes), the same `rootfs.ext4` (`6ec4f24f…`), the
fake API with the backlog fix (`858ec84`), live TTR request off. Log
`runs/20261129-phase04-handheld/runtime-run3.log` (380 lines, SHA-256
`ea6dedee…`), read in full: **`tests done: 9 passed, 0 failed, of 9`** in 41.2 s.
The fake API served 26 requests (16 from a check from the Mac before the
run, 2 from `py-ssl`, the 8 downloads).

| | Third attempt | First attempt |
|---|---|---|
| layout | `programs and libraries at 173 GB, data at 265-393 GB, window 220 GB (arena 512 GB)` | window ~170 GB (not logged then) |
| guest data at start | 6,895 MB (64 MB less: the bigger page table) | 6,959 MB |
| start to "imports done" | **1.905 s** (1.427 s in the interpreter) | 1.90 s |
| code mappings | 18, at most 19 of 512 | same |
| py-downloads | **8 of 8**, 0.25 s, each SHA-1 matched | 7 of 8 (server reset one) |
| Argon2id | 0.117 s (warm 0.113), +75 MB, kernel 229 → 229 MB | 0.113 s |
| bz2 of 100 MiB | 7.7 MiB/s (13.0 s) | 7.1 MiB/s |
| TLS handshake + GET / requests GET | 100 ms / 153 ms | 47 / 45 ms |
| kernel blocks, at most | 404 of 8,000 | 403 |
| each reset before the next program | 57–58 ms | about 31 ms |
| clock, console vs Mac | −46 s | −45 s |
| counter reads rewritten (C4) | 12 | 12 |

This launch's window (220 GB) would have fitted the old 256 GB arena too:
the console has not yet run gx across a window wider than 256 GB. nx2-like
runs every test with the widest one (512 GB) since `da00f68`.
