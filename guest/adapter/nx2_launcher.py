# SPDX-License-Identifier: GPL-2.0-only
"""TTR NX2 (unofficial): the launcher adapter's main program.

    python3.12 /opt/ttr-nx2/adapter/nx2_launcher.py [--test-redirect CONFIG]

Runs the unmodified Simple TTR Launcher (launcher.Launcher, patcher, encrypt,
helper; never main.py) with every terminal call site replaced (nx2_shims),
driven by the host over protocol version 1 (docs/protocol.md) on the
descriptors NX2_HOST_IN and NX2_HOST_OUT. The same file runs on macOS (unit
tests, tools/drive.py), on the gx bench and on the console.

Credential policy (ADR 0012): stored accounts are always encrypted with a
master password, by upstream's own Argon2id + Fernet path; the OS keyring is
never used; nothing offers plaintext storage. The install directory is the
game/ mount, always.

The first line of the log (stderr) says which build this is and whether the
test redirection is on.
"""

from __future__ import annotations

import argparse
import errno
import json
import os
import re
import shutil
import sys
import traceback
from typing import Any

import nx2_build
import nx2_runtime
import nx2_secrets
from nx2_protocol import VERSION, Cancelled, Channel, HostGone
from nx2_shims import Config, HandoffRefused, NoSpace, Shims, Upstream, import_upstream, log

ADAPTER_VERSION = "0.6.0"
COMMANDS = ("play", "add_account", "change_password", "remove_account", "get_settings",
            "set_setting", "quit")
# tempfile.TemporaryDirectory names: "tmp" + 8 of [a-z0-9_] (CPython's
# _RandomNameSequence). The patcher stages downloads in one inside the
# install directory; a process that ended silently (C1) leaves it.
STALE_TEMP = re.compile(r"^tmp[a-z0-9_]{8}$")
NO_SPACE = {errno.ENOSPC, errno.EFBIG, errno.EDQUOT}


class Adapter:
    def __init__(self, channel: Channel, config: Config) -> None:
        self.ch = channel
        self.cfg = config
        self.shims = Shims(channel, config)
        self.up: Upstream | None = None
        self.launcher: Any = None

    # -- start -------------------------------------------------------------------
    def first_run_settings(self) -> None:
        """Before upstream creates launcher.json with its defaults (OS
        keyring on, install directory next to the source): our own, with
        storage off until a master password exists."""
        os.makedirs(self.cfg.settings_dir, exist_ok=True)
        path = os.path.join(self.cfg.settings_dir, "launcher.json")
        if os.path.exists(path):
            if not self.empty_settings(path):
                return
            # A process that ended during upstream's write (C1: open with
            # "w", then the data) leaves the file empty, or on FAT zeros of
            # its new length; upstream then refuses every start with "Badly
            # formatted launcher.json" until someone deletes it by hand
            # (Phase 9 console runs 1 and 4). It holds nothing to keep.
            os.remove(path)
            log(f"{path} was empty (an earlier run ended while writing it): "
                "starting again with first-run settings")
            self.shims.status("The launcher's settings were empty after an earlier run ended "
                              "while saving them: they start again from the defaults.", "warn")
        settings = {"accounts": {},
                    "launcher": {"ttr-dir": self.cfg.game,
                                 "use-stored-accounts": False,
                                 "use-password-encryption": False,
                                 "display-logging": False,
                                 "use-os-keyring": False}}
        tmp = path + ".new"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(settings, f, indent=4)
        os.replace(tmp, path)
        log(f"first run: {path} written (accounts stored only with a master password)")

    @staticmethod
    def empty_settings(path: str) -> bool:
        """Whether launcher.json holds nothing: no byte but blanks and NULs."""
        try:
            with open(path, "rb") as f:
                data = f.read(1 << 20)
        except OSError:
            return False
        return not data.strip(b" \t\r\n\x00")

    def clean_stale_temp(self) -> None:
        removed = 0
        try:
            names = os.listdir(self.cfg.game)
        except OSError:
            return
        for name in names:
            path = os.path.join(self.cfg.game, name)
            if STALE_TEMP.match(name) and os.path.isdir(path) and not os.path.islink(path):
                shutil.rmtree(path, ignore_errors=True)
                removed += 1
        if removed:
            log(f"removed {removed} staging folder(s) an earlier run left in {self.cfg.game}")

    def policy(self) -> str | None:
        """Holds the credential policy over launcher.json; returns a reason
        when stored accounts are not encrypted (they must be, first)."""
        assert self.up is not None
        data = self.launcher.settings_data
        s = data["launcher"]
        changed = False
        if s.get("use-os-keyring"):
            if any(a.get("password") == "KEYRING_PASS" for a in data["accounts"].values()):
                return "launcher.json keeps passwords in an OS keyring, which the console has not"
            s["use-os-keyring"] = False
            changed = True
        if s.get("ttr-dir") != self.cfg.game:
            s["ttr-dir"] = self.cfg.game
            changed = True
        if not s.get("use-password-encryption"):
            if s.get("use-stored-accounts"):
                # Storage on with no master password (a cancelled set-up):
                # off, or the next account would be stored in clear.
                s["use-stored-accounts"] = False
                changed = True
            if data["accounts"]:
                reason = "stored accounts are not encrypted"
                if changed:
                    self.up.helper.update_launcher_json(data)
                return reason
        if changed:
            self.up.helper.update_launcher_json(data)
        return None

    def start(self) -> None:
        self.up = import_upstream(self.cfg.launcher_dir)
        self.shims.install(self.up)
        self._refuse_keyring()
        self.clean_stale_temp()
        os.makedirs(self.cfg.settings_dir, exist_ok=True)
        # helper renames ./login.json (relative to the working directory).
        os.chdir(self.cfg.settings_dir)
        self.first_run_settings()
        self.launcher = self.up.launcher.Launcher()
        self.shims.launcher_obj = self.launcher
        was_stored = bool(self.launcher.settings_data["launcher"].get("use-stored-accounts"))
        reason = self.policy()
        if reason:
            # Upstream's own path: create a master password, encrypt them.
            self.shims.status(f"{reason}: create a master password to encrypt them", "warn")
            try:
                self.launcher.manage_password_encryption()
            except Cancelled:
                pass
            if self.policy():
                self.fatal(f"{reason}; remove {self.cfg.settings_dir}/launcher.json "
                           "or encrypt them")
            if was_stored:
                self.launcher.settings_data["launcher"]["use-stored-accounts"] = True
                self.up.helper.update_launcher_json(self.launcher.settings_data)
        self.send_accounts()
        self.send_settings()

    @staticmethod
    def _refuse_keyring() -> None:
        """No OS keyring on the console, and on the Mac the tests must never
        touch the user's keychain: every keyring call fails (upstream
        reports it and changes nothing)."""
        import keyring
        import keyring.backend
        import keyring.errors

        class Refuse(keyring.backend.KeyringBackend):
            priority = 1  # type: ignore[assignment]

            def get_password(self, service: str, username: str) -> str | None:
                raise keyring.errors.KeyringError("no OS keyring (TTR NX2)")

            def set_password(self, service: str, username: str, password: str) -> None:
                raise keyring.errors.PasswordSetError("no OS keyring (TTR NX2)")

            def delete_password(self, service: str, username: str) -> None:
                raise keyring.errors.PasswordDeleteError("no OS keyring (TTR NX2)")

        keyring.set_keyring(Refuse())

    # -- messages ------------------------------------------------------------------
    def send_accounts(self) -> None:
        accounts = self.launcher.settings_data.get("accounts", {})
        self.ch.send({"type": "accounts", "accounts": [
            {"number": n, "username": accounts[f"account{n}"]["username"]}
            for n in range(1, len(accounts) + 1) if f"account{n}" in accounts]})

    def send_settings(self) -> None:
        s = self.launcher.settings_data["launcher"]
        self.ch.send({"type": "settings",
                      "stored_accounts": bool(s.get("use-stored-accounts")),
                      "encrypted": bool(s.get("use-password-encryption")),
                      "install_dir": self.cfg.game,
                      "accounts": len(self.launcher.settings_data.get("accounts", {})),
                      "writable": ["use-stored-accounts"]})

    def fatal(self, text: str) -> None:
        self.ch.send({"type": "fatal", "text": text})
        log(f"fatal: {text}")
        raise SystemExit(1)

    # -- commands ------------------------------------------------------------------
    def play(self, cmd: dict[str, Any]) -> bool:
        account = cmd.get("account")
        argv = ["main.py"]
        if account is not None:
            if not isinstance(account, int) or isinstance(account, bool) or account < 1:
                self.shims.status("play: account must be a number from 1", "error")
                return False
            argv.append(str(account))      # upstream: sys.argv[1] picks it
        saved = sys.argv
        sys.argv = argv
        try:
            self.launcher.prepare_login()  # returns only when there was no handoff
        finally:
            sys.argv = saved
        return False

    def add_account(self, cmd: dict[str, Any]) -> bool:
        if not self.launcher.settings_data["launcher"].get("use-password-encryption"):
            # The first stored account: a master password first (upstream's
            # own Argon2id + Fernet), so nothing is ever stored in clear.
            self.launcher.manage_password_encryption()
            self.send_settings()
        return bool(self.launcher.add_account())

    def change_password(self, cmd: dict[str, Any]) -> bool:
        return bool(self.launcher.change_account())

    def remove_account(self, cmd: dict[str, Any]) -> bool:
        return bool(self.launcher.remove_account())

    def set_setting(self, cmd: dict[str, Any]) -> bool:
        name, value = cmd.get("name"), cmd.get("value")
        refused = {
            "use-password-encryption": "stored accounts are always encrypted",
            "use-os-keyring": "there is no OS keyring on the console",
            "ttr-dir": "the install directory is the app's game folder",
            "display-logging": "the game's log is the host's",
        }
        if name in refused:
            self.shims.status(f"{name}: not changeable ({refused[name]})", "error")
            return False
        if name != "use-stored-accounts" or not isinstance(value, bool):
            self.shims.status(f"set_setting: unknown setting or value {name!r}", "error")
            return False
        if bool(self.launcher.settings_data["launcher"].get("use-stored-accounts")) != value:
            # Turning it on without a master password asks for one (upstream).
            self.launcher.toggle_account_storage()
        return bool(self.launcher.settings_data["launcher"].get("use-stored-accounts")) == value

    def run(self) -> int:
        self.ch.send({"type": "ready"})
        while True:
            cmd = self.ch.commands.get()
            if cmd is None:
                log("the host closed the protocol: exit")
                return 0
            name = cmd.get("command")
            if name == "quit":
                log("quit")
                return 0
            if name not in COMMANDS:
                self.shims.status(f"unknown command {name!r}", "error")
                self.ch.send({"type": "ready"})
                continue
            self.do(name, cmd)
            self.ch.send({"type": "ready"})

    def do(self, name: str, cmd: dict[str, Any]) -> None:
        self.shims.cancelled = False
        self.shims._take_context()
        log(f"command {name}")
        outcome = "failed"
        try:
            if name == "get_settings":
                self.send_settings()
                outcome = "ok"
            else:
                ok = getattr(self, name)(cmd)
                outcome = "ok" if ok else "cancelled" if self.shims.cancelled else "failed"
        except Cancelled as e:
            # No "<command>: <word>": "change_password: x" reads as a key and
            # its value to the host log's filter (issue #23's kind).
            log(f"cancelled at {e.args[0] if e.args else '?'} in {name}")
            outcome = "cancelled"
        except HostGone:
            raise
        except HandoffRefused as e:
            self.shims.status(f"The game was not started: {e}", "error")
        except NoSpace as e:
            self.shims.status(str(e.strerror), "error")
            log(f"refused before the download: {e.strerror}")
        except OSError as e:
            if e.errno in NO_SPACE:
                self.shims.status("There is not enough free space on the SD card for the game "
                                  f"files ({os.strerror(e.errno)}).", "error")
            else:
                self.shims.status(f"{type(e).__name__}: {e}", "error")
            log(traceback.format_exc())
        except Exception as e:  # noqa: BLE001 - one command fails, the adapter goes on
            self.shims.status(f"{name} failed: {type(e).__name__}: {e}", "error")
            log(traceback.format_exc())
        reason = self.policy()
        if reason:
            self.fatal(reason)
        self.send_accounts()
        self.send_settings()
        self.ch.send({"type": "result", "command": name, "outcome": outcome})


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="TTR NX2 launcher adapter (unofficial)")
    parser.add_argument("--test-redirect", metavar="CONFIG",
                        help="debug builds: send TTR's host names to a fake server")
    args = parser.parse_args(argv)
    nx2_secrets.install_streams()
    nx2_runtime.install()
    cfg = Config.from_environment()

    hooks = None
    if args.test_redirect and nx2_build.BUILD == "debug":
        try:
            import nx2_testhooks
            hooks = nx2_testhooks
        except ImportError:
            hooks = None
    if args.test_redirect is None:
        redirect = "test redirect off"
    elif hooks is None:
        redirect = f"test redirect IGNORED ({nx2_build.BUILD} build): --test-redirect {args.test_redirect}"
    else:
        redirect = f"TEST REDIRECT ON: --test-redirect {args.test_redirect}"
    # The log's first line (docs/protocol.md, "Test redirection").
    log(f"adapter {ADAPTER_VERSION}, protocol {VERSION}, {nx2_build.BUILD} build, {redirect}")

    ch = Channel.from_environment()
    ch.start()
    ch.send({"type": "hello", "protocol": VERSION, "adapter": ADAPTER_VERSION,
             "build": nx2_build.BUILD, "test_redirect": hooks is not None})
    adapter = Adapter(ch, cfg)
    try:
        if hooks is not None:
            up = import_upstream(cfg.launcher_dir)
            log("test redirect: " + hooks.install(args.test_redirect, up.helper, up.launcher))
        adapter.start()
        return adapter.run()
    except HostGone:
        log("the host closed the protocol: exit")
        return 0
    except Cancelled:
        adapter.fatal("cancelled while starting")
        return 1


if __name__ == "__main__":
    sys.exit(main())
