# docs/hardware/

Probe reports, hardware checklists (`phase-NN-checklist.md`) and test logs
from the console, by date, each with the build's commit hash. Hardware results
exist only here.

## The deploy loop (Phase 1)

- `make deploy [IP=… PORT=…]` uploads the NROs in `build/` to
  `sdmc:/switch/ttr-nx2/` over the console's FTP server (Sphaira) (`tools/deploy.sh`).
- `make logs [IP=… PORT=…]` copies `sdmc:/switch/ttr-nx2/logs/` into
  `build/console-logs/<date-time>/` (git-ignored) and prints a summary of
  the probe results (`tools/pull-logs.sh`, `tools/probe_report.py`).
- `make logserver` prints the log the console streams while it runs, when
  `LOGSERVER_HOST` is set in `tools/console.local` (`tools/logserver.py`).
- The console's address lives in the git-ignored `tools/console.local`
  (copy `tools/console.local.example`); `IP=`/`PORT=` on the command line
  win; the port defaults to 21. The repository is public: the address is
  never committed (the guard rails reject the file).
- Every remote path is checked to stay under `/switch/ttr-nx2/`; nothing on
  the console is deleted.
- A failed connection means, nearly always, that the console is off or
  asleep or Sphaira's FTP server is off. The tools say so and do not retry.

**SD-card reader fallback.** Without FTP: turn the console off, copy the
NROs into `switch/ttr-nx2/` on the card, and copy the card's
`switch/ttr-nx2/logs/` into `build/console-logs/manual-<date>/` to read it.
It is the same files, a slower loop.

Before anything from `build/console-logs/` is committed here, it is read in
full: the logs are filtered on the console (`host/platform/log.c`), but a
person checks.
