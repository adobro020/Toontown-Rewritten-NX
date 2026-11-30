# tests/

- `unit/` — macOS tier, `make test` (unittest cases, run by pytest).
- `launcher/` — launcher contract suite, `make test`: the unmodified Simple
  TTR Launcher against `tools/fake_ttr_api/` (ADR 0004,
  `docs/recon/launcher-contract.md`).
- `bench/` — PC bench tier (Phase 3+): `run.sh` (the runtime's C tests on
  the test root), `python.sh` (the guest's Python tests on the real root,
  Phase 4). `make bench`, `make test-nx2like` run both.
- `guest/python/` — the guest's Python tests (Phase 4), one program each,
  each ending in one `PASS` or `FAIL` line; `lists/` is the console's list
  and the bench's. The fake TTR API for them: `tools/fake_ttr_api/guest.py`.
- `nx2like/` — bench in nx2-like mode enforcing C1–C8 (Phase 3+).
- `toolchain/hello/` — Phase 0 toolchain proof, `make hello`.
