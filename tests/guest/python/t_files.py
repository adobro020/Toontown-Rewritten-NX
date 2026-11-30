# SPDX-License-Identifier: GPL-2.0-only
"""Files where the launcher will keep them:

- ``tempfile`` lands on cache/ (TMPDIR; the launcher stages downloads there,
  and tmpfs lives in the kernel library's 256 MB): a 16 MiB temporary file
  is written and read back;
- a JSON settings file on data/ round trips (written whole, as the
  launcher's helper.update_launcher_json does, and replaced atomically, as
  nx2_keyring does);
- folders of data/ and cache/ list what was written in them (issue #16: the
  console listed none; the patcher lists the install folder);
- HOME and XDG_* are on data/.
"""

from __future__ import annotations

import errno
import json
import os
import shutil
import sys
import tempfile

import nx2test


def listing(t: nx2test.Test, folder: str, expect: set[str]) -> None:
    try:
        names = set(os.listdir(folder))
    except OSError as e:
        t.check(f"list {folder}", False, f"{errno.errorcode.get(e.errno or 0, e.errno)}: {e}")
        return
    print(f"{folder}: {len(names)} entries: {sorted(names)[:20]}")
    t.check(f"list {folder} shows what was written", expect <= names,
            f"missing {sorted(expect - names)}")
    with os.scandir(folder) as it:
        kinds = {e.name: ("dir" if e.is_dir() else "file") for e in it if e.name in expect}
    t.check(f"scandir {folder} tells files from folders",
            all(kinds.get(n) == ("dir" if n.endswith(".d") else "file") for n in expect), str(kinds))


def main() -> int:
    t = nx2test.Test("py-files")
    for var, where in (("TMPDIR", nx2test.CACHE), ("HOME", nx2test.DATA),
                       ("XDG_CONFIG_HOME", nx2test.DATA), ("XDG_DATA_HOME", nx2test.DATA),
                       ("XDG_STATE_HOME", nx2test.DATA), ("XDG_CACHE_HOME", nx2test.CACHE)):
        value = os.environ.get(var, "")
        t.check(f"{var} is on {where}", value.startswith(where + "/") and os.path.isdir(value),
                repr(value))
    t.check("tempfile.gettempdir() is on cache/",
            tempfile.gettempdir().startswith(nx2test.CACHE + "/"), tempfile.gettempdir())
    with tempfile.NamedTemporaryFile(prefix="nx2-") as f:
        t.check("a temporary file is made on cache/", f.name.startswith(nx2test.CACHE + "/"), f.name)
        block = os.urandom(1 << 20)
        for _ in range(16):
            f.write(block)
        f.flush()
        f.seek(0)
        same = all(f.read(1 << 20) == block for _ in range(16))
        t.check("16 MiB written and read back", same)

    settings_dir = os.path.join(nx2test.DATA, "nx2-test", "settings.d")
    os.makedirs(settings_dir, exist_ok=True)
    path = os.path.join(nx2test.DATA, "nx2-test", "launcher.json")
    settings = {"accounts": {}, "launcher": {"ttr-dir": "/mnt/game", "use-stored-accounts": True,
                                             "use-password-encryption": True, "note": "ü 日本"}}
    with open(path, "w", encoding="utf-8") as f:
        json.dump(settings, f, indent=4)
    with open(path, encoding="utf-8") as f:
        t.check("JSON settings round trip on data/", json.load(f) == settings)
    settings["launcher"]["display-logging"] = True
    tmp = path + ".new"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(settings, f)
        f.flush()
        os.fsync(f.fileno())
    t.run("os.replace over the old settings", lambda: os.replace(tmp, path))
    with open(path, encoding="utf-8") as f:
        t.check("the replaced settings read back", json.load(f) == settings)
    listing(t, os.path.join(nx2test.DATA, "nx2-test"), {"launcher.json", "config.json", "settings.d"})

    marker = os.path.join(nx2test.CACHE, "nx2-test-listing.d")
    os.makedirs(marker, exist_ok=True)
    with open(os.path.join(nx2test.CACHE, "nx2-test-listing.txt"), "w") as f:
        f.write("listed\n")
    listing(t, nx2test.CACHE, {"nx2-test-listing.txt", "nx2-test-listing.d"})
    usage = shutil.disk_usage(nx2test.CACHE)
    print(f"cache/: {usage.free >> 20} MB free of {usage.total >> 20} MB")
    os.unlink(os.path.join(nx2test.CACHE, "nx2-test-listing.txt"))
    os.rmdir(marker)
    os.unlink(path)
    os.rmdir(settings_dir)
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
