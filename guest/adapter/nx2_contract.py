# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): what the adapter relies on in the pinned Simple TTR
Launcher, as data.

One table, two readers:

* the adapter (``nx2_shims``) maps each terminal prompt to a protocol prompt
  by its exact text, and substitutes exactly the names listed here;
* the drift check (``tools/check_sttrl_contract.py``) reads the launcher's
  source with ``ast`` (never importing it: ``main.py`` runs its menu at
  import) and fails when a name, a signature, an import or a prompt text is
  not where this table says. It is the first thing to run when the submodule
  is bumped.

Line numbers and the reasoning are in docs/recon/launcher-contract.md (at
af80b26, tag 4.0). Nothing here is imported from the launcher.
"""

from __future__ import annotations

from dataclasses import dataclass, field

LAUNCHER_COMMIT = "af80b26bbf06cbd9d25c53b225003bd310c00252"


@dataclass(frozen=True)
class Function:
    """``module.qualname`` is defined with exactly these parameters (in
    order; ``*args``/``**kwargs`` written as such, defaults as source)."""
    module: str
    qualname: str
    params: tuple[str, ...]
    why: str


@dataclass(frozen=True)
class ModuleName:
    """``module`` binds ``name`` at module level by an import (the adapter
    replaces that binding, so only that module sees the substitute)."""
    module: str
    name: str
    source: str          # "import X" or "from X import Y"
    why: str


@dataclass(frozen=True)
class Call:
    """``module`` calls ``func`` (dotted, as written) at least once, with at
    least these keyword arguments."""
    module: str
    func: str
    keywords: tuple[str, ...] = ()
    why: str = ""


@dataclass(frozen=True)
class Prompt:
    """A terminal prompt: the exact text passed to ``input``/``pwinput``/
    ``helper.confirm`` somewhere in ``module``, and what it becomes."""
    module: str
    via: str             # "input", "pwinput", "confirm"
    text: str
    kind: str            # protocol kind: text, secret, choice, confirm
    purpose: str         # stable key for the UI and the driver
    cancel: str | None = None   # the answer upstream itself reads as "cancel"


FUNCTIONS: tuple[Function, ...] = (
    Function("helper", "confirm", ("text", "lower_bound", "upper_bound"),
             "replaced by a choice/confirm prompt"),
    Function("helper", "clear", (), "replaced by nothing (os.system, C7)"),
    Function("helper", "quit_launcher", ("ret=0",), "replaced by fatal + exit"),
    Function("helper", "get_launcher_path", (), "replaced: launcher.json on data/"),
    Function("helper", "load_launcher_json", (), "called at start (first-run settings)"),
    Function("helper", "update_launcher_json", ("settings_data",), "called to enforce the policy"),
    Function("launcher", "Launcher.__init__", ("self",), "constructed once"),
    Function("launcher", "Launcher.prepare_login", ("self",), "command play"),
    Function("launcher", "Launcher.add_account", ("self",), "command add_account"),
    Function("launcher", "Launcher.change_account", ("self",), "command change_password"),
    Function("launcher", "Launcher.remove_account", ("self",), "command remove_account"),
    Function("launcher", "Launcher.toggle_account_storage", ("self",),
             "set_setting use-stored-accounts"),
    Function("patcher", "Patcher.__init__", ("self", "debug=False"),
             "subclassed: worker count capped"),
    Function("patcher", "Patcher.__download_worker", ("self", "ttr_dir", "download_info"),
             "wrapped in the subclass: a plan event with the number of files (Phase 6); the "
             "free-space check before the first download (Phase 9)"),
    Function("patcher", "Patcher.check_update", ("self", "ttr_dir", "patch_manifest"),
             "wrapped in the subclass: called once the login API said yes, a login stage event "
             "(Phase 9)"),
    Function("encrypt", "Encrypt.decrypt",
             ("self", "master_password_encoded", "data", "salt", "hashing_params=None"),
             "wrapped: a decrypted password is a secret the moment it exists"),
    Function("encrypt", "Encrypt.verify_master_password",
             ("self", "settings_data", "msg='\\nYou have made too many password attempts.'"),
             "asked once at start to move accounts saved under a master password (ADR 0026)"),
    Function("helper", "add_keyring_account", ("username", "password"),
             "saved passwords go to the account file through the keyring (ADR 0026)"),
    Function("helper", "get_keyring_password", ("username",), "a saved account's password"),
    Function("helper", "remove_keyring_account", ("username",), "remove_account"),
)

MODULE_NAMES: tuple[ModuleName, ...] = (
    ModuleName("launcher", "subprocess", "import subprocess",
               "replaced in launcher only: the game start becomes handoff + execve"),
    ModuleName("launcher", "requests", "import requests",
               "replaced in launcher only: login answers' tokens and cookie registered as secrets"),
    ModuleName("launcher", "patcher", "import patcher", "patcher.Patcher looked up at call time"),
    ModuleName("launcher", "pwinput", "import pwinput", "pwinput.pwinput replaced"),
    ModuleName("encrypt", "pwinput", "import pwinput", "pwinput.pwinput replaced"),
    ModuleName("patcher", "tqdm", "from tqdm.auto import tqdm",
               "replaced in patcher only: progress events"),
    ModuleName("launcher", "platform", "import platform",
               "replaced in launcher only: system() is Linux (TTREngine, Box64)"),
    ModuleName("patcher", "sys", "import sys",
               "replaced in patcher only: sys.platform is linux (the Linux files)"),
    ModuleName("helper", "time", "import time", "debug builds' test hooks scale retry waits"),
    ModuleName("launcher", "time", "import time", "debug builds' test hooks scale queue waits"),
)

CALLS: tuple[Call, ...] = (
    Call("launcher", "subprocess.Popen", ("args", "cwd"), "the Linux game start"),
    Call("launcher", "subprocess.run", ("args", "cwd"), "the game start with display-logging"),
    Call("launcher", "requests.post", ("url", "data"), "the login API"),
    Call("launcher", "patcher.Patcher", (), "constructed per update check"),
    Call("patcher", "tqdm.wrapattr", ("total", "desc"), "download progress"),
    Call("patcher", "tqdm", ("total", "desc"), "decompress progress"),
    Call("patcher", "concurrent.futures.ThreadPoolExecutor", ("max_workers",),
         "worker count read from self.cpus"),
    Call("launcher", "os.path.join", (), "TTREngine path in the install directory"),
    Call("launcher", "platform.system", (), "picks TTREngine for 'Linux'"),
)

# Every input/pwinput/confirm text of the pinned launcher outside main.py.
PROMPTS: tuple[Prompt, ...] = (
    Prompt("launcher", "input", "Enter token: ", "secret", "token"),
    Prompt("launcher", "input", "Enter username to store or 0 to cancel: ", "text",
           "username", cancel="0"),
    Prompt("launcher", "pwinput", "Enter password to store: ", "secret", "password"),
    Prompt("launcher", "pwinput", "Enter new password: ", "secret", "new_password"),
    Prompt("launcher", "input", "Enter username: ", "text", "username"),
    Prompt("launcher", "pwinput", "Enter password: ", "secret", "password"),
    Prompt("launcher", "input", "Enter your desired installation path or 0 to cancel: ",
           "text", "install_path", cancel="0"),
    Prompt("launcher", "confirm", "Enter account number or 0 to cancel: ", "choice",
           "account", cancel="0"),
    Prompt("launcher", "confirm", "Enter 1 to confirm or 0 to cancel: ", "confirm",
           "confirm_keyring", cancel="0"),
    Prompt("patcher", "confirm", "Enter 1 to confirm or 0 to cancel: ", "confirm",
           "confirm_create_dir", cancel="0"),
    Prompt("encrypt", "confirm", "Enter 1 to confirm or 0 to cancel: ", "confirm",
           "confirm_remove_encryption", cancel="0"),
    Prompt("encrypt", "pwinput", "Create a master password: ", "secret", "new_master_password"),
    Prompt("encrypt", "pwinput", "Enter your master password: ", "secret", "master_password"),
    Prompt("helper", "input", "Press enter to quit.", "text", "quit"),
)

# The exact strings the adapter keys on besides prompts (status texts it
# never parses for logic, but whose presence the scenario tests check).
TEXTS: dict[str, tuple[str, ...]] = {
    "launcher": ("Login successful!", "Requesting login...", "You are queued in position "),
    "helper": ("Retrying...", "Invalid choice. Try again."),
    "patcher": ("One or more downloads failed. ",),
    "encrypt": ("The password entered was incorrect.",),
}


def prompt_for(module: str, via: str, text: str) -> Prompt | None:
    for p in PROMPTS:
        if p.module == module and p.via == via and p.text == text:
            return p
    return None


@dataclass
class Contract:
    functions: tuple[Function, ...] = FUNCTIONS
    module_names: tuple[ModuleName, ...] = MODULE_NAMES
    calls: tuple[Call, ...] = CALLS
    prompts: tuple[Prompt, ...] = PROMPTS
    texts: dict[str, tuple[str, ...]] = field(default_factory=lambda: dict(TEXTS))
