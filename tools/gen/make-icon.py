#!/usr/bin/env python3
"""Writes a 512x512 PNG icon (sce_sys/icon0.png): "MV MZ" in blocky letters on a gradient.
No image libraries needed. usage: make-icon.py out.png [label under the letters, e.g. SPIKE]"""
import struct, sys, zlib

FONT = {  # 5x7
    'M': ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    'V': ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    'Z': ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    'S': ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    'P': ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    'I': ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    'K': ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
    'E': ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    ' ': ["00000"] * 7,
}
W = H = 512
px = bytearray()
img = [[(20 + y // 8, 24 + y // 10, 60 + y // 5) for x in range(W)] for y in range(H)]

def text(s, cx, cy, scale, color):
    w = len(s) * 6 * scale - scale
    x0, y0 = cx - w // 2, cy - 7 * scale // 2
    for i, ch in enumerate(s):
        for r, row in enumerate(FONT[ch]):
            for c, bit in enumerate(row):
                if bit == '1':
                    for yy in range(scale):
                        for xx in range(scale):
                            img[y0 + r * scale + yy][x0 + (i * 6 + c) * scale + xx] = color

text("MV", W // 2, 150, 20, (250, 220, 120))
text("MZ", W // 2, 330, 20, (130, 210, 250))
if len(sys.argv) > 2:
    text(sys.argv[2].upper(), W // 2, 460, 7, (240, 240, 240))
raw = b"".join(b"\0" + bytes(v for p in row for v in p) for row in img)
def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
open(sys.argv[1], "wb").write(png)
