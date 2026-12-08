#!/usr/bin/env python3.12
# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - checks that an AArch64 program holds no
# instruction the Switch 1's Cortex-A57 does not have (ADR 0032): the A57 is
# ARMv8.0-A with CRC32 and the cryptographic extension, and nothing later.
# What it looks for, in objdump's disassembly of every function:
#   - LSE atomics (ARMv8.1): cas*, casp*, ld<op>*, st<op>*, swp*;
#   - the other ARMv8.1-8.7 instructions a compiler emits: sqrdmlah/sqrdmlsh,
#     sdot/udot, ldapr/ldapur/stlur, fjcvtzs, fcmla/fcadd, frint32/64,
#     pointer authentication's non-hint forms (ldraa, retaa, braa...),
#     bfloat16 and int8 matrix instructions, ld64b/st64b;
#   - half-precision arithmetic (ARMv8.2 FP16) on h registers;
#   - SVE (z and p registers).
# Hint-space instructions (paciasp, autiasp, bti, ...) execute as NOPs on an
# A57 and are allowed. The Switch 1 build is compiled with devkitPro's A57
# flags (-march=armv8-a+crc+crypto) and its libraries for the same CPU;
# this is the check that nothing linked in says otherwise.
#
#   tools/check_a57.py [--objdump aarch64-none-elf-objdump] <elf or object>...
#
# Exit 0 when clean; 1 with each offending instruction's function listed.
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from collections import Counter, defaultdict

_LSE = (
    r"casp?(a|al|l)?[bh]?"
    r"|ld(add|clr|eor|set|smax|smin|umax|umin)(a|al|l)?[bh]?"
    r"|st(add|clr|eor|set|smax|smin|umax|umin)l?[bh]?"
    r"|swp(a|al|l)?[bh]?"
)
_LATER = (
    r"sqrdml[as]h|sdot|udot|usdot|sudot|ldapr[bh]?|ldapur(s?[bhw])?|stlur[bh]?"
    r"|fjcvtzs|fcmla|fcadd|frint(32|64)[xz]|ldra[ab]|reta[ab]|bra[ab]z?|blra[ab]z?|eretaa|eretab"
    r"|bfdot|bfmmla|bfmlal[bt]|bfcvtn2?|bfcvt|smmla|ummla|usmmla|ld64b|st64bv?0?|rmif|setf8|setf16|cfinv"
    r"|axflag|xaflag|cpy\w*|set[pme]\w*|irg|stg|stzg|st2g|ldg|subp|subps|addg|subg"
)
BAD_MNEMONIC = re.compile(rf"^(?:{_LSE}|{_LATER})$")
# FP16 arithmetic: an FP data-processing instruction on h registers. Loads,
# stores, moves and conversions to or from h are ARMv8.0 (fcvt, ldr h...).
# fcvtzs and the other conversions from h to an integer are FP16 too.
FP16_ALLOWED = {"fcvt", "fcvtl", "fcvtl2", "fcvtn", "fcvtn2"}
H_REG = re.compile(r"\bh([0-9]|[12][0-9]|3[01])\b")
FP16_VEC = re.compile(r"\bv([0-9]|[12][0-9]|3[01])\.[48]h\b")
SVE_REG = re.compile(r"\b[zp]([0-9]|[12][0-9]|3[01])\.[bhsdq]\b|\bp([0-9]|1[0-5])/[zm]\b")
FUNC = re.compile(r"^[0-9a-f]+ <(.+)>:$")
INSN = re.compile(r"^\s+[0-9a-f]+:\t(\S+)\s*(.*)$")


def offending(mnemonic: str, operands: str) -> str | None:
    """Why this instruction is not an A57's, or None."""
    if BAD_MNEMONIC.match(mnemonic):
        return "ARMv8.1+ (LSE or later)"
    if SVE_REG.search(operands):
        return "SVE"
    if mnemonic.startswith("f") and mnemonic not in FP16_ALLOWED:
        if H_REG.search(operands) or FP16_VEC.search(operands):
            return "ARMv8.2 FP16"
    return None


def scan(lines: list[str]) -> dict[str, Counter[str]]:
    found: dict[str, Counter[str]] = defaultdict(Counter)
    func = "?"
    for line in lines:
        m = FUNC.match(line)
        if m:
            func = m.group(1)
            continue
        m = INSN.match(line)
        if not m:
            continue
        mnemonic, operands = m.group(1), m.group(2)
        why = offending(mnemonic, operands)
        if why:
            found[func][f"{mnemonic} ({why})"] += 1
    return found


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[2] if __doc__ else None)
    ap.add_argument("--objdump", default="aarch64-none-elf-objdump")
    ap.add_argument("files", nargs="+")
    args = ap.parse_args()
    bad = 0
    for path in args.files:
        out = subprocess.run([args.objdump, "-d", "--no-show-raw-insn", path], check=True,
                             capture_output=True, text=True).stdout
        lines = out.splitlines()
        insns = sum(1 for line in lines if INSN.match(line))
        found = scan(lines)
        if not found:
            print(f"check_a57: {path}: {insns} instructions, none an A57 lacks")
            continue
        bad += 1
        total = sum(sum(c.values()) for c in found.values())
        print(f"check_a57: {path}: {total} instruction(s) an A57 lacks, in {len(found)} function(s):")
        for func, counts in sorted(found.items())[:40]:
            print(f"  {func}: " + ", ".join(f"{k} x{v}" for k, v in counts.most_common()))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
