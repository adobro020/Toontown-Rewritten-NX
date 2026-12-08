#!/usr/bin/env python3.12
# SPDX-License-Identifier: GPL-2.0-only
"""The human's logged-in reference run (docs/recon/human-run.md).

Runs the **unmodified** launcher (``Launcher().prepare_login()``) inside
docker/bench-arm64. The human types their own username, password and any
token at the launcher's own prompts; this script never sees them except as
the launcher holds them in memory. Only three things are adapted from
outside, as Phase 5's adapter will do:

* ``helper.get_launcher_path`` points at a scratch directory inside the
  container, with account storage and the OS keyring off, so nothing about
  the account is written to disk;
* the install directory is a copy of ``ref/game`` inside the container;
* the final ``subprocess.Popen``/``run`` (launcher.py:284-288) starts
  ``box64 TTREngine`` instead, optionally under ``strace -f -c``, with Mesa's
  frame counter dumped to a file, and samples thread count, memory and CPU.

When the game exits, every output file is searched for the play cookie and
each occurrence is replaced with ``[REDACTED-COOKIE]`` (CLAUDE.md rule 4);
the number of replacements is printed, never the value. Output:
``build/human-run/<mode>/`` (git-ignored).
"""

from __future__ import annotations

import argparse
import json
import re
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LAUNCHER_DIR = ROOT / "third_party" / "Simple-TTR-Launcher"
STAGE = ROOT / "build" / "box64-bench" / "stage"
BOX64 = ROOT / "build" / "box64-bench" / "box64"
REDACTED = b"[REDACTED-COOKIE]"
# Our Box64 (box64/build.sh, make box64-gx): the patch series gx runs, as a
# plain Linux program. Its staged-JIT client falls back to a local model
# when there is no gx (box64/patches/0005), so it runs here unchanged.
OUR_BOX64 = ROOT / "box64" / "build" / "gx" / "box64"
OUR_STAGE = ROOT / "box64" / "build" / "stage"
OUR_RC = ROOT / "box64" / "box64rc"
# The environment gx gives the launcher, which the adapter passes to the
# engine whole (runtime/ext/guestenv.c, guest/adapter/nx2_shims.py
# _handoff, tools/bench_play.py). The /mnt/... folders are made under a
# scratch folder here; the other values are the runtime's own.
NX2_ENV = {
    "PATH": "/opt/python/bin:/usr/bin:/bin",
    "LD_LIBRARY_PATH": "/lib:/usr/lib",
    "HOME": "/mnt/data/home",
    "TMPDIR": "/mnt/cache/tmp",
    "XDG_CONFIG_HOME": "/mnt/data/config",
    "XDG_DATA_HOME": "/mnt/data/share",
    "XDG_STATE_HOME": "/mnt/data/state",
    "XDG_CACHE_HOME": "/mnt/cache/xdg",
    "LANG": "C.UTF-8",
    "PYTHONDONTWRITEBYTECODE": "1",
    "NX2_DATA": "/mnt/data",
    "NX2_CACHE": "/mnt/cache",
    "NX2_GAME": "/mnt/game",
    "NX2_HOST_IN": "3",
    "NX2_HOST_OUT": "4",
    "NX2_ENGINE_EXEC": "/usr/bin/box64",
}


def newest_engine_pid() -> int | None:
    """The newest process whose name is TTREngine, read from /proc."""
    best = None
    for entry in Path("/proc").iterdir():
        if not entry.name.isdigit():
            continue
        try:
            if (entry / "comm").read_text().strip() == "TTREngine":
                best = max(best or 0, int(entry.name))
        except OSError:
            continue
    return best


def sample(pid_holder: dict[str, int], out: Path, stop: threading.Event) -> None:
    clk = os.sysconf("SC_CLK_TCK")
    start = time.monotonic()
    with out.open("w") as f:
        f.write("t_s threads vmrss_kb vmhwm_kb utime_s stime_s\n")
        while not stop.wait(5):
            pid = pid_holder.get("engine")
            if not pid:
                continue
            try:
                # Not subprocess/pgrep: main() replaces subprocess.run with
                # start_engine, which made every sample fail in the first
                # human runs. Box64 renames its process to TTREngine.
                pid = newest_engine_pid() or pid
                status = Path(f"/proc/{pid}/status").read_text()
                stat = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
            except (OSError, ValueError):
                continue
            fields = dict(line.split(":", 1) for line in status.splitlines() if ":" in line)
            f.write(f"{time.monotonic() - start:.0f} {fields['Threads'].strip()} "
                    f"{fields['VmRSS'].split()[0]} {fields['VmHWM'].split()[0]} "
                    f"{int(stat[11]) / clk:.2f} {int(stat[12]) / clk:.2f}\n")
            f.flush()


# The engine's own log prints a login token after "Successful login: "
# (seen in the first human runs). It is not the play cookie, so it is
# scrubbed by pattern (CLAUDE.md rule 4).
LOGIN_TOKEN_RE = re.compile(rb"(Successful login: )(?!\[REDACTED)\S+")
REDACTED_TOKEN = rb"\1[REDACTED-LOGIN-TOKEN]"


def scrub(directory: Path, secret: str) -> int:
    """Redact the cookie and the engine's login token under ``directory``.

    Returns the number of replacements made.
    """
    needle = secret.encode() if secret else b""
    total = 0
    for path in directory.rglob("*"):
        if path.is_file() and not path.is_symlink():
            data = path.read_bytes()
            n = data.count(needle) if needle else 0
            if n:
                data = data.replace(needle, REDACTED)
            data, k = LOGIN_TOKEN_RE.subn(REDACTED_TOKEN, data)
            if n or k:
                path.write_bytes(data)
                total += n + k
    return total


def our_rcfile(mode: str, scratch: Path) -> Path:
    """box64/box64rc as the image installs it (rootfs/build.sh), with the
    emulated libraries' folder pointed at our build's staging root and the
    recompiler set by ``mode``."""
    rc = OUR_RC.read_text()
    rc = rc.replace("BOX64_LD_LIBRARY_PATH=/usr/lib/box64-x86_64-linux-gnu",
                    f"BOX64_LD_LIBRARY_PATH={OUR_STAGE / 'usr/lib/box64-x86_64-linux-gnu'}")
    if mode != "dynarec":
        rc = rc.replace("BOX64_DYNAREC=1", "BOX64_DYNAREC=0")
    path = scratch / "box64.box64rc"
    path.write_text(rc)
    return path


def nx2_environment(game: Path, scratch: Path) -> dict[str, str]:
    """The engine's environment under gx (NX2_ENV), with /mnt/game this
    run's game copy and /mnt/data and /mnt/cache folders in ``scratch``.
    DISPLAY stays: the engine reaches the container's X server through it,
    where on gx the X11 shim needs none."""
    mounts = {"/mnt/game": str(game), "/mnt/data": str(scratch / "data"),
              "/mnt/cache": str(scratch / "cache")}
    env = {}
    for key, value in NX2_ENV.items():
        for mnt, real in mounts.items():
            if value == mnt or value.startswith(mnt + "/"):
                value = real + value[len(mnt):]
                Path(value).mkdir(parents=True, exist_ok=True)
        env[key] = value
    env["DISPLAY"] = os.environ["DISPLAY"]
    return env


def ntp_resolvable() -> bool:
    """Whether the C library knows the "ntp" service (/etc/services), which
    the engine's time sync asks for; the bench image lacks netbase."""
    try:
        return socket.getservbyname("ntp", "udp") == 123
    except OSError:
        return False


def dmi_visible() -> bool:
    """Whether any firmware identity file can be read, as the engine reads
    them (sys_vendor, bios_vendor, product_name, product_uuid)."""
    return any(Path("/sys/class/dmi/id", name).exists()
               for name in ("sys_vendor", "bios_vendor", "product_name", "product_uuid"))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--mode", choices=["dynarec", "interp"], default="dynarec")
    parser.add_argument("--box64", choices=["stock", "ours"], default="stock",
                        help="stock Box64 v0.4.4 (build/box64-bench) or ours, with the "
                             "project's patches (box64/build/gx, make box64-gx)")
    parser.add_argument("--env", choices=["stock", "nx2"], default="stock",
                        help="the engine's environment: this container's, or the one gx "
                             "gives it (runtime/ext/guestenv.c and the adapter's)")
    parser.add_argument("--ntp", action="store_true",
                        help="the container has the image's /etc/services (make human-run "
                             "NTP=on), so the engine's time sync can resolve \"ntp\" as under gx")
    parser.add_argument("--no-dmi", action="store_true",
                        help="the container's firmware identity hidden, as under gx, where "
                             "LKL has none (make human-run DMI=off mounts an empty folder "
                             "on /sys/class/dmi/id)")
    parser.add_argument("--strace", action="store_true",
                        help="run the engine under strace -f -c (syscall counts only)")
    args = parser.parse_args()
    if args.strace:
        # strace traces the engine, so its one ptrace(PTRACE_TRACEME) fails
        # and it exits with status 1 (observed in the first human run).
        # The offline runs answered that call with strace fault injection;
        # doing that while logged in to TTR's live servers would mean
        # defeating their anti-debugging check, which is the open decision
        # in docs/STATUS.md question 6. So logged-in runs never use strace.
        print("human-run: --strace is not available for logged-in runs: the "
              "engine refuses to run under a tracer (docs/recon/human-run.md)",
              file=sys.stderr)
        return 2

    variant = args.mode + ("" if args.box64 == "stock" else "-ourbox64") + \
        ("" if args.env == "stock" else "-nx2env") + ("-ntp" if args.ntp else "") + \
        ("-nodmi" if args.no_dmi else "")
    out = ROOT / "build" / "human-run" / variant
    if args.no_dmi and dmi_visible():
        print("human-run: --no-dmi, but this container still shows DMI "
              "(make human-run DMI=off mounts an empty folder over it)", file=sys.stderr)
        return 2
    if args.ntp and not ntp_resolvable():
        print("human-run: --ntp, but this container cannot resolve the ntp service "
              "(make human-run NTP=on mounts the image's /etc/services)", file=sys.stderr)
        return 2
    box64 = OUR_BOX64 if args.box64 == "ours" else BOX64
    if not os.access(box64, os.X_OK):
        print(f"human-run: no {box64} (make {'box64-gx' if args.box64 == 'ours' else 'box64-bench'})",
              file=sys.stderr)
        return 2
    shutil.rmtree(out, ignore_errors=True)
    (out / "hud").mkdir(parents=True)
    home = Path(tempfile.mkdtemp(prefix="launcher-home-"))
    game = Path(tempfile.mkdtemp(prefix="game-")) / "game"
    scratch = Path(tempfile.mkdtemp(prefix="nx2-"))
    shutil.copytree(ROOT / "ref" / "game", game)
    (home / "launcher.json").write_text(json.dumps({
        "accounts": {},
        "launcher": {"ttr-dir": str(game), "use-stored-accounts": False,
                     "use-password-encryption": False, "display-logging": False,
                     "use-os-keyring": False}}))

    sys.dont_write_bytecode = True
    sys.path.insert(0, str(LAUNCHER_DIR))
    sys.argv = ["main.py"]
    import helper    # upstream, unmodified
    import launcher  # upstream, unmodified
    helper.get_launcher_path = lambda: str(home)
    os.chdir(home)

    pid_holder: dict[str, int] = {}
    stop = threading.Event()
    real_popen = subprocess.Popen

    def start_engine(*_a: object, **kw: object) -> subprocess.CompletedProcess[bytes]:
        process = str(kw["args"])
        if args.env == "nx2":
            # The cookie and the game server, which the launcher put in
            # os.environ, go along as on gx; nothing else of this container.
            env = nx2_environment(game, scratch)
            env.update({k: os.environ[k] for k in ("TTR_GAMESERVER", "TTR_PLAYCOOKIE")
                        if k in os.environ})
        else:
            env = dict(os.environ)
            env.update({
                "BOX64_LOG": "1",
                "LIBGL_ALWAYS_SOFTWARE": "1", "GALLIUM_DRIVER": "llvmpipe",
                "GALLIUM_HUD": "fps", "GALLIUM_HUD_PERIOD": "1",
                "GALLIUM_HUD_DUMP_DIR": str(out / "hud"),
            })
        if args.box64 == "ours":
            # Its settings come from its rc file, which wins over the
            # environment (as on gx, where BOX64_RCFILE is the only one).
            env["BOX64_RCFILE"] = str(our_rcfile(args.mode, scratch))
        else:
            env["BOX64_DYNAREC"] = "1" if args.mode == "dynarec" else "0"
            env["BOX64_RCFILE"] = str(STAGE / "etc" / "box64.box64rc")
            env["BOX64_LD_LIBRARY_PATH"] = str(STAGE / "usr/lib/box64-x86_64-linux-gnu")
        names = " ".join(sorted(env))
        print(f"human-run: Box64 {args.box64}, environment {args.env}: {len(env)} variables "
              f"({names})", flush=True)
        cmd = [str(box64), process]
        if args.strace:
            cmd = ["strace", "-f", "-c", "-S", "calls", "-o",
                   str(out / "strace-count.txt"), *cmd]
        print(f"human-run: starting the engine ({variant}); play until the "
              "toon selection screen, wait 60 s there, then quit the game.",
              flush=True)
        threading.Thread(target=sample, args=(pid_holder, out / "samples.txt", stop),
                         daemon=True).start()
        with (out / "engine.log").open("wb") as log:
            proc = real_popen(cmd, cwd=str(kw.get("cwd", game)), env=env,
                              stdout=log, stderr=subprocess.STDOUT)
            pid_holder["engine"] = proc.pid
            rc = proc.wait()
        stop.set()
        print(f"human-run: engine exited with status {rc}", flush=True)
        return subprocess.CompletedProcess(cmd, rc)

    subprocess.Popen = start_engine  # type: ignore[assignment,misc]
    subprocess.run = start_engine    # type: ignore[assignment]

    cookie = ""
    try:
        launcher.Launcher().prepare_login()
    finally:
        cookie = os.environ.pop("TTR_PLAYCOOKIE", "")
        os.environ.pop("TTR_GAMESERVER", None)
        # The engine's own logs and settings, then scrub everything.
        for name in ("logs", "settings.json"):
            src = game / name
            if src.is_dir():
                shutil.copytree(src, out / "game-files" / name)
            elif src.is_file():
                (out / "game-files").mkdir(exist_ok=True)
                shutil.copy2(src, out / "game-files" / name)
        n = scrub(out, cookie)
        n += scrub(game, cookie)
        cookie = ""
        print(f"human-run: redacted the play cookie and login token {n} time(s) in the output; "
              f"files are in build/human-run/{variant}/", flush=True)
        shutil.rmtree(home, ignore_errors=True)
        shutil.rmtree(scratch, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
