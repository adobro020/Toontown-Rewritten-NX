# SPDX-License-Identifier: GPL-2.0-only
"""Toontown-Rewritten-NX (unofficial): the adapter's files as an image carries them.

    python3 tools/stage_adapter.py --build debug|release DEST

Copies guest/adapter/*.py into DEST (rootfs/build.sh: /opt/Toontown-Rewritten-NX/adapter)
and writes nx2_build.py with the build's name. A release copy has no
nx2_testhooks.py: the test redirection is not in it at all, so no flag can
turn it on (docs/protocol.md, "Test redirection"; the test
tests/unit/test_adapter_release.py starts a release copy with the flag).
"""

from __future__ import annotations

import argparse
import shutil
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / "guest" / "adapter"
DEBUG_ONLY = {"nx2_testhooks.py"}
NOT_IN_IMAGE = {"sitecustomize.py"}   # installed into site-packages instead


def stage(build: str, dest: Path) -> list[str]:
    if build not in ("debug", "release"):
        raise ValueError(build)
    dest.mkdir(parents=True, exist_ok=True)
    copied = []
    for f in sorted(SRC.glob("*.py")):
        if f.name in NOT_IN_IMAGE or (build == "release" and f.name in DEBUG_ONLY):
            continue
        if f.name == "nx2_build.py":
            text = f.read_text().replace('BUILD = "debug"', f'BUILD = "{build}"')
            if f'BUILD = "{build}"' not in text:
                raise SystemExit("stage_adapter: nx2_build.py has no BUILD line")
            (dest / f.name).write_text(text)
        else:
            shutil.copyfile(f, dest / f.name)
        copied.append(f.name)
    return copied


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--build", required=True, choices=["debug", "release"])
    p.add_argument("dest", type=Path)
    a = p.parse_args()
    names = stage(a.build, a.dest)
    print(f"stage_adapter: {a.build}: {len(names)} files in {a.dest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
