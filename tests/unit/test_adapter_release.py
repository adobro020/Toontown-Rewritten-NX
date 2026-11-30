# SPDX-License-Identifier: GPL-2.0-only
"""A release-configuration adapter ignores the test redirection flag
(Phase 5 acceptance): the staged release copy has no nx2_testhooks.py and
says BUILD = "release"; started with --test-redirect it names the flag as
ignored in its log's first line, and its login goes to TTR's real host name,
which this test refuses at the socket (rule 5: nothing reaches TTR)."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import textwrap
from pathlib import Path

from tools.stage_adapter import stage

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / "third_party" / "Simple-TTR-Launcher"

# Run before the adapter: every connection is refused and recorded, so the
# release build's attempt is seen and goes nowhere.
GUARD = textwrap.dedent("""
    import json, os, socket, sys
    asked = []
    def refuse(address, *a, **k):
        asked.append(list(address))
        with open(os.environ["GUARD_LOG"], "w") as f:
            json.dump(asked, f)
        raise ConnectionRefusedError("test guard: no network")
    socket.create_connection = refuse
    import urllib3.util.connection as c
    c.create_connection = refuse
    sys.argv = sys.argv[1:]
    import runpy
    runpy.run_path(sys.argv[0], run_name="__main__")
""")


def adapter_run(tmp: Path, build: str) -> tuple[str, list[dict], list]:
    adapter = tmp / build / "adapter"
    names = stage(build, adapter)
    assert ("nx2_testhooks.py" in names) == (build == "debug")
    assert f'BUILD = "{build}"' in (adapter / "nx2_build.py").read_text()
    data, game, cache = tmp / build / "data", tmp / build / "game", tmp / build / "cache"
    for d in (data / "nx2-test", game, cache / "tmp"):
        d.mkdir(parents=True)
    # A redirect config that would send everything to a port nobody serves.
    (data / "nx2-test" / "redirect.json").write_text(json.dumps({
        "ip": "127.0.0.1", "port": 9, "ca": str(data / "nx2-test" / "ca.pem"),
        "hosts": ["www.toontownrewritten.com"], "sleep_scale": 0.0}))
    import certifi
    (data / "nx2-test" / "ca.pem").write_bytes(Path(certifi.where()).read_bytes())
    guard = tmp / build / "guard.py"
    guard.write_text(GUARD)
    to_r, to_w = os.pipe()
    from_r, from_w = os.pipe()
    env = {k: v for k, v in os.environ.items() if not k.startswith(("NX2_", "PYTHON"))}
    env.update(PYTHONPATH=str(adapter), PYTHONDONTWRITEBYTECODE="1",
               NX2_HOST_IN=str(to_r), NX2_HOST_OUT=str(from_w), NX2_DATA=str(data),
               NX2_GAME=str(game), NX2_CACHE=str(cache), NX2_LAUNCHER_DIR=str(LAUNCHER),
               HOME=str(data), TMPDIR=str(cache / "tmp"), GUARD_LOG=str(tmp / build / "asked.json"))
    proc = subprocess.Popen(
        [sys.executable, "-B", str(guard), str(adapter / "nx2_launcher.py"),
         "--test-redirect", str(data / "nx2-test" / "redirect.json")],
        env=env, pass_fds=(to_r, from_w), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    os.close(to_r)
    os.close(from_w)
    w = os.fdopen(to_w, "wb", buffering=0)
    r = os.fdopen(from_r, "rb")
    messages: list[dict] = []

    def until(kind: str) -> dict:
        for line in iter(r.readline, b""):
            messages.append(json.loads(line))
            if messages[-1]["type"] == kind:
                return messages[-1]
        raise AssertionError(f"no {kind}: {messages}")

    until("ready")
    w.write(b'{"type":"command","command":"play"}\n')
    p = until("prompt")
    w.write(json.dumps({"type": "answer", "id": p["id"], "value": "fixture-user"}).encode() + b"\n")
    p = until("prompt")
    w.write(json.dumps({"type": "answer", "id": p["id"], "value": "fixture-pw"}).encode() + b"\n")
    until("result")
    w.write(b'{"type":"command","command":"quit"}\n')
    w.close()
    out = proc.communicate(timeout=120)[0].decode()
    asked_file = tmp / build / "asked.json"
    asked = json.loads(asked_file.read_text()) if asked_file.exists() else []
    return out, messages, asked


def test_release_build_ignores_redirect_flag(tmp_path: Path) -> None:
    out, messages, asked = adapter_run(tmp_path, "release")
    first = out.splitlines()[0]
    assert "release build" in first and "test redirect IGNORED" in first, first
    assert messages[0] == {**messages[0], "type": "hello", "build": "release", "test_redirect": False}
    # It tried TTR's real host (refused here), never the redirect's port 9.
    assert ["www.toontownrewritten.com", 443] in asked, asked
    assert all(a[1] != 9 for a in asked)
    assert any(m.get("text", "").startswith("Could not connect to the Toontown Rewritten login")
               for m in messages)


def test_debug_build_uses_redirect_flag(tmp_path: Path) -> None:
    """The control: the same run in a debug copy goes to the redirect."""
    out, messages, asked = adapter_run(tmp_path, "debug")
    first = out.splitlines()[0]
    assert "debug build" in first and "TEST REDIRECT ON" in first, first
    assert messages[0]["test_redirect"] is True
    assert ["127.0.0.1", 9] in asked, asked
    assert ["www.toontownrewritten.com", 443] not in asked
