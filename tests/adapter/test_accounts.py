# SPDX-License-Identifier: GPL-2.0-only
"""Account management through the adapter, and the credential policy (ADR
0024): saved passwords go through upstream's own keyring path into one
scrambled file on data/ (accounts.nx2, its key in accounts.key); no master
password; launcher.json never holds a password; accounts saved under ADR
0012's master password move over once."""

from __future__ import annotations

import base64
import json
import os
import sys

from tools.drive import Driver
from tools.fake_ttr_api import LOGIN_HOST

from .conftest import ROOT, Run
from .test_scenarios import handoff


def add_account(d: Driver, user: str, password: str) -> None:
    """No master password: the username and the password, nothing else."""
    d.command("add_account")
    d.answer(d.expect("prompt", purpose="username", kind="text"), user)
    d.answer(d.expect("prompt", purpose="password", kind="secret"), password)
    assert d.expect("result", command="add_account")["outcome"] == "ok"


def stored(r: Run) -> dict:
    return json.loads(r.settings_file().read_text())


def account_file(r: Run) -> bytes:
    return (r.settings_file().parent / "accounts.nx2").read_bytes()


def assert_in_account_file(r: Run, passwords: list[str]) -> None:
    s = stored(r)
    assert s["launcher"]["use-password-encryption"] is False
    assert s["launcher"]["use-os-keyring"] is True
    assert "password-verification" not in s["launcher"]
    for acc in s["accounts"].values():
        assert acc["password"] == "KEYRING_PASS" and "salt" not in acc
    text = r.settings_file().read_bytes() + account_file(r)
    for p in passwords:
        assert p.encode() not in text
        assert base64.b64encode(p.encode()) not in text


def logins(r: Run) -> list[dict]:
    assert r.s.fake is not None
    return [q.form for q in r.s.fake.requests_to(LOGIN_HOST, "/api/login")]


def test_add_account_then_play_stored(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    pw = run.secret("fixture-password")
    add_account(d, "fixture-user", pw)
    assert [a["username"] for a in d.accounts] == ["fixture-user"]
    assert d.settings["stored_accounts"] is True and "encrypted" not in d.settings
    assert_in_account_file(run, [pw])
    key = run.settings_file().parent / "accounts.key"
    assert len(key.read_bytes()) == 44
    d.expect("ready")
    d.command("play")                       # no prompt at all with one account
    handoff(d, run)
    assert logins(run) == [{"username": "fixture-user", "password": pw}]
    # The console's clock against the login server's, once (nx2_shims.clock_line).
    logs = "".join(f.read_text(errors="replace") for f in run.s.dirs.logs.glob("*.log"))
    assert logs.count("nx2-adapter: clock: the login server says ") == 1, logs[-2000:]
    assert " s ahead of the server (within " in logs or " s behind the server (within " in logs


def test_saved_account_survives_a_restart(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    pw = run.secret("fixture-password")
    add_account(d, "user-a", pw)
    d.expect("ready")
    d.command("quit")
    assert d.until_exit() == 0
    d = run.adapter()
    assert [a["username"] for a in d.accounts] == ["user-a"]
    d.command("play")
    handoff(d, run)
    assert logins(run) == [{"username": "user-a", "password": pw}]


def test_change_password(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    old, new = run.secret("old-password"), run.secret("new-password")
    add_account(d, "user-a", old)
    add_account(d, "user-b", run.secret("b-password"))
    before = account_file(run)
    d.command("change_password")
    p = d.expect("prompt", purpose="account", kind="choice")
    assert (p["min"], p["max"]) == (0, 2)
    assert p["options"] == [{"value": 1, "label": "user-a"}, {"value": 2, "label": "user-b"}]
    d.answer(p, 7)                                  # out of range: asked again
    p = d.expect("prompt", purpose="account")
    assert p["error"] == "Invalid choice. Try again."
    d.answer(p, 2)
    d.answer(d.expect("prompt", purpose="new_password", kind="secret"), new)
    assert d.expect("result", command="change_password")["outcome"] == "ok"
    assert account_file(run) != before
    assert_in_account_file(run, [old, new])
    # The new password is the one the login sends.
    d.command("play")
    d.answer(d.expect("prompt", purpose="account"), 2)
    handoff(d, run)
    assert logins(run) == [{"username": "user-b", "password": new}]


def test_remove_account(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    add_account(d, "user-a", run.secret("a-password"))
    add_account(d, "user-b", run.secret("b-password"))
    d.command("remove_account")
    d.answer(d.expect("prompt", purpose="account"), 1)
    assert d.expect("result", command="remove_account")["outcome"] == "ok"
    assert [a["username"] for a in d.accounts] == ["user-b"]
    s = stored(run)
    assert list(s["accounts"]) == ["account1"] and s["accounts"]["account1"]["username"] == "user-b"


def test_policy_settings_refused(run: Run) -> None:
    run.fake("success")
    d = run.adapter()
    assert d.settings["writable"] == ["use-stored-accounts"]
    for name, value in (("use-password-encryption", True), ("use-os-keyring", False),
                        ("ttr-dir", "/tmp"), ("display-logging", True), ("nonsense", 1)):
        d.command("set_setting", name=name, value=value)
        assert d.expect("result", command="set_setting")["outcome"] == "failed", name
    s = stored(run)["launcher"]
    assert s["use-os-keyring"] is True and s["use-password-encryption"] is False
    assert s["ttr-dir"] == d.settings["install_dir"]
    # Storage on: no master password any more.
    d.command("set_setting", name="use-stored-accounts", value=True)
    assert d.expect("result", command="set_setting")["outcome"] == "ok"
    assert not d.of("prompt")
    assert stored(run)["launcher"]["use-stored-accounts"] is True


def write_settings(r: Run, settings: dict) -> None:
    r.settings_file().parent.mkdir(parents=True, exist_ok=True)
    r.settings_file().write_text(json.dumps(settings))


def master_settings(r: Run, master: str, accounts: dict[str, str]) -> dict:
    """launcher.json as ADR 0012's builds left it: upstream's own encryption
    (its Encrypt class, so the format is upstream's)."""
    sys.path.insert(0, os.fspath(ROOT / "third_party" / "Simple-TTR-Launcher"))
    try:
        import encrypt
    finally:
        sys.path.pop(0)
    settings = {"accounts": {f"account{n}": {"username": user, "password": pw}
                             for n, (user, pw) in enumerate(accounts.items(), 1)},
                "launcher": {"ttr-dir": "/elsewhere", "use-stored-accounts": True,
                             "use-password-encryption": False, "display-logging": False,
                             "use-os-keyring": False}}
    # What manage_password_encryption does after "Create a master password".
    encrypt.Encrypt(settings)._Encrypt__encrypt_accounts(master.encode(), settings)
    assert settings["launcher"]["use-password-encryption"] is True
    return settings


def test_master_password_accounts_move_once(run: Run) -> None:
    """Accounts saved under a master password (ADR 0012): asked one last
    time at the start, then moved into the account file; never again."""
    run.fake("success")
    master, a, b = run.secret("master"), run.secret("a-password"), run.secret("b-password")
    write_settings(run, master_settings(run, master, {"user-a": a, "user-b": b}))
    d = run.s.start_adapter()
    d.expect("hello")
    d.answer(d.expect("prompt", purpose="master_password", kind="secret"), master)
    d.expect("ready")
    assert [x["username"] for x in d.accounts] == ["user-a", "user-b"]
    assert any("moved" in s for s in d.statuses())
    assert_in_account_file(run, [a, b, master])
    assert stored(run)["launcher"]["ttr-dir"] == d.settings["install_dir"]
    d.command("play")
    d.answer(d.expect("prompt", purpose="account"), 2)
    handoff(d, run)
    assert logins(run) == [{"username": "user-b", "password": b}]


def test_master_password_refused_sets_aside(run: Run) -> None:
    """Three wrong master passwords: launcher.json is kept as
    launcher.json.old (not deleted) and the app starts with no accounts."""
    run.fake("success")
    master = run.secret("master")
    write_settings(run, master_settings(run, master, {"user-a": run.secret("a-password")}))
    original = stored(run)["accounts"]
    d = run.s.start_adapter()
    d.expect("hello")
    for _ in range(3):
        d.answer(d.expect("prompt", purpose="master_password"), run.secret("wrong-master"))
    d.expect("ready")
    assert d.accounts == []
    assert any("launcher.json.old" in s for s in d.statuses())
    old = json.loads((run.settings_file().parent / "launcher.json.old").read_text())
    assert old["accounts"] == original and old["launcher"]["use-password-encryption"] is True
    s = stored(run)
    assert s["accounts"] == {} and s["launcher"]["use-os-keyring"] is True


def test_plaintext_accounts_move_at_start(run: Run) -> None:
    """A launcher.json from a desktop with accounts in clear: moved into the
    account file before anything else, without a question."""
    run.fake("success")
    pw = run.secret("plain-password")
    write_settings(run, {
        "accounts": {"account1": {"username": "user-a", "password": pw}},
        "launcher": {"ttr-dir": "/elsewhere", "use-stored-accounts": True,
                     "use-password-encryption": False, "display-logging": False,
                     "use-os-keyring": False}})
    d = run.adapter()
    assert [x["username"] for x in d.accounts] == ["user-a"]
    assert_in_account_file(run, [pw])


def test_lost_key_removes_the_accounts(run: Run) -> None:
    """The key file deleted: the passwords cannot be read; the accounts
    leave the list with a message instead of a login with no password."""
    run.fake("success")
    d = run.adapter()
    add_account(d, "user-a", run.secret("a-password"))
    d.expect("ready")
    d.command("quit")
    assert d.until_exit() == 0
    (run.settings_file().parent / "accounts.key").unlink()
    d = run.adapter()
    assert d.accounts == []
    assert any("could not be read" in s for s in d.statuses())
    assert (run.settings_file().parent / "accounts.nx2.old").exists()
