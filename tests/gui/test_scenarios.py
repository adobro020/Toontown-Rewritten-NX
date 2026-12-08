# SPDX-License-Identifier: GPL-2.0-only
"""Every scenario of host/gui/scenarios through the mock bridge, then:

* each PNG against host/gui/golden/ (a channel may differ by 8 of 255 at
  most 0.1 % of the pixels: compilers' last bits);
* rule 4: no secret typed into the mock keyboard is in the UI's log, plain
  or in base64, and the log holds no [REDACTED] (the UI never even tried to
  write one); every secret prompt opened the keyboard in password mode
  (the runner fails a run that does not, and the log shows each);
* every protocol message type the guest sends is fed to the UI by some
  scenario that then asserts the screen (docs/protocol.md).

``NX2_GUI_UPDATE=1`` copies the PNGs over the goldens instead of comparing
(make gui-golden).
"""
from __future__ import annotations

import base64
import os
import re
import shutil
import subprocess
from pathlib import Path

from tests.gui.conftest import ROOT, runner_env
from tests.gui.pngread import differing_pixels, read_rgb

SCENARIOS = sorted((ROOT / "host/gui/scenarios").glob("*.scn"))
GOLDEN = ROOT / "host/gui/golden"
TOLERANCE, MAX_SHARE = 8, 0.001
GUEST_TYPES = ("hello", "accounts", "settings", "ready", "prompt", "status", "progress", "link",
               "handoff", "result", "fatal", "engine", "queue", "plan", "stage", "news")


def _run_all(runner: Path, out: Path) -> tuple[subprocess.CompletedProcess[str], Path]:
    log = out / "ui.log"
    run = subprocess.run([str(runner), "--out", str(out / "png"), "--secrets", str(out / "secrets.txt"),
                          "--log", str(log), *map(str, SCENARIOS)],
                         capture_output=True, text=True, env=runner_env(), timeout=900)
    return run, log


def test_scenarios_pass_and_match_goldens(runner: Path, tmp_path: Path) -> None:
    run, log = _run_all(runner, tmp_path)
    assert run.returncode == 0, run.stdout + run.stderr
    assert f"scenarios: {len(SCENARIOS)} passed, 0 failed" in run.stdout, run.stdout
    pngs = sorted((tmp_path / "png").glob("*.png"))
    if os.environ.get("NX2_GUI_UPDATE") == "1":
        GOLDEN.mkdir(exist_ok=True)
        for old in GOLDEN.glob("*.png"):
            old.unlink()
        for p in pngs:
            shutil.copyfile(p, GOLDEN / p.name)
        return
    assert {p.name for p in pngs} == {p.name for p in GOLDEN.glob("*.png")}, \
        "the scenarios' snapshots and host/gui/golden/ differ (make gui-golden after a deliberate change)"
    bad = []
    for p in pngs:
        w, h, got = read_rgb(p)
        gw, gh, want = read_rgb(GOLDEN / p.name)
        if (w, h) != (gw, gh):
            bad.append(f"{p.name}: {w}x{h}, golden {gw}x{gh}")
            continue
        n = differing_pixels(got, want, TOLERANCE)
        if n > MAX_SHARE * w * h:
            bad.append(f"{p.name}: {n} pixels differ")
    assert not bad, bad


def test_no_secret_in_the_ui_log(runner: Path, tmp_path: Path) -> None:
    run, log = _run_all(runner, tmp_path)
    assert run.returncode == 0, run.stdout + run.stderr
    secrets = [s for s in (tmp_path / "secrets.txt").read_text().splitlines() if s]
    assert len(secrets) >= 5, secrets          # the scenarios type at least these many
    text = log.read_bytes()
    for s in secrets:
        raw = s.encode()
        for form in (raw, base64.b64encode(raw), base64.urlsafe_b64encode(raw)):
            assert form not in text, f"a secret ({len(s)} chars) is in the UI log"
    assert b"[REDACTED]" not in text, "the UI tried to log a secret (the filter caught it)"
    # Every secret prompt opened the keyboard in password mode.
    lines = log.read_text().splitlines()
    asked = 0
    for i, line in enumerate(lines):
        if re.search(r"ui: keyboard for prompt id=\d+ ", line):
            prompt = next(p for p in reversed(lines[:i]) if "ui: <- prompt id=" in p)
            if "kind=secret" in prompt:
                asked += 1
                assert "(password mode)" in line, (prompt, line)
    assert asked >= 5, asked


def test_every_message_type_has_a_scenario() -> None:
    text = "\n".join(p.read_text() for p in SCENARIOS)
    for t in GUEST_TYPES:
        assert re.search(rf'^guest \{{"type":"{t}"', text, re.M), f"no scenario sends {t}"
    # And every kind of prompt.
    for kind in ("text", "secret", "choice", "confirm"):
        assert f'"kind":"{kind}"' in text, kind
