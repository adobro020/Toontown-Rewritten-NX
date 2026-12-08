# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the headless driver, the host's side of the launcher
protocol (docs/protocol.md) for tests.

As a library (tests/adapter):

    with Session(tmp, transport="local") as s:      # or "gx-plain", "gx-nx2like"
        s.start_fake("success")                      # tools/fake_ttr_api
        d = s.start_adapter()
        d.expect("ready")
        d.command("play")
        d.answer(d.expect("prompt", purpose="username"), "fixture-user")
        ...

Transports:

  local       the adapter in this machine's CPython 3.12 (macOS: the unit
              tier), the protocol on two pipes passed as NX2_HOST_IN/OUT;
  gx-plain    the adapter in the guest root (build/rootfs/rootfs.ext4) under
  gx-nx2like  gx-bench -P (docker/bench-arm64): the host relays its stdin to
              the guest's fd 3 and the guest's fd 4 to its stdout.

As a program:

    drive.py run --transport T --script FILE [--scenario S]   one script
    drive.py serve --advertise IP --stage DIR [--big-mb N] [--big-files N] [--scenario S]
              [--refuse-first N]   the fake API and the console's scripted flow
              (docs/hardware/phase-05-checklist.md), or the login UI's session
              (phase-06-checklist.md: --scenario tour --refuse-first 3)

Scripts (the same file is run here and by the C driver on the console,
runtime/ext/protodrive.c):

  # comment
  expect <type> [<fragment>...]   wait for a message of that type whose
                                  compact JSON contains every fragment, e.g.
                                  expect prompt "purpose":"username"
  send <json>                     a line to the guest, as written
  answer <json value>             answer the last prompt or handoff
  cancel                          cancel the last prompt or handoff
  end                             the guest must exit (or EOF) next

While an ``expect`` waits, status, progress, accounts, settings, ready,
result, queue and plan messages that do not match are passed over; a prompt, handoff, fatal
or engine message that does not match fails the script.

Rule 5: nothing here talks to TTR. Rule 4: the transcript (driver.log) never
holds an answer to a secret prompt.
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import queue
import shutil
import signal
import subprocess
import sys
import threading
import time
from collections.abc import Iterator
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tools.fake_ttr_api import HOSTS, FakeTTR, Faults, GameFixture  # noqa: E402

ADAPTER_DIR = ROOT / "guest" / "adapter"
LAUNCHER_DIR = ROOT / "third_party" / "Simple-TTR-Launcher"
GX = ROOT / "build" / "bench" / "gx-bench"
IMAGE = ROOT / "build" / "rootfs" / "rootfs.ext4"
GUEST_PY = "/opt/python/bin/python3.12"
GUEST_ADAPTER = "/opt/Toontown-Rewritten-NX/adapter/nx2_launcher.py"
GUEST_STUB = "/opt/Toontown-Rewritten-NX/tests/stub-engine"
PASSIVE = {"status", "progress", "accounts", "settings", "ready", "result", "hello", "link",
           "queue", "plan", "stage", "news"}   # news: its own thread, any time (ADR 0031)
REDACTED = "[REDACTED]"


class DriveError(AssertionError):
    pass


def compact(msg: dict[str, Any]) -> str:
    return json.dumps(msg, ensure_ascii=False, separators=(",", ":"))


# ---------------------------------------------------------------- transports
class Transport:
    log_files: list[Path]

    def send_line(self, line: str) -> None:
        raise NotImplementedError

    def lines(self) -> "queue.Queue[str | None]":
        raise NotImplementedError

    def wait(self, timeout: float) -> int:
        raise NotImplementedError

    def kill(self) -> None:
        raise NotImplementedError


class _ProcTransport(Transport):
    """A child process; protocol lines in through ``self._w``, out through
    ``self._r``; a reader thread queues them."""

    proc: subprocess.Popen[bytes]
    _w: Any
    _r: Any

    def _start_reader(self) -> None:
        self._q: "queue.Queue[str | None]" = queue.Queue()

        def read() -> None:
            for raw in iter(self._r.readline, b""):
                self._q.put(raw.decode("utf-8", "replace").rstrip("\n"))
            self._q.put(None)

        threading.Thread(target=read, daemon=True).start()

    def send_line(self, line: str) -> None:
        try:
            self._w.write((line + "\n").encode("utf-8"))
            self._w.flush()
        except (BrokenPipeError, OSError):
            pass

    def lines(self) -> "queue.Queue[str | None]":
        return self._q

    def wait(self, timeout: float) -> int:
        try:
            return self.proc.wait(timeout)
        except subprocess.TimeoutExpired:
            self.kill()
            raise DriveError(f"the adapter did not exit within {timeout} s")

    def kill(self) -> None:
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(10)


class LocalTransport(_ProcTransport):
    """The adapter in this machine's Python, as on the console but without
    gx: macOS (unit tier) or any Linux."""

    def __init__(self, dirs: "Dirs", args: list[str], env: dict[str, str],
                 python: str = sys.executable) -> None:
        to_child_r, to_child_w = os.pipe()
        from_child_r, from_child_w = os.pipe()
        full_env = {k: v for k, v in os.environ.items()
                    if not k.startswith(("NX2_", "TTR_", "REQUESTS_", "PYTHON"))}
        full_env.update({
            "PYTHONPATH": str(ADAPTER_DIR),
            "PYTHONDONTWRITEBYTECODE": "1",
            "NX2_HOST_IN": str(to_child_r), "NX2_HOST_OUT": str(from_child_w),
            "NX2_DATA": str(dirs.data), "NX2_GAME": str(dirs.game), "NX2_CACHE": str(dirs.cache),
            "NX2_LAUNCHER_DIR": str(LAUNCHER_DIR),
            "HOME": str(dirs.data / "home"), "TMPDIR": str(dirs.cache / "tmp"),
        })
        full_env.update(env)
        (dirs.data / "home").mkdir(parents=True, exist_ok=True)
        (dirs.cache / "tmp").mkdir(parents=True, exist_ok=True)
        self.log_files = [dirs.logs / "adapter.log"]
        self._log = open(self.log_files[0], "wb")
        self.proc = subprocess.Popen(
            [python, "-B", str(ADAPTER_DIR / "nx2_launcher.py"), *args],
            env=full_env, stdin=subprocess.DEVNULL, stdout=self._log, stderr=subprocess.STDOUT,
            pass_fds=(to_child_r, from_child_w), cwd=str(dirs.data))
        os.close(to_child_r)
        os.close(from_child_w)
        self._w = os.fdopen(to_child_w, "wb", buffering=0)
        self._r = os.fdopen(from_child_r, "rb")
        self._start_reader()


class GxTransport(_ProcTransport):
    """The adapter in the guest root under gx-bench -P (docker/bench-arm64)."""

    def __init__(self, dirs: "Dirs", args: list[str], env: dict[str, str],
                 nx2like: bool, image: Path = IMAGE, gx: Path = GX,
                 gx_args: list[str] | None = None) -> None:
        for f in (gx, image):
            if not f.exists():
                raise DriveError(f"no {f} (make bench-build rootfs; gx transports run in "
                                 "docker/bench-arm64)")
        self.log_files = [dirs.logs / "gx.log"]
        cmd = [str(gx), *(["-x"] if nx2like else []), "-n", "-P",
               "-m", f"{dirs.data}:/mnt/data", "-m", f"{dirs.game}:/mnt/game",
               "-m", f"{dirs.cache}:/mnt/cache", "-l", str(self.log_files[0]), *(gx_args or [])]
        for k, v in env.items():
            cmd += ["-e", f"{k}={v}"]
        cmd += [str(image), GUEST_PY, GUEST_ADAPTER, *args]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL)
        self._w = self.proc.stdin
        self._r = self.proc.stdout
        self._start_reader()


# ---------------------------------------------------------------- the driver
class Driver:
    def __init__(self, transport: Transport, transcript: Path, timeout: float = 120) -> None:
        self.t = transport
        self.timeout = timeout
        self.messages: list[dict[str, Any]] = []     # everything the guest sent
        self.accounts: list[dict[str, Any]] = []
        self.settings: dict[str, Any] = {}
        self.last_asked: dict[str, Any] | None = None
        self.exit_code: int | None = None
        self._eof = False
        self._log = open(transcript, "a", encoding="utf-8")

    # -- the transcript (rule 4: secret answers never written) ----------------
    def _note(self, direction: str, text: str) -> None:
        self._log.write(f"{time.monotonic():.3f} {direction} {text}\n")
        self._log.flush()

    def close(self) -> None:
        self._log.close()

    # -- receiving ------------------------------------------------------------
    def recv(self, timeout: float | None = None) -> dict[str, Any] | None:
        if self._eof:
            return None
        try:
            line = self.t.lines().get(timeout=timeout or self.timeout)
        except queue.Empty:
            raise DriveError(f"no message from the adapter within {timeout or self.timeout} s; "
                             f"last: {self.messages[-3:]}") from None
        if line is None:
            self._eof = True
            self._note("<-", "EOF")
            return None
        self._note("<-", line)
        try:
            msg = json.loads(line)
        except ValueError:
            raise DriveError(f"not JSON from the adapter: {line!r}") from None
        self.messages.append(msg)
        if msg.get("type") == "accounts":
            self.accounts = msg.get("accounts", [])
        elif msg.get("type") == "settings":
            self.settings = msg
        return msg

    def expect(self, kind: str, /, *fragments: str, timeout: float | None = None,
               **fields: Any) -> dict[str, Any]:
        """The next message of ``kind`` whose compact JSON contains each
        fragment and whose ``fields`` are equal; passive messages that do
        not match are passed over, any other is a failure."""
        while True:
            msg = self.recv(timeout)
            if msg is None:
                raise DriveError(f"the adapter ended while {kind} {fragments} {fields} was expected; "
                                 f"last: {self.messages[-5:]}")
            text = compact(msg)
            if msg.get("type") == kind and all(f in text for f in fragments) \
                    and all(msg.get(k) == v for k, v in fields.items()):
                if kind in ("prompt", "handoff"):
                    self.last_asked = msg
                return msg
            if msg.get("type") not in PASSIVE:
                raise DriveError(f"expected {kind} {fragments} {fields}, got {text}")

    def until_exit(self, timeout: float | None = None) -> int:
        while self.recv(timeout) is not None:
            pass
        self.exit_code = self.t.wait(timeout or self.timeout)
        return self.exit_code

    # -- sending --------------------------------------------------------------
    def send(self, msg: dict[str, Any], shown: dict[str, Any] | None = None) -> None:
        line = compact(msg)
        self._note("->", compact(shown) if shown is not None else line)
        self.t.send_line(line)

    def command(self, name: str, /, **kw: Any) -> None:
        self.send({"type": "command", "command": name, **kw})

    def answer(self, asked: dict[str, Any] | None, value: Any = None, cancel: bool = False) -> None:
        asked = asked or self.last_asked
        if asked is None:
            raise DriveError("nothing asked to answer")
        msg: dict[str, Any] = {"type": "answer", "id": asked["id"]}
        if cancel:
            msg["cancel"] = True
        else:
            msg["value"] = value
        shown = {**msg, "value": REDACTED} if asked.get("kind") == "secret" and not cancel else None
        self.send(msg, shown)

    # -- views ----------------------------------------------------------------
    def statuses(self) -> list[str]:
        return [m["text"] for m in self.messages if m.get("type") == "status"]

    def of(self, kind: str) -> list[dict[str, Any]]:
        return [m for m in self.messages if m.get("type") == kind]

    # -- scripts --------------------------------------------------------------
    def run_script(self, text: str) -> None:
        for number, raw in enumerate(text.splitlines(), 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            word, _, rest = line.partition(" ")
            rest = rest.strip()
            try:
                if word == "expect":
                    kind, _, frags = rest.partition(" ")
                    self.expect(kind, *split_fragments(frags))
                elif word == "send":
                    json.loads(rest)
                    self.t.send_line(rest)
                    self._note("->", rest)
                elif word == "answer":
                    self.answer(None, json.loads(rest))
                elif word == "cancel":
                    self.answer(None, cancel=True)
                elif word == "end":
                    self.until_exit()
                else:
                    raise DriveError(f"unknown word {word!r}")
            except DriveError as e:
                raise DriveError(f"script line {number} ({line}): {e}") from None


def split_fragments(text: str) -> list[str]:
    """Fragments are separated by spaces outside double quotes."""
    out, cur, quoted, escaped = [], "", False, False
    for ch in text:
        if escaped:
            cur += ch
            escaped = False
        elif ch == "\\":
            cur += ch
            escaped = True
        elif ch == '"':
            cur += ch
            quoted = not quoted
        elif ch == " " and not quoted:
            if cur:
                out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur:
        out.append(cur)
    return out


# ---------------------------------------------------------------- a session
@dataclass
class Dirs:
    root: Path

    @property
    def data(self) -> Path:
        return self.root / "data"

    @property
    def game(self) -> Path:
        return self.root / "game"

    @property
    def cache(self) -> Path:
        return self.root / "cache"

    @property
    def logs(self) -> Path:
        return self.root / "logs"

    def make(self) -> None:
        for d in (self.data, self.game, self.cache, self.logs):
            d.mkdir(parents=True, exist_ok=True)


def guest_address(transport: str) -> str:
    # gx's NAT gives the host's loopback at 10.0.2.2 (Phase 4).
    return "127.0.0.1" if transport == "local" else "10.0.2.2"


@dataclass
class Session:
    """One adapter run against one fake server, in folders of its own."""
    root: Path
    transport: str = "local"
    stub: Path | None = None            # local: the stub engine built for this machine
    game_dir: Path | None = None        # instead of root/game (a small file system)
    timeout: float = 120
    fake: FakeTTR | None = None
    driver: Driver | None = None
    secrets: list[str] = field(default_factory=list)
    _t: Transport | None = None

    def __post_init__(self) -> None:
        self.dirs = Dirs(self.root)
        self.dirs.make()
        self._game = self.game_dir or self.dirs.game

    @property
    def game(self) -> Path:
        return self._game

    def start_fake(self, scenario: str = "success", faults: Faults | None = None,
                   fixture: GameFixture | None = None, refuse_first: int = 0,
                   sleep_scale: float = 0.0, gameserver: str | None = None) -> FakeTTR:
        bind = "127.0.0.1"
        extra = {"gameserver": gameserver} if gameserver else {}
        self.fake = FakeTTR(self.root / "fake", scenario, fixture=fixture, faults=faults,
                            bind=(bind, 0), **extra).start()
        self.secrets += [self.fake.cookie, *self.fake.tokens.values()]
        test = self.dirs.data / "nx2-test"
        test.mkdir(exist_ok=True)
        shutil.copyfile(self.fake.certs.ca_pem, test / "ca.pem")
        guest_data = str(self.dirs.data) if self.transport == "local" else "/mnt/data"
        (test / "redirect.json").write_text(json.dumps({
            "ip": guest_address(self.transport), "port": self.fake.port,
            "ca": f"{guest_data}/nx2-test/ca.pem", "hosts": list(HOSTS),
            "refuse_first": refuse_first, "sleep_scale": sleep_scale}, indent=1))
        return self.fake

    def redirect_arg(self) -> list[str]:
        guest_data = str(self.dirs.data) if self.transport == "local" else "/mnt/data"
        return ["--test-redirect", f"{guest_data}/nx2-test/redirect.json"]

    def start_adapter(self, args: list[str] | None = None, env: dict[str, str] | None = None,
                      python: str = sys.executable, gx_args: list[str] | None = None) -> Driver:
        """gx_args: more gx-bench options (gx transports; Phase 9: -R, -S)."""
        if self.driver is not None:
            self.stop_adapter()
        args = self.redirect_arg() if args is None else args
        env = dict(env or {})
        if self.transport == "local":
            if self.stub is not None:
                env.setdefault("NX2_ENGINE_EXEC", str(self.stub))
            env["NX2_GAME"] = str(self._game)
            self._t = LocalTransport(self.dirs, args, env, python=python)
        elif self.transport in ("gx-plain", "gx-nx2like"):
            env.setdefault("NX2_ENGINE_EXEC", GUEST_STUB)
            env.setdefault("NX2_GAME", "/mnt/game")
            dirs = self.dirs if self.game_dir is None else _GameElsewhere(self.root, self.game_dir)
            self._t = GxTransport(dirs, args, env, nx2like=self.transport == "gx-nx2like",
                                  gx_args=gx_args)
        else:
            raise DriveError(f"unknown transport {self.transport!r}")
        self.driver = Driver(self._t, self.dirs.logs / "driver.log", timeout=self.timeout)
        return self.driver

    def stop_adapter(self) -> None:
        if self.driver is not None:
            self.driver.close()
        if self._t is not None:
            self._t.kill()
            if isinstance(self._t, LocalTransport):
                self._t._log.close()
        self.driver = None
        self._t = None

    def close(self) -> None:
        self.stop_adapter()
        if self.fake is not None:
            self.fake.stop()

    def __enter__(self) -> "Session":
        return self

    def __exit__(self, *exc: Any) -> None:
        self.close()

    # -- the leak scan (rule 4) -------------------------------------------------
    def scan(self, extra: list[str] = ()) -> list[str]:
        """Every file under data/, cache/, logs/ and the install directory,
        for every secret of this session: plain, and base64 (standard and
        URL-safe, padded or not). Returns what was found where (never the
        value)."""
        needles: list[tuple[str, bytes]] = []
        for i, s in enumerate([*self.secrets, *extra]):
            raw = s.encode()
            forms = [raw]
            for enc in (base64.b64encode(raw), base64.urlsafe_b64encode(raw)):
                forms += [enc, enc.rstrip(b"=")]
            needles += [(f"secret {i} ({len(s)} chars)", f) for f in forms]
        found = []
        for top in (self.dirs.data, self.dirs.cache, self.dirs.logs, self._game):
            for path in sorted(top.rglob("*")) if top.exists() else []:
                if path.is_file() and not path.is_symlink():
                    data = path.read_bytes()
                    for what, needle in needles:
                        if needle in data:
                            found.append(f"{what} in {path.relative_to(self.root) if path.is_relative_to(self.root) else path}")
        return sorted(set(found))


class _GameElsewhere(Dirs):
    def __init__(self, root: Path, game: Path) -> None:
        super().__init__(root)
        self._g = game

    @property
    def game(self) -> Path:  # type: ignore[override]
        return self._g


# ---------------------------------------------------------------- the console flow
BIG_NAME = "nx2-big.bin"


def big_fixture(mb: int, cache: Path, files: int = 1) -> GameFixture:
    """The fixture of the console's flow: the small game of the tests plus
    ``mb`` MiB of pseudo-random bytes (incompressible, so the download itself
    is that size), made once and kept in ``cache``. With ``files`` > 1 the
    bytes are split over that many files of unequal sizes, so the launcher
    downloads several at once, as it does the real game (Phase 9: 21 files,
    four at a time)."""
    fixture = GameFixture.build()
    if files <= 1:
        _add_big(fixture, cache, BIG_NAME, mb << 20, f"Toontown-Rewritten-NX phase 5 big {mb}", 9)
        return fixture
    # Sizes from 1 to 2 shares, the largest first, summing to mb MiB.
    weights = [2.0 - i / max(files - 1, 1) for i in range(files)]
    total = mb << 20
    sizes = [int(total * w / sum(weights)) for w in weights]
    sizes[0] += total - sum(sizes)
    for i, size in enumerate(sizes):
        # bz2 level 1: random bytes do not compress at any level, and the
        # set is made once in less time.
        _add_big(fixture, cache, f"nx2-big-{i:02d}.bin", size,
                 f"Toontown-Rewritten-NX phase 9 big {mb} {files} {i}", 1)
    return fixture


def _add_big(fixture: GameFixture, cache: Path, name: str, size: int, seed: str,
             level: int) -> None:
    import bz2
    import hashlib
    import random
    path = cache / (f"{name}.{size >> 20}m.bz2" if name == BIG_NAME else f"{name}.{size}.bz2")
    meta = path.with_suffix(".json")
    if not (path.exists() and meta.exists()):
        cache.mkdir(parents=True, exist_ok=True)
        rng = random.Random(seed)
        comp = bz2.BZ2Compressor(level)
        sha_plain = hashlib.sha1()
        with open(path.with_suffix(".tmp"), "wb") as out:
            left = size
            while left:
                block = rng.randbytes(min(left, 1 << 20))
                left -= len(block)
                sha_plain.update(block)
                out.write(comp.compress(block))
            out.write(comp.flush())
        path.with_suffix(".tmp").replace(path)
        data = path.read_bytes()
        meta.write_text(json.dumps({"hash": sha_plain.hexdigest(),
                                    "compHash": hashlib.sha1(data).hexdigest(),
                                    "size": size, "size_compressed": len(data)}))
    m = json.loads(meta.read_text())
    dl = f"{name}.{m['hash'][:10]}.bz2"
    fixture.downloads[dl] = path.read_bytes()
    fixture.manifest[name] = {"dl": dl, "hash": m["hash"], "compHash": m["compHash"],
                              "only": ["linux", "darwin"], "patches": {}}


def flow_script(fixture: GameFixture, user: str, password: str, big: bool) -> str:
    """The scripted flow (login to handoff) for the C driver and for run."""
    lines = [
        "# Toontown-Rewritten-NX Phase 5: login to handoff against the fake API (tools/drive.py).",
        'expect hello "protocol":1 "test_redirect":true',
        "expect ready",
        'send {"type":"command","command":"play"}',
        'expect prompt "purpose":"username"',
        f"answer {json.dumps(user)}",
        'expect prompt "purpose":"password" "kind":"secret"',
        f"answer {json.dumps(password)}",
    ]
    if big and BIG_NAME in fixture.manifest:
        entry = fixture.manifest[BIG_NAME]
        size = len(fixture.downloads[entry["dl"]])
        lines += [
            "# The big file, downloaded whole (its last progress event) ...",
            f'expect progress "stage":"download" "file":"{BIG_NAME}" "done":{size},"total":{size}',
        ]
    lines += [
        "# ... then every SHA-1 checked by the patcher before it lets the game start:",
        'expect handoff "engine":',
        "answer true",
        'expect engine "gameserver_set":true "playvar_set":true',
        "end",
    ]
    return "\n".join(lines) + "\n"


def serve(args: argparse.Namespace) -> int:
    """The fake API on this Mac for the console's scripted flow; writes what
    the console reads into <stage>/data/nx2-test/."""
    stage = Path(args.stage)
    test = stage / "data" / "nx2-test"
    test.mkdir(parents=True, exist_ok=True)
    fixture = (big_fixture(args.big_mb, ROOT / "build" / "fixtures", args.big_files)
               if args.big_mb else GameFixture.build())
    fake = FakeTTR(stage / "fake", args.scenario, fixture=fixture, bind=(args.bind, args.port)).start()
    shutil.copyfile(fake.certs.ca_pem, test / "ca.pem")
    (test / "redirect.json").write_text(json.dumps({
        "ip": args.advertise, "port": fake.port, "ca": "/mnt/data/nx2-test/ca.pem",
        "hosts": list(HOSTS), "refuse_first": args.refuse_first, "sleep_scale": 1.0,
        "wipe_game": True}, indent=1))
    # Fake credentials, the same every run: they open nothing anywhere.
    (test / "adapter-flow.script").write_text(
        flow_script(fixture, "nx2-fixture-user", "nx2-fixture-Passw0rd", bool(args.big_mb)))
    print(f"fake TTR API for the console ({args.scenario}): {args.bind}:{fake.port}, the console "
          f"connects to {args.advertise}; big download {args.big_mb} MiB in {args.big_files} "
          f"file(s); the first {args.refuse_first} "
          f"connection(s) refused; files in {test}", flush=True)
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    signal.signal(signal.SIGINT, lambda *_: stop.set())
    stop.wait()
    fake.stop()
    big = [r for r in fake.requests if "nx2-big" in r.path]
    print(f"fake TTR API: {len(fake.requests)} requests served; big files asked {len(big)} time(s); "
          f"login done: {fake.login_done()}; unexpected: {fake.errors or 'none'}", flush=True)
    return 0


def run(args: argparse.Namespace) -> int:
    root = Path(args.work)
    with Session(root, transport=args.transport,
                 stub=Path(args.stub) if args.stub else None) as s:
        s.start_fake(args.scenario)
        d = s.start_adapter()
        d.run_script(Path(args.script).read_text())
        print(f"script passed: {len(d.messages)} messages; logs in {s.dirs.logs}")
    return 0


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run", help="run a script against the fake API")
    r.add_argument("--transport", default="local", choices=["local", "gx-plain", "gx-nx2like"])
    r.add_argument("--script", required=True)
    r.add_argument("--scenario", default="success")
    r.add_argument("--work", required=True)
    r.add_argument("--stub")
    r.set_defaults(fn=run)
    sv = sub.add_parser("serve", help="the fake API and the flow script for the console")
    sv.add_argument("--advertise", required=True)
    sv.add_argument("--stage", required=True)
    sv.add_argument("--bind", default="0.0.0.0")
    sv.add_argument("--port", type=int, default=28790)
    sv.add_argument("--big-mb", type=int, default=200)
    sv.add_argument("--big-files", type=int, default=1,
                    help="split the big download over this many files (Phase 9: 21)")
    sv.add_argument("--scenario", default="success", help="the fake API's scenario (tour: Phase 6)")
    sv.add_argument("--refuse-first", type=int, default=0,
                    help="connections the guest's redirect refuses first (network down)")
    sv.set_defaults(fn=serve)
    args = p.parse_args()
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
