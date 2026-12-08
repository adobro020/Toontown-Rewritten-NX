# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the host bridge from Python (``libnx2host.so``,
guest/shims/nx2host.h), through ctypes.

Plain calls only: ctypes calls C through libffi's ``ffi_call``, which needs
no executable memory. Callbacks (``CFUNCTYPE`` objects called from C) are
not used here: libffi makes them with closures, which want memory that is
writable and executable (constraint C2).

Off gx (the Mac, plain Linux) :func:`available` is False and the calls
return None.
"""

from __future__ import annotations

import ctypes
from dataclasses import dataclass

LIBRARY = "libnx2host.so"
SYS, SYS_LOG, SYS_INFO, SYS_SECRET = 0, 1, 2, 3
LOG_INFO, LOG_WARN, LOG_ERROR = 0, 1, 2


class _Info(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32), ("threads", ctypes.c_uint32),
                ("committed", ctypes.c_uint64), ("blocks", ctypes.c_uint64),
                ("blocks_peak", ctypes.c_uint64), ("code", ctypes.c_uint32),
                ("code_peak", ctypes.c_uint32), ("nx2like", ctypes.c_uint32),
                ("host", ctypes.c_uint32)]


@dataclass(frozen=True)
class Info:
    threads: int
    committed: int      # bytes of guest memory committed now
    blocks: int         # kernel memory blocks (C6), now
    blocks_peak: int
    code: int           # code mappings (C2), now
    code_peak: int
    nx2like: bool
    host: str           # "bench", "switch2" or "switch1"


_lib: ctypes.CDLL | None = None
_tried = False


def _load() -> ctypes.CDLL | None:
    global _lib, _tried
    if not _tried:
        _tried = True
        try:
            lib = ctypes.CDLL(LIBRARY)
        except OSError:
            return None
        lib.nx2host_version.restype = ctypes.c_int
        lib.nx2host_info.argtypes = [ctypes.POINTER(_Info)]
        lib.nx2host_info.restype = ctypes.c_int
        lib.nx2host_log.argtypes = [ctypes.c_int, ctypes.c_char_p]
        lib.nx2host_log.restype = ctypes.c_int
        lib.nx2host_secret.argtypes = [ctypes.c_char_p]
        lib.nx2host_secret.restype = ctypes.c_int
        if lib.nx2host_version() >= 1:
            _lib = lib
    return _lib


def available() -> bool:
    return _load() is not None


def info() -> Info | None:
    lib = _load()
    if lib is None:
        return None
    raw = _Info(size=ctypes.sizeof(_Info))
    if lib.nx2host_info(ctypes.byref(raw)) < 0:
        return None
    return Info(raw.threads, raw.committed, raw.blocks, raw.blocks_peak, raw.code,
                raw.code_peak, bool(raw.nx2like), {1: "bench", 2: "switch2", 3: "switch1"}.get(raw.host, "?"))


def log(text: str, level: int = LOG_INFO) -> bool:
    """One line to the host log, through its redaction filter."""
    lib = _load()
    return lib is not None and lib.nx2host_log(level, text.encode("utf-8", "replace")) >= 0


def secret(value: str) -> bool:
    """The host's log filter learns ``value`` (sys.secret): it never shows
    it. False if there is no host, or it refused (its table is full, or the
    value is over 512 bytes)."""
    lib = _load()
    raw = value.encode("utf-8")
    if lib is None or not raw or len(raw) > 512 or b"\n" in raw or b"\0" in raw:
        return False
    return lib.nx2host_secret(raw) == 0
