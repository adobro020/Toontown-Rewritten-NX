# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): secrets and the guest's redaction filter (rule 4).

A secret is registered the moment the adapter holds it: an answer to a
``secret`` prompt, a password the launcher decrypted, every value the login
API returns under ``cookie``, ``responseToken`` or ``queueToken``, and the
form values the launcher sends (``password``, ``appToken``, ``authToken``,
``queueToken``). Registering does two things:

* the value is replaced by ``[REDACTED]`` in everything the adapter writes:
  protocol lines, its own log on stdout/stderr (``install_streams``);
* on gx the host's log filter learns it too (``sys.secret`` hostcall,
  host/platform/log.c), so the host's log of the guest's output is filtered
  a second time.

Values are kept in memory only, for the life of the interpreter (the play
cookie must reach the engine; ADR 0009). Nothing here ever writes a value.
"""

from __future__ import annotations

import base64
import io
import threading
from typing import Any, TextIO

REDACTED = "[REDACTED]"
# Shorter values are not registered: "0" or "1" would redact every number.
MIN_LEN = 4

_lock = threading.Lock()
_values: list[str] = []
_host_refused = 0


def register(value: Any) -> None:
    """Never write ``value`` (nor its stripped form) anywhere."""
    global _host_refused
    if not isinstance(value, str):
        if isinstance(value, bytes):
            try:
                value = value.decode("utf-8")
            except UnicodeDecodeError:
                return
        else:
            return
    forms = {value, value.strip()}
    added = []
    with _lock:
        for v in forms:
            if len(v) >= MIN_LEN and v not in _values:
                _values.append(v)
                added.append(v)
        # Longest first: a value that contains another is replaced whole.
        _values.sort(key=len, reverse=True)
    for v in added:
        try:
            import nx2host
            if nx2host.available() and not nx2host.secret(v):
                _host_refused += 1
        except Exception:  # noqa: BLE001 - the guest filter still holds
            _host_refused += 1


def host_refused() -> int:
    """Secrets the host's log filter could not take (its table is full)."""
    return _host_refused


def registered() -> int:
    with _lock:
        return len(_values)


def redact(text: str) -> str:
    with _lock:
        values = list(_values)
    for v in values:
        if v in text:
            text = text.replace(v, REDACTED)
    return text


def encodings(value: str) -> list[bytes]:
    """The forms a leak scan looks for: the value, and base64 of it."""
    raw = value.encode("utf-8")
    out = [raw]
    for enc in (base64.b64encode(raw), base64.urlsafe_b64encode(raw)):
        out += [enc, enc.rstrip(b"=")]
    return out


class RedactingStream(io.TextIOBase):
    """A text stream that passes on whole lines, redacted. A secret split
    over two writes (print writes its text, then its end) is still caught:
    nothing leaves before its newline, or ``flush()``."""

    def __init__(self, inner: TextIO) -> None:
        super().__init__()
        self.inner = inner
        self._buf = ""
        self._lock = threading.Lock()

    def writable(self) -> bool:
        return True

    def write(self, s: str) -> int:
        with self._lock:
            self._buf += s
            if "\n" in self._buf:
                head, _, self._buf = self._buf.rpartition("\n")
                self.inner.write(redact(head + "\n"))
                self.inner.flush()
        return len(s)

    def flush(self) -> None:
        with self._lock:
            if self._buf:
                self.inner.write(redact(self._buf))
                self._buf = ""
            self.inner.flush()

    def fileno(self) -> int:
        return self.inner.fileno()

    @property
    def encoding(self) -> str:  # type: ignore[override]
        return getattr(self.inner, "encoding", "utf-8")


def install_streams() -> None:
    """stdout and stderr redacted (they are the adapter's log: on gx the
    host's log, on the Mac a file the driver keeps)."""
    import sys
    for name in ("stdout", "stderr"):
        stream = getattr(sys, name)
        if not isinstance(stream, RedactingStream):
            setattr(sys, name, RedactingStream(stream))
