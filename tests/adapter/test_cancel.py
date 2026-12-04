# SPDX-License-Identifier: GPL-2.0-only
"""The user cancels at each prompt of each flow the UI offers: the command
ends as "cancelled", nothing after the cancel happens (no login request, no
account change, no game start), and the adapter is ready for the next
command."""

from __future__ import annotations

from typing import Any

import pytest

from tools.drive import Driver
from tools.fake_ttr_api import LOGIN_HOST

from .conftest import Run
from .test_accounts import add_account

# flow -> the prompts it asks, in order (purpose, kind)
TYPED = [("username", "text"), ("password", "secret")]
TOKENS = [*TYPED, ("token", "secret"), ("token", "secret")]
FIRST_ACCOUNT = [("username", "text"), ("password", "secret")]
STORED_PLAY = [("account", "choice")]
CHANGE = [("account", "choice"), ("new_password", "secret")]
REMOVE = [("account", "choice")]

CASES = ([("play-typed", i) for i in range(len(TYPED))]
         + [("play-token", i) for i in range(2, len(TOKENS))]
         + [("add-first", i) for i in range(len(FIRST_ACCOUNT))]
         + [("play-stored", i) for i in range(len(STORED_PLAY))]
         + [("change", i) for i in range(len(CHANGE))]
         + [("remove", i) for i in range(len(REMOVE))])


def answers(r: Run) -> dict[str, Any]:
    return {"username": "fixture-user", "password": r.secret("fixture-password"),
            "token": r.secret("app-token"), "account": 1, "new_password": r.secret("new-password")}


def walk(d: Driver, prompts: list[tuple[str, str]], cancel_at: int, values: dict[str, Any]) -> str:
    for i, (purpose, kind) in enumerate(prompts):
        p = d.expect("prompt", purpose=purpose, kind=kind)
        if i == cancel_at:
            d.answer(p, cancel=True)
            return purpose
        d.answer(p, values[purpose])
    raise AssertionError("the cancel point was never reached")


def two_accounts(d: Driver, r: Run) -> None:
    add_account(d, "user-a", r.secret("a-password"))
    add_account(d, "user-b", r.secret("b-password"))


@pytest.mark.parametrize("flow,cancel_at", CASES, ids=[f"{f}-{i}" for f, i in CASES])
def test_cancel(run: Run, flow: str, cancel_at: int) -> None:
    run.fake("partial" if flow == "play-token" else "success")
    d = run.adapter()
    values = answers(run)
    if flow in ("play-stored", "change", "remove"):
        two_accounts(d, run)
    before = run.settings_file().read_bytes()
    assert run.s.fake is not None
    sent_before = len(run.s.fake.requests_to(LOGIN_HOST, "/api/login"))
    command, prompts = {
        "play-typed": ("play", TYPED), "play-token": ("play", TOKENS),
        "add-first": ("add_account", FIRST_ACCOUNT), "play-stored": ("play", STORED_PLAY),
        "change": ("change_password", CHANGE), "remove": ("remove_account", REMOVE),
    }[flow]
    d.command(command)
    purpose = walk(d, prompts, cancel_at, values)
    result = d.expect("result", command=command)
    assert result["outcome"] == "cancelled", (purpose, result, d.statuses())
    assert not d.of("handoff")
    after = len(run.s.fake.requests_to(LOGIN_HOST, "/api/login"))
    # A login request goes out only for answers given before the cancel.
    expected = {"play-token": 1 + max(0, cancel_at - 2)}.get(flow, 0)
    assert after - sent_before == expected, (flow, cancel_at, after - sent_before)
    assert run.settings_file().read_bytes() == before, "settings changed after a cancel"
    d.expect("ready")
    d.command("quit")
    assert d.until_exit() == 0
