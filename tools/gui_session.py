# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the login UI against the real adapter and the fake
TTR API, on this machine (Phase 6).

The UI (host/gui/mock: the window, or the headless runner) is the host side
of the protocol: its stdout goes to the adapter's NX2_HOST_IN, the adapter's
NX2_HOST_OUT to its stdin. tools/drive.py starts the adapter (any transport)
and the fake API; this module relays.

    python tools/gui_session.py --ui build/gui-mac/Toontown-Rewritten-NX-gui     (make gui-mac-run)

The relay never writes what crosses it anywhere (the UI's answers to secret
prompts pass through it): the UI's log and the adapter's are the record.
"""

from __future__ import annotations

import argparse
import queue
import subprocess
import sys
import tempfile
import threading
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tools.drive import Session, Transport  # noqa: E402
from tools.fake_ttr_api import GameFixture  # noqa: E402


class Relay:
    """Lines from the UI process to the transport and back. ``guest_lines``
    keeps the guest's (they hold no secret) for the test's assertions."""

    def __init__(self, ui: "subprocess.Popen[bytes]", transport: Transport) -> None:
        self.ui, self.t = ui, transport
        self.guest_lines: list[str] = []
        self._threads = [threading.Thread(target=self._up, daemon=True),
                         threading.Thread(target=self._down, daemon=True)]
        for th in self._threads:
            th.start()

    def _up(self) -> None:          # UI -> guest
        assert self.ui.stdout is not None
        for raw in iter(self.ui.stdout.readline, b""):
            self.t.send_line(raw.decode("utf-8", "replace").rstrip("\n"))
        # The UI closed its end: so does the guest's host side.
        w = getattr(self.t, "_w", None)
        if w is not None:
            try:
                w.close()
            except OSError:
                pass

    def _down(self) -> None:        # guest -> UI
        assert self.ui.stdin is not None
        q: "queue.Queue[str | None]" = self.t.lines()
        while True:
            line = q.get()
            if line is None:
                break
            self.guest_lines.append(line)
            try:
                self.ui.stdin.write((line + "\n").encode("utf-8"))
                self.ui.stdin.flush()
            except (BrokenPipeError, OSError):
                break
        try:
            self.ui.stdin.close()
        except OSError:
            pass

    def join(self, timeout: float) -> None:
        for th in self._threads:
            th.join(timeout)


def start_ui(cmd: list[str], **kwargs: Any) -> "subprocess.Popen[bytes]":
    return subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, **kwargs)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ui", required=True, help="the UI program (Toontown-Rewritten-NX-gui)")
    ap.add_argument("--scenario", default="success", help="the fake API's scenario (success, queue, partial, ...)")
    ap.add_argument("--transport", default="local")
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="gui-session-") as tmp:
        s = Session(Path(tmp), transport=args.transport)
        try:
            s.start_fake(args.scenario, fixture=GameFixture.build())
            print("fake TTR API: type any username and password (test server, no request to TTR)",
                  file=sys.stderr)
            s.start_adapter()
            assert s._t is not None
            ui = start_ui([args.ui, "--stdio", "--data", str(s.dirs.data)])
            relay = Relay(ui, s._t)
            rc = ui.wait()
            relay.join(10)
            print(f"UI exited {rc}; adapter and UI logs were in {tmp}", file=sys.stderr)
            return rc
        finally:
            s.close()


if __name__ == "__main__":
    sys.exit(main())
