# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): look through logs for a secret before sharing them
(Phase 9; tools/scan-logs.sh is the command the checklists name).

    tools/scan-logs.sh [--ask] <file or folder> ...

Two checks, over every file given or under every folder given:

1. A value after a secret's name that is not "[REDACTED]": the names the
   host's log filter redacts (host/platform/log.c's key table, mirrored in
   KEYS below; a unit test keeps the two the same), such as
   "password=...", "cookie: ...", "Successful login: <token>".
2. With --ask: strings you type at a hidden prompt (your username, your
   password, a ToonGuard code ...; an empty line ends), plain and base64.
   They stay in this process's memory and are never printed or written.

What is found is reported as file, line and the kind of finding, never the
value. Exit status: 0 nothing found, 1 something found, 2 usage.
"""

from __future__ import annotations

import argparse
import base64
import getpass
import re
import sys
from collections.abc import Iterable
from pathlib import Path

# host/platform/log.c's keys[] (name, the value is the rest of the line).
KEYS: list[tuple[str, bool]] = [
    ("password", False), ("passwd", False), ("passphrase", False), ("secret", False), ("token", False),
    ("apptoken", False), ("authtoken", False), ("queuetoken", False), ("cookie", False),
    ("playcookie", False), ("authorization", True), ("successful login", True),
]
REDACTED = "[REDACTED]"
# The markers of the reference run (tools/ref/human_run.py), which name what
# was taken out: "[REDACTED-COOKIE]", "[REDACTED-LOGIN-TOKEN]".
_MARKER_RE = re.compile(r"\[REDACTED(-[A-Z]+)*\]")
# A value shorter than this is a word such as "true" or "none", not a secret
# (the shortest the service issues is far longer).
MIN_SECRET = 8

_KEY_RE = re.compile(
    r"(?<![A-Za-z0-9])(?P<q>[\"']?)(?P<key>" + "|".join(re.escape(k) for k, _ in KEYS) + r")(?P=q)"
    r"[ \t]{0,4}[=:][ \t]{0,4}(?P<value>.*)", re.IGNORECASE)
_TO_EOL = {k for k, eol in KEYS if eol}
_ENDS = " \t\r,;&\"'})]<>"


def _value(raw: str, to_eol: bool) -> str:
    if to_eol:
        return raw.strip()
    if raw[:1] in ("\"", "'"):
        end = raw.find(raw[0], 1)
        return raw[1:end if end > 0 else len(raw)]
    for i, c in enumerate(raw):
        if c in _ENDS:
            return raw[:i]
    return raw


def scan_line(line: str) -> list[str]:
    """The secret names in one line whose value is not redacted."""
    found = []
    for m in _KEY_RE.finditer(line):
        key = m.group("key").lower()
        raw = m.group("value")
        if _MARKER_RE.match(raw.lstrip("\"'")):
            continue
        value = _value(raw, key in _TO_EOL)
        if len(value) < MIN_SECRET:
            continue
        found.append(key)
    return found


def needles(strings: Iterable[str]) -> list[tuple[int, bytes]]:
    out = []
    for i, s in enumerate(strings):
        raw = s.encode()
        forms = [raw]
        for enc in (base64.b64encode(raw), base64.urlsafe_b64encode(raw)):
            forms += [enc, enc.rstrip(b"=")]
        out += [(i + 1, f) for f in forms]
    return out


def files(paths: Iterable[Path]) -> Iterable[Path]:
    for p in paths:
        if p.is_dir():
            yield from (f for f in sorted(p.rglob("*")) if f.is_file() and not f.is_symlink())
        elif p.is_file():
            yield p


def scan(paths: list[Path], strings: list[str]) -> list[str]:
    """What was found, as "file:line: kind" (never the value)."""
    report = []
    typed = needles(strings)
    for f in files(paths):
        data = f.read_bytes()
        for n, needle in typed:
            if needle in data:
                line = data[:data.index(needle)].count(b"\n") + 1
                report.append(f"{f}:{line}: typed string {n}")
        for lineno, line in enumerate(data.decode("utf-8", "replace").splitlines(), 1):
            for key in scan_line(line):
                report.append(f"{f}:{lineno}: a value after \"{key}\" that is not {REDACTED}")
    return sorted(set(report))


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ask", action="store_true", help="also look for strings typed at a hidden prompt")
    ap.add_argument("paths", nargs="+", type=Path)
    args = ap.parse_args(argv)
    missing = [str(p) for p in args.paths if not p.exists()]
    if missing:
        print(f"scan-logs: no such file or folder: {', '.join(missing)}", file=sys.stderr)
        return 2
    strings: list[str] = []
    if args.ask:
        print("Type each string to look for (nothing is shown; an empty line ends).", file=sys.stderr)
        while True:
            s = getpass.getpass(f"string {len(strings) + 1}: ")
            if not s:
                break
            strings.append(s)
    n = sum(1 for _ in files(args.paths))
    report = scan(args.paths, strings)
    strings.clear()
    for r in report:
        print(r)
    if report:
        print(f"scan-logs: {len(report)} finding(s) in {n} file(s): do not share these logs; "
              "send the lines above (they hold no value) instead.", file=sys.stderr)
        return 1
    print(f"scan-logs: nothing found in {n} file(s)"
          f"{' (and none of the typed strings)' if args.ask else ''}.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
