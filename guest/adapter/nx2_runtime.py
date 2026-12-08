# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the guest interpreter's runtime policy.

Installed at every interpreter start by ``sitecustomize`` (rootfs/build.sh
puts it in the image's site-packages). One rule for now:

**No processes (constraint C7).** gx implements ``clone`` for threads only:
there is no ``fork``, no ``vfork`` and no second program beside the first
(``execve`` replaces the one program in place, ADR 0009). Stock CPython
already fails fast on gx: ``subprocess`` gets ``ENOSYS`` from
``_posixsubprocess`` and raises ``OSError`` at once, and ``os.system``
returns ``127 << 8`` because glibc's ``posix_spawn`` fails. A status of 127
is easy to miss (the launcher's ``helper.clear()`` ignores it), so every
call that would start a process raises :class:`ProcessesUnsupported`
instead, an ``OSError`` with ``errno.ENOSYS`` that names the constraint.
Code that already copes with ``OSError`` (``ctypes.util.find_library``,
``webbrowser``, ``platform``) keeps working.

``os.execve`` and the other ``exec`` functions are left alone: they are how
the game is started (Phase 5). ``NX2_RUNTIME_POLICY=off`` in the
environment leaves everything stock (the guest tests compare both).
"""

from __future__ import annotations

import contextlib
import errno
import os
from collections.abc import Iterator
from typing import Any, NoReturn

__all__ = ["ProcessesUnsupported", "install", "installed", "stock_processes"]

_installed = False
# What install() replaced: (owner, attribute) -> the original.
_stock: dict[tuple[Any, str], Any] = {}


class ProcessesUnsupported(OSError):
    """A process was asked for; the console's runtime has none (C7)."""


def _refuse(what: str) -> NoReturn:
    raise ProcessesUnsupported(
        errno.ENOSYS,
        f"{what}: no processes on the console (gx runs threads only, C7)")


def _refusing(what: str) -> Any:
    def refuse(*args: Any, **kwargs: Any) -> NoReturn:
        _refuse(what)
    refuse.__name__ = what.rsplit(".", 1)[-1]
    refuse.__qualname__ = refuse.__name__
    refuse.__doc__ = f"Raises ProcessesUnsupported: {what} would start a process (C7)."
    return refuse


_OS_CALLS = ("system", "popen", "fork", "forkpty", "posix_spawn", "posix_spawnp",
             "spawnv", "spawnve", "spawnvp", "spawnvpe", "spawnl", "spawnle",
             "spawnlp", "spawnlpe")


def install() -> None:
    """Make process creation fail with :class:`ProcessesUnsupported`."""
    global _installed
    if _installed or os.environ.get("NX2_RUNTIME_POLICY") == "off":
        return
    for name in _OS_CALLS:
        if hasattr(os, name):
            _stock[(os, name)] = getattr(os, name)
            setattr(os, name, _refusing(f"os.{name}"))
    import subprocess

    def _execute_child(self: subprocess.Popen[Any], args: Any, *rest: Any,
                       **kwargs: Any) -> NoReturn:
        program = args if isinstance(args, (str, bytes)) else (list(args)[:1] or ["?"])[0]
        _refuse(f"subprocess.Popen({os.fsdecode(program)!r})")

    _stock[(subprocess.Popen, "_execute_child")] = subprocess.Popen._execute_child
    subprocess.Popen._execute_child = _execute_child  # type: ignore[method-assign]
    _installed = True


def installed() -> bool:
    return _installed


@contextlib.contextmanager
def stock_processes() -> Iterator[None]:
    """The stock functions back for a while (the guest tests check that gx
    itself fails fast too)."""
    ours = {key: getattr(*key) for key in _stock}
    for (owner, name), original in _stock.items():
        setattr(owner, name, original)
    try:
        yield
    finally:
        for (owner, name), replaced in ours.items():
            setattr(owner, name, replaced)
