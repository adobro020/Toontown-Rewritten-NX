# SPDX-License-Identifier: GPL-2.0-only
"""The upstream drift check (tools/check_sttrl_contract.py): it passes at the
pinned commit and fails, naming the function, when one substituted
function is renamed in a copy (Phase 5 acceptance)."""

from __future__ import annotations

import shutil
import subprocess
import sys
from pathlib import Path

import pytest

from tools.check_sttrl_contract import DEFAULT_DIR, check, check_pin

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "check_sttrl_contract.py"


def copy(tmp: Path) -> Path:
    dest = tmp / "launcher"
    dest.mkdir()
    for f in DEFAULT_DIR.iterdir():
        if f.is_file():
            shutil.copyfile(f, dest / f.name)
    return dest


def edit(path: Path, old: str, new: str) -> None:
    text = path.read_text()
    assert text.count(old) >= 1, old
    path.write_text(text.replace(old, new, 1))


def test_passes_at_the_pin() -> None:
    out = subprocess.run([sys.executable, str(TOOL), "--pin"], capture_output=True, text=True)
    assert out.returncode == 0, out.stdout + out.stderr
    assert out.stdout.startswith("contract: ok")
    assert check(DEFAULT_DIR) == [] and check_pin(DEFAULT_DIR) == []


def test_fails_when_a_substituted_function_is_renamed(tmp_path: Path) -> None:
    d = copy(tmp_path)
    assert check(d) == [] and check_pin(d) == []           # an exact copy passes
    edit(d / "helper.py", "def confirm(text, lower_bound, upper_bound):",
         "def ask_number(text, lower_bound, upper_bound):")
    out = subprocess.run([sys.executable, str(TOOL), "--launcher-dir", str(d)],
                         capture_output=True, text=True)
    assert out.returncode == 1
    assert "contract: FAIL helper.confirm: not defined" in out.stdout, out.stdout
    assert any("helper.py differs" in p for p in check_pin(d))


@pytest.mark.parametrize("module,old,new,expect", [
    ("helper.py", "def quit_launcher(ret=0):", "def quit_launcher(ret=0, wait=True):",
     "helper.quit_launcher: parameters"),
    ("launcher.py", "token = input('Enter token: ')", "token = input('Token: ')",
     "launcher: no input('Enter token: ')"),
    ("patcher.py", "from tqdm.auto import tqdm", "from tqdm import tqdm",
     "patcher: no `from tqdm.auto import tqdm`"),
    ("launcher.py", "subprocess.run(args=process, cwd=ttr_dir, check=False)",
     "os.execv(process, [process])", "launcher: never calls subprocess.run"),
    ("encrypt.py", "def decrypt(self, master_password_encoded, data, salt, hashing_params=None):",
     "def decrypt(self, key, data, salt, hashing_params=None):", "encrypt.Encrypt.decrypt: parameters"),
])
def test_fails_on_other_drift(tmp_path: Path, module: str, old: str, new: str, expect: str) -> None:
    d = copy(tmp_path)
    edit(d / module, old, new)
    problems = check(d)
    assert any(p.startswith(expect) for p in problems), problems
