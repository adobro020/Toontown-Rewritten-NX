# SPDX-License-Identifier: GPL-2.0-only
"""Run by rootfs/build.sh with the image's own interpreter (in a chroot):
every distribution installed in /opt/python must be a line of the lock file
(name and version), and every line of the lock must be installed. Prints the
list; exits 1 on any difference. CPython's own pip is removed before this.
"""

import re
import sys
from importlib import metadata


def norm(name: str) -> str:
    return re.sub(r"[-_.]+", "-", name).lower()


def main() -> int:
    locked: dict[str, str] = {}
    for line in open(sys.argv[1], encoding="utf-8"):
        line = line.split("#", 1)[0].strip()
        if line:
            spec = line.split()[0]
            name, version = spec.split("==")
            locked[norm(name)] = version
    installed = {norm(d.metadata["Name"]): d.version for d in metadata.distributions()}
    bad = 0
    for name in sorted(installed):
        ok = locked.get(name) == installed[name]
        print(f"{'ok' if ok else 'NOT IN LOCK'}  {name}=={installed[name]}")
        bad += not ok
    for name in sorted(set(locked) - set(installed)):
        print(f"NOT INSTALLED  {name}=={locked[name]}")
        bad += 1
    print(f"{len(installed)} installed, {len(locked)} locked, {bad} differences")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
