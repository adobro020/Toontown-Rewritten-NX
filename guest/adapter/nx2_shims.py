# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the runtime substitutions that put the unmodified
Simple TTR Launcher behind the protocol (docs/protocol.md).

Every substitution is a name the launcher looks up at run time, listed in
``nx2_contract`` (and checked against the pinned source by
tools/check_sttrl_contract.py). Where Python allows it, the substitute is
bound in the launcher's own modules only (a module-level name shadows the
builtin or the imported module), so nothing else in the interpreter changes:

  input, print            names in helper, launcher, encrypt, patcher
                          (and builtins.input: nothing may read the terminal)
  pwinput.pwinput         the function in the pwinput module
  helper.confirm, clear, quit_launcher, get_launcher_path
  launcher.subprocess     handoff + execve instead of Popen/run (C7)
  launcher.requests       login answers' tokens and cookie become secrets;
                          a queued answer's position and eta become a
                          queue event (Phase 6); the first answer's Date
                          header against this clock, one log line
  patcher.tqdm            progress events
  patcher.Patcher         a subclass whose worker count is capped, which
                          announces how many files it downloads (a plan
                          event, Phase 6), says the login is done (a stage
                          event) and refuses a download the SD card has no
                          room for (Phase 9)
  encrypt.Encrypt.decrypt a decrypted password becomes a secret
  launcher.platform,      the game is always the Linux x86-64 build (run by
  patcher.sys             Box64), whatever the host: TTREngine, linux files
  webbrowser.open         a link event
"""

from __future__ import annotations

import email.utils
import errno
import json
import os
import sys
import threading
import time
import types
import webbrowser
from collections.abc import Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any, NoReturn

import nx2_contract
import nx2_secrets
from nx2_protocol import Cancelled, Channel, clip

ENGINE_NAME = "TTREngine"   # what launcher.py starts on Linux (linux_bin)
UPSTREAM = ("helper", "launcher", "encrypt", "patcher")
PROGRESS_EVERY = 0.25       # seconds between progress events of one bar
MIB = 1 << 20
# Free space the patcher needs before its first download (Phase 9, ADR 0020).
# The manifest gives no sizes, so these are bounds from the install as
# measured (docs/recon/engine-91bff107.md: about 0.68 GB): the patcher stages
# each compressed file in a temporary folder of the install folder beside
# the file it decompresses, so a first install peaks above the install's
# size. An update replaces files: twice their present size, at least
# UPDATE_MIN, never more than a first install.
FRESH_INSTALL_NEED = 1536 * MIB
UPDATE_MIN = 256 * MIB
UPDATE_UNKNOWN_FILE = 128 * MIB   # a file the update adds: its size is unknown
UPDATE_MARGIN = 64 * MIB


class NoSpace(OSError):
    """The SD card has less free space than the download needs: refused
    before the first byte is written (Phase 9)."""


def space_needed(ttr_dir: str, download_info: Any) -> int:
    """Bytes the patcher may need for this download (see FRESH_INSTALL_NEED)."""
    if not os.path.isfile(os.path.join(ttr_dir, ENGINE_NAME)):
        return FRESH_INSTALL_NEED
    total = 0
    for name in download_info or ():
        try:
            total += os.path.getsize(os.path.join(ttr_dir, str(name)))
        except OSError:
            total += UPDATE_UNKNOWN_FILE
    return min(FRESH_INSTALL_NEED, max(UPDATE_MIN, 2 * total + UPDATE_MARGIN))


def free_space(path: str) -> int | None:
    """Bytes free for this process on path's file system (hostfs asks the
    console's fs service for the SD card's), or None if unknown."""
    try:
        st = os.statvfs(path)
    except OSError:
        return None
    return st.f_bavail * st.f_frsize


def format_size(n: int) -> str:
    return f"{n / (1 << 30):.1f} GB" if n >= 1 << 30 else f"{max(1, round(n / MIB))} MB"


def _number(value: Any) -> int | None:
    """The API's numbers come as strings (api-doc login.md)."""
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


class HandoffRefused(BaseException):
    """The launcher asked to start something that is not TTREngine in the
    install directory, or the exec target is not acceptable."""


@dataclass
class Config:
    data: str               # NX2_DATA (/mnt/data): launcher.json under data/launcher/
    game: str               # NX2_GAME (/mnt/game): the install directory, fixed
    cache: str              # NX2_CACHE (/mnt/cache)
    launcher_dir: str       # the unmodified launcher's source
    exec_target: str        # what execve starts (Box64; a stub in tests)
    workers: int            # download worker threads (SD card and NAT)
    space_check: bool = True    # NX2_SPACE_CHECK=0: tests of a disk that fills up

    @property
    def settings_dir(self) -> str:
        return os.path.join(self.data, "launcher")

    @classmethod
    def from_environment(cls) -> "Config":
        env = os.environ
        try:
            workers = max(1, min(16, int(env.get("NX2_DOWNLOAD_WORKERS", "4"))))
        except ValueError:
            workers = 4
        return cls(data=env.get("NX2_DATA", "/mnt/data"),
                   game=env.get("NX2_GAME", "/mnt/game"),
                   cache=env.get("NX2_CACHE", "/mnt/cache"),
                   launcher_dir=env.get("NX2_LAUNCHER_DIR", "/opt/Toontown-Rewritten-NX/launcher"),
                   exec_target=env.get("NX2_ENGINE_EXEC", "/usr/bin/box64"),
                   workers=workers,
                   space_check=env.get("NX2_SPACE_CHECK", "1") != "0")


@dataclass
class Upstream:
    helper: types.ModuleType
    launcher: types.ModuleType
    encrypt: types.ModuleType
    patcher: types.ModuleType
    pwinput: types.ModuleType


def import_upstream(launcher_dir: str) -> Upstream:
    """The launcher's modules, from its own directory, as they are. Never
    ``main``: it runs the text menu at import."""
    sys.dont_write_bytecode = True    # the source tree stays byte-identical
    if launcher_dir not in sys.path:
        sys.path.insert(0, launcher_dir)
    import encrypt
    import helper
    import launcher
    import patcher
    import pwinput
    for mod in (helper, encrypt, patcher, launcher):
        where = os.path.dirname(os.path.abspath(mod.__file__ or ""))
        if where != os.path.abspath(launcher_dir):
            raise ImportError(f"{mod.__name__} came from {where}, not {launcher_dir}")
    return Upstream(helper, launcher, encrypt, patcher, pwinput)


def label(text: str) -> str:
    """A prompt's text as a label: upstream's words without the trailing
    colon a terminal needs. (With it, "password:" followed by a quote reads
    as a key and its value to the host log's filter, which hid the rest of
    the line: issue #23's kind.)"""
    return text.strip().rstrip(":").rstrip()


def log(text: str) -> None:
    print(f"nx2-adapter: {text}", file=sys.stderr, flush=True)


def _utc(t: float) -> str:
    return time.strftime("%Y-%m-%d %H:%M:%S", time.gmtime(t)) + f".{int(t % 1 * 10)}"


def clock_line(date: str | None, sent: float, got: float) -> str:
    """This clock against the login server's, from its answer's HTTP Date
    header. The game's engine runs on this clock (the guest's is set from
    the console's at start, nx.c), and its first console runs ended in a
    refused play cookie with "successfully synced: 53 s" in its log; this
    says whether the console's clock is off. The header is to the second,
    so its time is taken as the middle of that second, and this clock's as
    the middle of the exchange: the error is half a second plus half the
    exchange."""
    if not date:
        return "clock: the login answer has no Date header"
    try:
        server = email.utils.parsedate_to_datetime(date).timestamp() + 0.5
    except (TypeError, ValueError, IndexError, OverflowError):
        return "clock: the login answer's Date header cannot be read"
    here = (sent + got) / 2
    diff = here - server
    side = "ahead of" if diff >= 0 else "behind"
    return (f"clock: the login server says {_utc(server - 0.5)[:-2]} UTC, this console "
            f"{_utc(here)} UTC: the console is {abs(diff):.1f} s {side} the server "
            f"(within {0.5 + (got - sent) / 2:.1f} s; the answer took {got - sent:.2f} s)")


class Shims:
    def __init__(self, channel: Channel, config: Config) -> None:
        self.ch = channel
        self.cfg = config
        self.up: Upstream | None = None
        self.launcher_obj: Any = None     # set once Launcher() exists
        self.cancelled = False            # the host cancelled a prompt in this command
        self.handoff_counters: dict[str, Any] = {}
        self._context: list[str] = []
        self._context_lock = threading.Lock()

    # -- status ----------------------------------------------------------------
    def status(self, text: str, severity: str = "info", source: str = "adapter") -> None:
        text = clip(text)
        self.ch.send({"type": "status", "severity": severity, "source": source, "text": text})
        log(f"status {severity}: {text}")

    def _print(self, *args: Any, sep: str | None = " ", end: str | None = "\n",
               file: Any = None, flush: bool = False) -> None:
        """print in the launcher's modules: a status line with upstream's
        wording (blank lines around it, terminal layout, dropped). Never
        parsed for logic."""
        text = (" " if sep is None else sep).join(str(a) for a in args).strip("\n")
        if not text.strip():
            return
        with self._context_lock:
            self._context.append(clip(text))
            del self._context[:-8]
        self.status(text, source="launcher")

    def _take_context(self) -> list[str]:
        with self._context_lock:
            out, self._context = self._context, []
        return out

    # -- prompts ----------------------------------------------------------------
    def _caller(self, depth: int) -> str:
        return sys._getframe(depth + 1).f_globals.get("__name__", "?")

    def _ask_text(self, via: str, text: str, module: str) -> str:
        spec = nx2_contract.prompt_for(module, via, text)
        kind = spec.kind if spec else ("secret" if via == "pwinput" else "text")
        purpose = spec.purpose if spec else "unknown"
        msg: dict[str, Any] = {"type": "prompt", "kind": kind, "purpose": purpose,
                               "label": label(text), "max_length": 256,
                               "context": self._take_context()}
        if spec is None:
            log(f"prompt not in the contract, from {module} by {via}, text {label(text)!r}")
        while True:
            answer = self.ch.ask(msg, secret=(kind == "secret"))
            if answer.cancel:
                self.cancelled = True
                if spec is not None and spec.cancel is not None:
                    return spec.cancel     # upstream's own "0 to cancel"
                raise Cancelled(purpose)
            if isinstance(answer.value, str) and len(answer.value) <= 256 and "\n" not in answer.value:
                return answer.value
            msg = {**msg, "error": "expected a line of text", "context": []}

    def _input(self, prompt: Any = "") -> str:
        module = self._caller(1)
        if module == "helper" and str(prompt) == "Press enter to quit.":
            return ""                      # quit_launcher is replaced; never asked
        return self._ask_text("input", str(prompt), module)

    def _pwinput(self, prompt: str = "Password: ", mask: str = "*") -> str:
        return self._ask_text("pwinput", str(prompt), self._caller(1))

    def _confirm(self, text: str, lower_bound: int, upper_bound: int) -> int:
        """helper.confirm: the same bounds, the same return type (an int in
        [lower_bound, upper_bound]); an answer out of range is refused with
        upstream's wording and asked again, as upstream does."""
        module = self._caller(1)
        spec = nx2_contract.prompt_for(module, "confirm", text)
        kind = "confirm" if spec and spec.kind == "confirm" and (lower_bound, upper_bound) == (0, 1) \
            else "choice"
        msg: dict[str, Any] = {"type": "prompt", "kind": kind,
                               "purpose": spec.purpose if spec else "choice",
                               "label": label(text), "min": lower_bound, "max": upper_bound,
                               "context": self._take_context()}
        if spec and spec.purpose == "account" and self.launcher_obj is not None:
            accounts = self.launcher_obj.settings_data.get("accounts", {})
            msg["options"] = [{"value": n, "label": accounts[f"account{n}"]["username"]}
                              for n in range(1, len(accounts) + 1) if f"account{n}" in accounts]
        while True:
            answer = self.ch.ask(msg)
            if answer.cancel:
                self.cancelled = True
                if spec is not None and spec.cancel == "0" and lower_bound <= 0 <= upper_bound:
                    return 0
                raise Cancelled(msg["purpose"])
            value = answer.value
            if kind == "confirm" and isinstance(value, bool):
                value = int(value)
            if isinstance(value, int) and not isinstance(value, bool) \
                    and lower_bound <= value <= upper_bound:
                return value
            self.status("Invalid choice. Try again.", "warn", source="launcher")
            msg = {**msg, "error": "Invalid choice. Try again.", "context": []}

    # -- the rest of helper ----------------------------------------------------
    def _quit_launcher(self, ret: int = 0) -> NoReturn:
        """Upstream waits for enter, then exits. Here: fatal, then exit."""
        self.ch.send({"type": "fatal", "text": clip("\n".join(self._take_context())
                                                    or "the launcher quit")})
        log(f"fatal: the launcher quit ({ret})")
        sys.stdout.flush()
        sys.stderr.flush()
        raise SystemExit(ret or 1)

    @staticmethod
    def _clear() -> None:
        """helper.clear runs os.system('clear'): no processes here (C7), and
        no terminal to clear."""

    def _link(self, url: str, new: int = 0, autoraise: bool = True) -> bool:
        self.ch.send({"type": "link", "url": str(url)})
        return True

    # -- the game start ----------------------------------------------------------
    def _handoff(self, args: Any = None, cwd: Any = None, **kwargs: Any) -> NoReturn:
        """launcher.subprocess.Popen / run: TTREngine in the install
        directory, started by execve in place of this interpreter (ADR 0009,
        C7). The cookie is in os.environ (upstream put it there) and goes to
        the engine's environment, nowhere else."""
        game = os.path.realpath(self.cfg.game)
        if not isinstance(args, str):
            raise HandoffRefused(f"the launcher asked to start {type(args).__name__}, not a path")
        engine = os.path.realpath(args)
        if engine != os.path.join(game, ENGINE_NAME) or os.path.dirname(engine) != game:
            raise HandoffRefused(f"the launcher asked to start {args}, not {ENGINE_NAME} "
                                 f"in the install directory")
        if cwd is None or os.path.realpath(str(cwd)) != game:
            raise HandoffRefused(f"the launcher asked for working directory {cwd}, not {game}")
        if not os.path.isfile(engine):
            raise FileNotFoundError(engine)
        target = self.cfg.exec_target
        mounts = [os.path.realpath(p) for p in (self.cfg.data, self.cfg.game, self.cfg.cache)]
        real_target = os.path.realpath(target)
        if not os.path.isabs(target) or any(real_target == m or real_target.startswith(m + os.sep)
                                            for m in mounts):
            # Only a program of the read-only image may be started: never a
            # file someone put on the SD card.
            raise HandoffRefused(f"exec target {target} is not a program of the image")
        if not os.access(real_target, os.X_OK):
            raise HandoffRefused(f"exec target {target} is not there")
        counters: dict[str, Any] = {}
        try:
            import nx2host
            info = nx2host.info()
            if info is not None:
                counters = {"threads": info.threads, "committed": info.committed,
                            "blocks": info.blocks, "code": info.code}
        except Exception:  # noqa: BLE001 - counters are for the log only
            pass
        self.handoff_counters = counters
        msg = {"type": "handoff", "engine": engine, "cwd": game, "exec": target,
               "interpreter": counters}
        answer = self.ch.ask(msg)
        if answer.cancel or answer.value is not True:
            self.cancelled = True
            raise Cancelled("handoff")
        env = dict(os.environ)
        log(f"handoff: execve {target} {engine} in {game}; interpreter {counters}")
        sys.stdout.flush()
        sys.stderr.flush()
        os.chdir(game)
        os.execve(target, [target, engine], env)
        raise HandoffRefused("execve returned")   # not reached: execve raises on failure

    def _subprocess_module(self) -> types.ModuleType:
        import subprocess as real
        mod = types.ModuleType("subprocess", "launcher's subprocess: Toontown-Rewritten-NX handoff")
        for name in ("DEVNULL", "STDOUT", "PIPE", "CompletedProcess", "CalledProcessError",
                     "SubprocessError", "TimeoutExpired"):
            setattr(mod, name, getattr(real, name))
        mod.Popen = self._handoff   # type: ignore[attr-defined]
        mod.run = self._handoff     # type: ignore[attr-defined]
        return mod

    # -- login answers -----------------------------------------------------------
    def _requests_module(self) -> types.ModuleType:
        import requests as real
        mod = types.ModuleType("requests", "launcher's requests: secrets registered")
        shims = self
        queued = [False]
        clock_said = [False]

        def post(*args: Any, **kwargs: Any) -> Any:
            data = kwargs.get("data")
            if isinstance(data, dict):
                for key in ("password", "appToken", "authToken", "queueToken"):
                    nx2_secrets.register(data.get(key))
            sent = time.time()
            resp = real.post(*args, **kwargs)
            if not clock_said[0]:
                clock_said[0] = True
                log(clock_line(resp.headers.get("Date"), sent, time.time()))
            # The moment the answer exists: before the launcher reads it.
            try:
                body = json.loads(resp.content)
            except (ValueError, TypeError):
                body = None
            if isinstance(body, dict):
                for key in ("cookie", "responseToken", "queueToken"):
                    nx2_secrets.register(body.get(key))
                # The queue as numbers (Phase 6, docs/ui.md): upstream prints
                # only the position, and the UI never parses text.
                if body.get("success") == "delayed":
                    queued[0] = True
                    shims.ch.send({"type": "queue", "position": _number(body.get("position")),
                                   "eta": _number(body.get("eta"))})
                elif queued[0]:
                    queued[0] = False
                    shims.ch.send({"type": "queue", "done": True})
            return resp

        mod.post = post             # type: ignore[attr-defined]
        mod.exceptions = real.exceptions   # type: ignore[attr-defined]
        mod.__getattr__ = lambda name: getattr(real, name)   # type: ignore[attr-defined]
        return mod

    # -- progress ----------------------------------------------------------------
    def _progress_class(self) -> type:
        shims = self

        class Progress:
            """tqdm as patcher.py uses it: ``tqdm(total=..., desc=...)`` as a
            context manager with ``update(n)``, and ``tqdm.wrapattr(stream,
            'write', total=..., desc=...)``. Events at most every 0.25 s per
            bar, plus the first and the last."""

            def __init__(self, iterable: Any = None, total: int | None = None, desc: str = "",
                         stage: str = "decompress", **kwargs: Any) -> None:
                self.total = int(total) if total is not None else None
                self.desc = str(desc)
                self.file = self.desc.split(" ", 1)[1] if " " in self.desc else self.desc
                self.stage = stage
                self.n = 0
                self._last = 0.0
                self._lock = threading.Lock()
                self._emit(force=True)

            def _emit(self, force: bool = False) -> None:
                now = time.monotonic()
                if not force and now - self._last < PROGRESS_EVERY:
                    return
                self._last = now
                shims.ch.send({"type": "progress", "stage": self.stage, "file": self.file,
                               "done": self.n, "total": self.total, "label": self.desc})

            def update(self, n: int = 1) -> None:
                with self._lock:
                    self.n += int(n)
                    self._emit(force=self.total is not None and self.n == self.total)

            def close(self) -> None:
                with self._lock:
                    self._emit(force=True)

            def __enter__(self) -> "Progress":
                return self

            def __exit__(self, *exc: Any) -> None:
                self.close()

            @classmethod
            @contextmanager
            def wrapattr(cls, stream: Any, method: str, total: int | None = None,
                         bytes: bool = True, desc: str = "", **kwargs: Any) -> Iterator[Any]:
                bar = cls(total=total, desc=desc, stage="download")
                original = getattr(stream, method)

                class Wrapped:
                    def __getattr__(self, name: str) -> Any:
                        return getattr(stream, name)

                def counted(data: Any, *a: Any, **kw: Any) -> Any:
                    out = original(data, *a, **kw)
                    bar.update(len(data))
                    return out

                proxy = Wrapped()
                setattr(proxy, method, counted)
                try:
                    yield proxy
                finally:
                    bar.close()

        return Progress

    def _patcher_class(self) -> type:
        assert self.up is not None
        base = self.up.patcher.Patcher
        workers = self.cfg.workers
        shims = self

        class Patcher(base):  # type: ignore[misc, valid-type]
            """Upstream's Patcher with its download pool capped: upstream uses
            one worker per processor; the SD card and the NAT do better
            with fewer (Phase 5 hardware run)."""

            def __init__(self, debug: bool = False) -> None:
                super().__init__(debug)
                self.cpus = min(self.cpus or workers, workers)

            def check_update(self, ttr_dir: Any, patch_manifest: Any) -> Any:
                # The launcher checks for updates only once the login API
                # said yes (after ToonGuard, 2FA and the queue): the host's
                # last-session record notes the login (ADR 0019).
                shims.ch.send({"type": "stage", "stage": "login"})
                return base.check_update(self, ttr_dir, patch_manifest)

            def _Patcher__download_worker(self, ttr_dir: Any, download_info: Any) -> Any:
                # Refused before the first byte when the card has no room
                # (Phase 9): a download that fills the card half way leaves
                # the user waiting for nothing, and the card full.
                need = space_needed(str(ttr_dir), download_info)
                free = free_space(str(ttr_dir))
                log(f"free space: {free if free is not None else 'unknown'} bytes, "
                    f"this download may need {need}")
                if shims.cfg.space_check and free is not None and free < need:
                    raise NoSpace(errno.ENOSPC,
                                  f"There is not enough free space on the SD card for the game files: "
                                  f"about {format_size(need)} is needed and {format_size(free)} is "
                                  f"free. Free some space and try again.")
                # How many files this update downloads, before the first one
                # starts (Phase 6: the UI's total progress).
                try:
                    files = len(download_info)
                except TypeError:
                    files = 0
                shims.ch.send({"type": "plan", "stage": "download", "files": files})
                return base._Patcher__download_worker(self, ttr_dir, download_info)

        Patcher.__qualname__ = Patcher.__name__ = "Patcher"
        Patcher.__module__ = "patcher"
        return Patcher

    @staticmethod
    def _linux_module(name: str, **attrs: Any) -> types.ModuleType:
        """The launcher's view of platform/sys: Linux. On gx it is Linux
        already; on the Mac (the unit tier) upstream would pick the macOS
        app and macOS files."""
        real = sys.modules[name]
        mod = types.ModuleType(name, f"the launcher's {name}: always Linux (Toontown-Rewritten-NX)")
        mod.__getattr__ = lambda attr: getattr(real, attr)  # type: ignore[attr-defined]
        for k, v in attrs.items():
            setattr(mod, k, v)
        return mod

    # -- install -------------------------------------------------------------------
    def install(self, up: Upstream) -> None:
        import builtins
        self.up = up
        for mod in (up.helper, up.launcher, up.encrypt, up.patcher):
            mod.print = self._print        # type: ignore[attr-defined]
            mod.input = self._input        # type: ignore[attr-defined]
        builtins.input = self._input
        up.pwinput.pwinput = self._pwinput
        up.helper.confirm = self._confirm
        up.helper.clear = self._clear
        up.helper.quit_launcher = self._quit_launcher
        settings_dir = self.cfg.settings_dir
        up.helper.get_launcher_path = lambda: settings_dir
        up.launcher.subprocess = self._subprocess_module()
        up.launcher.requests = self._requests_module()
        up.launcher.platform = self._linux_module("platform", system=lambda: "Linux")
        up.patcher.sys = self._linux_module("sys", platform="linux")
        up.patcher.tqdm = self._progress_class()
        up.patcher.Patcher = self._patcher_class()
        decrypt = up.encrypt.Encrypt.decrypt

        def decrypt_secret(enc_self: Any, *args: Any, **kwargs: Any) -> Any:
            plain = decrypt(enc_self, *args, **kwargs)
            nx2_secrets.register(plain)
            return plain

        up.encrypt.Encrypt.decrypt = decrypt_secret
        webbrowser.open = self._link
        webbrowser.open_new = self._link
        webbrowser.open_new_tab = self._link
