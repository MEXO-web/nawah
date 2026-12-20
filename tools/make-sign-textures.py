#!/usr/bin/env python3
"""Paint the writing a street has on it.

A street with no lettering reads as a model of a street. The signs here are
textures, not geometry: no extruded letters, no font square, and nothing
generic. Every name is a plausible thing to find on one block of an American
street, chosen to sit with the buildings already on it - a hardware store on
the corner, a bar with a blade sign, a laundromat, a grocer, a taqueria.

Signs are painted at the size they are seen. A fascia sign is 1024 x 192 across
about five metres, which is roughly 200 pixels a metre: the letters are about
130 pixels tall, so at the camera's distance the name is legible and at forty
metres it is still a word rather than a smudge.

Run from the repository root: python3 tools/make-sign-textures.py
"""
import os
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "scenes", "street", "tex")

FONTS = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
]
SERIF = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"


def font(size, serif=False):
    for path in ([SERIF] if serif else []) + FONTS:
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    raise SystemExit("no usable font found")


def weather(image, seed, dirt=0.10):
    """Paint that has been outside for twenty years: grain, a few streaks, and
    the dust that collects along the bottom edge of anything."""
    rng = np.random.default_rng(seed)
    a = np.asarray(image, dtype=np.float32)
    h, w = a.shape[:2]
    a += rng.normal(0.0, 3.0, (h, w, 1))
    streak = rng.normal(0.0, 1.0, (h, 1)).repeat(w, axis=1)
    streak = np.array(Image.fromarray(((streak * 0.5 + 0.5) * 255).astype(np.uint8))
                      .filter(ImageFilter.GaussianBlur(1.2)), dtype=np.float32)[:, :, None]
    a *= 1.0 + (streak - 127.5) / 255.0 * dirt
    ramp = np.linspace(0.0, 1.0, h)[:, None, None] ** 3.0
    a *= 1.0 - ramp * 0.22
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


def fascia(name, board, ink, seed, serif=False, small=None, border=True, size=(1024, 192)):
    """One shop's fascia sign: a painted board with the trade on it."""
    w, h = size
    image = Image.new("RGB", size, board)
    draw = ImageDraw.Draw(image)
    if border:
        inset = 9
        draw.rectangle([inset, inset, w - inset, h - inset], outline=ink, width=4)
    # The name is set to fill the board, which is how a painted fascia works:
    # the lettering is the sign, not a label on one.
    target = int(h * 0.62)
    chosen = font(target, serif)
    while True:
        box = draw.textbbox((0, 0), name, font=chosen)
        if box[2] - box[0] <= w * 0.86 or target <= 24:
            break
        target -= 3
        chosen = font(target, serif)
    box = draw.textbbox((0, 0), name, font=chosen)
    tw, th = box[2] - box[0], box[3] - box[1]
    x = (w - tw) * 0.5 - box[0]
    y = (h - th) * 0.5 - box[1] - (8 if small else 0)
    draw.text((x, y), name, font=chosen, fill=ink)
    if small:
        tag = font(int(h * 0.16))
        box = draw.textbbox((0, 0), small, font=tag)
        draw.text(((w - (box[2] - box[0])) * 0.5 - box[0], h * 0.74),
                  small, font=tag, fill=ink)
    return weather(image, seed)


def blade(name, seed, size=(384, 512)):
    """A projecting sign, read from down the street: the board is square-ish and
    the lettering runs down it, because a blade sign is seen from the side."""
    w, h = size
    image = Image.new("RGB", (w, h), (26, 30, 34))
    draw = ImageDraw.Draw(image)
    draw.rectangle([10, 10, w - 10, h - 10], outline=(196, 176, 132), width=5)
    f = font(int(h * 0.15))
    letters = list(name.replace(" ", ""))
    step = (h - 90) / max(1, len(letters))
    for i, ch in enumerate(letters):
        box = draw.textbbox((0, 0), ch, font=f)
        draw.text(((w - (box[2] - box[0])) * 0.5 - box[0], 44 + i * step), ch, font=f,
                  fill=(232, 214, 168))
    return weather(image, seed, 0.14)


def street_plate(text, seed, size=(512, 128)):
    """The green plate on the corner: white letters, a border, and the block
    number, which is the part that makes it read as a real plate."""
    w, h = size
    image = Image.new("RGB", size, (18, 62, 46))
    draw = ImageDraw.Draw(image)
    draw.rectangle([6, 6, w - 6, h - 6], outline=(226, 226, 220), width=4)
    f = font(int(h * 0.44))
    box = draw.textbbox((0, 0), text, font=f)
    draw.text(((w - (box[2] - box[0])) * 0.5 - box[0], h * 0.16), text, font=f,
              fill=(238, 238, 232))
    num = font(int(h * 0.22))
    box = draw.textbbox((0, 0), "600", font=num)
    draw.text(((w - (box[2] - box[0])) * 0.5 - box[0], h * 0.66), "600", font=num,
              fill=(238, 238, 232))
    return weather(image, seed, 0.08)


def poster(lines, seed, size=(384, 512)):
    """Something taped in a window: a paper notice, printed cheap, sun-faded."""
    w, h = size
    image = Image.new("RGB", size, (232, 226, 208))
    draw = ImageDraw.Draw(image)
    f = font(int(h * 0.085))
    y = h * 0.08
    for line, scale in lines:
        g = font(int(h * 0.085 * scale))
        box = draw.textbbox((0, 0), line, font=g)
        draw.text(((w - (box[2] - box[0])) * 0.5 - box[0], y), line, font=g, fill=(28, 28, 30))
        y += (box[3] - box[1]) * 1.45
    return weather(image, seed, 0.06)


SIGNS = [
    ("BALBOA HARDWARE", (34, 40, 46), (226, 220, 206), dict(small="TOOLS - PAINT - KEYS", seed=11)),
    ("SIXTH STREET BAR", (22, 26, 30), (228, 196, 120), dict(seed=12)),
    ("WASH-O-MAT", (214, 210, 200), (28, 60, 120), dict(small="LAUNDRY - OPEN 7 DAYS", seed=13)),
    ("MARIO'S GROCERY", (168, 40, 36), (244, 238, 224), dict(seed=14)),
    ("EL RANCHO", (206, 176, 62), (46, 26, 20), dict(small="TAQUERIA", serif=True, seed=15)),
    ("BALBOA PHARMACY", (24, 58, 60), (222, 226, 218), dict(seed=16)),
    ("ACE RADIO & TV", (36, 34, 40), (206, 212, 226), dict(small="REPAIRS", seed=17)),
    ("THE BLUE DOOR", (26, 40, 74), (232, 226, 208), dict(seed=18)),
    ("LUCKY LAUNDRY", (232, 228, 216), (188, 44, 44), dict(small="WASH - DRY - FOLD", seed=19)),
    ("GOLDEN GATE TAILOR", (40, 36, 34), (214, 196, 148), dict(small="ALTERATIONS", serif=True, seed=20)),
]


def main():
    os.makedirs(OUT, exist_ok=True)
    for i, (name, board, ink, extra) in enumerate(SIGNS):
        img = fascia(name, board, ink, **extra)
        img.save(os.path.join(OUT, "sign-%02d.png" % i))
        # The lit version of the same sign: a light box, not a painted board
        # with a lamp on it. Same name, same weather, the board turned round to
        # near-white with the lettering dark, which is what a lit sign face
        # looks like in daylight - the one thing on the row brighter than the
        # shaded wall under it.
        lit = fascia(name, (248, 245, 234), (28, 30, 34), **extra)
        lit.save(os.path.join(OUT, "sign-%02d-lit.png" % i))
    front = blade("BALBOA", 31)
    front.save(os.path.join(OUT, "sign-blade.png"))
    # The back face is the same board seen from the other side, so its letters
    # have to be mirrored or the sign reads backwards down half the street.
    # The back of the board is the same board seen from the other end of the
    # street, and a face looking up +z already maps its lettering the right way
    # round. Mirroring the file here printed the name backwards.
    front.save(os.path.join(OUT, "sign-blade-back.png"))
    street_plate("S BALBOA ST", 41).save(os.path.join(OUT, "street-plate.png"))
    poster([("ROOMS", 1.5), ("BY THE WEEK", 0.9), ("ASK INSIDE", 0.8)], 51).save(os.path.join(OUT, "poster-00.png"))
    poster([("LOST", 1.4), ("CAT", 1.0), ("GREY - REWARD", 0.7)], 52).save(os.path.join(OUT, "poster-01.png"))
    print("wrote %d sign textures into %s" % (len(SIGNS) + 4, OUT))


if __name__ == "__main__":
    main()
