#!/usr/bin/env python3
"""A plaster wall map with something in it, built from the library photograph.

Every plaster map in the library is a smooth painted wall: the 4K photograph of
painted plaster has a luminance spread of four levels out of 255, and so do the
blue plaster and the ambientCG stucco. At any resolution they read as one flat
value, which is why the plaster half of the row was the flattest thing in the
frame. A higher resolution of the same smooth wall would not help.

So this keeps the photograph and adds the two things a real rendered wall has
and a studio photograph of one does not: trowel mottling at the scale the eye
reads from the pavement, and relief, as a normal map derived from a height
field rather than from the photograph's own flat luminance.

    ./tools/make-plaster-maps.py

Writes a Poly Haven style set next to the library entry it came from.
"""
import math
import os
import random

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'Assets', 'Library', 'Textures', 'Plaster', 'PolyHaven', 'painted_plaster_wall')
OUT = os.path.join(ROOT, 'Assets', 'Library', 'Textures', 'Plaster', 'PolyHaven', 'nawah_plaster')
STEM = 'nawah_plaster'
SIZE = 1024

# Metres per texture repeat. The kit maps plaster at this size, so a feature of
# 0.18 m in the map is 0.18 m on the wall.
TILE_METRES = 2.0


def value_noise(width, height, cells, rng):
    """A tileable value-noise field in [0,1], smoothly interpolated."""
    grid = [[rng.random() for _ in range(cells)] for _ in range(cells)]
    out = [[0.0] * width for _ in range(height)]
    for y in range(height):
        fy = y / float(height) * cells
        y0 = int(fy) % cells
        y1 = (y0 + 1) % cells
        ty = fy - int(fy)
        ty = ty * ty * (3.0 - 2.0 * ty)
        for x in range(width):
            fx = x / float(width) * cells
            x0 = int(fx) % cells
            x1 = (x0 + 1) % cells
            tx = fx - int(fx)
            tx = tx * tx * (3.0 - 2.0 * tx)
            a = grid[y0][x0] * (1 - tx) + grid[y0][x1] * tx
            b = grid[y1][x0] * (1 - tx) + grid[y1][x1] * tx
            out[y][x] = a * (1 - ty) + b * ty
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = random.Random(41)

    photo = Image.open(os.path.join(SRC, 'painted_plaster_wall_diff_4k.jpg')).convert('RGB').resize((SIZE, SIZE), Image.LANCZOS)
    base = photo.load()

    # Two scales of mottling: the broad patchiness of a hand-rendered wall, and
    # the finer trowel sweep over it. The fine scale is what the eye reads from
    # four metres; the broad one is what stops the wall being one even value.
    broad = value_noise(SIZE, SIZE, 5, rng)
    mid = value_noise(SIZE, SIZE, 13, rng)
    fine = value_noise(SIZE, SIZE, 34, rng)

    height = [[0.0] * SIZE for _ in range(SIZE)]
    colour = Image.new('RGB', (SIZE, SIZE))
    out = colour.load()
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b = base[x, y]
            n = (broad[y][x] - 0.5) * 0.10 + (mid[y][x] - 0.5) * 0.085 + (fine[y][x] - 0.5) * 0.05
            # a faint cool cast where the wall is damp, warm where it is dry
            tint = (broad[y][x] - 0.5) * 0.035
            out[x, y] = (max(0, min(255, int(r * (1.0 + n) - tint * 255))),
                         max(0, min(255, int(g * (1.0 + n)))),
                         max(0, min(255, int(b * (1.0 + n) + tint * 255))))
            height[y][x] = mid[y][x] * 0.6 + fine[y][x] * 0.4

    colour.save(os.path.join(OUT, STEM + '_diff_4k.jpg'), 'JPEG', quality=92, optimize=True, progressive=True)

    # Normal from the height field: a trowel ridge is a few millimetres proud
    # over about a hand's width, so the strength is chosen to bend the light
    # that much and no more.
    strength = 2.2
    normal = Image.new('RGB', (SIZE, SIZE))
    npx = normal.load()
    for y in range(SIZE):
        for x in range(SIZE):
            left = height[y][(x - 1) % SIZE]
            right = height[y][(x + 1) % SIZE]
            up = height[(y - 1) % SIZE][x]
            down = height[(y + 1) % SIZE][x]
            dx = (right - left) * strength
            dy = (down - up) * strength
            length = math.sqrt(dx * dx + dy * dy + 1.0)
            nx, ny, nz = -dx / length, -dy / length, 1.0 / length
            npx[x, y] = (int((nx * 0.5 + 0.5) * 255), int((ny * 0.5 + 0.5) * 255), int((nz * 0.5 + 0.5) * 255))
    normal.save(os.path.join(OUT, STEM + '_nor_gl_4k.png'), 'PNG', optimize=True)

    # Roughness: the photograph's own, lifted slightly where the mottling is
    # proud so the wall is not uniformly matte.
    rough = Image.open(os.path.join(SRC, 'painted_plaster_wall_rough_4k.jpg')).convert('L').resize((SIZE, SIZE), Image.LANCZOS)
    rpx = rough.load()
    for y in range(SIZE):
        for x in range(SIZE):
            v = rpx[x, y] * 0.75 + 60 + (mid[y][x] - 0.5) * 26
            rpx[x, y] = max(0, min(255, int(v)))
    rough.save(os.path.join(OUT, STEM + '_rough_4k.jpg'), 'JPEG', quality=90, optimize=True)

    ao = Image.open(os.path.join(SRC, 'painted_plaster_wall_ao_4k.jpg')).convert('L').resize((SIZE, SIZE), Image.LANCZOS)
    ao.save(os.path.join(OUT, STEM + '_ao_4k.jpg'), 'JPEG', quality=90, optimize=True)

    total = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print('nawah_plaster:', sorted(os.listdir(OUT)), total, 'bytes')


if __name__ == '__main__':
    main()
