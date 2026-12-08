# SPDX-License-Identifier: GPL-2.0-only
"""Phase 2's launcher contract scenarios, through the adapter and the
driver (docs/protocol.md): what the launcher does at its edges must reach
the host as protocol messages, and every answer must come back from it.
Transport: tests/adapter/conftest.py."""

from __future__ import annotations

import hashlib
import json
from typing import Any

import pytest

from tools.drive import Driver
from tools.fake_ttr_api import LOGIN_HOST, Faults, GameFixture

from .conftest import TRANSPORT, Run

BANNER_WRONG = "Fake: incorrect username or password."


def login_typed(d: Driver, user: str, password: str) -> None:
    d.command("play")
    d.answer(d.expect("prompt", purpose="username", kind="text"), user)
    d.answer(d.expect("prompt", purpose="password", kind="secret"), password)


def handoff(d: Driver, r: Run) -> dict[str, Any]:
    """The game start: the handoff names TTREngine in the install directory
    and carries no secret; the stub engine started by execve sees both
    variables and the install directory as its working directory."""
    h = d.expect("handoff")
    assert h["engine"].endswith("/TTREngine")
    assert h["cwd"] == h["engine"].rsplit("/", 1)[0]
    text = str(h)
    assert all(s not in text for s in r.s.secrets), "a secret in the handoff"
    d.answer(h, True)
    e = d.expect("engine")
    assert e["gameserver_set"] is True and e["playvar_set"] is True
    assert e["cwd"] == h["cwd"], (e["cwd"], h["cwd"])
    assert e["argc"] == 2 and e["argv1"] == h["engine"]
    assert d.until_exit() == 0
    return {"handoff": h, "engine": e}


def logins(r: Run) -> list[dict[str, str]]:
    assert r.s.fake is not None
    return [req.form for req in r.s.fake.requests_to(LOGIN_HOST, "/api/login")]


def installed_ok(r: Run, fixture: GameFixture) -> None:
    for f in fixture.files:
        path = r.game / f.name
        if "linux" in f.only:
            assert path.read_bytes() == f.new, f.name
        else:
            assert not path.exists(), f"{f.name} is not a Linux file"
    leftovers = [p.name for p in r.game.iterdir() if p.name.startswith("tmp")]
    assert not leftovers, f"staging folders left: {leftovers}"


# ---------------------------------------------------------------- login
def test_success_fresh_install_and_handoff(run: Run) -> None:
    fixture = GameFixture.build()
    run.fake("success", fixture=fixture)
    d = run.adapter()
    user, pw = "fixture-user", run.secret("fixture-password")
    login_typed(d, user, pw)
    out = handoff(d, run)
    assert logins(run) == [{"username": user, "password": pw}]
    assert "Requesting login..." in d.statuses() and "Login successful!" in d.statuses()
    installed_ok(run, fixture)
    # Phase 9: the login stage once the API said yes, before the patcher's plan.
    kinds = [m["type"] for m in d.messages]
    assert d.of("stage") == [{"type": "stage", "stage": "login"}], d.of("stage")
    assert kinds.index("stage") < kinds.index("plan") < kinds.index("handoff"), kinds
    # Phase 6: the patcher's plan (how many files) before the first download.
    plans = d.of("plan")
    linux = [f for f in fixture.files if "linux" in f.only]
    assert plans == [{"type": "plan", "stage": "download", "files": len(linux)}], plans
    # Progress: every downloaded file reached its total.
    done = {(m["stage"], m["file"]): m for m in d.of("progress")}
    for f in fixture.files:
        if "linux" in f.only:
            last = done[("download", f.name)]
            assert last["done"] == last["total"] > 0, last
    if TRANSPORT != "local":
        # The interpreter's threads and memory are gone: the stub engine
        # counts one thread, and less memory than Python had.
        before, after = out["handoff"]["interpreter"], out["engine"]["runtime"]
        assert after["threads"] == 1, after
        assert before["threads"] >= 2, before          # Python + the protocol reader
        assert after["committed"] < before["committed"] // 4, (before, after)


def test_wrong_password_banner(run: Run) -> None:
    run.fake("failure")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("wrong-password"))
    result = d.expect("result", command="play")
    assert result["outcome"] == "failed"
    assert BANNER_WRONG in d.statuses()              # verbatim from the API
    assert "Login failed!" in d.statuses()
    assert not d.of("handoff")


def test_token_accepted_on_second_try(run: Run) -> None:
    """partial -> token -> partial -> token -> success: both tokens are
    secret prompts, each banner reaches the host verbatim as the prompt's
    context, and the launcher sends the last responseToken each time."""
    run.fake("partial")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    t1, t2 = run.secret("app-token-1"), run.secret("app-token-2")
    p1 = d.expect("prompt", purpose="token", kind="secret")
    assert "Fake: please enter an authenticator token." in p1["context"]
    d.answer(p1, t1 + "  ")                          # upstream rstrips it
    p2 = d.expect("prompt", purpose="token", kind="secret")
    assert "Fake: please enter a ToonGuard code." in p2["context"]
    d.answer(p2, t2)
    handoff(d, run)
    forms = logins(run)
    assert [f.get("appToken") for f in forms[1:]] == [t1, t2]
    assert run.s.fake is not None and not run.s.fake.errors


def test_token_rejected(run: Run) -> None:
    run.fake("partial_rejected")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    d.answer(d.expect("prompt", purpose="token"), run.secret("bad-token"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert "Fake: too many token attempts." in d.statuses()


def test_queue_position_decreases(run: Run) -> None:
    run.fake("queue")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    handoff(d, run)
    queued = [s for s in d.statuses() if s.startswith("You are queued in position")]
    assert queued == [f"You are queued in position {n}." for n in (3, 2, 1)]
    # Phase 6: the same as numbers (the UI never parses text), then "done"
    # once the API stops queueing.
    events = d.of("queue")
    assert [(e.get("position"), e.get("eta")) for e in events[:3]] == [(3, 0), (2, 2), (1, 1)]
    assert events[-1] == {"type": "queue", "done": True}


def test_network_down_then_recovered(run: Run) -> None:
    """Three refused connections: the login's three attempts fail (upstream
    retries, then gives up); the next play goes through."""
    run.fake("success", refuse_first=3)
    # The news would take one of the refused connections (ADR 0031).
    d = run.adapter(env={"NX2_NEWS": "0"})
    pw = run.secret("fixture-password")
    login_typed(d, "fixture-user", pw)
    assert d.expect("result", command="play")["outcome"] == "failed"
    statuses = d.statuses()
    assert statuses.count("Retrying...") >= 2
    assert any(s.startswith("Could not connect to the Toontown Rewritten login server") for s in statuses)
    d.expect("ready")
    login_typed(d, "fixture-user", pw)
    handoff(d, run)


def test_bsdiff_update(run: Run) -> None:
    fixture = GameFixture.build()
    run.fake("success", fixture=fixture)
    for f in fixture.files:
        if f.old is not None:
            (run.game / f.name).write_bytes(f.old)
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    handoff(d, run)
    assert run.s.fake is not None
    fetched = run.s.fake.downloaded()
    for f in fixture.files:
        if f.old is not None:
            assert fixture.patch_download_name(f.name) in fetched
            assert fixture.full_download_name(f.name) not in fetched
    installed_ok(run, fixture)


def test_hash_mismatch(run: Run) -> None:
    fixture = GameFixture.build()
    bad = fixture.full_download_name("resources_a.bin")
    run.fake("success", fixture=fixture, faults=Faults(corrupt_downloads={bad}))
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert any(s.startswith("One or more downloads failed.") for s in d.statuses())
    assert not d.of("handoff")
    assert not (run.game / "resources_a.bin").exists()
    assert not [p for p in run.game.iterdir() if p.name.startswith("tmp")]


def test_disk_full(run_small: Run) -> None:
    """Phase 9: too little free space is refused before the first download,
    with the sizes in the message; the adapter goes on."""
    run = run_small
    run.fake("success")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    said = [s for s in d.statuses() if "not enough free space" in s]
    assert said and "1.5 GB is needed" in said[0] and "Free some space" in said[0], d.statuses()
    assert not d.of("plan") and not d.of("progress"), "refused before the download"
    assert run.s.fake is not None and not run.s.fake.downloaded()
    assert not d.of("handoff")
    assert not [p for p in run.game.iterdir() if p.name.startswith("tmp")]
    d.expect("ready")
    d.command("get_settings")
    assert d.expect("result", command="get_settings")["outcome"] == "ok"


def test_disk_fills_during_download(run_small: Run) -> None:
    """The card fills up during the download all the same (the check is a
    bound, NX2_SPACE_CHECK=0 here): the patcher's own ENOSPC is reported and
    its temporary files go (Phase 5)."""
    run = run_small
    run.fake("success")
    d = run.adapter(env={"NX2_SPACE_CHECK": "0"})
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert any("not enough free space" in s for s in d.statuses()), d.statuses()
    assert d.of("plan"), "this one got as far as the download"
    assert not d.of("handoff")
    assert not [p for p in run.game.iterdir() if p.name.startswith("tmp")]
    # The adapter is still there for the next command.
    d.expect("ready")
    d.command("get_settings")
    assert d.expect("result", command="get_settings")["outcome"] == "ok"


def test_mirror_list_down(run: Run) -> None:
    run.fake("success", faults=Faults(mirrors_http_errors=3))
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert any(s.startswith("Could not get the download mirrors.") for s in d.statuses())


# ---------------------------------------------------------------- the engine path
def test_handoff_refused_when_engine_missing(run: Run) -> None:
    """A manifest without TTREngine: upstream's FileNotFoundError path, no
    handoff, the adapter goes on."""
    fixture = GameFixture.build()
    del fixture.manifest["TTREngine"]
    run.fake("success", fixture=fixture)
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert any(s.startswith("Could not find Toontown Rewritten.") for s in d.statuses())


def test_handoff_cancelled_by_host(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    d.answer(d.expect("handoff"), cancel=True)
    assert d.expect("result", command="play")["outcome"] == "cancelled"
    d.expect("ready")
    d.command("quit")
    assert d.until_exit() == 0


def test_news_from_the_api(run: Run) -> None:
    """ADR 0031: the game's latest post, from the news API the adapter asks
    once per start (through the test redirect to the fake), plain text, and
    kept in cache/ for the next start."""
    run.fake("success")
    d = run.adapter()
    # From its own thread: it may have come before "ready".
    live = [m for m in d.of("news") if m["source"] == "live"]
    news = live[0] if live else d.expect("news", source="live", timeout=30)
    assert news["title"] == "Fake news for the tests"
    assert "<" not in news["body"] and "Second & last." in news["body"]
    assert run.s.fake is not None and len(run.s.fake.requests_to(LOGIN_HOST, "/api/news")) == 1
    assert (run.s.dirs.cache / "news.json").is_file()
    d.command("quit")
    assert d.until_exit() == 0


def test_hello_and_files_once(run: Run) -> None:
    """hello names the protocol; launcher.json is on data/, never next to
    the launcher's source; the install directory is the game folder."""
    run.fake("success")
    d = run.adapter()
    hello = d.messages[0]
    assert hello["type"] == "hello" and hello["protocol"] == 1
    assert hello["test_redirect"] is True
    settings = d.settings
    assert settings["stored_accounts"] is False and settings["accounts"] == 0
    assert run.settings_file().exists()
    d.command("quit")
    assert d.until_exit() == 0


@pytest.mark.parametrize("left", [b"", b"\0" * 225], ids=["empty", "zeros"])
def test_empty_settings_left_by_a_crash(run: Run, left: bytes) -> None:
    """Phase 9 console runs 1 and 4: a process that ended while upstream wrote
    launcher.json left it empty (on FAT it can also be zeros of its new
    length). Upstream refuses such a file at every start; the adapter starts
    again from its first-run settings, says so, and the game still starts."""
    run.settings_file().parent.mkdir(parents=True, exist_ok=True)
    run.settings_file().write_bytes(left)
    run.fake("success", fixture=GameFixture.build())
    d = run.adapter()
    warns = [m["text"] for m in d.of("status") if m["severity"] == "warn"]
    assert any("settings were empty" in t for t in warns), warns
    settings = json.loads(run.settings_file().read_text())
    assert settings["accounts"] == {}
    assert settings["launcher"]["use-stored-accounts"] is False
    login_typed(d, "fixture-user", run.secret("fixture-password"))
    handoff(d, run)
    assert not d.of("fatal"), d.of("fatal")
