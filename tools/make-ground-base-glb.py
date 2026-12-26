#!/usr/bin/env python3
"""One grass plane under the whole street, so no gap shows sky.

Measured: with the sky's lower hemisphere painted magenta, 19.5% of the driver
frame changed colour, so a fifth of the frame had no ground geometry at all -
the pale slab the review called "a mathematical plane with no texture" is the
sky dome's own ground colour seen through holes between the road model and the
side strips. This plane closes every hole; the road, pavement and side strips
stay on top of it.

Placed at y 1.40: under the asphalt (1.45) and under the side strips (1.69).
"""
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location('side', os.path.join(ROOT, 'tools', 'make-side-ground-glb.py'))
side = importlib.util.module_from_spec(spec)
sys.argv_saved = list(sys.argv)
sys.argv = ['x']
spec.loader.exec_module(side)
sys.argv = sys.argv_saved

X0, X1 = -110.0, 110.0
Z0, Z1 = 35.0, 235.0
STEP = 2.0
TILE = side.GRASS_TILE


def main():
    positions, normals, uvs, indices, mats = [], [], [], [], []
    n = int(round((X1 - X0) / STEP))
    m = int(round((Z1 - Z0) / STEP))
    for i in range(n):
        for j in range(m):
            x0, x1 = X0 + i * STEP, X0 + (i + 1) * STEP
            z0, z1 = Z0 + j * STEP, Z0 + (j + 1) * STEP
            base = len(positions)
            for px, pz in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
                positions.append((px, 0.0, pz))
                normals.append((0.0, 1.0, 0.0))
                uvs.append((px / TILE, pz / TILE))
            indices += [base, base + 2, base + 1, base, base + 3, base + 2]
            mats.append(1 if (not side.GRASS_MIX or side.grass_at(0.0, z0)) else 0)
    path = os.path.join(ROOT, 'scenes', 'materials', 'ground-base.glb')
    side.write_two_material_glb(path, positions, normals, uvs, indices, mats, 'brown_mud_02')
    print('%s  %d quads all grass, %.1f x %.1f m, %d bytes'
          % (path, len(mats), X1 - X0, Z1 - Z0, os.path.getsize(path)))


if __name__ == '__main__':
    main()
