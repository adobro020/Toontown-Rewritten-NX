# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the Phase 9 rehearsal on the bench. The whole start
with the real game, as the console runs it, with the person at the Mac:

    make bench-play                     (MODE=nx2like by default; or plain)

- the login UI in a window on the Mac (host/gui/mock, the console's screens);
- the adapter and the unmodified launcher in the guest root under gx-bench,
  in docker/bench-arm64, talking to TTR's real servers: the person types
  their own username and password into the UI, as they would on the console
  (CLAUDE.md: nobody else does, and nothing automated logs in);
- the launcher's patcher keeping the game in a Docker volume (VM-local, for
  speed; never in the repository: rule 1);
- the handoff to our Box64 and TTREngine, whose window appears in a browser
  at http://127.0.0.1:8099/ (gx-bench -V, runtime/host/bench_view.c), with
  the browser's keyboard and mouse going back to the game.

The run sheet is docs/hardware/phase-09-bench-run.md. Logs: build/bench-play/
logs/gx.log (the host log, redacted as on the console) and the UI's log.

The relay never writes what crosses it anywhere: the UI's answers to the
password prompt pass through it.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GUEST_PY = "/opt/python/bin/python3.12"
GUEST_ADAPTER = "/opt/Toontown-Rewritten-NX/adapter/nx2_launcher.py"
CONTAINER = "Toontown-Rewritten-NX-bench-play"


def copy_lines(src: "object", dst: "object") -> None:
    """Protocol lines from one pipe to the other until either end closes."""
    for raw in iter(src.readline, b""):  # type: ignore[attr-defined]
        try:
            dst.write(raw)  # type: ignore[attr-defined]
            dst.flush()  # type: ignore[attr-defined]
        except (BrokenPipeError, OSError):
            break
    try:
        dst.close()  # type: ignore[attr-defined]
    except OSError:
        pass


def docker(*args: str, check: bool = True) -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(["docker", *args], check=check, stdout=subprocess.DEVNULL,
                          stderr=None if check else subprocess.DEVNULL)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--image", required=True, help="the docker/bench-arm64 image (the Makefile's BENCH_IMAGE)")
    ap.add_argument("--ui", required=True, help="the UI program (build/gui-mac/Toontown-Rewritten-NX-gui)")
    ap.add_argument("--mode", choices=["nx2like", "plain"], default="nx2like")
    ap.add_argument("--game", default="Toontown-Rewritten-NX-p9game",
                    help="the install folder: a Docker volume name (default) or an absolute host path")
    ap.add_argument("--box64", choices=["recompiler", "interpreter"], default="recompiler",
                    help="Box64's profile: the recompiler (as on the console) or the interpreter only "
                         "(/etc/box64-interpreter.box64rc), to tell a recompiler fault from the rest")
    ap.add_argument("--port", type=int, default=8099, help="the live view's port on the Mac's 127.0.0.1")
    ap.add_argument("--dir", default=str(ROOT / "build" / "bench-play"),
                    help="data/, cache/ and logs/ of the run (default build/bench-play)")
    args = ap.parse_args()

    gx, image = ROOT / "build" / "bench" / "gx-bench", ROOT / "build" / "rootfs" / "rootfs.ext4"
    for f in (gx, image, Path(args.ui)):
        if not f.exists():
            print(f"bench_play: no {f} (make bench-build rootfs gui-mac)", file=sys.stderr)
            return 2
    run = Path(args.dir).resolve()
    try:
        rel = run.relative_to(ROOT)
    except ValueError:
        print("bench_play: --dir must be inside the repository (it is mounted at /work)", file=sys.stderr)
        return 2
    for d in ("data", "cache", "logs"):
        (run / d).mkdir(parents=True, exist_ok=True)
    uid, gid = os.getuid(), os.getgid()
    if not args.game.startswith("/"):
        # A named volume is root's when made: the run is the user's.
        docker("volume", "create", args.game)
        docker("run", "--rm", "-v", f"{args.game}:/game", args.image, "chown", f"{uid}:{gid}", "/game")
    docker("rm", "-f", CONTAINER, check=False)

    work = f"/work/{rel.as_posix()}"
    cmd = ["docker", "run", "--rm", "-i", "--name", CONTAINER, "--user", f"{uid}:{gid}",
           "-v", f"{ROOT}:/work", "-w", "/work", "-v", f"{args.game}:/game", "-e", "HOME=/tmp",
           "-p", f"127.0.0.1:{args.port}:{args.port}", args.image,
           "build/bench/gx-bench", *(["-x"] if args.mode == "nx2like" else []), "-n", "-P", "-R",
           "-V", str(args.port),
           "-m", f"{work}/data:/mnt/data", "-m", "/game:/mnt/game", "-m", f"{work}/cache:/mnt/cache",
           "-l", f"{work}/logs/gx.log",
           "-e", "NX2_ENGINE_EXEC=/usr/bin/box64", "-e", "NX2_GAME=/mnt/game",
           # The adapter's environment goes to the engine whole (execve), so
           # Box64 reads its profile from here.
           *(["-e", "BOX64_RCFILE=/etc/box64-interpreter.box64rc"] if args.box64 == "interpreter" else []),
           "build/rootfs/rootfs.ext4", GUEST_PY, GUEST_ADAPTER]
    guest = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    ui = subprocess.Popen([args.ui, "--stdio", "--data", str(run / "data")],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    assert guest.stdin and guest.stdout and ui.stdin and ui.stdout
    threads = [threading.Thread(target=copy_lines, args=(ui.stdout, guest.stdin), daemon=True),
               threading.Thread(target=copy_lines, args=(guest.stdout, ui.stdin), daemon=True)]
    for t in threads:
        t.start()
    print(f"bench_play: {args.mode}, Box64 {args.box64}; log in with the UI window (your own account, typed by you).\n"
          f"bench_play: after the update the game's window is at http://127.0.0.1:{args.port}/\n"
          f"bench_play: the host log is {run / 'logs' / 'gx.log'}", file=sys.stderr)
    try:
        rc = guest.wait()
        print(f"bench_play: the runtime exited {rc}", file=sys.stderr)
        try:
            ui.wait(timeout=30)
        except subprocess.TimeoutExpired:
            ui.terminate()
    except KeyboardInterrupt:
        # Docker passes the interrupt on to gx-bench, which logs its budgets
        # and counts and exits; only if it does not is the container killed.
        print("bench_play: stopping (the runtime writes its report first)", file=sys.stderr)
        try:
            guest.wait(timeout=15)
        except (subprocess.TimeoutExpired, KeyboardInterrupt):
            docker("kill", CONTAINER, check=False)
        ui.terminate()
        rc = 130
    docker("rm", "-f", CONTAINER, check=False)
    return rc


if __name__ == "__main__":
    sys.exit(main())
