# SPDX-License-Identifier: GPL-2.0-only
"""Tests for tools/probe_report.py with synthetic probe results."""
from __future__ import annotations

import io
import json
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

from tools import probe_report


def line(probe: str, mode: str, verdict: str = "measured", session: int = 1,
         reason: str | None = None) -> str:
    r = {"session": session, "variant": "main", "mode": mode, "probe": probe,
         "verdict": verdict, "duration_ms": 1.0, "value": {}}
    if reason:
        r["reason"] = reason
    return json.dumps(r)


class ProbeReport(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        self.ids = probe_report.expected_ids()

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def write(self, lines: list[str]) -> Path:
        p = self.tmp / "probe-results.jsonl"
        p.write_text("\n".join(lines) + "\n")
        return p

    def full(self) -> list[str]:
        out = []
        for mode in probe_report.MODES:
            for pid in self.ids:
                if pid.startswith("destructive.") and mode == "docked":
                    continue
                out.append(line(pid, mode))
        return out

    def test_ids_come_from_the_sources(self) -> None:
        for pid in ("identity.kaihen", "memory.physical", "memory.records", "jit.region_256mb",
                    "jit.second_thread", "gfx.gl_compat_2_1", "network.tcp443",
                    "input.swkbd_password", "lifecycle.home_sleep", "destructive.cntvct",
                    "destructive.unmapped_read", "destructive.wx_request"):
            self.assertIn(pid, self.ids)
        self.assertEqual(len(self.ids), len(set(self.ids)))

    def test_check_passes_when_complete(self) -> None:
        with redirect_stdout(io.StringIO()):
            self.assertEqual(probe_report.main(["check", str(self.write(self.full()))]), 0)

    def test_check_fails_on_missing_or_reasonless_not_run(self) -> None:
        lines = self.full()
        lines = [ln for ln in lines if '"probe": "jit.second_thread", "verdict"' not in ln
                 or '"docked"' not in ln]
        lines.append(line("audio.tone", "handheld", verdict="not_run"))
        out = io.StringIO()
        with redirect_stdout(out):
            rc = probe_report.main(["check", str(self.write(lines))])
        self.assertEqual(rc, 1)
        self.assertIn("jit.second_thread: no result (docked)", out.getvalue())
        self.assertIn("audio.tone: not run without a reason (handheld)", out.getvalue())

    def test_check_can_be_limited_to_handheld(self) -> None:
        lines = [ln for ln in self.full() if '"docked"' not in ln]
        path = str(self.write(lines))
        with redirect_stdout(io.StringIO()):
            self.assertEqual(probe_report.main(["check", path]), 1)
            self.assertEqual(probe_report.main(["check", path, "--modes", "handheld"]), 0)
        with self.assertRaises(SystemExit), redirect_stderr(io.StringIO()):
            probe_report.main(["check", path, "--modes", "tv"])

    def test_latest_result_wins_and_cut_lines_are_skipped(self) -> None:
        lines = self.full()
        lines.append(line("jit.second_thread", "handheld", verdict="pass", session=2))
        lines.append('{"session": 3, "probe": "memory.reco')   # a crash cut this line
        out = self.tmp / "merged.json"
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()) as err:
            probe_report.main(["merge", str(self.write(lines)), "--mode", "handheld",
                               "--out", str(out)])
        self.assertIn("unreadable line", err.getvalue())
        merged = json.loads(out.read_text())
        self.assertEqual(merged["results"]["jit.second_thread"]["verdict"], "pass")
        self.assertEqual(merged["missing"], [])
        self.assertIn("destructive.cntvct", merged["results"])

    def test_merge_includes_destructive_from_other_mode(self) -> None:
        lines = [line(p, "docked") for p in self.ids if p.startswith("destructive.")]
        out = self.tmp / "m.json"
        with redirect_stdout(io.StringIO()):
            probe_report.main(["merge", str(self.write(lines)), "--mode", "handheld",
                               "--out", str(out)])
        merged = json.loads(out.read_text())
        self.assertIn("destructive.wx_request", merged["results"])


if __name__ == "__main__":
    unittest.main()
