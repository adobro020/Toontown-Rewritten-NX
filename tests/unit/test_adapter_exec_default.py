# SPDX-License-Identifier: GPL-2.0-only
"""The adapter's default exec target is the image's Box64 (Phase 9): it was
/opt/box64/bin/box64, which the image does not have, and only the tests'
explicit NX2_ENGINE_EXEC hid it. The image installs Box64 as /usr/bin/box64
(rootfs/build.sh)."""
from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "guest" / "adapter"))

import nx2_shims as s  # noqa: E402


class ExecDefault(unittest.TestCase):
    def test_default_is_the_images_box64(self) -> None:
        env = {k: v for k, v in os.environ.items() if not k.startswith("NX2_")}
        with mock.patch.dict(os.environ, env, clear=True):
            self.assertEqual(s.Config.from_environment().exec_target, "/usr/bin/box64")

    def test_the_image_installs_it_there(self) -> None:
        self.assertIn('-o "$STAGE/usr/bin/box64"', (ROOT / "rootfs" / "build.sh").read_text())
        self.assertIn("/usr/bin/box64", (ROOT / "rootfs" / "lists" / "console.txt").read_text())


if __name__ == "__main__":
    unittest.main()
