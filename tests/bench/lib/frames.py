#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
#
# Toontown-Rewritten-NX (unofficial) - compares a captured frame (the GL shim's PNG,
# guest/shims/gl/capture.c) with its golden image (Phase 8). No imaging
# library: the bench container has python3 and zlib only.
#
# usage: frames.py compare <captured.png> <golden.png> [--tolerance N] [--max-bad F]
#   A pixel is bad when one of its channels differs by more than N (16 by
#   default: rounding and the last bit of filtering differ between GPUs);
#   the frames match when at most F of the pixels are bad (0.005: edges
#   rasterised a pixel apart) and the mean difference is under 2. Prints one
#   line; exit 0 when they match, 1 when not, 2 when a file cannot be read.
#        frames.py info <file.png>
#        frames.py pack <in.png> <out.png>   the same pixels, deflated (the
#            shim writes stored blocks; golden images are kept small)
import struct
import sys
import zlib


def read_png(path: str) -> tuple[int, int, bytes]:
    """Width, height and the RGBA bytes (rows top to bottom)."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat = 8, b""
    w = h = depth = ctype = 0
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos : pos + 4])
        kind = data[pos + 4 : pos + 8]
        body = data[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
    if depth != 8 or ctype not in (2, 6):
        raise ValueError(f"{path}: only 8-bit RGB or RGBA (got depth {depth}, type {ctype})")
    bpp = 4 if ctype == 6 else 3
    raw = zlib.decompress(idat)
    stride = w * bpp
    out = bytearray(w * h * 4)
    prev = bytearray(stride)
    for y in range(h):
        filt = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)])
        for i in range(stride if filt else 0):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if filt == 1:
                line[i] = (line[i] + a) & 0xFF
            elif filt == 2:
                line[i] = (line[i] + b) & 0xFF
            elif filt == 3:
                line[i] = (line[i] + (a + b) // 2) & 0xFF
            elif filt == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
        if bpp == 4:
            out[y * stride : (y + 1) * stride] = line
        else:
            for x in range(w):
                o = (y * w + x) * 4
                out[o : o + 3] = line[x * 3 : x * 3 + 3]
                out[o + 3] = 255
        prev = line
    return w, h, bytes(out)


def pack(src: str, dst: str) -> int:
    w, h, px = read_png(src)
    raw = b"".join(b"\x00" + px[y * w * 4 : (y + 1) * w * 4] for y in range(h))

    def chunk(kind: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))

    with open(dst, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))
    return 0


def compare(captured: str, golden: str, tolerance: int, max_bad: float) -> int:
    try:
        cw, ch, c = read_png(captured)
        gw, gh, g = read_png(golden)
    except (OSError, ValueError, zlib.error) as e:
        print(f"frames: {e}")
        return 2
    if (cw, ch) != (gw, gh):
        print(f"frames: {captured} is {cw}x{ch}, the golden image {gw}x{gh}")
        return 1
    bad = 0
    total = 0
    # Per pixel: the largest channel difference (alpha is always opaque).
    for i in range(0, len(c), 4):
        d = max(abs(c[i] - g[i]), abs(c[i + 1] - g[i + 1]), abs(c[i + 2] - g[i + 2]))
        total += d
        if d > tolerance:
            bad += 1
    pixels = cw * ch
    mean = total / pixels
    ok = bad <= max_bad * pixels and mean < 2.0
    print(
        f"frames: {captured.rsplit('/', 1)[-1]} against {golden.rsplit('/', 1)[-1]}: "
        f"{bad} of {pixels} pixels differ by more than {tolerance} ({100.0 * bad / pixels:.3f}%), "
        f"mean difference {mean:.3f}: {'match' if ok else 'DIFFERENT'}"
    )
    return 0 if ok else 1


def main() -> int:
    args = sys.argv[1:]
    if len(args) >= 3 and args[0] == "compare":
        tol, max_bad = 16, 0.005
        if "--tolerance" in args:
            tol = int(args[args.index("--tolerance") + 1])
        if "--max-bad" in args:
            max_bad = float(args[args.index("--max-bad") + 1])
        return compare(args[1], args[2], tol, max_bad)
    if len(args) == 3 and args[0] == "pack":
        return pack(args[1], args[2])
    if len(args) == 2 and args[0] == "info":
        w, h, px = read_png(args[1])
        print(f"{args[1]}: {w}x{h}, centre pixel {tuple(px[((h // 2) * w + w // 2) * 4 : ((h // 2) * w + w // 2) * 4 + 4])}")
        return 0
    print(__doc__ or "usage: frames.py compare <captured.png> <golden.png> | info <file.png>", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
