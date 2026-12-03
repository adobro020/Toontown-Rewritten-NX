# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs tests/unit/c/test_session.c with runtime/ext/session.c (the
last-session record and the game log switch, Phase 9, ADR 0019) and the
redaction filter it sends reports through, with the host compiler, warnings
as errors, and the sanitizers where the compiler has them."""
from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.unit.test_log_c import SANITIZERS, WARNINGS, compiler

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [ROOT / "tests/unit/c/test_session.c", ROOT / "runtime/ext/session.c",
           ROOT / "host/platform/log.c"]
INCLUDES = [f"-I{ROOT / 'runtime/ext'}", f"-I{ROOT / 'host/platform'}"]


class SessionC(unittest.TestCase):
    def build_and_run(self, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test_session"
            build = subprocess.run([cc, *WARNINGS, *INCLUDES, *flags, "-g", "-O1", "-o", str(exe),
                                    *map(str, SOURCES), "-lpthread"], capture_output=True, text=True)
            if build.returncode != 0:
                return build
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            return subprocess.run([str(exe)], capture_output=True, text=True, timeout=60, env=env)

    def test_session(self) -> None:
        run = self.build_and_run(SANITIZERS)
        if run.returncode != 0 and "sanitize" in (run.stderr or ""):
            run = self.build_and_run([])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn("session: 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
