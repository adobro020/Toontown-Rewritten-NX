# SPDX-License-Identifier: GPL-2.0-only
"""The login UI end to end (Phase 6): the headless UI (gui-scenario --stdio)
drives the real adapter, with the unmodified launcher inside, against the
fake TTR API, from the first-run notice to the stub engine's start:

* with the controller only (D-pad, A, B) and with touch only;
* the UI's log, the adapter's and every file the run left are searched
  for the password typed (plain and base64): nothing (rule 4);
* the stub engine started in the interpreter's place reports both of the
  game's variables (the handoff answered after the GPU's release).

NX2_DRIVE_TRANSPORT picks where the adapter runs, as for tests/adapter:
local (this machine's CPython), gx-plain or gx-nx2like (the bench).
"""
from __future__ import annotations

import json
import os
import secrets
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.gui.conftest import ROOT, runner_env
from tools.drive import Session
from tools.fake_ttr_api import GameFixture
from tests.adapter.test_scenarios import LOGIN_HOST
from tools.gui_session import Relay, start_ui

TRANSPORT = os.environ.get("NX2_DRIVE_TRANSPORT", "local")

CONTROLLER = """\
press A
await screen home 180
expect focus "Log in"
press A
await screen prompt 60
expect focus "Type username"
keyboard "fixture-user"
press A
expect keyboard username
await screen prompt 60
expect text "Type the password for fixture-user."
keyboard "{password}"
press A
expect keyboard password
await screen handoff 600
wait 50
expect release
release
expect handoff-answered
await eof 120
"""

TOUCH = """\
tap "I understand"
await screen home 180
tap "Log in"
await screen prompt 60
keyboard "fixture-user"
tap "Type username"
expect keyboard username
await screen prompt 60
keyboard "{password}"
tap "Type password"
expect keyboard password
await screen handoff 600
wait 50
expect release
release
expect handoff-answered
await eof 120
"""


@pytest.fixture(scope="module")
def stub(tmp_path_factory: pytest.TempPathFactory) -> Path | None:
    if TRANSPORT != "local":
        return None
    out = tmp_path_factory.mktemp("stub") / "stub-engine"
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    assert cc, "no C compiler for the stub engine"
    subprocess.run([cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DSTUB_NO_NX2HOST",
                    "-o", str(out), str(ROOT / "tests" / "stub-engine" / "stub_engine.c")], check=True)
    return out


@pytest.mark.parametrize("hands", ["controller", "touch"])
def test_login_to_handoff(hands: str, runner: Path, stub: Path | None, tmp_path: Path) -> None:
    password = f"ui-flow-password-{secrets.token_hex(6)}"
    script = tmp_path / f"{hands}.scn"
    script.write_text((CONTROLLER if hands == "controller" else TOUCH).replace("{password}", password))
    s = Session(tmp_path / "run", transport=TRANSPORT, stub=stub, timeout=600)
    s.secrets.append(password)
    ui_log = s.dirs.logs / "ui.log"
    try:
        fixture = GameFixture.build()
        s.start_fake("success", fixture=fixture)
        s.start_adapter()
        assert s._t is not None
        ui = start_ui([str(runner), "--stdio", "--out", str(tmp_path / "png"), "--log", str(ui_log),
                       str(script)], stderr=subprocess.PIPE, env=runner_env())
        relay = Relay(ui, s._t)
        try:
            rc = ui.wait(900)
        except subprocess.TimeoutExpired:
            ui.kill()
            raise
        relay.join(30)
        err = ui.stderr.read().decode() if ui.stderr else ""
        assert rc == 0, err + ui_log.read_text()
        assert f"PASS {script} (stdio)" in err, err
        # The fake API saw one login with what was typed.
        assert s.fake is not None
        forms = [req.form for req in s.fake.requests_to(LOGIN_HOST, "/api/login")]
        assert forms == [{"username": "fixture-user", "password": password}], len(forms)
        engine = [json.loads(line) for line in relay.guest_lines if '"type":"engine"' in line]
        assert engine and engine[-1]["gameserver_set"] and engine[-1]["playvar_set"], relay.guest_lines[-5:]
        log = ui_log.read_text()
        assert "ui: -> answer id=" in log and "(secret)" in log
        assert "ui: after the handoff: engine message" in log
        assert "[REDACTED]" not in log
        # The patcher's files are installed (its SHA-1 checks passed).
        for f in fixture.files:
            if "linux" in f.only:
                assert (s.game / f.name).is_file(), f.name
    finally:
        s.close()
        found = s.scan()
        assert not found, f"secrets found after the run: {found}"


TOUR = """\
press A
await screen home 180
press A
await screen prompt 60
keyboard cancel
press A
expect keyboard username
expect screen prompt
keyboard "fixture-user"
press A
await screen prompt 60
keyboard "{password}"
press A
await screen error 120
expect text "Could not connect to the Toontown Rewritten login server"
press A
await screen home 30
press A
await screen prompt 60
keyboard "fixture-user"
press A
await screen prompt 60
keyboard "{password}"
press A
await screen error 120
expect text "Fake: incorrect username or password."
press A
await screen home 30
press A
await screen prompt 60
keyboard "fixture-user"
press A
await screen prompt 60
keyboard "{password}"
press A
await screen token 60
expect text "Fake: please enter an authenticator token."
keyboard "{token}"
press A
expect keyboard password
await screen queue 60
expect text "Estimated wait"
await screen handoff 600
wait 50
expect release
release
await eof 120
"""


def test_tour(runner: Path, stub: Path | None, tmp_path: Path) -> None:
    """The hardware session's run (scenario "tour", three refused
    connections): the network error, the wrong password, the security code
    and the queue, then the update and the handoff. Waits scaled down."""
    password, token = f"tour-pw-{secrets.token_hex(6)}", f"tour-code-{secrets.token_hex(3)}"
    script = tmp_path / "tour.scn"
    script.write_text(TOUR.replace("{password}", password).replace("{token}", token))
    s = Session(tmp_path / "run", transport=TRANSPORT, stub=stub, timeout=600)
    s.secrets += [password, token]
    ui_log = s.dirs.logs / "ui.log"
    try:
        s.start_fake("tour", fixture=GameFixture.build(), refuse_first=3, sleep_scale=0.01)
        s.start_adapter()
        assert s._t is not None
        ui = start_ui([str(runner), "--stdio", "--out", str(tmp_path / "png"), "--log", str(ui_log),
                       str(script)], stderr=subprocess.PIPE, env=runner_env())
        relay = Relay(ui, s._t)
        rc = ui.wait(900)
        relay.join(30)
        err = ui.stderr.read().decode() if ui.stderr else ""
        assert rc == 0, err + ui_log.read_text()
        assert s.fake is not None and s.fake.login_done() and not s.fake.errors, s.fake.errors
        log = ui_log.read_text()
        assert log.count("ui: <- result play failed") == 2
        assert "[REDACTED]" not in log
    finally:
        s.close()
        found = s.scan()
        assert not found, f"secrets found after the run: {found}"
