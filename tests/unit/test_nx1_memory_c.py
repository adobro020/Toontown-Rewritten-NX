# SPDX-License-Identifier: GPL-2.0-only
"""Builds and runs tests/unit/c/test_nx1_memory.c: the Switch 1's guest memory
(runtime/host/nx.c without __SWITCH2__; ADR 0033, ADR 0034) against a model
of the kernel's records. The sections are cut out of nx.c as it is, by the
lines that start and end them, so the test runs the code that ships."""
from __future__ import annotations

import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.unit.test_log_c import SANITIZERS, WARNINGS, compiler

ROOT = Path(__file__).resolve().parents[2]
NX_C = ROOT / "runtime/host/nx.c"
SOURCE = ROOT / "tests/unit/c/test_nx1_memory.c"


def cut(lines: list[str], start: str, end: str, last: bool = False) -> str:
    """The lines from the one that starts with `start` (the last such with
    `last`) to the first after it that starts with `end`, both kept."""
    starts = [i for i, line in enumerate(lines) if line.startswith(start)]
    if not starts:
        raise AssertionError(f"nx.c has no line starting {start!r}")
    first = starts[-1] if last else starts[0]
    for i in range(first + 1, len(lines)):
        if lines[i].startswith(end):
            return "".join(lines[first:i + 1])
    raise AssertionError(f"nx.c has no {end!r} after {start!r}")


def sections() -> dict[str, str]:
    lines = NX_C.read_text().splitlines(keepends=True)
    # The Switch 1's host_decommit() is the last one in the file.
    decommit = cut(lines, "int host_decommit(void *addr, size_t len)", "}", last=True)
    memory = cut(lines, "static int unmap_pages(size_t p, size_t n)", "int host_decommit", last=True)
    return {
        "nx1_leaf.inc": cut(lines, "#define PG_MAPPED 0x80", "static Handle self;"),
        "nx1_pool.inc": cut(lines, "static size_t page_of(void *addr)", "#define KERNEL_BLOCKS_MAX"),
        "nx1_memory.inc": memory.rsplit("int host_decommit", 1)[0] + decommit,
    }


class Nx1Memory(unittest.TestCase):
    def build_and_run(self, flags: list[str]) -> subprocess.CompletedProcess[str]:
        cc = compiler()
        if cc is None:
            self.fail("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            for name, text in sections().items():
                (Path(tmp) / name).write_text(text)
            exe = Path(tmp) / "test_nx1_memory"
            # The sections hold helpers only the console's code calls.
            build = subprocess.run([cc, *WARNINGS, "-Wno-unused-function", "-Wno-sign-compare",
                                    f"-I{tmp}", *flags, "-g", "-O1", "-o", str(exe), str(SOURCE)],
                                   capture_output=True, text=True)
            if build.returncode != 0:
                return build
            return subprocess.run([str(exe)], capture_output=True, text=True, timeout=300)

    def test_memory(self) -> None:
        run = self.build_and_run(SANITIZERS)
        if run.returncode != 0 and "sanitize" in (run.stderr or ""):
            run = self.build_and_run([])
        self.assertEqual(run.returncode, 0, msg=f"{run.stdout}\n{run.stderr}")
        self.assertIn("nx1_memory: 0 failures", run.stdout)


if __name__ == "__main__":
    unittest.main()
