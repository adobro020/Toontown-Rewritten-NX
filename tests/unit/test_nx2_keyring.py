# SPDX-License-Identifier: GPL-2.0-only
"""guest/adapter/nx2_keyring.py on macOS (the guest runs the same tests on
gx: tests/guest/python/t_keyring.py)."""

from __future__ import annotations

import base64
import json
import sys
from pathlib import Path

import keyring
import pytest
from keyring.errors import KeyringError, PasswordDeleteError

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "guest" / "adapter"))
import nx2_keyring  # noqa: E402
from nx2_keyring import NX2Keyring, WrongSecret  # noqa: E402

FAST = {"t": 1, "m": 8, "p": 1}   # Argon2id's smallest: the logic, not the cost
PASSWORDS = ["hunter2-Sw1tch!", "correct horse battery staple", "pässwörd-ü-日本"]


def forms(secret: str) -> list[bytes]:
    """The plain and base64 forms a careless store might leave on disk."""
    raw = secret.encode("utf-8")
    out = [raw]
    for enc in (base64.b64encode, base64.urlsafe_b64encode):
        b = enc(raw)
        out += [b, b.rstrip(b"=")]
    return out


def assert_hidden(path: Path, secrets: list[str]) -> None:
    data = path.read_bytes()
    for s in secrets:
        for form in forms(s):
            assert form not in data, f"{s!r} is in the file as {form!r}"


@pytest.fixture
def store(tmp_path: Path) -> Path:
    return tmp_path / "data" / "keyring.nx2"


def make(path: Path, secret: str = "the user's secret", **kw: object) -> NX2Keyring:
    calls: list[int] = []

    def callback() -> str:
        calls.append(1)
        return secret
    kr = NX2Keyring(str(path), secret_callback=callback, kdf_params=kw.get("params", FAST))  # type: ignore[arg-type]
    kr.calls = calls  # type: ignore[attr-defined]
    return kr


def test_round_trip_and_persistence(store: Path) -> None:
    kr = make(store)
    for i, pw in enumerate(PASSWORDS):
        kr.set_password("Toontown Rewritten", f"user{i}", pw)
    assert [kr.get_password("Toontown Rewritten", f"user{i}") for i in range(3)] == PASSWORDS
    assert kr.get_password("Toontown Rewritten", "nobody") is None
    assert kr.get_password("another service", "user0") is None
    again = make(store)
    assert again.get_password("Toontown Rewritten", "user2") == PASSWORDS[2]
    assert_hidden(store, PASSWORDS)


def test_file_hides_names_and_has_no_plain_parts(store: Path) -> None:
    kr = make(store)
    kr.set_password("Toontown Rewritten", "someuser", PASSWORDS[0])
    doc = json.loads(store.read_text())
    assert set(doc) == {"format", "kdf", "check", "entries"}
    assert doc["format"] == "nx2-keyring/1" and doc["kdf"]["name"] == "argon2id"
    assert b"someuser" not in store.read_bytes()
    assert b"Toontown" not in store.read_bytes()
    assert_hidden(store, PASSWORDS[:1] + ["the user's secret"])


def test_key_derived_once_per_object(store: Path) -> None:
    kr = make(store)
    kr.set_password("s", "u", "p1")
    kr.set_password("s", "u2", "p2")
    kr.get_password("s", "u")
    assert len(kr.calls) == 1  # type: ignore[attr-defined]
    kr.forget_key()
    kr.get_password("s", "u")
    assert len(kr.calls) == 2  # type: ignore[attr-defined]


def test_wrong_secret_refused(store: Path) -> None:
    make(store).set_password("s", "u", PASSWORDS[1])
    with pytest.raises(WrongSecret):
        make(store, secret="not it").get_password("s", "u")
    assert make(store).get_password("s", "u") == PASSWORDS[1]


def test_delete(store: Path) -> None:
    kr = make(store)
    kr.set_password("s", "u", "p")
    kr.delete_password("s", "u")
    assert kr.get_password("s", "u") is None
    with pytest.raises(PasswordDeleteError):
        kr.delete_password("s", "u")


def test_no_callback_no_secret(store: Path) -> None:
    nx2_keyring.set_secret_callback(None)
    with pytest.raises(KeyringError):
        NX2Keyring(str(store), kdf_params=FAST).set_password("s", "u", "p")
    with pytest.raises(KeyringError):
        make(store, secret="").set_password("s", "u", "p")
    assert not store.exists()


def test_damaged_and_foreign_files(store: Path) -> None:
    kr = make(store)
    kr.set_password("s", "u", "p")
    doc = json.loads(store.read_text())
    doc["entries"] = doc["entries"][:-4] + "AAAA"
    store.write_text(json.dumps(doc))
    with pytest.raises(KeyringError):
        make(store).get_password("s", "u")
    store.write_text(json.dumps({"format": "plain", "entries": {}}))
    with pytest.raises(KeyringError):
        make(store).get_password("s", "u")


def test_launcher_parameters_and_keyring_api(store: Path) -> None:
    """The real parameters (encrypt.py), through keyring's own functions, as
    the launcher's helper calls them."""
    nx2_keyring.set_secret_callback(lambda: "secret through the default callback")
    try:
        kr = NX2Keyring(str(store))
        assert kr._params == {"t": 3, "m": 65536, "p": 4}
        keyring.set_keyring(kr)
        keyring.set_password("Toontown Rewritten", "launcheruser", PASSWORDS[0])
        assert keyring.get_password("Toontown Rewritten", "launcheruser") == PASSWORDS[0]
        assert json.loads(store.read_text())["kdf"] | {"salt": ""} == {
            "name": "argon2id", "t": 3, "m": 65536, "p": 4, "salt": ""}
        assert_hidden(store, PASSWORDS[:1])
    finally:
        nx2_keyring.set_secret_callback(None)
        keyring.set_keyring(keyring.backends.fail.Keyring())
