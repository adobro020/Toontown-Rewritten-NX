# SPDX-License-Identifier: GPL-2.0-only
"""The adapter's free-space bound before a download (guest/adapter/nx2_shims.py,
Phase 9, ADR 0020): a first install asks for FRESH_INSTALL_NEED; an update
twice the present size of the files it replaces, at least UPDATE_MIN and
never more than a first install; a new file counts UPDATE_UNKNOWN_FILE."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "guest" / "adapter"))

import nx2_shims as s  # noqa: E402


class SpaceNeeded(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.game = Path(self._tmp.name)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_fresh_install(self) -> None:
        self.assertEqual(s.space_needed(str(self.game), {"TTREngine": {}, "phase_3.mf": {}}),
                         s.FRESH_INSTALL_NEED)
        self.assertGreater(s.FRESH_INSTALL_NEED, 2 * 680 * s.MIB)   # the install, measured, twice

    def test_small_update(self) -> None:
        (self.game / "TTREngine").write_bytes(b"x" * 1000)
        self.assertEqual(s.space_needed(str(self.game), {"TTREngine": {}}), s.UPDATE_MIN)

    def test_large_update(self) -> None:
        (self.game / "TTREngine").write_bytes(b"x")
        big = self.game / "phase_4.mf"
        with big.open("wb") as f:
            f.truncate(200 * s.MIB)   # sparse: no 200 MB written
        self.assertEqual(s.space_needed(str(self.game), {"phase_4.mf": {}}), 400 * s.MIB + s.UPDATE_MARGIN)

    def test_new_files_and_the_cap(self) -> None:
        (self.game / "TTREngine").write_bytes(b"x")
        many = {f"new_{i}.mf": {} for i in range(20)}
        self.assertEqual(s.space_needed(str(self.game), many), s.FRESH_INSTALL_NEED)
        self.assertEqual(s.space_needed(str(self.game), {"new.mf": {}}),
                         s.UPDATE_MIN if 2 * s.UPDATE_UNKNOWN_FILE + s.UPDATE_MARGIN < s.UPDATE_MIN
                         else 2 * s.UPDATE_UNKNOWN_FILE + s.UPDATE_MARGIN)

    def test_free_space_and_words(self) -> None:
        free = s.free_space(str(self.game))
        self.assertIsNotNone(free)
        self.assertIsNone(s.free_space(str(self.game / "missing")))
        self.assertEqual(s.format_size(s.FRESH_INSTALL_NEED), "1.5 GB")
        self.assertEqual(s.format_size(64 * 1024), "1 MB")
        self.assertEqual(s.format_size(300 * s.MIB), "300 MB")


if __name__ == "__main__":
    unittest.main()
