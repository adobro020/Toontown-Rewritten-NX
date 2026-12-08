# SPDX-License-Identifier: GPL-2.0-only
"""Tests for the deploy loop without a console: tools/deploy.sh and
tools/pull-logs.sh against a fake lftp that records what it was asked to do,
and tools/logserver.py over a loopback socket."""
from __future__ import annotations

import io
import os
import socket
import stat
import subprocess
import tempfile
import threading
import unittest
from pathlib import Path

from tools import logserver

ROOT = Path(__file__).resolve().parents[2]

FAKE_LFTP = """#!/usr/bin/env bash
# Records argv and the script on stdin; fails if FAKE_LFTP_FAIL is set.
printf '%s\\n' "$@" > "$FAKE_LFTP_DIR/argv"
cat > "$FAKE_LFTP_DIR/script"
[ -z "${FAKE_LFTP_FAIL:-}" ] || exit 1
# A pulled mirror: create the destination with one log in it.
dest=$(sed -n 's/^mirror .* "\\(.*\\)"$/\\1/p' "$FAKE_LFTP_DIR/script")
if [ -n "$dest" ]; then mkdir -p "$dest"; echo "STAGE x end rc=0" > "$dest/probe.log"; fi
exit 0
"""


class DeployTools(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        # A copy of the tools in a fake checkout, so tools/console.local and
        # build/ here never touch the real ones.
        self.root = self.tmp / "repo"
        (self.root / "tools").mkdir(parents=True)
        (self.root / "build").mkdir()
        for name in ("console-lib.sh", "deploy.sh", "pull-logs.sh", "probe_report.py"):
            src = ROOT / "tools" / name
            if src.exists():
                (self.root / "tools" / name).write_bytes(src.read_bytes())
        (self.root / "build/probe.nro").write_bytes(b"\0" * 64)
        bindir = self.tmp / "bin"
        bindir.mkdir()
        lftp = bindir / "lftp"
        lftp.write_text(FAKE_LFTP)
        lftp.chmod(lftp.stat().st_mode | stat.S_IEXEC)
        self.env = dict(os.environ, PATH=f"{bindir}:{os.environ['PATH']}",
                        FAKE_LFTP_DIR=str(self.tmp))
        for key in ("CONSOLE_IP", "CONSOLE_PORT", "CONSOLE_SD_ROOT", "SWITCH", "FTP_USER", "FTP_PASS",
                    "LOGSERVER_HOST", "LOGSERVER_PORT"):
            self.env.pop(key, None)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def run_tool(self, tool: str, *args: str, **env: str) -> subprocess.CompletedProcess[str]:
        return subprocess.run(["bash", str(self.root / "tools" / tool), *args],
                              env={**self.env, **env}, capture_output=True, text=True)

    def script(self) -> str:
        return (self.tmp / "script").read_text()

    def test_deploy_needs_an_address(self) -> None:
        run = self.run_tool("deploy.sh")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("no console address", run.stderr)

    def test_deploy_uploads_under_project_dir(self) -> None:
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", CONSOLE_PORT="1337")
        self.assertEqual(run.returncode, 0, run.stderr)
        script = self.script()
        self.assertIn("open -p 1337 192.0.2.10", script)
        self.assertIn('-o "/switch/Toontown-Rewritten-NX2/probe.nro"', script)
        for line in script.splitlines():
            if line.startswith(("put ", "mkdir ")):
                self.assertIn("/switch/Toontown-Rewritten-NX2", line, line)

    def test_switch_1_uses_its_own_folder(self) -> None:
        # The SD folder is the console's (ADR 0032): Toontown-Rewritten-NX2 on
        # a Switch 2 (the default), Toontown-Rewritten-NX on a Switch 1.
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", SWITCH="1")
        self.assertEqual(run.returncode, 0, run.stderr)
        script = self.script()
        self.assertIn('-o "/switch/Toontown-Rewritten-NX/probe.nro"', script)
        self.assertNotIn("Toontown-Rewritten-NX2", script)
        run = self.run_tool("pull-logs.sh", CONSOLE_IP="192.0.2.10", SWITCH="1")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn('mirror --verbose=1 --no-perms "/switch/Toontown-Rewritten-NX/logs"', self.script())

    def test_bad_switch_refused(self) -> None:
        for value in ("3", "0", "nx", "../x"):
            with self.subTest(value=value):
                run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", SWITCH=value)
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("SWITCH must be 1 or 2", run.stderr)

    def test_default_port_is_21(self) -> None:
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn("open -p 21 192.0.2.10", self.script())

    def test_console_local_is_read_and_cli_wins(self) -> None:
        (self.root / "tools/console.local").write_text(
            "# comment\nCONSOLE_IP=192.0.2.11\nCONSOLE_PORT=2121\n"
            "FTP_USER=u\nFTP_PASS=pw-not-in-argv\n")
        run = self.run_tool("deploy.sh")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn("open -p 2121 192.0.2.11", self.script())
        # The password goes through stdin, never the argument list.
        self.assertNotIn("pw-not-in-argv", (self.tmp / "argv").read_text())
        self.assertNotIn("pw-not-in-argv", run.stdout + run.stderr)
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.12", CONSOLE_PORT="21")
        self.assertIn("open -p 21 192.0.2.12", self.script())

    def test_console_local_is_not_executed(self) -> None:
        marker = self.tmp / "pwned"
        (self.root / "tools/console.local").write_text(f"CONSOLE_IP=192.0.2.10\n$(touch {marker})\n")
        run = self.run_tool("deploy.sh")
        self.assertNotEqual(run.returncode, 0)
        self.assertFalse(marker.exists())

    def test_remote_paths_cannot_escape(self) -> None:
        for rel in ("../evil.nro", "a/../../b", "/abs", "x y", "data/./x", "a//b"):
            with self.subTest(rel=rel):
                run = self.run_tool("deploy.sh", f"build/probe.nro:{rel}",
                                    CONSOLE_IP="192.0.2.10")
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("refusing remote path", run.stderr)

    def test_bad_address_and_port_refused(self) -> None:
        for ip, port in (("console.local", "21"), ("192.0.2.10", "0"), ("192.0.2.10", "70000")):
            with self.subTest(ip=ip, port=port):
                run = self.run_tool("deploy.sh", CONSOLE_IP=ip, CONSOLE_PORT=port)
                self.assertNotEqual(run.returncode, 0)

    def test_failed_connection_explains_and_does_not_loop(self) -> None:
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", FAKE_LFTP_FAIL="1")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Sphaira", run.stderr)
        self.assertIn("not retrying", run.stderr)

    def test_sphaira_sd_mount(self) -> None:
        # Sphaira shows the SD card as /sdmc:/ beside the system's storages.
        (self.root / "tools/console.local").write_text(
            "CONSOLE_IP=192.0.2.10\nCONSOLE_PORT=5000\nCONSOLE_SD_ROOT=/sdmc:\n")
        run = self.run_tool("deploy.sh")
        self.assertEqual(run.returncode, 0, run.stderr)
        script = self.script()
        self.assertIn('-o "/sdmc:/switch/Toontown-Rewritten-NX2/probe.nro"', script)
        for line in script.splitlines():
            if line.startswith(("put ", "mkdir ")):
                self.assertIn("/sdmc:/switch/Toontown-Rewritten-NX2", line, line)
        run = self.run_tool("pull-logs.sh")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn('mirror --verbose=1 --no-perms "/sdmc:/switch/Toontown-Rewritten-NX2/logs"', self.script())

    def test_other_storages_refused(self) -> None:
        for root in ("/bis_system:", "/bis_user:", "/sdmc:/..", "/", "sdmc:", "/album_sd:"):
            with self.subTest(root=root):
                run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", CONSOLE_SD_ROOT=root)
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("CONSOLE_SD_ROOT must be", run.stderr)

    def test_logsink_conf_written_when_asked(self) -> None:
        run = self.run_tool("deploy.sh", CONSOLE_IP="192.0.2.10", LOGSERVER_HOST="192.0.2.20")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertIn('-o "/switch/Toontown-Rewritten-NX2/data/logsink.conf"', self.script())

    def test_pull_logs_mirrors_only_the_logs_dir(self) -> None:
        run = self.run_tool("pull-logs.sh", CONSOLE_IP="192.0.2.10", CONSOLE_PORT="1337")
        self.assertEqual(run.returncode, 0, run.stderr)
        script = self.script()
        self.assertIn('mirror --verbose=1 --no-perms "/switch/Toontown-Rewritten-NX2/logs"', script)
        # Nothing is deleted or uploaded on the console. "-R " with its space:
        # the folder's own name ("Toontown-Rewritten-NX") holds a bare "-R".
        for word in ("rm ", "put ", "mrm", "--delete", "-R ", "--reverse"):
            self.assertNotIn(word, script)
        latest = self.root / "build/console-logs/latest/probe.log"
        self.assertTrue(latest.exists())


class LogServer(unittest.TestCase):
    def test_prints_lines_split_across_packets(self) -> None:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as srv:
            srv.bind(("127.0.0.1", 0))
            srv.listen(1)
            out, copy = io.StringIO(), io.StringIO()
            t = threading.Thread(target=logserver.serve, args=(srv, out, copy, True))
            t.start()
            with socket.create_connection(srv.getsockname()) as c:
                c.sendall(b"[    1.000] STAGE probe.jit beg")
                c.sendall(b"in\n[    1.010] second line\npartial")
            t.join(5)
            self.assertFalse(t.is_alive())
        text = out.getvalue()
        self.assertIn("[    1.000] STAGE probe.jit begin\n", text)
        self.assertIn("second line\n", text)
        self.assertIn("partial\n", text)
        self.assertEqual(copy.getvalue().count("\n"), 3)


if __name__ == "__main__":
    unittest.main()
