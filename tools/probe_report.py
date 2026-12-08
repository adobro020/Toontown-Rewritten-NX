#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Reads the probe's results (logs/probe-results.jsonl, pulled with
`make logs`) and turns them into the committed reports.

    probe_report.py summary RESULTS.jsonl
        latest verdict of every probe, per mode, and what is missing
    probe_report.py merge RESULTS.jsonl --mode handheld --out docs/hardware/probe-YYYYMMDD-handheld.json
        the latest result of every probe in that mode, in one JSON file
    probe_report.py check RESULTS.jsonl [--modes handheld]
        exit 1 unless every probe has a verdict in both modes (or the
        modes given; destructive probes: in either) and every "not_run"
        states a reason

The list of probes comes from the probe's own sources: every id appears
there once as PROBE_ID("...") (host/probe/source/*.c).
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "host/probe/source"
MODES = ("handheld", "docked")
# Needed once, in whichever mode: they end the process by design.
ONCE_PREFIXES = ("destructive.",)


def expected_ids(sources: Path = SOURCES) -> list[str]:
    ids: set[str] = set()
    for c in sorted(sources.glob("*.c")):
        ids.update(re.findall(r'PROBE_ID\("([a-z0-9_.]+)"\)', c.read_text()))
    return sorted(ids)


def read_results(paths: list[Path]) -> list[dict[str, Any]]:
    out: list[dict[str, Any]] = []
    for p in paths:
        for n, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            line = line.strip()
            if not line:
                continue
            try:
                out.append(json.loads(line))
            except json.JSONDecodeError as e:
                # A line cut by a crash (C1): note it, keep going.
                print(f"{p}:{n}: unreadable line ({e.msg})", file=sys.stderr)
    return out


def latest(results: list[dict[str, Any]], mode: str | None) -> dict[str, dict[str, Any]]:
    """The last result of each probe (in file order), optionally in one mode."""
    by: dict[str, dict[str, Any]] = {}
    for r in results:
        if mode is None or r.get("mode") == mode:
            by[str(r.get("probe"))] = r
    return by


def problems(results: list[dict[str, Any]], ids: list[str],
             wanted: tuple[str, ...] = MODES) -> list[str]:
    out: list[str] = []
    for pid in ids:
        once = pid.startswith(ONCE_PREFIXES)
        modes: tuple[str | None, ...] = (None,) if once else wanted
        for mode in modes:
            r = latest(results, mode).get(pid)
            where = mode or "any mode"
            if r is None:
                out.append(f"{pid}: no result ({where})")
            elif r.get("verdict") == "not_run" and not r.get("reason"):
                out.append(f"{pid}: not run without a reason ({where})")
    return out


def cmd_summary(args: argparse.Namespace) -> int:
    results = read_results(args.results)
    ids = expected_ids()
    for mode in MODES:
        by = latest(results, mode)
        print(f"== {mode}")
        for pid in ids:
            r = by.get(pid)
            if r is None:
                continue
            reason = f" - {r['reason']}" if r.get("reason") else ""
            print(f"  {r.get('verdict', '?'):9} {pid}{reason}")
    missing = problems(results, ids, args.modes)
    print(f"== {len(missing)} missing" + (":" if missing else ""))
    for m in missing:
        print(f"  {m}")
    return 0


def cmd_merge(args: argparse.Namespace) -> int:
    results = read_results(args.results)
    ids = expected_ids()
    by = latest(results, args.mode)
    # Destructive probes may have run in the other mode; include them.
    for pid, r in latest(results, None).items():
        if pid.startswith(ONCE_PREFIXES) and pid not in by:
            by[pid] = r
    report = {
        "format": 1,
        "program": "Toontown-Rewritten-NX probe (unofficial)",
        "mode": args.mode,
        "sessions": sorted({r.get("session") for r in by.values() if r.get("session") is not None}),
        "results": {pid: by[pid] for pid in ids if pid in by},
        "missing": [pid for pid in ids if pid not in by],
    }
    text = json.dumps(report, indent=1, sort_keys=False) + "\n"
    if args.out:
        args.out.write_text(text)
        print(f"probe_report: {len(report['results'])} results, "
              f"{len(report['missing'])} missing -> {args.out}")
    else:
        sys.stdout.write(text)
    return 0


def cmd_check(args: argparse.Namespace) -> int:
    found = problems(read_results(args.results), expected_ids(), args.modes)
    for p in found:
        print(p)
    print(f"probe_report: {'ok' if not found else f'{len(found)} problem(s)'}")
    return 1 if found else 0


def modes_arg(text: str) -> tuple[str, ...]:
    modes = tuple(m.strip() for m in text.split(",") if m.strip())
    bad = [m for m in modes if m not in MODES]
    if not modes or bad:
        raise argparse.ArgumentTypeError(f"modes are {', '.join(MODES)}; got {text!r}")
    return modes


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("summary", "merge", "check"):
        p = sub.add_parser(name)
        p.add_argument("results", type=Path, nargs="+")
        if name in ("summary", "check"):
            # A mode the owner decided not to run (docs/STATUS.md) is left
            # out here, never silently: the summary still lists both.
            p.add_argument("--modes", type=modes_arg, default=MODES,
                           help="comma-separated modes that must be complete "
                                "(default: handheld,docked)")
        if name == "merge":
            p.add_argument("--mode", choices=MODES, required=True)
            p.add_argument("--out", type=Path)
    args = ap.parse_args(argv)
    return {"summary": cmd_summary, "merge": cmd_merge, "check": cmd_check}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
