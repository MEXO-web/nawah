#!/usr/bin/env python3
"""Cap every published texture at a size a phone can take.

The library ships 4K source maps. stone_pavers_nor_gl_4k.png alone is 80 MB,
and the engine throws it away at load time anyway (tex512 in the status bar):
the download pays for pixels that are never drawn. Resizing here, on the copy
that goes to the site, keeps the repository's source images untouched.

    ./tools/shrink-textures.py --root <published tree> --max-px 1024
"""
import argparse
import os
import sys

from PIL import Image

Image.MAX_IMAGE_PIXELS = None


def shrink(path, max_px):
    before = os.path.getsize(path)
    try:
        im = Image.open(path)
    except Exception as error:                     # a file PIL cannot read is left alone
        print('  skip %s (%s)' % (path, error), file=sys.stderr)
        return 0
    w, h = im.size
    if max(w, h) > max_px:
        scale = max_px / float(max(w, h))
        im = im.resize((max(1, int(w * scale)), max(1, int(h * scale))), Image.LANCZOS)
    ext = os.path.splitext(path)[1].lower()
    if ext in ('.jpg', '.jpeg'):
        im.convert('RGB').save(path, 'JPEG', quality=82, optimize=True)
    else:
        if im.mode not in ('RGB', 'RGBA', 'L', 'LA'):
            im = im.convert('RGBA' if 'A' in im.getbands() else 'RGB')
        im.save(path, 'PNG', optimize=True)
    after = os.path.getsize(path)
    return max(0, before - after)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', required=True)
    ap.add_argument('--max-px', type=int, default=1024)
    args = ap.parse_args()
    saved = 0
    count = 0
    for base, _, files in os.walk(args.root):
        for name in files:
            if not name.lower().endswith(('.png', '.jpg', '.jpeg')):
                continue
            saved += shrink(os.path.join(base, name), args.max_px)
            count += 1
    print('%d textures, %.1f MB smaller (max %d px)' % (count, saved / 1048576.0, args.max_px))


if __name__ == '__main__':
    main()
