# SPDX-License-Identifier: GPL-2.0-only
"""Every module the pinned launcher imports, then the launcher's own modules
(not main.py: it is the text menu and runs at import).

The list is read from the launcher's source in the image
(/opt/Toontown-Rewritten-NX/launcher, unmodified), so it cannot drift from the code.
Prints "imports done" (the console's start-up figure is measured from the
host log: "TEST py-imports begin" to this line) and, from the host bridge,
the code mappings in use (constraint C2: RO's 512 per session).
"""

from __future__ import annotations

import time

T0 = time.perf_counter()

import sys  # noqa: E402

SPAWNS: list[str] = []
sys.addaudithook(lambda ev, args: SPAWNS.append(f"{ev} {args[:2]}") if ev in (
    "subprocess.Popen", "os.posix_spawn", "os.system", "os.fork", "os.spawn") else None)

import ast  # noqa: E402
import importlib  # noqa: E402
import os  # noqa: E402

import nx2test  # noqa: E402

LAUNCHER = "/opt/Toontown-Rewritten-NX/launcher"
OWN = {"launcher", "patcher", "encrypt", "helper", "main"}
WINDOWS_ONLY = {"winreg"}


def launcher_imports() -> list[str]:
    names: set[str] = set()
    for f in sorted(os.listdir(LAUNCHER)):
        if f.endswith(".py"):
            tree = ast.parse(open(os.path.join(LAUNCHER, f), encoding="utf-8").read())
            for node in ast.walk(tree):
                if isinstance(node, ast.Import):
                    names.update(a.name for a in node.names)
                elif isinstance(node, ast.ImportFrom) and node.module and not node.level:
                    names.add(node.module)
    return sorted(n for n in names if n.split(".")[0] not in OWN | WINDOWS_ONLY)


def main() -> int:
    t = nx2test.Test("py-imports")
    modules = t.run("read the launcher's imports", launcher_imports) or []
    t.check(f"the launcher imports {len(modules)} modules", len(modules) >= 20,
            ", ".join(modules))
    for name in modules:
        t.run(f"import {name}", lambda name=name: importlib.import_module(name))
    sys.path.insert(0, LAUNCHER)
    for name in ("helper", "encrypt", "patcher", "launcher"):
        t.run(f"import the launcher's {name}", lambda name=name: importlib.import_module(name))
    done = time.perf_counter()
    print(f"imports done: {len(modules)} modules and the launcher's 4 in "
          f"{done - T0:.3f} s after the interpreter's start-up", flush=True)
    nx2test.metric("imports.in_interpreter", done - T0, "s")

    extensions = sorted({m.__file__ for m in list(sys.modules.values())
                         if (getattr(m, "__file__", None) or "").endswith(".so")})
    print(f"extension modules loaded: {len(extensions)}", *extensions, sep="\n  ")
    nx2test.metric("imports.extension_modules", len(extensions), "files")
    import nx2host
    info = nx2host.info()
    if t.check("the host bridge answers", info is not None):
        assert info is not None
        print(f"host {info.host}{' (nx2-like)' if info.nx2like else ''}: code mappings "
              f"{info.code} (at most {info.code_peak}) of 512, kernel blocks {info.blocks} "
              f"(at most {info.blocks_peak}), {info.committed >> 20} MB committed, "
              f"{info.threads} threads")
        nx2test.metric("imports.code_mappings", info.code, "mappings")
        nx2test.metric("imports.code_mappings_peak", info.code_peak, "mappings")
        nx2test.metric("imports.committed", info.committed / 2**20, "MB")
        # At least half of RO's 512 left for later (acceptance criterion).
        t.check("code mappings leave half of the 512", info.code_peak <= 256,
                f"{info.code_peak} at most")
    # Nothing asked for a process (C7); keyring.get_keyring() would, probing
    # the macOS backend with ldconfig (tests choose the backend explicitly).
    t.check("the imports asked for no process", not SPAWNS, "; ".join(SPAWNS))
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
