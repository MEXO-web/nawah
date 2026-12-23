#!/usr/bin/env python3
"""Turn a folder of PNG/JPEG textures into KTX2, and report what it saved.

The engine loads KTX2 directly (engine/render/Ktx2.cpp), so a scene that names
`brick.ktx2` instead of `brick.png` downloads a third of the bytes and keeps a
quarter of the memory on the GPU.

    tools/encode-ktx2.py scenes/packed/textures --out scenes/packed/ktx2

Needs `basisu` on PATH (BinomialLLC/basis_universal). Normals go through
`-normal_map`, which is ETC1S's normal-map mode; everything else is colour or a
linear mask.
"""

import argparse
import os
import subprocess
import sys

NORMAL_HINTS = ("nor", "normal", "nrm")
MASK_HINTS = ("ao", "occlusion", "rough", "metal", "mask")


def role_of(path):
    name = os.path.basename(path).lower()
    if any(hint in name for hint in NORMAL_HINTS):
        return "normal"
    if any(hint in name for hint in MASK_HINTS):
        return "mask"
    return "color"


def encode(source, destination, role):
    options = {
        "color": ["-srgb"],
        "mask": ["-linear"],
        "normal": ["-linear", "-normal_map"],
    }[role]
    command = ["basisu", "-ktx2", "-mipmap", "-q", "128"] + options + [source, "-output_file", destination]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.stderr.write(f"{source}: basisu failed\n{result.stderr[-400:]}\n")
        return False
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source")
    parser.add_argument("--out", default=None, help="output folder; defaults to the source folder")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()

    out = args.out or args.source
    os.makedirs(out, exist_ok=True)
    before = after = 0
    failures = 0
    for name in sorted(os.listdir(args.source)):
        if not name.lower().endswith((".png", ".jpg", ".jpeg")):
            continue
        source = os.path.join(args.source, name)
        stem = os.path.splitext(name)[0]
        destination = os.path.join(out, stem + ".ktx2")
        before += os.path.getsize(source)
        if args.dry_run:
            continue
        if not encode(source, destination, role_of(source)):
            failures += 1
            continue
        size = os.path.getsize(destination)
        after += size
        print(f"{name:60s} {os.path.getsize(source):>9d} -> {size:>9d}  {100.0 * size / os.path.getsize(source):5.1f}%")

    if before and after:
        print(f"\ntotal {before} -> {after} bytes, {100.0 * after / before:.1f}% of the original")
    if failures:
        print(f"{failures} file(s) failed", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
