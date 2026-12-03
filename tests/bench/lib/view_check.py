# SPDX-License-Identifier: GPL-2.0-only
"""The bench's live view (gx-bench -V, runtime/host/bench_view.c; Phase 9):
a GL program under gx-bench with -V on a free port; the page, a frame (a
JPEG of the window's size) and input events are fetched as a browser does,
and the events must reach the program's input service (gx's log counts
them at the end).

    view_check.py <log> <gx-bench> [gx-bench arguments ...] -- <root> <program> [args ...]

Prints PASS or FAIL lines into the log (display.sh judges them) and exits 0
or 1. Called from tests/bench/display.sh in docker/bench-arm64.
"""

from __future__ import annotations

import re
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return int(s.getsockname()[1])


def get(url: str, timeout: float = 5) -> tuple[int, bytes, str]:
    try:
        with urllib.request.urlopen(url, timeout=timeout) as r:  # noqa: S310 (the bench's own server)
            return r.status, r.read(), r.headers.get("Content-Type", "")
    except urllib.error.HTTPError as e:
        return e.code, e.read(), ""
    except (urllib.error.URLError, OSError):
        return 0, b"", ""


def main() -> int:
    log_path, gx, rest = sys.argv[1], sys.argv[2], sys.argv[3:]
    split = rest.index("--")
    port = free_port()
    cmd = [gx, *rest[:split], "-V", str(port), "-l", log_path, *rest[split + 1:]]
    out = open(log_path, "a")
    problems: list[str] = []
    proc = subprocess.Popen(cmd, stdout=out, stderr=out)
    base = f"http://127.0.0.1:{port}"
    try:
        deadline = time.time() + 120
        status, page = 0, b""
        while time.time() < deadline and proc.poll() is None:
            status, page, _ = get(base + "/", timeout=2)
            if status == 200:
                break
            time.sleep(0.2)
        if status != 200 or b"bench view" not in page:
            problems.append(f"the page: status {status}")
        frame, ctype = b"", ""
        while time.time() < deadline and proc.poll() is None:
            status, frame, ctype = get(base + "/frame.jpg", timeout=5)
            if status == 200:
                break
            time.sleep(0.2)
        m = re.search(rb"\xff\xc0\x00\x11\x08(..)(..)", frame, re.S)
        if status != 200 or ctype != "image/jpeg" or not frame.startswith(b"\xff\xd8") or not m:
            problems.append(f"a frame: status {status}, {ctype!r}, {len(frame)} bytes")
        else:
            h, w = int.from_bytes(m.group(1), "big"), int.from_bytes(m.group(2), "big")
            if (w, h) != (1280, 720):
                problems.append(f"the frame is {w}x{h}, not the window's 1280x720")
        sent = 0
        for q in ("t=m&x=640&y=360", "t=b&b=1&d=1", "t=b&b=1&d=0", "t=k&n=a&d=1", "t=k&n=a&d=0"):
            status, _, _ = get(f"{base}/in?{q}")
            if status != 204:
                problems.append(f"/in?{q}: status {status}")
            else:
                sent += 1
        for q in ("t=k&n=no-such-key&d=1", "t=b&b=9&d=1", "t=z"):
            status, _, _ = get(f"{base}/in?{q}")
            if status != 400:
                problems.append(f"/in?{q} (refused): status {status}")
        code = proc.wait(timeout=600)
    except subprocess.TimeoutExpired:
        proc.kill()
        code = -9
        problems.append("the program did not end")
    finally:
        if proc.poll() is None:
            proc.kill()
    out.close()
    text = open(log_path, errors="replace").read()
    m = re.search(r"input (\d+) polls, (\d+) events", text)
    if not m or int(m.group(2)) < sent:
        problems.append(f"the input service took {m.group(2) if m else '?'} events of {sent} sent")
    if "view: the live view listens on port" not in text or not re.search(r"view: \d+ frames read, [1-9]", text):
        problems.append("gx's log has no live view lines")
    with open(log_path, "a") as f:
        for p in problems:
            f.write(f"[view] FAIL {p}\n")
        if not problems:
            f.write(f"[view] page, frame, {sent} input events (program exit {code})\n[view] PASS\n")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
