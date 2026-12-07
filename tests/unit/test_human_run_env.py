# SPDX-License-Identifier: GPL-2.0-only
"""The reference run's gx-like options (tools/ref/human_run.py): the
environment it gives the engine must stay the one gx gives it, and our
Box64's rc file must be the image's with only the library folder moved."""

from __future__ import annotations

import os
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "ref"))
import human_run  # noqa: E402


class NX2Environment(unittest.TestCase):
    def test_matches_the_runtime_defaults(self) -> None:
        src = (ROOT / "runtime" / "ext" / "guestenv.c").read_text()
        body = src.split("guestenv_default[", 1)[1].split("NULL", 1)[0]
        runtime = dict(e.split("=", 1) for e in re.findall(r'"([A-Z0-9_]+=[^"]*)"', body))
        ours = {k: v for k, v in human_run.NX2_ENV.items()
                if k not in ("NX2_HOST_IN", "NX2_HOST_OUT", "NX2_ENGINE_EXEC")}
        self.assertEqual(ours, runtime)

    def test_bench_play_adds_the_rest(self) -> None:
        bench = (ROOT / "tools" / "bench_play.py").read_text()
        self.assertIn('"NX2_ENGINE_EXEC=/usr/bin/box64"', bench)

    def test_mounts_mapped_and_display_kept(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            game, scratch = Path(d) / "game", Path(d) / "s"
            old = os.environ.get("DISPLAY")
            os.environ["DISPLAY"] = ":99"
            try:
                env = human_run.nx2_environment(game, scratch)
            finally:
                if old is None:
                    del os.environ["DISPLAY"]
                else:
                    os.environ["DISPLAY"] = old
            self.assertEqual(env["NX2_GAME"], str(game))
            self.assertEqual(env["HOME"], str(scratch / "data" / "home"))
            self.assertTrue((scratch / "cache" / "tmp").is_dir())
            self.assertEqual(env["PATH"], "/opt/python/bin:/usr/bin:/bin")
            self.assertEqual(env["DISPLAY"], ":99")
            self.assertFalse(any(v.startswith("/mnt/") for v in env.values()))


class OurRcFile(unittest.TestCase):
    def test_interp_and_library_folder(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            rc = human_run.our_rcfile("interp", Path(d)).read_text()
            self.assertNotIn("BOX64_DYNAREC=1", rc)
            self.assertIn("BOX64_DYNAREC=0", rc)
            self.assertNotIn("=/usr/lib/box64-x86_64-linux-gnu", rc)
            self.assertIn("BOX64_NOSIGSEGV=1", rc)
            rc = human_run.our_rcfile("dynarec", Path(d)).read_text()
            self.assertIn("BOX64_DYNAREC=1", rc)


if __name__ == "__main__":
    unittest.main()
