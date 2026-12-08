# SPDX-License-Identifier: GPL-2.0-only
"""The login UI end to end (Phase 6): the headless UI (gui-scenario --stdio)
drives the real adapter, with the unmodified launcher inside, against the
fake TTR API, from the login screen's form to the stub engine's start:

* with the controller only (D-pad, A, B), Remember Me on (the account
  saved, then played as saved), and with touch only, Remember Me off;
* the UI's log, the adapter's and every file the run left are searched
  for the password typed (plain and base64): nothing (rule 4);
* the stub engine started in the interpreter's place reports both of the
  game's variables (the handoff answered on the loading screen, before the
  GPU's release, ADR 0031).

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
await screen home 180
expect focus "Username"
keyboard "fixture-user"
press A
expect keyboard username
expect focus "Password"
keyboard "{password}"
press A
expect keyboard password
expect focus "GO"
press A
await screen handoff 600
wait 50
expect handoff-answered
expect release
release
await eof 120
"""

# Remember Me off: the account is not saved; the password is typed for this
# login only.
TOUCH = """\
await screen home 180
keyboard "fixture-user"
tap "Username"
expect keyboard username
tap "Remember Me"
keyboard "{password}"
tap "Password"
expect keyboard password
tap "GO"
await screen handoff 600
wait 50
expect handoff-answered
expect release
release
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
        assert "ui: -> answer id=" in log and "(secret, from the form)" in log
        assert ("ui: login from the form: 3 step(s), to be saved" if hands == "controller"
                else "ui: login from the form: 1 step(s), not saved") in log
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
await screen home 180
keyboard cancel
press A
expect keyboard username
expect screen home
keyboard "fixture-user"
press A
keyboard "{password}"
press A
tap "Remember Me"
tap "GO"
await text "Could not connect" 120
await text "The login did not go through." 30
keyboard "{password}"
tap "GO"
await text "Fake: incorrect" 120
keyboard "{password}"
tap "GO"
await screen token 60
expect text "Fake: please enter an authenticator token."
keyboard "{token}"
press A
expect keyboard password
await text "In the queue" 60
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
        # The news would take one of the refused connections (ADR 0031).
        s.start_adapter(env={"NX2_NEWS": "0"})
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
