# SPDX-License-Identifier: GPL-2.0-only
"""What the launcher's patcher does to a download, on the 100 MB fixture in
cache/ (tools/make_fixture.py; the bench run and the console's deploy put
it there): SHA-1 of the compressed file, bz2 decompression to a file in
cache/, SHA-1 of the result, with throughput recorded. Then a bsdiff patch
applied in place (bsdiff4.file_patch_inplace, as patcher.py does).

The patcher reads the compressed download whole and writes the decompressed
file in one go (patcher.py __decompress_file); this does the same, plus a
streamed decompression to compare.
"""

from __future__ import annotations

import bz2
import hashlib
import os
import random
import sys

import bsdiff4
import nx2test

CHUNK = 1 << 20


def sha1_file(path: str) -> str:
    h = hashlib.sha1()
    with open(path, "rb") as f:
        while chunk := f.read(CHUNK):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    t = nx2test.Test("py-patch")
    fx = nx2test.config()["fixture"]
    work = os.path.join(nx2test.CACHE, "nx2-test-patch")
    os.makedirs(work, exist_ok=True)
    out = os.path.join(work, "decompressed.bin")
    mib = fx["size"] / 2**20

    with nx2test.timed() as took:
        digest = t.run("SHA-1 of the compressed fixture", lambda: sha1_file(fx["path"]))
    t.check("the compressed fixture's SHA-1", digest == fx["sha1_compressed"], str(digest))
    nx2test.metric("patch.sha1_compressed", fx["size_compressed"] / 2**20 / took[0], "MiB/s")

    def whole() -> None:
        with open(fx["path"], "rb") as f:
            data = bz2.decompress(f.read())
        with open(out, "wb") as f:
            f.write(data)
    with nx2test.timed() as took:
        t.run("bz2 decompression, whole (as patcher.py)", whole)
    nx2test.metric("patch.bz2_whole", mib / took[0], "MiB/s")
    nx2test.metric("patch.bz2_whole_seconds", took[0], "s")
    with nx2test.timed() as took:
        digest = t.run("SHA-1 of the decompressed file", lambda: sha1_file(out))
    t.check("the decompressed file's SHA-1", digest == fx["sha1"], str(digest))
    t.check("the decompressed file's size", os.path.getsize(out) == fx["size"])
    nx2test.metric("patch.sha1", mib / took[0], "MiB/s")

    def streamed() -> str:
        h = hashlib.sha1()
        with bz2.open(fx["path"], "rb") as f:
            while chunk := f.read(CHUNK):
                h.update(chunk)
        return h.hexdigest()
    with nx2test.timed() as took:
        digest = t.run("bz2 decompression, streamed", streamed)
    t.check("streamed SHA-1", digest == fx["sha1"], str(digest))
    nx2test.metric("patch.bz2_streamed", mib / took[0], "MiB/s")
    os.unlink(out)

    # bsdiff: a 4 MiB file and a version with scattered edits.
    rng = random.Random(4)
    old = bytearray(rng.randbytes(4 << 20))
    new = bytearray(old)
    for _ in range(200):
        at = rng.randrange(len(new) - 64)
        new[at:at + 64] = rng.randbytes(64)
    new += rng.randbytes(65536)
    target = os.path.join(work, "file.bin")
    patch = os.path.join(work, "file.patch")
    with open(target, "wb") as f:
        f.write(old)
    with nx2test.timed() as took:
        t.run("bsdiff4.file_diff", lambda: bsdiff4.file_diff(target, _write(work, bytes(new)), patch))
    nx2test.metric("patch.bsdiff_diff", took[0], "s")
    with nx2test.timed() as took:
        t.run("bsdiff4.file_patch_inplace", lambda: bsdiff4.file_patch_inplace(target, patch))
    nx2test.metric("patch.bsdiff_patch", took[0], "s")
    t.check("the patched file is the new version",
            sha1_file(target) == hashlib.sha1(new).hexdigest())
    for f in ("file.bin", "file.patch", "new.bin"):
        os.unlink(os.path.join(work, f))
    os.rmdir(work)
    return t.finish()


def _write(work: str, data: bytes) -> str:
    path = os.path.join(work, "new.bin")
    with open(path, "wb") as f:
        f.write(data)
    return path


if __name__ == "__main__":
    sys.exit(main())
