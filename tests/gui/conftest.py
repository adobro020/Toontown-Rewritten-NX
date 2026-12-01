# SPDX-License-Identifier: GPL-2.0-only
"""The login UI's tests (Phase 6, docs/ui.md "Tests"): the headless runner
(host/gui/mock/scenario.c) built once per session with this machine's
compiler, with AddressSanitizer and UndefinedBehaviorSanitizer where the
compiler has them."""
from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


def _build(out: Path, san: bool) -> subprocess.CompletedProcess[str]:
    env = dict(os.environ, SAN="1" if san else "0")
    return subprocess.run([str(ROOT / "host/gui/build-mock.sh"), str(out)], env=env,
                          capture_output=True, text=True)


@pytest.fixture(scope="session")
def runner(tmp_path_factory: pytest.TempPathFactory) -> Path:
    if not (shutil.which(os.environ.get("CC", "cc")) or shutil.which("gcc")):
        pytest.fail("no C compiler: the UI's tests cannot be skipped")
    out = tmp_path_factory.mktemp("gui-build")
    build = _build(out, san=True)
    if build.returncode != 0 and "sanitize" in (build.stderr + build.stdout):
        build = _build(out, san=False)   # a compiler without the runtimes
    assert build.returncode == 0, build.stdout + build.stderr
    return out / "gui-scenario"


def runner_env() -> dict[str, str]:
    return dict(os.environ, ASAN_OPTIONS="detect_leaks=0", UBSAN_OPTIONS="print_stacktrace=1")
