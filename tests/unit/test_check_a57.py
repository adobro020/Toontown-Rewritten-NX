# SPDX-License-Identifier: GPL-2.0-only
"""tools/check_a57.py's rules (ADR 0032): what a Cortex-A57 lacks is found
in objdump's text, and what it has is not, without a toolchain."""
from __future__ import annotations

import unittest

from tools import check_a57

DISASSEMBLY = """
build/nx1/x.elf:     file format elf64-littleaarch64

Disassembly of section .text:

0000000000001000 <clean>:
    1000:\tldaxr\tw1, [x0]
    1004:\tstlxr\tw2, w1, [x0]
    1008:\tcrc32cx\tw0, w0, x1
    100c:\taese\tv0.16b, v1.16b
    1010:\tpaciasp
    1014:\tfcvt\th0, s1
    1018:\tldr\th2, [x0]
    101c:\tfadd\ts0, s1, s2
    1020:\tfmla\tv0.4s, v1.4s, v2.4s
    1024:\tret

0000000000002000 <atomics>:
    2000:\tldaddal\tw1, w2, [x0]
    2004:\tcasal\tx1, x2, [x0]
    2008:\tswpb\tw1, w2, [x0]
    200c:\tstaddl\tw1, [x0]
    2010:\tldapr\tx0, [x1]

0000000000003000 <later>:
    3000:\tfadd\th0, h1, h2
    3004:\tfmla\tv0.8h, v1.8h, v2.8h
    3006:\tfcvtzs\tw0, h1
    3008:\tsdot\tv0.4s, v1.16b, v2.16b
    300c:\tld1d\t{z0.d}, p0/z, [x0]
"""


class CheckA57(unittest.TestCase):
    def test_clean_function_has_nothing(self) -> None:
        found = check_a57.scan(DISASSEMBLY.splitlines())
        self.assertNotIn("clean", found)

    def test_lse_and_rcpc_found(self) -> None:
        found = check_a57.scan(DISASSEMBLY.splitlines())
        names = {k.split()[0] for k in found["atomics"]}
        self.assertEqual(names, {"ldaddal", "casal", "swpb", "staddl", "ldapr"})

    def test_fp16_dot_and_sve_found(self) -> None:
        found = check_a57.scan(DISASSEMBLY.splitlines())
        reasons = " ".join(found["later"])
        self.assertIn("fadd (ARMv8.2 FP16)", reasons)
        self.assertIn("fmla (ARMv8.2 FP16)", reasons)
        self.assertIn("sdot", reasons)
        self.assertIn("fcvtzs (ARMv8.2 FP16)", reasons)
        self.assertIn("ld1d (SVE)", reasons)

    def test_armv8_0_exclusives_and_plain_names_pass(self) -> None:
        for mnemonic, operands in [("ldxr", "x0, [x1]"), ("stlr", "x0, [x1]"), ("ldar", "w0, [x1]"),
                                   ("stp", "x29, x30, [sp, #-16]!"), ("ldp", "x0, x1, [x2]"),
                                   ("ld1", "{v0.8h}, [x0]"), ("fcvtl", "v0.4s, v1.4h"),
                                   ("fcvt", "h0, s1"), ("ldr", "h0, [x0]")]:
            self.assertIsNone(check_a57.offending(mnemonic, operands), mnemonic)


if __name__ == "__main__":
    unittest.main()
