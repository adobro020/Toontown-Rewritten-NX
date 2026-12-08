# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs tests/unit/c/test_netaddr.c with runtime/ext/netaddr.c (the
guest network card's address, one per install, ADR 0028) with the host
compiler, warnings as errors, and the sanitizers where the compiler has
them."""
from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.unit.test_log_c import SANITIZERS, WARNINGS, compiler

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [ROOT / "tests/unit/c/test_netaddr.c", ROOT / "runtime/ext/netaddr.c"]
INCLUDES = [f"-I{ROOT / 'runtime/ext'}"]


class NetaddrC(unittest.TestCase):
    def build_and_run(self, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test_netaddr"
            build = subprocess.run([cc, *WARNINGS, *INCLUDES, *flags, "-g", "-O1", "-o", str(exe),
                                    *map(str, SOURCES)], capture_output=True, text=True)
            if build.returncode != 0:
                return build
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0")
            return subprocess.run([str(exe)], capture_output=True, text=True, timeout=60, env=env)

    def test_netaddr(self) -> None:
        run = self.build_and_run(SANITIZERS)
        if run.returncode != 0 and "sanitize" in (run.stderr or ""):
            run = self.build_and_run([])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn("netaddr: 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
