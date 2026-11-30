# tests/

- `unit/` — macOS tier, `make test` (unittest cases, run by pytest).
- `launcher/` — launcher contract suite, `make test`: the unmodified Simple
  TTR Launcher against `tools/fake_ttr_api/` (ADR 0004,
  `docs/recon/launcher-contract.md`).
- `adapter/` — the launcher adapter's scenarios (Phase 5) through
  `tools/drive.py`: the Phase 2 contract scenarios, account management, a
  cancel at every prompt, a leak scan after each test. `NX2_DRIVE_TRANSPORT`
  picks where the adapter runs: `local` (`make test`, macOS and CI), or
  `gx-plain`/`gx-nx2like` (`bench/adapter.sh`). `lists/` is the console's
  Phase 5 list and the bench's rehearsal of it (the C driver).
- `stub-engine/` — what the adapter's handoff starts in tests instead of
  Box64 + TTREngine; reports the variables (present or not), the working
  directory, the arguments and the runtime's counters.
- `bench/` — PC bench tier (Phase 3+): `run.sh` (the runtime's C tests on
  the test root), `python.sh` (the guest's Python tests on the real root,
  Phase 4), `adapter.sh` (the adapter's scenarios and the console's list,
  Phase 5). `make bench`, `make test-nx2like` run all three.
- `guest/python/` — the guest's Python tests (Phase 4), one program each,
  each ending in one `PASS` or `FAIL` line; `lists/` is the console's list
  and the bench's. The fake TTR API for them: `tools/fake_ttr_api/guest.py`.
- `nx2like/` — bench in nx2-like mode enforcing C1–C8 (Phase 3+).
- `toolchain/hello/` — Phase 0 toolchain proof, `make hello`.
