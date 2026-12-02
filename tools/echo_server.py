#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""TCP echo server for the x86-64 sockets test (Phase 7).

    python3 tools/echo_server.py [--bind ADDR] [--port N] --advertise HOST
                                 [--stage DIR] [--list NAME]

Echoes every byte back on every connection, one thread per connection,
until stopped. Writes ``HOST:PORT`` (the address the guest should use) to
``DIR/data/nx2-test/echo.txt`` when ``--stage`` is given, and the list name
to ``DIR/data/nx2-test/list.txt`` with ``--list`` (the console then runs
/etc/console-NAME.txt: runtime/ext/runlist.c). The bench runs it in the
container (the guest reaches it at 10.0.2.2 through gx's NAT); the console
run on the Mac (``make box64-console``). Nothing but bytes it was sent ever
leaves it, and it reads nothing from disk.
"""
from __future__ import annotations

import argparse
import socketserver
import sys
from pathlib import Path


class _Echo(socketserver.BaseRequestHandler):
    def handle(self) -> None:
        total = 0
        while True:
            data = self.request.recv(65536)
            if not data:
                break
            self.request.sendall(data)
            total += len(data)
        print(f"echo: {self.client_address[0]} sent and got back {total} bytes", flush=True)


class _Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    # macOS resets connections past a small backlog (Phase 4's finding).
    request_queue_size = 64


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--bind", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--advertise", required=True, help="the host name or address the guest uses")
    ap.add_argument("--stage", type=Path, help="write data/nx2-test/echo.txt under this folder")
    ap.add_argument("--list", help="also write data/nx2-test/list.txt naming this list")
    args = ap.parse_args(argv)

    with _Server((args.bind, args.port), _Echo) as srv:
        port = srv.server_address[1]
        if args.stage:
            d = args.stage / "data" / "nx2-test"
            d.mkdir(parents=True, exist_ok=True)
            (d / "echo.txt").write_text(f"{args.advertise}:{port}\n")
            if args.list:
                (d / "list.txt").write_text(args.list + "\n")
        print(f"echo: listening on {args.bind}:{port}, advertised as {args.advertise}:{port}", flush=True)
        try:
            srv.serve_forever()
        except KeyboardInterrupt:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
