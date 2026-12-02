# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs the C unit tests of the host's input and audio services
(host/bridge/input.c and audio.c, Phase 8: the controller profile, sticks,
pointer, text, the queue; the mixer and its underrun count) with the host
compiler, warnings as errors, AddressSanitizer + UndefinedBehaviorSanitizer
where the compiler has them."""
from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [ROOT / "tests/unit/c/test_av.c", ROOT / "host/bridge/input.c", ROOT / "host/bridge/audio.c",
           ROOT / "host/gui/json.c", ROOT / "host/gui/gq.c"]
INCLUDES = [f"-I{ROOT / d}" for d in ("host/bridge", "host/gui", "host/platform", "third_party/chromium-nx/gx")]
WARNINGS = ["-std=gnu11", "-D_DEFAULT_SOURCE", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
SANITIZERS = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]


def compiler() -> str | None:
    return os.environ.get("CC") or shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")


class AvC(unittest.TestCase):
    def build_and_run(self, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test_av"
            build = subprocess.run([cc, *WARNINGS, *INCLUDES, *flags, "-g", "-O1", "-o", str(exe),
                                    *map(str, SOURCES), "-lpthread"], capture_output=True, text=True)
            if build.returncode != 0:
                return build
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1")
            return subprocess.run([str(exe)], capture_output=True, text=True, env=env, timeout=120)

    def test_input_and_audio(self) -> None:
        run = self.build_and_run(SANITIZERS)
        if run.returncode != 0 and "sanitize" in (run.stderr or ""):
            run = self.build_and_run([])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn(" 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
