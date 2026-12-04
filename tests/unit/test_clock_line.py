# SPDX-License-Identifier: GPL-2.0-only
"""The adapter's clock line (guest/adapter/nx2_shims.py, clock_line): this
clock against the login server's Date header, the first console runs of the
game having ended in a refused play cookie."""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "guest" / "adapter"))

import nx2_shims as s  # noqa: E402

# Fri, 04 Dec 2026 05:12:33 GMT
DATE = "Fri, 04 Dec 2026 05:12:33 GMT"
T = 1796361153.0


class ClockLine(unittest.TestCase):
    def test_ahead(self) -> None:
        line = s.clock_line(DATE, T + 53.3, T + 53.7)
        self.assertEqual(line, "clock: the login server says 2026-12-04 05:12:33 UTC, this console "
                               "2026-12-04 05:13:26.5 UTC: the console is 53.0 s ahead of the server "
                               "(within 0.7 s; the answer took 0.40 s)")

    def test_behind(self) -> None:
        self.assertIn("the console is 9.5 s behind the server", s.clock_line(DATE, T - 9, T - 9))

    def test_missing_or_bad(self) -> None:
        self.assertEqual(s.clock_line(None, T, T), "clock: the login answer has no Date header")
        self.assertEqual(s.clock_line("yesterday", T, T),
                         "clock: the login answer's Date header cannot be read")


if __name__ == "__main__":
    unittest.main()
