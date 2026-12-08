#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Prints the log lines that the console streams to the Mac.

The console's log library (host/platform/log.c) has an optional TCP sink:
when sdmc:/switch/Toontown-Rewritten-NX/data/logsink.conf names this Mac (tools/deploy.sh
writes it from LOGSERVER_HOST in tools/console.local), every filtered line
also comes here. Lines are redacted on the console before they are sent;
this server only prints them, and copies them to a file under
build/console-logs/ if --out is given.

    python3 tools/logserver.py [--bind 0.0.0.0] [--port 28771] [--out FILE]
    make logserver

It accepts one connection at a time and keeps serving after a disconnect
(the console's process ends at the end of every probe run).
"""
from __future__ import annotations

import argparse
import datetime as _dt
import socket
import sys
from pathlib import Path
from typing import TextIO

DEFAULT_PORT = 28771


def serve(sock: socket.socket, out: TextIO, copy: TextIO | None,
          once: bool = False) -> None:
    while True:
        conn, (host, port) = sock.accept()
        stamp = _dt.datetime.now().strftime("%H:%M:%S")
        print(f"--- {stamp} console connected from {host}:{port}", file=out, flush=True)
        pending = b""
        with conn:
            while True:
                data = conn.recv(65536)
                if not data:
                    break
                pending += data
                *lines, pending = pending.split(b"\n")
                for raw in lines:
                    line = raw.decode("utf-8", "replace")
                    print(line, file=out, flush=True)
                    if copy:
                        copy.write(line + "\n")
                        copy.flush()
        if pending:
            line = pending.decode("utf-8", "replace")
            print(line, file=out, flush=True)
            if copy:
                copy.write(line + "\n")
        stamp = _dt.datetime.now().strftime("%H:%M:%S")
        print(f"--- {stamp} console disconnected", file=out, flush=True)
        if once:
            return


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--bind", default="0.0.0.0",
                    help="address to listen on (default: every interface, so the console can reach it)")
    ap.add_argument("--port", type=int, default=DEFAULT_PORT)
    ap.add_argument("--out", type=Path, help="also append the lines to this file")
    ap.add_argument("--once", action="store_true", help="exit after one connection")
    args = ap.parse_args(argv)

    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind((args.bind, args.port))
        sock.listen(1)
        print(f"logserver: listening on {args.bind}:{sock.getsockname()[1]} (Ctrl-C to stop)",
              flush=True)
        copy = None
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            copy = args.out.open("a", encoding="utf-8")
        try:
            serve(sock, sys.stdout, copy, once=args.once)
        except KeyboardInterrupt:
            pass
        finally:
            if copy:
                copy.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
