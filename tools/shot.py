#!/usr/bin/env python3
"""Converts a CEmu autotester VRAM dump (8bpp, 1 or 2 buffers) to PNG using the game palette.
usage: shot.py dump.bin out_prefix [palette.bin]   -> out_prefix_a.png [, out_prefix_b.png]
"""
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from palette import PALETTE, GROUPS  # noqa: E402


def png(path, w, h, rgb_rows):
    raw = b"".join(b"\x00" + r for r in rgb_rows)

    def ch(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + ch(b"IDAT", zlib.compress(raw, 6)) + ch(b"IEND", b""))


def main():
    data = open(sys.argv[1], "rb").read()
    pal = [rgb for _, rgb in PALETTE]
    pal += [(255, 0, 255)] * (256 - len(pal))
    # palette slots animated at runtime (side ground / gravel / track bed): base colours
    names = dict(PALETTE)
    for _, base, n, name in GROUPS:
        pal[base:base + n] = [names[name]] * n
    pal[255] = (255, 255, 255)
    if len(sys.argv) > 3 and os.path.exists(sys.argv[3]):   # real LCD palette dump (1555)
        raw = open(sys.argv[3], "rb").read()
        pal = []
        for i in range(256):
            v = raw[2 * i] | raw[2 * i + 1] << 8
            pal.append((((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31))
    lut = [bytes(c) for c in pal]
    n = len(data) // 76800
    for b in range(n):
        buf = data[b * 76800:(b + 1) * 76800]
        rows = []
        for y in range(240):
            rows.append(b"".join(lut[v] for v in buf[y * 320:(y + 1) * 320]))
        png(f"{sys.argv[2]}_{'ab'[b]}.png", 320, 240, rows)


if __name__ == "__main__":
    main()
