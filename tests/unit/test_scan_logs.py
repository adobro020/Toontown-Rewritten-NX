# SPDX-License-Identifier: GPL-2.0-only
"""tools/scan_logs.py (Phase 9): what the person runs on logs before sharing
them. Its key list must be the host filter's (host/platform/log.c); a value
that is not redacted is reported by place and kind, never by value."""
from __future__ import annotations

import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools import scan_logs as s  # noqa: E402


class Keys(unittest.TestCase):
    def test_same_as_the_host_filter(self) -> None:
        src = (ROOT / "host" / "platform" / "log.c").read_text()
        table = src[src.index("} keys[] = {"):]
        table = table[:table.index("};")]
        c_keys = [(name, eol == "true") for name, eol in re.findall(r'\{\s*"([^"]+)",\s*(true|false)\s*\}', table)]
        self.assertEqual(c_keys, s.KEYS)


class Lines(unittest.TestCase):
    def test_redacted_lines_are_clean(self) -> None:
        for line in ("[12.0] [1] :vlt0da460e1: Successful login: [REDACTED]",
                     "password=[REDACTED] user=someone",
                     '{"cookie": "[REDACTED]", "x": 1}',
                     "TTR_PLAYCOOKIE=[REDACTED]",
                     "Authorization: [REDACTED]",
                     ":vlt57aa0548: Successful login: [REDACTED-LOGIN-TOKEN]",
                     "TTR_PLAYCOOKIE=[REDACTED-COOKIE]",
                     '{"type":"prompt","kind":"secret","purpose":"password","label":"Enter password"}',
                     "token prompt shown; stored_accounts: false",
                     "cookie: none"):
            self.assertEqual(s.scan_line(line), [], line)

    def test_values_found(self) -> None:
        self.assertEqual(s.scan_line("[1] Successful login: 6f9c2a.b81e-77d0 x"), ["successful login"])
        self.assertEqual(s.scan_line("password=hunter2hunter2"), ["password"])
        self.assertEqual(s.scan_line('{"playcookie": "abcdef0123456789"}'), ["playcookie"])
        self.assertEqual(s.scan_line("TTR_" + "PLAYCOOKIE=abcdef0123456789"), ["playcookie"])
        self.assertEqual(s.scan_line("Authorization: Bearer abcdef0123"), ["authorization"])
        # Only a whole marker counts as redacted.
        self.assertEqual(s.scan_line("Successful login: [REDACTEDabcdef0123]"), ["successful login"])


class Files(unittest.TestCase):
    def test_report_has_no_value(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            (d / "sub").mkdir()
            (d / "clean.log").write_text("Successful login: [REDACTED]\n")
            (d / "sub" / "leak.log").write_text("ok\nqueuetoken=fake-queue-value\n")
            (d / "typed.log").write_text("user is someone-unique-name here\n")
            import base64
            (d / "b64.log").write_text(base64.b64encode(b"my-pass-phrase-1").decode() + "\n")
            report = s.scan([d], ["someone-unique-name", "my-pass-phrase-1"])
            text = "\n".join(report)
            self.assertIn(f"{d / 'sub' / 'leak.log'}:2: a value after \"queuetoken\"", text)
            self.assertIn(f"{d / 'typed.log'}:1: typed string 1", text)
            self.assertIn(f"{d / 'b64.log'}:1: typed string 2", text)
            self.assertNotIn("clean.log", text)
            for value in ("fake-queue-value", "someone-unique-name", "my-pass-phrase-1"):
                self.assertNotIn(value, text)
            self.assertEqual(s.main([str(d / "clean.log")]), 0)
            self.assertEqual(s.main([str(d)]), 1)
            self.assertEqual(s.main([str(d / "missing")]), 2)


if __name__ == "__main__":
    unittest.main()
