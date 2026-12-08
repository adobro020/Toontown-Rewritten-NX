# SPDX-License-Identifier: GPL-2.0-only
"""The launcher's cryptography (encrypt.py): Fernet, and Argon2id with the
pinned launcher's parameters (t=3, m=65536 KiB, p=4, 32 bytes), checked
against a known answer computed on the Mac with the same cryptography
version. Time and peak memory of the derivation are recorded:

- guest memory: committed bytes from the host bridge, sampled every 2 ms on
  a second thread while the derivation runs (gx's data, the alias region on
  the console);
- the kernel library's memory: MemFree of /proc/meminfo (256 MB in all,
  tmpfs and the page cache live there), before and after.
"""

from __future__ import annotations

import sys
import threading
import time

import nx2host
import nx2test
from cryptography.fernet import Fernet, InvalidToken
from cryptography.hazmat.primitives.kdf.argon2 import Argon2id

PARAMS = {"t": 3, "m": 65536, "p": 4}
KAT_PASSWORD = b"Toontown-Rewritten-NX known answer"
KAT_SALT = b"Toontown-Rewritten-NX kat salt"
KAT_DIGEST = "88773b7ea94e2a0e9803d259b68968195842e8074e3a0061b2db2ca76294e511"


def kernel_free() -> int:
    with open("/proc/meminfo") as f:
        for line in f:
            if line.startswith("MemFree:"):
                return int(line.split()[1]) << 10
    return -1


def derive() -> bytes:
    return Argon2id(salt=KAT_SALT, length=32, iterations=PARAMS["t"],
                    memory_cost=PARAMS["m"], lanes=PARAMS["p"]).derive(KAT_PASSWORD)


def main() -> int:
    t = nx2test.Test("py-crypto")
    key = Fernet.generate_key()
    f = Fernet(key)
    secret = "a password that is only a test".encode()
    token = f.encrypt(secret)
    t.check("Fernet round trip", f.decrypt(token) == secret)
    t.raises("Fernet refuses another key", lambda: Fernet(Fernet.generate_key()).decrypt(token),
             InvalidToken)
    tampered = token[:-6] + (b"AAAAAA" if token[-6:] != b"AAAAAA" else b"BBBBBB")
    t.raises("Fernet refuses an altered message", lambda: f.decrypt(tampered), InvalidToken)

    base = nx2host.info()
    peak = [base.committed if base else 0]
    stop = threading.Event()

    def sample() -> None:
        while not stop.is_set():
            info = nx2host.info()
            if info:
                peak[0] = max(peak[0], info.committed)
            time.sleep(0.002)

    sampler = threading.Thread(target=sample, daemon=True)
    kfree = kernel_free()
    sampler.start()
    with nx2test.timed() as took:
        got = t.run("Argon2id with the launcher's parameters", derive)
    stop.set()
    sampler.join()
    kfree_after = kernel_free()
    if got is not None:
        t.check("Argon2id matches the known answer", got.hex() == KAT_DIGEST, got.hex())
        nx2test.metric("argon2id.seconds", took[0], "s")
    if base:
        extra = (peak[0] - base.committed) / 2**20
        print(f"guest memory: {base.committed >> 20} MB committed before, "
              f"{peak[0] >> 20} MB at most during the derivation ({extra:+.0f} MB)")
        nx2test.metric("argon2id.guest_peak_extra", extra, "MB")
        # 64 MiB of Argon2 memory, and the guest has ~6,959 MB (ADR 0010).
        t.check("guest memory peak within budget", extra < 512, f"{extra:.0f} MB")
    print(f"kernel memory free: {kfree >> 20} MB before, {kfree_after >> 20} MB after")
    nx2test.metric("argon2id.kernel_free_after", kfree_after / 2**20, "MB")
    t.check("the kernel library's memory is untouched by it",
            kfree_after > 0 and kfree - kfree_after < 16 << 20,
            f"{(kfree - kfree_after) >> 20} MB less")
    # The derivation a second time (warm): what a second account costs.
    with nx2test.timed() as took2:
        again = t.run("Argon2id again", derive)
    t.check("the same key again", again == got)
    nx2test.metric("argon2id.seconds_warm", took2[0], "s")
    return t.finish()


if __name__ == "__main__":
    sys.exit(main())
