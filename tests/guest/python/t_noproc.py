# SPDX-License-Identifier: GPL-2.0-only
"""No processes on gx (constraint C7): every way the launcher or its
libraries could start one fails at once with a clear exception, instead of
hanging or ending the process.

With the runtime policy (guest/adapter/nx2_runtime.py, set up by
sitecustomize in every guest interpreter): ``ProcessesUnsupported``, an
OSError with ENOSYS that names C7. Stock CPython (the policy undone for the
second half) also fails fast: subprocess raises OSError(ENOSYS), os.system
returns 127 << 8. Each call must come back within a second.
"""

from __future__ import annotations

import errno
import os
import subprocess
import sys
import time
import webbrowser

import nx2_runtime
import nx2test

QUICK = 1.0


def timed_call(fn):  # type: ignore[no-untyped-def]
    t = time.perf_counter()
    try:
        return fn(), None, time.perf_counter() - t
    except BaseException as e:  # noqa: BLE001
        return None, e, time.perf_counter() - t


def main() -> int:
    t = nx2test.Test("py-noproc")
    t.check("the runtime policy is installed at start (sitecustomize)", nx2_runtime.installed())
    calls = {
        "subprocess.run": lambda: subprocess.run(["clear"]),
        "subprocess.Popen": lambda: subprocess.Popen(["/opt/python/bin/python3.12", "-c", "0"]),
        "subprocess.check_output": lambda: subprocess.check_output(["uname", "-p"]),
        "os.system": lambda: os.system("clear"),
        "os.popen": lambda: os.popen("ls"),
        "os.fork": os.fork,
        "os.posix_spawn": lambda: os.posix_spawn("/bin/true", ["true"], {}),
    }
    for name, fn in calls.items():
        _, e, took = timed_call(fn)
        ok = isinstance(e, nx2_runtime.ProcessesUnsupported) and e.errno == errno.ENOSYS \
            and "C7" in str(e) and took < QUICK
        t.check(f"{name} raises ProcessesUnsupported at once", ok,
                f"{type(e).__name__ if e else 'returned'}: {e} in {took * 1000:.1f} ms")
    # What the launcher calls (helper.clear, webbrowser.open in launcher.py)
    # copes: webbrowser answers False, nothing hangs.
    result, e, took = timed_call(lambda: webbrowser.open("https://example.invalid/"))
    t.check("webbrowser.open answers False at once", result is False and e is None and took < QUICK,
            f"{result!r} {e!r} in {took * 1000:.1f} ms")

    # The stock functions, undone: gx itself must fail fast too.
    with nx2_runtime.stock_processes():
        _, e, took = timed_call(lambda: subprocess.run(["clear"]))
        t.check("stock subprocess.run: OSError ENOSYS at once",
                isinstance(e, OSError) and not isinstance(e, nx2_runtime.ProcessesUnsupported)
                and e.errno == errno.ENOSYS and took < QUICK,
                f"{type(e).__name__ if e else 'returned'}: {e} in {took * 1000:.1f} ms")
        result, e, took = timed_call(lambda: os.system("clear"))
        t.check("stock os.system: status 127 at once",
                e is None and result is not None and os.waitstatus_to_exitcode(result) == 127
                and took < QUICK, f"{result!r} {e!r} in {took * 1000:.1f} ms")
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
