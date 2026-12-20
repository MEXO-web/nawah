#!/usr/bin/env python3
"""Paint the pavement surface, one 4 m x 4 m tile, as a texture.

A photographed concrete texture tiled at a metre is a flat field with a grid on
it: the eye reads the grid as joints and then finds nothing else, and a pavement
that is a third of the frame turns into a pale table top. What a poured concrete
sidewalk actually carries, in the order it reads at three metres:

  slabs of slightly different tone, because they were poured on different days
  a groove between them, darker than the slabs and not perfectly straight
  a broomed finish, so the surface has a direction
  aggregate, and the stains and tyre marks that collect on it
  a repair, and a crack that runs out of it
  grime where the kerb meets it, because that is where the water goes

The tile is 4 m square, which is one texture repeat on a piece laid at
TILE_METRES. U runs across the pavement from the kerb (u = 0) to the buildings
(u = 1), which is why the grime band is on the left edge: every piece of
pavement in the kit has the kerb on that side of its own UVs.

Run from the repository root: python3 tools/make-pavement-texture.py
"""
import os
import random

import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "scenes", "street", "tex", "pavement.png")

SIZE = 1024          # 256 px per metre on a 4 m tile
SLABS = 4            # 1 m slabs
SLAB = SIZE // SLABS
BASE = 124.0         # mid grey; the scene's light is what makes it bright


def main():
    rng = random.Random(20261220)
    nprng = np.random.default_rng(20261220)

    # --- slabs: a tone of their own, and a groove between them ---------------
    img = np.full((SIZE, SIZE), BASE, dtype=np.float32)
    tone = np.ones((SIZE, SIZE), dtype=np.float32)
    for sy in range(SLABS):
        for sx in range(SLABS):
            slab_tone = 1.0 + rng.uniform(-0.38, 0.38)
            slab_warm = rng.uniform(-0.012, 0.012)
            y0, x0 = sy * SLAB, sx * SLAB
            patch = tone[y0:y0 + SLAB, x0:x0 + SLAB]
            patch *= slab_tone
            # Each slab is a slightly different colour, not only a different
            # brightness: concrete poured separately ages separately.
            img[y0:y0 + SLAB, x0:x0 + SLAB] += slab_warm * BASE
    img *= tone

    # --- broomed finish: fine streaks running across the pavement ------------
    # Rows are constant in u, so streaks along a row run across the width, which
    # is the direction a broom is pulled on a sidewalk.
    streak = nprng.normal(0.0, 1.0, (SIZE, 1)).repeat(SIZE, axis=1)
    streak = np.array(Image.fromarray(((streak * 0.5 + 0.5) * 255).astype(np.uint8))
                      .filter(ImageFilter.GaussianBlur(0.6)), dtype=np.float32)
    img += (streak - 127.5) * 0.028

    # --- aggregate ----------------------------------------------------------
    grain = nprng.normal(0.0, 4.2, (SIZE, SIZE)).astype(np.float32)
    grain = np.array(Image.fromarray(np.clip(grain + 128, 0, 255).astype(np.uint8))
                     .filter(ImageFilter.GaussianBlur(0.4)), dtype=np.float32) - 128.0
    img += grain
    # Coarser stones: at a metre the fine grain is gone by the time it is a few
    # pixels wide, so the aggregate has to exist at two sizes.
    for _ in range(900):
        cx, cy = rng.randrange(SIZE), rng.randrange(SIZE)
        r = rng.uniform(1.5, 4.0)
        tone = rng.uniform(-14.0, 14.0)
        y0, y1 = max(0, int(cy - r)), min(SIZE, int(cy + r) + 1)
        x0, x1 = max(0, int(cx - r)), min(SIZE, int(cx + r) + 1)
        img[y0:y1, x0:x1] += tone * 0.5

    # --- joints: a groove at every slab edge, and a lip of cream next to it ---
    # A groove is a shadow in a V, not a drawn line: darkest in the middle, and
    # the arris either side of it catches the light. Straightness is what gives a
    # grid away, so each joint wanders by a pixel along its length.
    def groove(fixed_axis, position, length):
        for i in range(length):
            wander = int(round(nprng.normal(0.0, 0.55)))
            c = position + wander
            if c < 2 or c >= SIZE - 3:
                continue
            if fixed_axis == 0:      # a joint running along v, at a fixed u
                img[i, c] *= 0.42
                img[i, c - 1] *= 0.86
                img[i, c + 1] *= 0.86
                img[i, c - 2] *= 1.035
                img[i, c + 2] *= 1.035
            else:                    # a joint running along u, at a fixed v
                img[c, i] *= 0.42
                img[c - 1, i] *= 0.86
                img[c + 1, i] *= 0.90
                img[c - 2, i] *= 1.035
                img[c + 2, i] *= 1.035

    for i in range(1, SLABS):
        groove(0, i * SLAB, SIZE)
        groove(1, i * SLAB, SIZE)

    # --- stains: the soft dark things that collect in the low spots ----------
    stain = Image.new("L", (SIZE, SIZE), 0)
    draw = np.zeros((SIZE, SIZE), dtype=np.float32)
    for _ in range(20):
        cx, cy = rng.uniform(0, SIZE), rng.uniform(0, SIZE)
        rx, ry = rng.uniform(30, 150), rng.uniform(30, 150)
        strength = rng.uniform(0.20, 0.52)
        yy, xx = np.ogrid[:SIZE, :SIZE]
        blob = np.exp(-(((xx - cx) / rx) ** 2 + ((yy - cy) / ry) ** 2) * 2.2) * strength
        draw = np.maximum(draw, blob)
    img *= (1.0 - draw)

    # --- a repair: a rectangle of newer concrete with a tarry edge ----------
    # Filled, not outlined. An outline reads as something drawn on the surface;
    # a repair is a different surface in the same hole, so the tone inside has to
    # differ and only its edge is dark.
    px, py = 96, 620
    pw, ph = 210, 150
    inner = img[py:py + ph, px:px + pw]
    img[py:py + ph, px:px + pw] = inner * 1.028 + nprng.normal(0.0, 2.0, (ph, pw))
    edge = np.zeros((SIZE, SIZE), dtype=np.float32)
    edge[py - 2:py + ph + 2, px - 2:px + pw + 2] = 1.0
    edge[py:py + ph, px:px + pw] = 0.0
    edge = np.array(Image.fromarray((edge * 255).astype(np.uint8))
                    .filter(ImageFilter.GaussianBlur(3.4)), dtype=np.float32) / 255.0
    img = img * (1.0 - 0.38 * edge) + 12.0 * edge

    # --- a crack running out of the repair ---------------------------------
    cx, cy = float(px + pw - 10), float(py + ph * 0.5)
    for _ in range(150):
        step = rng.uniform(2.0, 5.0)
        cx += step
        cy += rng.uniform(-1.6, 1.6)
        if cx >= SIZE - 2 or cy < 2 or cy > SIZE - 2:
            break
        x, y = int(cx), int(cy)
        img[y:y + 2, x:x + 1] *= 0.55

    # --- grime at the kerb, and wear at the building line -------------------
    yy, xx = np.ogrid[:SIZE, :SIZE]
    u = xx / float(SIZE)
    kerb_grime = np.clip((0.24 - u) / 0.24, 0.0, 1.0) ** 1.2 * 0.62
    img *= (1.0 - kerb_grime)
    wall_wear = np.clip((u - 0.90) / 0.10, 0.0, 1.0) ** 1.4 * 0.08
    # The line people walk on: the middle of a pavement is worn darker than the
    # strip against the wall, because that is where the feet are.
    img *= (1.0 - np.exp(-((u - 0.52) ** 2) / (2 * 0.16 ** 2)) * 0.10)
    img *= (1.0 - wall_wear)

    out = np.clip(img, 0, 255).astype(np.uint8)
    out = np.array(Image.fromarray(out).filter(ImageFilter.GaussianBlur(0.4)), dtype=np.uint8)
    rgb = np.stack([out, out, np.clip(out * 0.985, 0, 255).astype(np.uint8)], axis=-1)
    Image.fromarray(rgb).save(OUT)
    print("wrote", OUT, rgb.shape)


if __name__ == "__main__":
    main()
