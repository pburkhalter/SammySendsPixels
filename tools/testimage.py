#!/usr/bin/env python3
"""Generates synthetic test images (PPM, 480×270 like the TV) — standard library only.

tools/testimage.py thirds OUT.ppm   thirds red | green | blue (tests)
tools/testimage.py scene  OUT.ppm   scene with color gradients (documentation)
"""

import argparse
import math

W, H = 480, 270


def thirds(x: int, y: int) -> tuple[int, int, int]:
    if x < W // 3:
        return (255, 0, 0)
    if x < 2 * W // 3:
        return (0, 255, 0)
    return (0, 0, 255)


def scene(x: int, y: int) -> tuple[int, int, int]:
    """Evening sky with sun, violet left edge, turquoise right edge, dark ground."""
    t = y / H
    r = int(40 + 215 * t)
    g = int(60 + 90 * t)
    b = int(160 - 120 * t)
    if math.hypot(x - 300, y - 150) < 40:
        r, g, b = 255, 220, 120
    if x < 60:
        r, g, b = (r + 140) // 2, g // 3, (b + 200) // 2
    if x >= W - 60:
        r, g, b = r // 4, (g + 200) // 2, (b + 190) // 2
    if y >= 0.8 * H:
        r, g, b = 20, 50 + (x % 40), 25
    return (r, g, b)


def write_ppm(path: str, pixel) -> None:
    data = bytearray()
    for y in range(H):
        for x in range(W):
            data.extend(pixel(x, y))
    with open(path, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (W, H) + bytes(data))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kind", choices=["thirds", "scene"])
    ap.add_argument("out")
    a = ap.parse_args()
    write_ppm(a.out, thirds if a.kind == "thirds" else scene)


if __name__ == "__main__":
    main()
