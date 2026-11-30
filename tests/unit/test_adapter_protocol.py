# SPDX-License-Identifier: GPL-2.0-only
"""The adapter's protocol channel and redaction filter, on their own
(guest/adapter/nx2_protocol.py, nx2_secrets.py)."""

from __future__ import annotations

import io
import json
import os
import sys
import threading
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "guest" / "adapter"))

import nx2_protocol  # noqa: E402
import nx2_secrets  # noqa: E402


@pytest.fixture
def channel():  # type: ignore[no-untyped-def]
    to_r, to_w = os.pipe()
    from_r, from_w = os.pipe()
    ch = nx2_protocol.Channel(os.fdopen(to_r, "rb", buffering=0), os.fdopen(from_w, "wb", buffering=0))
    ch.start()
    host_w = os.fdopen(to_w, "wb", buffering=0)
    host_r = os.fdopen(from_r, "rb")
    yield ch, host_w, host_r
    host_w.close()


def read(host_r) -> dict:  # type: ignore[no-untyped-def]
    return json.loads(host_r.readline())


def test_secret_split_over_writes_is_redacted() -> None:
    value = "split-secret-" + os.urandom(4).hex()
    nx2_secrets.register(value)
    out = io.StringIO()
    s = nx2_secrets.RedactingStream(out)  # type: ignore[arg-type]
    s.write("before " + value[:7])
    s.write(value[7:] + " after\n")
    s.write(value)
    s.flush()
    assert value not in out.getvalue()
    assert out.getvalue() == "before [REDACTED] after\n[REDACTED]"


def test_short_values_are_not_registered() -> None:
    n = nx2_secrets.registered()
    nx2_secrets.register("0")
    nx2_secrets.register(None)
    nx2_secrets.register(12345)
    assert nx2_secrets.registered() == n


def test_stripped_form_registered() -> None:
    nx2_secrets.register("  tok-" + "ab12" * 3 + "\n")
    assert nx2_secrets.redact("x tok-ab12ab12ab12 y") == "x [REDACTED] y"


def test_answer_to_a_secret_prompt_is_redacted_on_the_way_out(channel) -> None:  # type: ignore[no-untyped-def]
    ch, host_w, host_r = channel
    secret = "typed-" + os.urandom(6).hex()
    got: list = []
    t = threading.Thread(target=lambda: got.append(ch.ask({"type": "prompt", "kind": "secret"}, secret=True)))
    t.start()
    p = read(host_r)
    host_w.write(json.dumps({"type": "answer", "id": p["id"], "value": secret}).encode() + b"\n")
    t.join(5)
    assert got[0].value == secret
    ch.send({"type": "status", "text": f"echo {secret}"})
    assert read(host_r)["text"] == "echo [REDACTED]"


def test_bad_lines_and_unknown_ids_are_reported(channel) -> None:  # type: ignore[no-untyped-def]
    ch, host_w, host_r = channel
    host_w.write(b"not json\n")
    assert "not a JSON object" in read(host_r)["text"]
    host_w.write(b'{"type":"answer","id":99,"value":1}\n')
    assert "not asked" in read(host_r)["text"]
    host_w.write(b'{"type":"what"}\n')
    assert "unknown message type" in read(host_r)["text"]
    host_w.write(b'{"type":"command","command":"quit"}\n')
    assert ch.commands.get(timeout=5) == {"type": "command", "command": "quit"}


def test_host_gone_wakes_a_waiting_prompt(channel) -> None:  # type: ignore[no-untyped-def]
    ch, host_w, host_r = channel
    errors: list = []

    def ask() -> None:
        try:
            ch.ask({"type": "prompt"})
        except nx2_protocol.HostGone as e:
            errors.append(e)

    t = threading.Thread(target=ask)
    t.start()
    read(host_r)
    host_w.close()
    t.join(5)
    assert errors and ch.closed.is_set()
    assert ch.commands.get(timeout=5) is None


def test_line_too_long_is_refused(channel) -> None:  # type: ignore[no-untyped-def]
    ch, _, _ = channel
    with pytest.raises(ValueError):
        ch.send({"type": "status", "text": "x" * nx2_protocol.MAX_LINE})
