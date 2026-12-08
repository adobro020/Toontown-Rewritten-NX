# Phase 5 hardware run — 2026-11-30, handheld

**Result: `tests done: 1 passed, 0 failed, of 1`**: the scripted fake-server
flow, login to stub-engine handoff, passed on the console over Wi-Fi,
including the 200 MB fixture downloaded to the SD card with its hashes
checked. The Phase 5 hardware criterion is met.

The owner's console, handheld, firmware 23.0.1, kaiHEN 20261117.1, started
fresh from hbmenu. Build `b37e3cbf2ffd` (`Toontown-Rewritten-NX.nro` SHA-256 `bc5e1dfd…76c2`,
`rootfs.ext4` `89b84e10…fdb80`, the image `make bench` and `make
test-nx2like` passed with), uploaded with `make deploy-adapter` (165,991,968
bytes in 14 s). Fake API on the Mac's Wi-Fi address (`make adapter-console`,
port 28790, 200 MiB fixture). No request to TTR. Its last line:

```
fake TTR API: 7 requests served; big file asked 1 time(s); login done: True; unexpected: none
```

Log: `docs/hardware/runs/20261130-phase05-handheld/runtime.log` (this run's
361 lines of the pulled file, which also held earlier phases' runs; the
Mac's address replaced by `<mac-address>`; SHA-256 of the unmasked extract
`7609054c…`), read in full and compared with the bench's nx2-like run of the
same list (`build/bench/logs/adapter-nx2like/drive-list.log`, 8 MiB file).

## Verdict, step by step

| Step | Console | Bench, nx2-like (8 MiB) |
|---|---|---|
| start | `gx: /mnt/cache/tmp emptied: 0 file(s), 0 bytes` (STAGE `cache-tmp` rc 0: the listing and the walk work on hostfs_nx; nothing was left to remove) | 2 files removed (one in a folder) |
| first line | `adapter 0.5.0, protocol 1, debug build, TEST REDIRECT ON: …` at 0.95 s | same |
| imports | `hello` at 0.954 s, `ready` at 2.047 s (the launcher's modules and the redirect) | 0.3 s |
| login | username and password prompts answered by the script; `Requesting login...` at 2.08 s, `Login successful!` at 68.51 s (upstream prints it after the patcher) | same order |
| download | `nx2-big.bin` 210,644,610 bytes in 19.2 s, **10.5 MiB/s** over Wi-Fi, 77 progress events, last `done` = `total` (the script's exact line, step 10 at 21.6 s) | 8,425,313 bytes |
| decompress | 209,715,200 bytes in 44.8 s, **4.5 MiB/s** (incompressible data, bz2's slowest case; Phase 4's compressible 100 MiB went at 7.1) | — |
| hashes | the handoff at 68.52 s: upstream's patcher lets the game start only after every compressed and decompressed SHA-1 matched; SHA-1 and the move took about 2 s | same |
| handoff | `"interpreter":{"threads":2,"committed":102637568,…}`; `execve: 96400 KB of guest memory given back, 3832 KB still committed` | threads 2, 86.7 MB |
| engine | `TTR_GAMESERVER present, TTR_PLAYCOOKIE present`, working directory the install directory, `1 guest thread(s), 14276 KB committed`, `PASS` | 1 thread, 14 MB |
| verdict | `drive adapter-flow: script done (12 of 12 steps)`, `TEST adapter-flow PASS (exit 0, 68591 ms)` | PASS, 1.2 s |
| rule 4 | no `[REDACTED]`, no fixture password, no cookie in the log | same |

## Numbers

- **The whole flow: 68.6 s** from the program's start to the stub engine's
  `PASS`, of which 19 s downloading and 45 s decompressing 200 MB.
- **Kernel blocks** at most 395 of 8,000 (146 before the program); **code
  mappings** at most 19 of 512 (7 for the stub engine).
- **Memory:** guest memory 97 MB committed at most; 6,854–6,895 MB of the
  process free throughout; image pool 459 MB free of 512 at worst.
- Counter reads rewritten (C4): 2. Nothing faulted.

## Findings

1. **bz2 of incompressible data runs at 4.5 MiB/s on the console.** The
   real game's files compress (Phase 4's measurement, 7.1 MiB/s, stands for
   them); a first install of the game (about 1 GB of files) will spend
   minutes decompressing. The progress events show it; nothing to change in
   the adapter (upstream's verification steps stay as they are).
2. **Four download workers were not tested with many files here** (one big
   file, three small): the Wi-Fi rate of one connection was 10.5 MiB/s.
   Whether 4 suits a full install's thousands of small files (4.7 ms to create
   a file on the card, Phase 1) is for the first real install (Phase 9).
3. The `cache/tmp` cleanup found nothing to remove: its removing path on
   hostfs_nx has not run yet (the bench's has). It will on the first run
   after a silent end (#20 would let the bench cover it).

Docked: not needed (as in Phases 1, 3 and 4, the mode changes nothing here).
