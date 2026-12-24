#!/usr/bin/env python3
"""A splash-and-drip map for the base of a wall: coverage in alpha, nothing else.

No plaster map in the library carries staining - all three are smooth painted
plaster, and their luminance spread is four levels out of 255, so at any size
they read as one flat value. What a wall has that a map does not is dirt: the
band of splash where the pavement throws water and grit back at it, and the
drips that run down from every sill and string course.

This writes that band as coverage. The kit puts it on a quad in front of the
wall with the colour coming from the material factor, so one map serves brick,
stone and plaster alike.

    ./tools/make-grime-map.py
"""
import math
import os
import random

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'scenes', 'facade', 'tex')

WIDTH, HEIGHT = 1024, 512


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = random.Random(23)
    alpha = [[0.0] * WIDTH for _ in range(HEIGHT)]

    # The splash: dense at the ground, gone by about a metre and a half. v runs
    # top to bottom here, so row 0 is the top of the band.
    for y in range(HEIGHT):
        down = y / float(HEIGHT - 1)              # 0 at the top, 1 at the ground
        base = 0.92 * (down ** 2.6)
        for x in range(WIDTH):
            alpha[y][x] = base

    # Blotches: where the render has spalled or the ground has thrown grit.
    for _ in range(240):
        cx = rng.uniform(0, WIDTH)
        cy = rng.uniform(HEIGHT * 0.45, HEIGHT)
        rx = rng.uniform(6, 46)
        ry = rng.uniform(4, 26)
        strength = rng.uniform(0.15, 0.55)
        for y in range(max(0, int(cy - ry)), min(HEIGHT, int(cy + ry))):
            for x in range(max(0, int(cx - rx)), min(WIDTH, int(cx + rx))):
                dx = (x - cx) / rx
                dy = (y - cy) / ry
                d = dx * dx + dy * dy
                if d < 1.0:
                    alpha[y][x] = min(1.0, alpha[y][x] + strength * (1.0 - d) ** 2)

    # Drips: thin columns running down from the top of the band, thinning as
    # they go, which is what a wet wall actually does.
    for _ in range(90):
        cx = rng.uniform(0, WIDTH)
        width = rng.uniform(2.0, 7.0)
        start = rng.uniform(0.0, HEIGHT * 0.35)
        length = rng.uniform(HEIGHT * 0.25, HEIGHT * 0.85)
        strength = rng.uniform(0.25, 0.6)
        for y in range(int(start), min(HEIGHT, int(start + length))):
            fade = 1.0 - (y - start) / length
            for x in range(max(0, int(cx - width)), min(WIDTH, int(cx + width))):
                d = abs(x - cx) / width
                if d < 1.0:
                    alpha[y][x] = min(1.0, alpha[y][x] + strength * (1.0 - d) * fade)

    # Grain so the edge of the band is not a ruled line.
    for y in range(HEIGHT):
        for x in range(WIDTH):
            alpha[y][x] = max(0.0, min(1.0, alpha[y][x] + rng.uniform(-0.03, 0.03)))

    image = Image.new('RGBA', (WIDTH, HEIGHT), (255, 255, 255, 0))
    pixels = image.load()
    for y in range(HEIGHT):
        row = alpha[y]
        for x in range(WIDTH):
            a = int(row[x] * 255)
            if a:
                pixels[x, y] = (255, 255, 255, a)
    path = os.path.join(OUT, 'wall-grime.png')
    image.save(path, 'PNG', optimize=True)
    print('wall-grime.png', os.path.getsize(path), 'bytes', image.size)


if __name__ == '__main__':
    main()
