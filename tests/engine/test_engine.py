# SPDX-License-Identifier: GPL-2.0-only
"""The whole start, through to the game (Phase 9), on the bench: the
adapter in the guest root under gx-bench, the unmodified launcher against
the fake TTR API, its patcher installing a game whose TTREngine is the
x86-64 stand-in (tests/guest/x86_64/engine-stub.c), and the handoff that
execs our Box64 with it, in the interpreter's place. The stand-in opens a
GLX window, shows frames, connects to a stub game server and sends the play
cookie, and prints and logs the token the server answers, as TTREngine does.

The cookie test (work item 7): with a known fake cookie against the stub
game server, neither the cookie nor the token appears in any file under
logs/, data/, cache/ or the install folder, nor in any line sent to the log
server. With it: the game log switch (ADR 0019), the engine's logs/ in
memory (ADR 0018), the card's file modes (nx2-like mode), and the
last-session record's stages.

Runs with NX2_DRIVE_TRANSPORT=gx-plain or gx-nx2like (tests/bench/engine.sh,
in docker/bench-arm64 after make bench-build rootfs x86-tests); skipped
elsewhere.
"""
from __future__ import annotations

import json
import os
import secrets
import socket
import threading
from collections.abc import Iterator
from pathlib import Path

import pytest

from tools.drive import ROOT, Session
from tools.fake_ttr_api import GameFixture

TRANSPORT = os.environ.get("NX2_DRIVE_TRANSPORT", "local")
ENGINE_STUB = ROOT / "build" / "x86_64" / "engine-stub"
GUEST_ADDRESS = "10.0.2.2"   # the container's loopback, from the guest (gx's NAT)

pytestmark = pytest.mark.skipif(not TRANSPORT.startswith("gx-"),
                                reason="the engine runs under gx-bench (tests/bench/engine.sh)")


class GameServer:
    """A stub game server: reads "COOKIE <cookie>", answers "TOKEN <token>"
    with a token made for the connection, as TTR's issues one."""

    def __init__(self) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.port = self.sock.getsockname()[1]
        self.cookies: list[str] = []
        self.tokens: list[str] = []
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self) -> None:
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            with conn:
                data = b""
                while not data.endswith(b"\n") and len(data) < 4096:
                    piece = conn.recv(4096)
                    if not piece:
                        break
                    data += piece
                line = data.decode(errors="replace").strip()
                if line.startswith("COOKIE "):
                    self.cookies.append(line[7:])
                    token = f"nx2-game-token-{secrets.token_hex(12)}"
                    self.tokens.append(token)
                    conn.sendall(f"TOKEN {token}\n".encode())

    def close(self) -> None:
        self.sock.close()


class LogServer:
    """tools/logserver.py's part: every byte the host's TCP sink sends."""

    def __init__(self) -> None:
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.port = self.sock.getsockname()[1]
        self.data = b""
        self.connections = 0
        self._lock = threading.Lock()
        threading.Thread(target=self._serve, daemon=True).start()

    def _serve(self) -> None:
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            self.connections += 1
            threading.Thread(target=self._read, args=(conn,), daemon=True).start()

    def _read(self, conn: socket.socket) -> None:
        with conn:
            while True:
                piece = conn.recv(65536)
                if not piece:
                    return
                with self._lock:
                    self.data += piece

    def text(self) -> str:
        with self._lock:
            return self.data.decode(errors="replace")

    def close(self) -> None:
        self.sock.close()


@pytest.fixture
def engine_run(tmp_path: Path) -> Iterator[tuple[Session, GameServer, LogServer, GameFixture]]:
    if not ENGINE_STUB.exists():
        pytest.fail(f"no {ENGINE_STUB} (make x86-tests)")
    game_server, log_server = GameServer(), LogServer()
    session = Session(tmp_path / "run", transport=TRANSPORT,
                      timeout=float(os.environ.get("NX2_DRIVE_TIMEOUT", "600")))
    fixture = GameFixture.build(engine=ENGINE_STUB.read_bytes())
    session.start_fake("success", fixture=fixture, gameserver=f"{GUEST_ADDRESS}:{game_server.port}")
    try:
        yield session, game_server, log_server, fixture
    finally:
        session.close()
        game_server.close()
        log_server.close()


def play(session: Session, log_server: LogServer, password: str) -> int:
    """One start: log in, update, hand over; the engine's exit code."""
    d = session.start_adapter(env={"NX2_ENGINE_EXEC": "/usr/bin/box64"},
                              gx_args=["-R", "-S", f"127.0.0.1:{log_server.port}"])
    d.expect("hello")
    d.expect("ready")
    d.command("play")
    d.answer(d.expect("prompt", purpose="username", kind="text"), "fixture-user")
    d.answer(d.expect("prompt", purpose="password", kind="secret"), password)
    h = d.expect("handoff")
    assert h["exec"] == "/usr/bin/box64" and h["engine"] == "/mnt/game/TTREngine", h
    d.answer(h, True)
    code = d.until_exit()
    session.stop_adapter()
    return code


def record(session: Session) -> dict:
    return json.loads((session.dirs.data / "last-session.json").read_text())


def test_engine_start_cookie_and_game_log(engine_run: tuple[Session, GameServer, LogServer, GameFixture]) -> None:
    session, game_server, log_server, _ = engine_run
    password = f"fixture-password-{secrets.token_hex(6)}"
    session.secrets.append(password)
    gx_log = session.dirs.logs / "gx.log"

    # 1. The game log off (Settings, "Keep the game's log" turned off).
    (session.dirs.data / "ui.json").write_text('{"notice":1,"game_log":false}\n')
    assert play(session, log_server, password) == 0, gx_log.read_text()[-3000:]
    assert game_server.cookies == [session.fake.cookie], "the engine sent the play cookie"
    first = gx_log.read_text()
    assert "gx: the engine starts; its output is not kept (game log off)" in first
    assert "line(s) of the engine's output not kept (game log off)" in first
    assert "Using gameServer from launcher" not in first, "an engine line reached the log"
    assert "[game log " not in first, "the engine's log file is copied only with the game log on"
    assert "/mnt/game/logs in memory (tmpfs" in first
    rec = record(session)
    assert rec["ended"] is True and rec["exit"] == 0, rec
    assert list(rec["stages"]) == ["start", "login", "patch", "handoff", "window", "frame", "network"], rec
    s = rec["stages"]
    assert s["start"] <= s["login"] <= s["patch"] <= s["handoff"] <= s["window"] <= s["frame"], s
    # The card's modes (nx2-like: the console's): the launcher's chmod did
    # not reach the file, and Box64 ran it all the same (cardfs.h, ADR 0018).
    mode = (session.game / "TTREngine").stat().st_mode
    if TRANSPORT == "gx-nx2like":
        assert mode & 0o111 == 0, oct(mode)
    else:
        assert mode & 0o111, oct(mode)

    # 2. The game log on (no ui.json: the default, ADR 0019): the engine's
    # lines in the log, its token redacted; the previous session read at start.
    (session.dirs.data / "ui.json").unlink()
    session.fake.replay()
    assert play(session, log_server, password) == 0
    assert len(game_server.cookies) == 2 and game_server.cookies[1] == session.fake.cookie
    second = gx_log.read_text()[len(first):]
    assert 'gx: the previous session ended after "network"' in second, second[:2000]
    assert "goes to the log (game log on)" in second
    assert f"[1] Using gameServer from launcher: {GUEST_ADDRESS}:{game_server.port}" in second
    assert "[1] Successful login: [REDACTED]" in second, "the engine's token line, redacted"
    assert "engine-stub: TTR_GAMESERVER present, TTR_PLAYCOOKIE present" in second
    # The engine's own log file, copied after the exit through the filter
    # (enginelogs_dump): its traceback there, its token and the cookie not.
    assert "STAGE engine-log end rc=1" in second, second[-3000:]
    assert "gx: the game's log stub-engine.log: " in second
    assert "[game log stub-engine.log] Successful login: [REDACTED]" in second
    assert "[game log stub-engine.log] engine-stub: connected with the play cookie [REDACTED]" in second
    assert "[game log stub-engine.log] RuntimeError: engine-stub: a test exception for the log copy" in second
    assert session.fake.cookie not in second
    # A line per connection (gx patch 0020): the launcher's login over TLS,
    # by its server name; the engine's to the game server, where and how it
    # ended. And the console's clock against the login server's.
    assert "gx: nat: tcp " in second and " (www.toontownrewritten.com): " in second, second[-3000:]
    assert " (TLS: " in second
    assert f": to {GUEST_ADDRESS}:{game_server.port}\n" in second
    assert "nx2-adapter: clock: the login server says " in second
    # Where the guests look for certificates (gx patch 0021): the launcher's
    # test CA here (REQUESTS_CA_BUNDLE), not CPython's own files.
    assert "gx: certificates: open " in second and "ca.pem: found" in second, second[-3000:]
    assert "gx: certificates: stat /opt/python/" not in second

    # The engine's own log went to memory: nothing in game/logs on the card.
    assert not list((session.game / "logs").glob("*")), list((session.game / "logs").glob("*"))
    # The cookie test: the cookie, the tokens, the password: in no file of
    # logs/, data/, cache/ or the install folder, in no line the log server
    # got (plain or base64).
    leaks = session.scan(extra=game_server.tokens)
    assert not leaks, leaks
    assert log_server.connections >= 2 and "gx: last-session record" in log_server.text()
    sent = log_server.text()
    for value in [*session.secrets, *game_server.tokens]:
        assert value not in sent, "a secret reached the log server"
    assert "Successful login: [REDACTED]" in sent
    # Nothing the engine needed was missing (work item 3).
    for bad in ("not found in lib", "Unsupported Syscall", "Unimplemented"):
        assert bad not in first + second, bad
