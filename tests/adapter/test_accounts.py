# SPDX-License-Identifier: GPL-2.0-only
"""Account management through the adapter, and the credential policy (ADR
0012): stored accounts are always encrypted with a master password by
upstream's Argon2id + Fernet; the OS keyring is never used; nothing offers
plaintext storage."""

from __future__ import annotations

import json

from tools.drive import Driver
from tools.fake_ttr_api import LOGIN_HOST

from .conftest import Run
from .test_scenarios import handoff


def add_first(d: Driver, master: str, user: str, password: str) -> None:
    """The first account: a master password is created first (upstream
    asks for it again to encrypt the account)."""
    d.command("add_account")
    d.answer(d.expect("prompt", purpose="new_master_password", kind="secret"), master)
    d.answer(d.expect("prompt", purpose="username", kind="text"), user)
    d.answer(d.expect("prompt", purpose="password", kind="secret"), password)
    d.answer(d.expect("prompt", purpose="master_password", kind="secret"), master)
    assert d.expect("result", command="add_account")["outcome"] == "ok"


def add_more(d: Driver, master: str, user: str, password: str) -> None:
    d.command("add_account")
    d.answer(d.expect("prompt", purpose="username"), user)
    d.answer(d.expect("prompt", purpose="password"), password)
    d.answer(d.expect("prompt", purpose="master_password"), master)
    assert d.expect("result", command="add_account")["outcome"] == "ok"


def stored(r: Run) -> dict:
    return json.loads(r.settings_file().read_text())


def assert_encrypted(r: Run, passwords: list[str]) -> None:
    s = stored(r)
    assert s["launcher"]["use-password-encryption"] is True
    assert s["launcher"]["use-os-keyring"] is False
    for acc in s["accounts"].values():
        assert acc["password"].startswith("gAAAAA"), "a Fernet token"
        assert "salt" in acc
    text = r.settings_file().read_text()
    assert all(p not in text for p in passwords)


def test_add_account_then_play_stored(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    master, pw = run.secret("master"), run.secret("fixture-password")
    add_first(d, master, "fixture-user", pw)
    assert [a["username"] for a in d.accounts] == ["fixture-user"]
    assert d.settings["stored_accounts"] is True and d.settings["encrypted"] is True
    assert_encrypted(run, [pw, master])
    d.expect("ready")
    d.command("play")
    d.answer(d.expect("prompt", purpose="master_password", kind="secret"), master)
    handoff(d, run)
    assert run.s.fake is not None
    forms = [q.form for q in run.s.fake.requests_to(LOGIN_HOST, "/api/login")]
    assert forms == [{"username": "fixture-user", "password": pw}]


def test_change_password(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    master, old, new = run.secret("master"), run.secret("old-password"), run.secret("new-password")
    add_first(d, master, "user-a", old)
    add_more(d, master, "user-b", run.secret("b-password"))
    before = stored(run)["accounts"]["account2"]["password"]
    d.command("change_password")
    p = d.expect("prompt", purpose="account", kind="choice")
    assert (p["min"], p["max"]) == (0, 2)
    assert p["options"] == [{"value": 1, "label": "user-a"}, {"value": 2, "label": "user-b"}]
    d.answer(p, 7)                                  # out of range: asked again
    p = d.expect("prompt", purpose="account")
    assert p["error"] == "Invalid choice. Try again."
    d.answer(p, 2)
    d.answer(d.expect("prompt", purpose="new_password", kind="secret"), new)
    d.answer(d.expect("prompt", purpose="master_password"), master)
    assert d.expect("result", command="change_password")["outcome"] == "ok"
    assert stored(run)["accounts"]["account2"]["password"] != before
    assert_encrypted(run, [old, new, master])
    # The new password is the one the login sends.
    d.command("play")
    p = d.expect("prompt", purpose="account")
    d.answer(p, 2)
    d.answer(d.expect("prompt", purpose="master_password"), master)
    handoff(d, run)
    assert run.s.fake is not None
    forms = [q.form for q in run.s.fake.requests_to(LOGIN_HOST, "/api/login")]
    assert forms == [{"username": "user-b", "password": new}]


def test_remove_account(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    master = run.secret("master")
    add_first(d, master, "user-a", run.secret("a-password"))
    add_more(d, master, "user-b", run.secret("b-password"))
    d.command("remove_account")
    d.answer(d.expect("prompt", purpose="account"), 1)
    assert d.expect("result", command="remove_account")["outcome"] == "ok"
    assert [a["username"] for a in d.accounts] == ["user-b"]
    s = stored(run)
    assert list(s["accounts"]) == ["account1"] and s["accounts"]["account1"]["username"] == "user-b"


def test_wrong_master_password_three_times(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    master = run.secret("master")
    add_first(d, master, "user-a", run.secret("a-password"))
    before = run.settings_file().read_bytes()
    d.command("play")
    for _ in range(3):
        d.answer(d.expect("prompt", purpose="master_password"), run.secret("wrong-master"))
    assert d.expect("result", command="play")["outcome"] == "failed"
    assert d.statuses().count("The password entered was incorrect.") == 3
    assert any("too many password attempts" in s for s in d.statuses())
    assert run.settings_file().read_bytes() == before
    assert run.s.fake is not None and not run.s.fake.requests_to(LOGIN_HOST, "/api/login")


def test_policy_no_plaintext_no_keyring(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    assert d.settings["writable"] == ["use-stored-accounts"]
    for name, value in (("use-password-encryption", False), ("use-os-keyring", True),
                        ("ttr-dir", "/tmp"), ("display-logging", True), ("nonsense", 1)):
        d.command("set_setting", name=name, value=value)
        assert d.expect("result", command="set_setting")["outcome"] == "failed", name
    s = stored(run)["launcher"]
    assert s["use-os-keyring"] is False and s["ttr-dir"] == d.settings["install_dir"]
    # Storage on: a master password first (upstream's own path).
    master = run.secret("master")
    d.command("set_setting", name="use-stored-accounts", value=True)
    d.answer(d.expect("prompt", purpose="new_master_password"), master)
    assert d.expect("result", command="set_setting")["outcome"] == "ok"
    assert stored(run)["launcher"]["use-password-encryption"] is True


def test_storage_cancelled_stays_off(run: Run) -> None:
    """Upstream turns storage on, then asks for the master password: a
    cancel there would leave storage on without encryption, and the next
    account in clear. The adapter turns storage back off."""
    run.fake("success")
    d = run.adapter()
    d.command("set_setting", name="use-stored-accounts", value=True)
    d.answer(d.expect("prompt", purpose="new_master_password"), cancel=True)
    assert d.expect("result", command="set_setting")["outcome"] == "cancelled"
    s = stored(run)["launcher"]
    assert s["use-stored-accounts"] is False and s["use-password-encryption"] is False


def test_plaintext_accounts_get_encrypted_at_start(run: Run) -> None:
    """A launcher.json from a desktop with accounts in clear: the adapter
    asks for a master password before anything else and encrypts them."""
    run.fake("success")
    pw, master = run.secret("plain-password"), run.secret("master")
    run.settings_file().parent.mkdir(parents=True, exist_ok=True)
    run.settings_file().write_text(json.dumps({
        "accounts": {"account1": {"username": "user-a", "password": pw}},
        "launcher": {"ttr-dir": "/elsewhere", "use-stored-accounts": True,
                     "use-password-encryption": False, "display-logging": False,
                     "use-os-keyring": False}}))
    d = run.s.start_adapter()
    d.expect("hello")
    d.answer(d.expect("prompt", purpose="new_master_password"), master)
    d.expect("ready")
    assert_encrypted(run, [pw, master])
    assert stored(run)["launcher"]["ttr-dir"] == d.settings["install_dir"]
