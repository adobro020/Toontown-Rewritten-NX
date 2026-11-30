# SPDX-License-Identifier: GPL-2.0-only
"""guest/adapter/nx2_keyring.py on gx, with the launcher's Argon2id
parameters, through keyring's own functions as the launcher's helper calls
them; the file on data/ must hold none of the test passwords, plain or in
base64 (tests/unit/test_nx2_keyring.py does the rest on the Mac)."""

from __future__ import annotations

import base64
import os
import sys

import keyring
import nx2_keyring
import nx2test

PASSWORDS = ["hunter2-Sw1tch!", "correct horse battery staple", "pässwörd-ü-日本"]
SERVICE = "Toontown Rewritten"


def forms(secret: str) -> list[bytes]:
    raw = secret.encode()
    out = [raw]
    for enc in (base64.b64encode, base64.urlsafe_b64encode):
        out += [enc(raw), enc(raw).rstrip(b"=")]
    return out


def main() -> int:
    t = nx2test.Test("py-keyring")
    path = os.path.join(nx2test.DATA, "nx2-test", "keyring.nx2")
    if os.path.exists(path):
        os.unlink(path)
    nx2_keyring.set_secret_callback(lambda: "the user's keyring secret")
    keyring.set_keyring(nx2_keyring.NX2Keyring(path))
    with nx2test.timed() as took:
        for i, pw in enumerate(PASSWORDS):
            keyring.set_password(SERVICE, f"toon{i}", pw)
    nx2test.metric("keyring.set_three", took[0], "s")
    t.check("three passwords read back",
            [keyring.get_password(SERVICE, f"toon{i}") for i in range(3)] == PASSWORDS)
    with nx2test.timed() as took:
        fresh = nx2_keyring.NX2Keyring(path)
        got = fresh.get_password(SERVICE, "toon2")
    t.check("a new backend opens the file", got == PASSWORDS[2])
    nx2test.metric("keyring.open", took[0], "s")
    data = open(path, "rb").read()
    leaked = [s for s in PASSWORDS + ["the user's keyring secret"] for f in forms(s) if f in data]
    t.check("no password in the file, plain or base64", not leaked, str(leaked))
    t.check("no user name in the file", b"toon0" not in data)
    nx2_keyring.set_secret_callback(lambda: "a wrong secret")
    t.raises("a wrong secret is refused", lambda: nx2_keyring.NX2Keyring(path).get_password(SERVICE, "toon0"),
             nx2_keyring.WrongSecret)
    nx2_keyring.set_secret_callback(lambda: "the user's keyring secret")
    keyring.delete_password(SERVICE, "toon1")
    t.check("a deleted password is gone", keyring.get_password(SERVICE, "toon1") is None)
    os.unlink(path)
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
