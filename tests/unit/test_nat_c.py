# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs tests/unit/c/test_nat.c with gx/nat.c as the project builds
it (Chromium NX's file with runtime/patches applied, runtime/series.sh) and
the part of lkl_host.h it uses (tests/unit/c/stub/), with the host compiler,
warnings as errors, and the sanitizers where the compiler has them: the
network device must wait, not spin, when the kernel takes no frames (gx
patch 0019; the Phase 9 console's stopped downloads)."""
from __future__ import annotations

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.unit.test_log_c import SANITIZERS, WARNINGS, compiler

ROOT = Path(__file__).resolve().parents[2]


class NatC(unittest.TestCase):
    def build_and_run(self, gx: Path, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        exe = gx.parent / "test_nat"
        build = subprocess.run(
            # _DARWIN_C_SOURCE: macOS hides INADDR_LOOPBACK under strict POSIX.
            [cc, *WARNINGS, "-D_DARWIN_C_SOURCE", f"-I{ROOT / 'tests/unit/c/stub'}", f"-I{gx}", *flags, "-g", "-O1",
             "-o", str(exe), str(ROOT / "tests/unit/c/test_nat.c"), str(gx / "nat.c"), "-lpthread"],
            capture_output=True, text=True)
        if build.returncode != 0:
            return build
        env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1")
        return subprocess.run([str(exe)], capture_output=True, text=True, env=env, timeout=120)

    def test_waits_when_the_kernel_takes_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "gx-src"
            subprocess.run([str(ROOT / "runtime/series.sh"), "apply", str(src)], check=True,
                           capture_output=True, text=True)
            run = self.build_and_run(src / "gx", SANITIZERS)
            if run.returncode != 0 and "sanitize" in (run.stderr or ""):
                run = self.build_and_run(src / "gx", [])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn(" 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
