# SPDX-License-Identifier: GPL-2.0-only
"""The guest's 100 MB patch fixture (tests/guest/python/t_patch.py): a
bz2 file that decompresses to 100 MiB, made the same every time from a seed.
No game data: pseudo-random words and bytes, compressible about as much as
a game file, so bz2 has real work to do.

    python3 tools/make_fixture.py <out.bz2>      writes <out.bz2> and <out.bz2>.json

The JSON holds the sizes and SHA-1s the test checks (the launcher's patcher
checks SHA-1 of the compressed download and of the file it decompresses).
An existing file whose JSON matches this script's version is kept.
"""

from __future__ import annotations

import bz2
import hashlib
import json
import random
import sys
from pathlib import Path

VERSION = 1
SIZE = 100 << 20
SEED = "Toontown-Rewritten-NX fixture 1"


def generate() -> bytes:
    rng = random.Random(SEED)
    letters = "etaoinshrdlcumwfgypbvkjxqz"
    words = ["".join(rng.choices(letters, k=rng.randint(2, 11))) for _ in range(30000)]
    dictionary = " ".join(rng.choices(words, k=200000)).encode()
    out = bytearray()
    while len(out) < SIZE:
        if rng.random() < 0.125:
            out += rng.randbytes(rng.randint(256, 4096))
        else:
            n = rng.randint(256, 4096)
            at = rng.randrange(len(dictionary) - n)
            out += dictionary[at:at + n]
    return bytes(out[:SIZE])


def main() -> int:
    out = Path(sys.argv[1])
    meta_path = out.with_name(out.name + ".json")
    if out.exists() and meta_path.exists():
        meta = json.loads(meta_path.read_text())
        if meta.get("version") == VERSION and hashlib.sha1(out.read_bytes()).hexdigest() == meta["sha1_compressed"]:
            print(f"fixture: {out} kept")
            return 0
    data = generate()
    packed = bz2.compress(data, 9)
    meta = {
        "version": VERSION,
        "size": len(data),
        "sha1": hashlib.sha1(data).hexdigest(),
        "size_compressed": len(packed),
        "sha1_compressed": hashlib.sha1(packed).hexdigest(),
    }
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(packed)
    meta_path.write_text(json.dumps(meta, indent=1) + "\n")
    print(f"fixture: {out}, {len(packed)} bytes for {len(data)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
