# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): a ``keyring`` backend for the console.

The launcher keeps account passwords in the OS keyring by default
(``helper.add_keyring_account`` / ``get_keyring_password``). The console has
no keyring service, and the SD card is readable by every homebrew program and
by anyone who takes the card out (ARCHITECTURE.md §4, decision 8). So this
backend keeps the entries in one file on ``data/``, **encrypted with a key
derived from a secret the user supplies** through a callback (the native
login UI asks for it, Phase 6). There is no plaintext and no
obfuscation-only mode, and no secret is ever stored.

File format (JSON, ``nx2-keyring/1``)::

    {"format": "nx2-keyring/1",
     "kdf": {"name": "argon2id", "t": 3, "m": 65536, "p": 4, "salt": "<b64>"},
     "check": "<Fernet token of a fixed text>",
     "entries": "<Fernet token of {service: {username: password}}>"}

The key derivation is the launcher's own (``encrypt.py``: Argon2id with
RFC 9106's second recommended parameters, 32 bytes, Fernet), through
``cryptography``. Service and user names are inside the encrypted part too:
the file tells nothing but its size. The derived key is kept in memory for
the life of the backend object, so the slow derivation runs once per
session, not once per lookup.

Select it with ``keyring.set_keyring(NX2Keyring(secret_callback=...))``, or
with ``PYTHON_KEYRING_BACKEND=nx2_keyring.NX2Keyring`` after
:func:`set_secret_callback`.
"""

from __future__ import annotations

import base64
import json
import os
import tempfile
import threading
from collections.abc import Callable
from typing import Any

from cryptography.fernet import Fernet, InvalidToken
from cryptography.hazmat.primitives.kdf.argon2 import Argon2id
from keyring.backend import KeyringBackend
from keyring.errors import KeyringError, PasswordDeleteError

FORMAT = "nx2-keyring/1"
# encrypt.py of the pinned launcher (af80b26): t=3, m=65536 KiB, p=4.
LAUNCHER_KDF = {"t": 3, "m": 65536, "p": 4}
SALT_LENGTH = 16
KEY_LENGTH = 32
_CHECK_TEXT = b"nx2-keyring check"

SecretCallback = Callable[[], "str | bytes"]
_default_callback: SecretCallback | None = None


def set_secret_callback(callback: SecretCallback | None) -> None:
    """The callback a backend made without one uses (for selection through
    ``PYTHON_KEYRING_BACKEND``, which makes the object itself)."""
    global _default_callback
    _default_callback = callback


def default_path() -> str:
    data = os.environ.get("NX2_DATA", "/mnt/data")
    return os.environ.get("NX2_KEYRING_FILE", os.path.join(data, "keyring.nx2"))


class WrongSecret(KeyringError):
    """The secret does not open this keyring file."""


class NX2Keyring(KeyringBackend):
    """Entries in one file, encrypted with a key derived from a user secret."""

    priority = 1.0  # above the "fail" backend; chosen explicitly in practice

    def __init__(self, path: str | None = None,
                 secret_callback: SecretCallback | None = None,
                 kdf_params: dict[str, int] | None = None) -> None:
        super().__init__()
        self.path = path or default_path()
        self._callback = secret_callback
        self._params = dict(kdf_params or LAUNCHER_KDF)
        self._lock = threading.Lock()
        self._fernet: Fernet | None = None
        self._salt: bytes | None = None

    # -- the key ---------------------------------------------------------------
    def _secret(self) -> bytes:
        callback = self._callback or _default_callback
        if callback is None:
            raise KeyringError("nx2_keyring: no secret callback set")
        secret = callback()
        if isinstance(secret, str):
            secret = secret.encode("utf-8")
        if not secret:
            raise KeyringError("nx2_keyring: the secret is empty")
        return secret

    @staticmethod
    def _derive(secret: bytes, salt: bytes, params: dict[str, int]) -> Fernet:
        kdf = Argon2id(salt=salt, length=KEY_LENGTH, iterations=params["t"],
                       memory_cost=params["m"], lanes=params["p"])
        return Fernet(base64.urlsafe_b64encode(kdf.derive(secret)))

    def _read(self) -> dict[str, Any] | None:
        try:
            with open(self.path, encoding="utf-8") as f:
                doc = json.load(f)
        except FileNotFoundError:
            return None
        if doc.get("format") != FORMAT or doc.get("kdf", {}).get("name") != "argon2id":
            raise KeyringError(f"nx2_keyring: {self.path} is not an {FORMAT} file")
        return doc

    def _open(self) -> dict[str, dict[str, str]]:
        """The entries; derives the key on first use."""
        doc = self._read()
        if doc is None:
            if self._fernet is None:
                self._salt = os.urandom(SALT_LENGTH)
                self._fernet = self._derive(self._secret(), self._salt, self._params)
            return {}
        kdf = doc["kdf"]
        salt = base64.b64decode(kdf["salt"])
        if self._fernet is None or salt != self._salt:
            params = {k: int(kdf[k]) for k in ("t", "m", "p")}
            fernet = self._derive(self._secret(), salt, params)
            try:
                if fernet.decrypt(doc["check"].encode()) != _CHECK_TEXT:
                    raise InvalidToken
            except InvalidToken:
                raise WrongSecret("nx2_keyring: the secret does not open the keyring") from None
            self._fernet, self._salt, self._params = fernet, salt, params
        try:
            return json.loads(self._fernet.decrypt(doc["entries"].encode()))
        except InvalidToken:
            raise KeyringError("nx2_keyring: the keyring file is damaged") from None

    def _write(self, entries: dict[str, dict[str, str]]) -> None:
        assert self._fernet is not None and self._salt is not None
        doc = {
            "format": FORMAT,
            "kdf": {"name": "argon2id", **self._params,
                    "salt": base64.b64encode(self._salt).decode()},
            "check": self._fernet.encrypt(_CHECK_TEXT).decode(),
            "entries": self._fernet.encrypt(
                json.dumps(entries, sort_keys=True).encode()).decode(),
        }
        folder = os.path.dirname(os.path.abspath(self.path))
        os.makedirs(folder, exist_ok=True)
        # A new file next to the old one, then renamed over it: a crash (C1)
        # leaves the old file or the new one, never half of one.
        fd, tmp = tempfile.mkstemp(prefix=".keyring-", dir=folder)
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                json.dump(doc, f)
                f.flush()
                os.fsync(f.fileno())
            os.replace(tmp, self.path)
        except BaseException:
            try:
                os.unlink(tmp)
            except OSError:
                pass
            raise

    # -- KeyringBackend -----------------------------------------------------------
    def get_password(self, service: str, username: str) -> str | None:
        with self._lock:
            return self._open().get(service, {}).get(username)

    def set_password(self, service: str, username: str, password: str) -> None:
        with self._lock:
            entries = self._open()
            entries.setdefault(service, {})[username] = password
            self._write(entries)

    def delete_password(self, service: str, username: str) -> None:
        with self._lock:
            entries = self._open()
            if username not in entries.get(service, {}):
                raise PasswordDeleteError(f"no password for {username!r} in {service!r}")
            del entries[service][username]
            if not entries[service]:
                del entries[service]
            self._write(entries)

    def forget_key(self) -> None:
        """Drop the derived key from memory (the next use asks again)."""
        with self._lock:
            self._fernet = None
            self._salt = None
