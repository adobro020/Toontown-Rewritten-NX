# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the launcher adapter's main program.

    python3.12 /opt/Toontown-Rewritten-NX/adapter/nx2_launcher.py [--test-redirect CONFIG]

Runs the unmodified Simple TTR Launcher (launcher.Launcher, patcher, encrypt,
helper; never main.py) with every terminal call site replaced (nx2_shims),
driven by the host over protocol version 1 (docs/protocol.md) on the
descriptors NX2_HOST_IN and NX2_HOST_OUT. The same file runs on macOS (unit
tests, tools/drive.py), on the gx bench and on the console.

Credential policy (ADR 0026, replacing ADR 0012's master password): saved
passwords go through upstream's own OS-keyring path into one scrambled file
on data/ (nx2_keyring, Fernet), whose key is a random file beside it. No
master password; nothing stores a password in launcher.json. The install
directory is the game/ mount, always.

The first line of the log (stderr) says which build this is and whether the
test redirection is on.
"""

from __future__ import annotations

import argparse
import base64
import errno
import json
import os
import re
import shutil
import sys
import traceback
from typing import Any

import nx2_build
import nx2_news
import nx2_runtime
import nx2_secrets
from nx2_protocol import VERSION, Cancelled, Channel, HostGone
from nx2_shims import Config, HandoffRefused, NoSpace, Shims, Upstream, import_upstream, log

ADAPTER_VERSION = "0.7.1"
COMMANDS = ("play", "add_account", "change_password", "remove_account", "get_settings",
            "set_setting", "quit")
# tempfile.TemporaryDirectory names: "tmp" + 8 of [a-z0-9_] (CPython's
# _RandomNameSequence). The patcher stages downloads in one inside the
# install directory; a process that ended silently (C1) leaves it.
STALE_TEMP = re.compile(r"^tmp[a-z0-9_]{8}$")
NO_SPACE = {errno.ENOSPC, errno.EFBIG, errno.EDQUOT}
# Upstream's keyring service name and its launcher.json placeholder
# (helper.add_keyring_account, launcher.add_account).
KEYRING_SERVICE = "Simple-TTR-Launcher"
KEYRING_PASS = "KEYRING_PASS"
# The account file and its key, in data/launcher/ beside launcher.json.
ACCOUNTS_FILE = "accounts.nx2"
ACCOUNTS_KEY = "accounts.key"
# The key is 32 random bytes, not something a person chose: stretching it
# buys nothing, so Argon2id at its smallest cost (8 KiB, one pass).
ACCOUNTS_KDF = {"t": 1, "m": 8, "p": 1}
# What upstream's master password left in launcher.json.
MASTER_KEYS = ("password-verification", "salt-verification")


class Adapter:
    def __init__(self, channel: Channel, config: Config) -> None:
        self.ch = channel
        self.cfg = config
        self.shims = Shims(channel, config)
        self.up: Upstream | None = None
        self.launcher: Any = None

    # -- start -------------------------------------------------------------------
    def first_run_settings(self) -> None:
        """Before upstream creates launcher.json with its defaults (install
        directory next to the source): our own, storage off until the first
        account, passwords through the keyring (our account file)."""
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
                                 "use-os-keyring": True}}
        tmp = path + ".new"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(settings, f, indent=4)
        os.replace(tmp, path)
        log(f"first run: {path} written (saved passwords go to {ACCOUNTS_FILE})")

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
        when saved accounts are not in the account file yet (they must be
        moved first: move_accounts)."""
        assert self.up is not None
        data = self.launcher.settings_data
        s = data["launcher"]
        changed = False
        if s.get("ttr-dir") != self.cfg.game:
            s["ttr-dir"] = self.cfg.game
            changed = True
        outside = s.get("use-password-encryption") or not s.get("use-os-keyring") or any(
            a.get("password") != KEYRING_PASS for a in data["accounts"].values())
        if outside:
            if data["accounts"]:
                if changed:
                    self.up.helper.update_launcher_json(data)
                return "saved accounts are not in the app's account file"
            # Nothing saved: only the settings change.
            s["use-password-encryption"] = False
            s["use-os-keyring"] = True
            for key in MASTER_KEYS:
                s.pop(key, None)
            changed = True
        if changed:
            self.up.helper.update_launcher_json(data)
        return None

    def start(self) -> None:
        self.up = import_upstream(self.cfg.launcher_dir)
        self.shims.install(self.up)
        self.clean_stale_temp()
        os.makedirs(self.cfg.settings_dir, exist_ok=True)
        self._install_store()
        # helper renames ./login.json (relative to the working directory).
        os.chdir(self.cfg.settings_dir)
        self.first_run_settings()
        self._new_launcher()
        if self.policy():
            self.move_accounts()
            reason = self.policy()
            if reason:
                self.fatal(reason)
        self.check_store()
        self.send_accounts()
        self.send_settings()

    def _new_launcher(self) -> None:
        assert self.up is not None
        self.launcher = self.up.launcher.Launcher()
        self.shims.launcher_obj = self.launcher

    # -- the account file (ADR 0026) ---------------------------------------------
    def _install_store(self) -> None:
        """Upstream's keyring calls go to one file on data/ (nx2_keyring),
        scrambled with a random key kept beside it. Not a secret from anyone
        who has the card (ADR 0026: the owner's choice over a master
        password); it keeps passwords out of launcher.json, logs, reports
        and a glance over FTP. On the Mac the tests never touch the user's
        keychain: the backend is set explicitly."""
        import keyring

        import nx2_keyring

        key_path = os.path.join(self.cfg.settings_dir, ACCOUNTS_KEY)

        class Store(nx2_keyring.NX2Keyring):
            def get_password(self, service: str, username: str) -> str | None:
                value = super().get_password(service, username)
                if value:
                    nx2_secrets.register(value)   # rule 4: from here on, redacted
                return value

        self.store = Store(path=os.path.join(self.cfg.settings_dir, ACCOUNTS_FILE),
                           secret_callback=lambda: self._account_key(key_path),
                           kdf_params=ACCOUNTS_KDF)
        keyring.set_keyring(self.store)

    @staticmethod
    def _account_key(path: str) -> bytes:
        """The account file's key: read, or made on first use. Written to a
        new file and renamed (C1: a crash leaves no key or the whole key)."""
        try:
            with open(path, "rb") as f:
                key = f.read().strip()
            if len(key) >= 43:                     # 32 bytes in base64
                return key
        except FileNotFoundError:
            pass
        key = base64.urlsafe_b64encode(os.urandom(32))
        tmp = path + ".new"
        with open(tmp, "wb") as f:
            f.write(key)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, path)
        return key

    def move_accounts(self) -> None:
        """Accounts saved by an earlier version (encrypted with a master
        password, ADR 0012) or brought from a desktop (in clear): into the
        account file, once. The master password is asked one last time; a
        cancel or three wrong ones set launcher.json aside (kept, not
        deleted) and start with no saved accounts."""
        assert self.up is not None
        data = self.launcher.settings_data
        s = data["launcher"]
        accounts = data["accounts"]
        names = [accounts[f"account{n}"]["username"] for n in range(1, len(accounts) + 1)
                 if f"account{n}" in accounts]
        if len(names) != len(accounts) or (s.get("use-os-keyring") and any(
                a.get("password") == KEYRING_PASS for a in accounts.values())):
            # Numbered oddly, or kept in a desktop's own keyring: nothing here
            # can read them.
            self._set_aside("they are kept in a desktop's keyring, which this console cannot read")
            return
        master = None
        if s.get("use-password-encryption"):
            self.shims.status("Saved accounts no longer need a master password. Type it one last "
                              "time to move them into the app's account file.", "info")
            try:
                master = self.launcher.encrypt.verify_master_password(
                    data, "\nYou made too many password attempts. No changes have been made.")
            except Cancelled:
                master = None
            if not master:
                self._set_aside("the master password was not given")
                return
        plain: list[str] = []
        try:
            for n in range(1, len(accounts) + 1):
                acc = accounts[f"account{n}"]
                if master:
                    plain.append(self.launcher.encrypt.decrypt(
                        master, acc["password"], acc["salt"]))
                else:
                    nx2_secrets.register(acc["password"])
                    plain.append(acc["password"])
        except Exception as e:  # noqa: BLE001 - a damaged entry: set the file aside
            log(f"moving the saved accounts: {type(e).__name__}")
            self._set_aside("a saved password could not be decrypted")
            return
        # The account file first, then launcher.json: a crash between them
        # (C1) leaves launcher.json as it was, and the next start moves them
        # again.
        for name, pw in zip(names, plain):
            self.store.set_password(KEYRING_SERVICE, name, pw)
        for acc in accounts.values():
            acc["password"] = KEYRING_PASS
            acc.pop("salt", None)
        s["use-password-encryption"] = False
        s["use-os-keyring"] = True
        for key in MASTER_KEYS:
            s.pop(key, None)
        self.up.helper.update_launcher_json(data)
        log(f"moved {len(names)} saved account(s) into {ACCOUNTS_FILE}")
        self.shims.status(f"{len(names)} saved account(s) moved. No master password is needed "
                          "any more.", "info")

    def _set_aside(self, why: str) -> None:
        """launcher.json renamed to launcher.json.old (the user's file: kept),
        and a new one with no saved accounts."""
        path = os.path.join(self.cfg.settings_dir, "launcher.json")
        os.replace(path, path + ".old")
        log(f"saved accounts not moved ({why}): launcher.json kept as launcher.json.old")
        self.first_run_settings()
        self._new_launcher()
        self.shims.status(f"The saved accounts could not be moved ({why}). Add them again; "
                          "the old settings are kept in data/launcher/launcher.json.old.", "warn")

    def check_store(self) -> None:
        """Every saved account has its password in the account file. One
        that has not (the file or its key deleted or damaged) is removed
        from the list, with a message, rather than logging in with no
        password."""
        assert self.up is not None
        data = self.launcher.settings_data
        accounts = data["accounts"]
        if not accounts:
            return
        try:
            missing = [a["username"] for a in accounts.values()
                       if not self.store.get_password(KEYRING_SERVICE, a["username"])]
        except Exception as e:  # noqa: BLE001 - WrongSecret, damaged, unreadable
            log(f"the account file cannot be read: {type(e).__name__}")
            path = self.store.path
            if os.path.exists(path):
                os.replace(path, path + ".old")
            missing = [a["username"] for a in accounts.values()]
        if not missing:
            return
        kept = [a for a in (accounts[f"account{n}"] for n in range(1, len(accounts) + 1))
                if a["username"] not in missing]
        data["accounts"] = {f"account{n}": a for n, a in enumerate(kept, 1)}
        self.up.helper.update_launcher_json(data)
        log(f"{len(missing)} saved account(s) had no password in {ACCOUNTS_FILE}: removed")
        self.shims.status(f"{len(missing)} saved account(s) could not be read from the account "
                          "file and were removed from the list. Add them again.", "warn")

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
        return bool(self.launcher.add_account())

    def change_password(self, cmd: dict[str, Any]) -> bool:
        return bool(self.launcher.change_account())

    def remove_account(self, cmd: dict[str, Any]) -> bool:
        return bool(self.launcher.remove_account())

    def set_setting(self, cmd: dict[str, Any]) -> bool:
        name, value = cmd.get("name"), cmd.get("value")
        refused = {
            "use-password-encryption": "saved passwords are always in the app's account file",
            "use-os-keyring": "saved passwords are always in the app's account file",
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
    parser = argparse.ArgumentParser(description="Toontown-Rewritten-NX launcher adapter (unofficial)")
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
        # The login screen's news (ADR 0031): after the redirect, so tests
        # ask the fake server; NX2_NEWS=0 leaves it out.
        if os.environ.get("NX2_NEWS", "1") != "0":
            nx2_news.start(cfg.cache, ch.send, log)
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
