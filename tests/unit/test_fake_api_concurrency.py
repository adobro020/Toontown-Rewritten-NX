# SPDX-License-Identifier: GPL-2.0-only
"""The fake TTR API takes many TLS connections at once (Phase 4 console run:
the guest's eight downloads at once got one "connection reset by peer").

socketserver's listen backlog is 5. Linux drops connections past it and the
client tries again; macOS, where the fake API runs for the console, resets
them. The test makes 32 at once, as eight downloads with retries could."""

from __future__ import annotations

import socket
import ssl
import threading
from pathlib import Path

from tools.fake_ttr_api.server import LOGIN_HOST, FakeTTR

AT_ONCE = 32


def test_many_tls_connections_at_once(tmp_path: Path) -> None:
    with FakeTTR(tmp_path) as fake:
        ctx = ssl.create_default_context(cafile=str(fake.certs.ca_pem))
        go = threading.Event()
        results: list[str] = []
        lock = threading.Lock()

        def one() -> None:
            go.wait()
            try:
                with socket.create_connection(("127.0.0.1", fake.port), timeout=20) as raw:
                    with ctx.wrap_socket(raw, server_hostname=LOGIN_HOST) as tls:
                        tls.sendall(f"GET /api/mirrors HTTP/1.1\r\nHost: {LOGIN_HOST}\r\n"
                                    "Connection: close\r\n\r\n".encode())
                        result = "ok" if tls.recv(16).startswith(b"HTTP/1.1 200") else "bad"
            except OSError as e:
                result = type(e).__name__
            with lock:
                results.append(result)

        threads = [threading.Thread(target=one) for _ in range(AT_ONCE)]
        for t in threads:
            t.start()
        go.set()
        for t in threads:
            t.join()
    assert results.count("ok") == AT_ONCE, sorted(results)
