#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Writes the x86-64 "program" the x86data test maps (architecture decision 4).

Not a real program: an ELF64 header of machine EM_X86_64 (62), then four
pages whose 32-bit words include the bit patterns gx rewrites in aarch64
code -- svc #0 (0xD4000001) and mrs x0..x30, cntvct_el0 (0xD53BE040 | reg) --
among varied filler. If gx treated the file as aarch64 code, those words
would change when the file is mapped executable; the test checks they do not.
"""
import struct
import sys

PAGE = 4096
SVC0 = 0xD4000001
CNTVCT = 0xD53BE040


def main(path: str) -> None:
    ident = b"\x7fELF" + bytes([2, 1, 1, 0]) + bytes(8)  # ELF64, little endian, SysV
    # e_type ET_DYN, e_machine EM_X86_64, e_version 1, then zeros.
    header = ident + struct.pack("<HHI", 3, 62, 1) + bytes(64 - 16 - 8)
    words = []
    for i in range(4 * PAGE // 4 - len(header) // 4):
        if i % 97 == 5:
            words.append(SVC0)
        elif i % 89 == 7:
            words.append(CNTVCT | (i % 31))
        else:
            words.append((i * 2654435761) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(header + struct.pack(f"<{len(words)}I", *words))


if __name__ == "__main__":
    main(sys.argv[1])
