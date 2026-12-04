#!/usr/bin/env python3
"""Converts binary PPM files (P6) to PNG — standard library only.

tools/ppm2png.py IN.ppm OUT.png [--scale N]
"""

import argparse
import struct
import zlib


def read_ppm(path: str) -> tuple[int, int, bytes]:
    with open(path, "rb") as f:
        data = f.read()
    fields: list[bytes] = []
    pos = 0
    while len(fields) < 4:
        while data[pos : pos + 1].isspace():
            pos += 1
        if data[pos : pos + 1] == b"#":
            pos = data.index(b"\n", pos) + 1
            continue
        start = pos
        while not data[pos : pos + 1].isspace():
            pos += 1
        fields.append(data[start:pos])
    if fields[0] != b"P6" or fields[3] != b"255":
        raise ValueError(f"{path}: only P6 with maxval 255 supported")
    w, h = int(fields[1]), int(fields[2])
    pixels = data[pos + 1 : pos + 1 + w * h * 3]
    return w, h, pixels


def scale(w: int, h: int, px: bytes, n: int) -> tuple[int, int, bytes]:
    rows = []
    for y in range(h):
        row = b"".join(px[(y * w + x) * 3 : (y * w + x) * 3 + 3] * n for x in range(w))
        rows.extend([row] * n)
    return w * n, h * n, b"".join(rows)


def write_png(path: str, w: int, h: int, px: bytes) -> None:
    def chunk(tag: bytes, body: bytes) -> bytes:
        crc = zlib.crc32(tag + body) & 0xFFFFFFFF
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", crc)

    raw = b"".join(b"\x00" + px[y * w * 3 : (y + 1) * w * 3] for y in range(h))
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--scale", type=int, default=1)
    a = ap.parse_args()
    w, h, px = read_ppm(a.src)
    if a.scale > 1:
        w, h, px = scale(w, h, px, a.scale)
    write_png(a.dst, w, h, px)


if __name__ == "__main__":
    main()
