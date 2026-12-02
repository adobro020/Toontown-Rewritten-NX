# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs tests/unit/c/test_runlist_choose.c with runtime/ext/runlist.c
(the console's choice of test list from a file on the SD card, Phase 7) with
the host compiler, warnings as errors, and the sanitizers where the compiler
has them."""
from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.unit.test_log_c import SANITIZERS, WARNINGS, compiler

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [ROOT / "tests/unit/c/test_runlist_choose.c", ROOT / "runtime/ext/runlist.c"]
INCLUDES = [f"-I{ROOT / 'third_party/chromium-nx/gx'}", f"-I{ROOT / 'runtime/ext'}"]


class RunlistChoose(unittest.TestCase):
    def build_and_run(self, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test_runlist_choose"
            build = subprocess.run([cc, *WARNINGS, *INCLUDES, *flags, "-g", "-O1", "-o", str(exe),
                                    *map(str, SOURCES)], capture_output=True, text=True)
            if build.returncode != 0:
                return build
            return subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)

    def test_choose(self) -> None:
        run = self.build_and_run(SANITIZERS)
        if run.returncode != 0 and "sanitize" in (run.stderr or ""):
            run = self.build_and_run([])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn("runlist_choose: 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
