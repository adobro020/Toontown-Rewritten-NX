# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the upstream drift check. Verifies that every name
the launcher adapter substitutes or calls (guest/adapter/nx2_contract.py)
is in the Simple TTR Launcher source with the expected signature, and that
every prompt text the adapter maps is still asked where it says.

    python3 tools/check_sttrl_contract.py [--launcher-dir DIR] [--pin]

Reads the source with ``ast`` only: importing it is never needed (and
``main.py`` would run its menu). ``--pin`` also checks that DIR's files are
byte-for-byte the pinned commit's (third_party/launcher.pin), by comparing
their git blob hashes with that commit's tree. Exit 0 with "contract: ok",
or 1 with one line per problem.

The first thing to run when the submodule is bumped (docs/upstream-notes.md).
"""

from __future__ import annotations

import argparse
import ast
import hashlib
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "guest" / "adapter"))

import nx2_contract  # noqa: E402

DEFAULT_DIR = ROOT / "third_party" / "Simple-TTR-Launcher"


def params_of(fn: ast.FunctionDef) -> tuple[str, ...]:
    a = fn.args
    out: list[str] = []
    positional = [*a.posonlyargs, *a.args]
    defaults = [None] * (len(positional) - len(a.defaults)) + list(a.defaults)
    for arg, default in zip(positional, defaults):
        out.append(arg.arg if default is None else f"{arg.arg}={ast.unparse(default)}")
    if a.vararg:
        out.append(f"*{a.vararg.arg}")
    for arg, default in zip(a.kwonlyargs, a.kw_defaults):
        out.append(arg.arg if default is None else f"{arg.arg}={ast.unparse(default)}")
    if a.kwarg:
        out.append(f"**{a.kwarg.arg}")
    return tuple(out)


def find_function(tree: ast.Module, qualname: str) -> ast.FunctionDef | None:
    scope: list[ast.stmt] = tree.body
    parts = qualname.split(".")
    for i, part in enumerate(parts):
        last = i == len(parts) - 1
        for node in scope:
            if last and isinstance(node, ast.FunctionDef) and node.name == part:
                return node
            if not last and isinstance(node, ast.ClassDef) and node.name == part:
                scope = node.body
                break
        else:
            return None
    return None


def module_imports(tree: ast.Module) -> list[str]:
    out = []
    for node in tree.body:
        if isinstance(node, ast.Import):
            out += [f"import {n.name}" + (f" as {n.asname}" if n.asname else "") for n in node.names]
        elif isinstance(node, ast.ImportFrom):
            out += [f"from {node.module} import {n.name}" for n in node.names]
    return out


def bound_names(tree: ast.Module) -> dict[str, int]:
    """Module-level names and how many times each is bound."""
    count: dict[str, int] = {}
    for node in tree.body:
        names: list[str] = []
        if isinstance(node, ast.Import):
            names = [(n.asname or n.name).split(".")[0] for n in node.names]
        elif isinstance(node, ast.ImportFrom):
            names = [n.asname or n.name for n in node.names]
        elif isinstance(node, (ast.FunctionDef, ast.ClassDef)):
            names = [node.name]
        elif isinstance(node, ast.Assign):
            names = [t.id for t in node.targets if isinstance(t, ast.Name)]
        for n in names:
            count[n] = count.get(n, 0) + 1
    return count


def calls(tree: ast.Module) -> list[tuple[str, set[str], list[ast.expr]]]:
    out = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Call):
            try:
                name = ast.unparse(node.func)
            except Exception:  # noqa: BLE001
                continue
            out.append((name, {k.arg for k in node.keywords if k.arg}, node.args))
    return out


def prompt_texts(tree: ast.Module, via: str) -> set[str]:
    """The string-literal first argument of each input/pwinput/confirm call."""
    func = {"input": ("input",), "pwinput": ("pwinput.pwinput",),
            "confirm": ("helper.confirm", "confirm")}[via]
    out = set()
    for name, _, args in calls(tree):
        if name in func and args and isinstance(args[0], ast.Constant) \
                and isinstance(args[0].value, str):
            out.add(args[0].value)
    return out


def string_constants(tree: ast.Module) -> list[str]:
    out = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Constant) and isinstance(node.value, str):
            out.append(node.value)
        elif isinstance(node, ast.JoinedStr):
            out.append("".join(v.value for v in node.values
                               if isinstance(v, ast.Constant) and isinstance(v.value, str)))
    return out


def check(launcher_dir: Path, contract: nx2_contract.Contract | None = None) -> list[str]:
    contract = contract or nx2_contract.Contract()
    problems: list[str] = []
    trees: dict[str, ast.Module] = {}
    for mod in ("helper", "launcher", "encrypt", "patcher"):
        path = launcher_dir / f"{mod}.py"
        try:
            trees[mod] = ast.parse(path.read_text(encoding="utf-8"), str(path))
        except (OSError, SyntaxError) as e:
            problems.append(f"{mod}.py: cannot read: {e}")
    if problems:
        return problems

    for f in contract.functions:
        node = find_function(trees[f.module], f.qualname)
        if node is None:
            problems.append(f"{f.module}.{f.qualname}: not defined ({f.why})")
        elif params_of(node) != f.params:
            problems.append(f"{f.module}.{f.qualname}: parameters {params_of(node)}, "
                            f"expected {f.params} ({f.why})")

    for m in contract.module_names:
        imports = module_imports(trees[m.module])
        if m.source not in imports:
            problems.append(f"{m.module}: no `{m.source}` ({m.why})")
        elif bound_names(trees[m.module]).get(m.name, 0) != 1:
            problems.append(f"{m.module}: `{m.name}` is bound more than once at module level")

    for c in contract.calls:
        found = [kw for name, kw, _ in calls(trees[c.module]) if name == c.func]
        if not found:
            problems.append(f"{c.module}: never calls {c.func} ({c.why})")
        elif not any(set(c.keywords) <= kw for kw in found):
            problems.append(f"{c.module}: {c.func} never called with {list(c.keywords)} ({c.why})")

    for p in contract.prompts:
        if p.text not in prompt_texts(trees[p.module], p.via):
            problems.append(f"{p.module}: no {p.via}({p.text!r}) (prompt {p.purpose})")

    for mod, texts in contract.texts.items():
        consts = string_constants(trees[mod])
        for t in texts:
            if not any(t in c for c in consts):
                problems.append(f"{mod}: the text {t!r} is gone")
    return problems


def check_pin(launcher_dir: Path) -> list[str]:
    """DIR's files equal the pinned commit's tree, blob for blob."""
    pin = (ROOT / "third_party" / "launcher.pin").read_text().strip()
    try:
        listing = subprocess.run(["git", "-C", str(DEFAULT_DIR), "ls-tree", "-r", pin],
                                 check=True, capture_output=True, text=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        return [f"pin: cannot list commit {pin[:12]}: {e}"]
    problems = []
    for line in listing.splitlines():
        meta, name = line.split("\t", 1)
        _, kind, blob = meta.split()
        if kind != "blob":
            continue
        path = launcher_dir / name
        if not path.exists():
            problems.append(f"pin: {name} missing")
            continue
        data = path.read_bytes()
        got = hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()
        if got != blob:
            problems.append(f"pin: {name} differs from {pin[:12]}")
    if pin != nx2_contract.LAUNCHER_COMMIT:
        problems.append(f"pin: third_party/launcher.pin is {pin[:12]}, the contract was written "
                        f"for {nx2_contract.LAUNCHER_COMMIT[:12]}: review nx2_contract.py")
    return problems


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--launcher-dir", type=Path, default=DEFAULT_DIR)
    p.add_argument("--pin", action="store_true", help="also compare the files with the pin")
    a = p.parse_args()
    problems = check(a.launcher_dir)
    if a.pin:
        problems += check_pin(a.launcher_dir)
    for line in problems:
        print(f"contract: FAIL {line}")
    if problems:
        return 1
    c = nx2_contract.Contract()
    print(f"contract: ok ({len(c.functions)} functions, {len(c.module_names)} module names, "
          f"{len(c.calls)} calls, {len(c.prompts)} prompts, "
          f"{sum(map(len, c.texts.values()))} texts{', files equal the pin' if a.pin else ''})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
