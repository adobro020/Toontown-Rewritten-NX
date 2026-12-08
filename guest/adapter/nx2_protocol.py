# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the guest's end of the launcher protocol, version 1
(docs/protocol.md).

Newline-delimited JSON over two descriptors the host gives the guest:
``NX2_HOST_IN`` (host to guest; 3 on gx) and ``NX2_HOST_OUT`` (guest to host;
4 on gx, runtime/ext/hostpipes.c). Neither is close-on-exec: the engine
started by ``execve`` inherits them (the test stub engine reports on the
second).

One reader thread takes every line the host sends. Answers wake the prompt
that waits for them (by id); commands go to a queue the adapter's main loop
takes from. Everything the guest sends passes the redaction filter
(``nx2_secrets``) on the way out. Lines the host sends are never logged:
they carry the answers to secret prompts.
"""

from __future__ import annotations

import json
import os
import queue
import threading
from dataclasses import dataclass
from typing import Any, BinaryIO

import nx2_secrets

VERSION = 1
# The host's pipe reader passes on lines of at most this many bytes
# (runtime/ext/hostpipes.c); longer texts are cut before they are sent.
MAX_LINE = 16384
MAX_TEXT = 4096


class Cancelled(BaseException):
    """The host answered a prompt with ``cancel``. A BaseException: the
    launcher's ``except Exception`` blocks (helper.retry) must not swallow
    it; it unwinds to the command that asked."""


class HostGone(BaseException):
    """The host closed its end: nobody is left to answer."""


@dataclass
class Answer:
    id: int
    value: Any
    cancel: bool


class Channel:
    def __init__(self, inp: BinaryIO, out: BinaryIO) -> None:
        self._in = inp
        self._out = out
        self._send_lock = threading.Lock()
        self._next_id = 0
        self._waiting: dict[int, "queue.Queue[Answer | None]"] = {}
        self._wait_lock = threading.Lock()
        self._secret_ids: set[int] = set()
        self.commands: "queue.Queue[dict[str, Any] | None]" = queue.Queue()
        self.closed = threading.Event()
        self._reader = threading.Thread(target=self._read, name="nx2-protocol", daemon=True)

    @classmethod
    def from_environment(cls) -> "Channel":
        fd_in = int(os.environ.get("NX2_HOST_IN", "3"))
        fd_out = int(os.environ.get("NX2_HOST_OUT", "4"))
        # closefd=False: the descriptors stay open for the engine (execve).
        return cls(os.fdopen(fd_in, "rb", buffering=0, closefd=False),
                   os.fdopen(fd_out, "wb", buffering=0, closefd=False))

    def start(self) -> None:
        self._reader.start()

    # -- sending -----------------------------------------------------------
    def send(self, msg: dict[str, Any]) -> None:
        line = nx2_secrets.redact(json.dumps(msg, ensure_ascii=False, separators=(",", ":")))
        data = (line + "\n").encode("utf-8")
        if len(data) > MAX_LINE:
            raise ValueError(f"protocol line of {len(data)} bytes, over {MAX_LINE}")
        with self._send_lock:
            try:
                self._out.write(data)
                self._out.flush()
            except (BrokenPipeError, OSError):
                self.closed.set()

    def new_id(self) -> int:
        with self._wait_lock:
            self._next_id += 1
            return self._next_id

    def ask(self, msg: dict[str, Any], secret: bool = False) -> Answer:
        """Sends ``msg`` (a prompt or handoff, given an ``id``) and waits for
        the host's answer to that id. ``secret``: the answer is registered
        with the redaction filter by the reader, before anything else sees
        it."""
        ident = self.new_id()
        box: "queue.Queue[Answer | None]" = queue.Queue(maxsize=1)
        with self._wait_lock:
            self._waiting[ident] = box
            if secret:
                self._secret_ids.add(ident)
        try:
            self.send({**msg, "id": ident})
            answer = box.get()
        finally:
            with self._wait_lock:
                self._waiting.pop(ident, None)
                self._secret_ids.discard(ident)
        if answer is None:
            raise HostGone("the host closed the protocol")
        return answer

    # -- receiving ---------------------------------------------------------
    def _read(self) -> None:
        buf = b""
        try:
            while True:
                chunk = self._in.read(4096)
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    self._dispatch(line)
                if len(buf) > MAX_LINE:
                    buf = b""
                    self.send({"type": "status", "severity": "warn",
                               "text": "protocol: a line from the host was too long; dropped"})
        except OSError:
            pass
        self.closed.set()
        with self._wait_lock:
            for box in self._waiting.values():
                box.put(None)
        self.commands.put(None)

    def _dispatch(self, raw: bytes) -> None:
        if not raw.strip():
            return
        try:
            msg = json.loads(raw.decode("utf-8"))
            if not isinstance(msg, dict):
                raise ValueError("not an object")
        except (ValueError, UnicodeDecodeError):
            self.send({"type": "status", "severity": "warn",
                       "text": "protocol: a line from the host is not a JSON object; ignored"})
            return
        kind = msg.get("type")
        if kind == "answer":
            ident = msg.get("id")
            with self._wait_lock:
                box = self._waiting.get(ident) if isinstance(ident, int) else None
                secret = ident in self._secret_ids
            if secret:
                nx2_secrets.register(msg.get("value"))
            if box is None:
                self.send({"type": "status", "severity": "warn",
                           "text": f"protocol: answer to {ident!r}, which is not asked"})
                return
            box.put(Answer(ident, msg.get("value"), bool(msg.get("cancel"))))
        elif kind == "command":
            self.commands.put(msg)
        else:
            self.send({"type": "status", "severity": "warn",
                       "text": f"protocol: unknown message type {kind!r}; ignored"})


def clip(text: str) -> str:
    return text if len(text) <= MAX_TEXT else text[:MAX_TEXT - 1] + "…"
