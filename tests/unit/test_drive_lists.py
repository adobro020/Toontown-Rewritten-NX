# SPDX-License-Identifier: GPL-2.0-only
"""The two protocol drivers pass over the same messages while they wait: the
C one the console runs (runtime/ext/protodrive.c) and the Python one the
tests use (tools/drive.py). Phase 9's "stage" message was added to the
second and not the first, and the bench's console-list run failed on it."""
from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools.drive import PASSIVE  # noqa: E402


class PassiveLists(unittest.TestCase):
    def test_same_in_c_and_python(self) -> None:
        src = (ROOT / "runtime" / "ext" / "protodrive.c").read_text()
        m = re.search(r"passive\[\]\s*=\s*\{([^}]*)\}", src)
        assert m is not None
        self.assertEqual(set(re.findall(r'"([^"]+)"', m.group(1))), PASSIVE)


if __name__ == "__main__":
    unittest.main()
