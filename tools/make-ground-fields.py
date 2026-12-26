#!/usr/bin/env python3
"""The ground between the pavement and the buildings, on both sides.

The pavement's outer edge is not a straight line: measured off the road model's
own sidewalk geometry it walks from x -26.9 at z 65 to x -5.8 at z 130 as the
street bends, so a fixed-width strip cannot cover the gap. This builds the field
from that measured edge to the building line instead, cell by cell, with the
edge broken by noise and the dirt scattered over the whole field.

    ./tools/make-ground-fields.py

Writes scenes/materials/ground-left.glb and ground-right.glb in world metres,
flat at y 0, for the scene to place at y 1.68.
"""
import importlib.util
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location('sg', os.path.join(ROOT, 'tools', 'make-side-ground-glb.py'))
sys.argv_saved = list(sys.argv)
sg = importlib.util.module_from_spec(spec)
sys.argv = ['x']
spec.loader.exec_module(sg)

GRASS_TILE = 5.02
DIRT_TILE = 3.2
GRASS_T = float(os.environ.get('NAWAH_GRASS_T', '0.414'))

# Measured from city-road.glb: the outer edge of the pavement on the left, per z.
# Past z 120 the pavement ends and the street bends, so the last measured
# points are the road's own far side, not a pavement edge. Held at -9.7 there:
# the field must never reach across the kerb onto the carriageway.
LEFT_EDGE = [(60, -26.9), (65, -26.9), (70, -25.9), (75, -24.8), (80, -23.8),
             (85, -22.7), (90, -21.3), (95, -19.4), (105, -16.9), (110, -13.5),
             (120, -9.7), (150, -9.7)]
LEFT_WALL = -33.5   # the building faces on the left, from the packed model boxes
RIGHT_WALL = 9.4    # and on the right
RIGHT_EDGE = [(60, 3.6), (150, 3.6)]


def interp(points, z):
    if z <= points[0][0]:
        return points[0][1]
    for (z0, v0), (z1, v1) in zip(points, points[1:]):
        if z0 <= z <= z1:
            t = (z - z0) / (z1 - z0)
            return v0 + (v1 - v0) * t
    return points[-1][1]


def cell_kind(cx, cz, threshold=None):
    if sg.bed_at(cx, cz):
        return 0
    n = sg.noise(cx / 40.0, cz / 40.0) * 0.75 + sg.noise(cx / 11.0 + 5.0, cz / 11.0) * 0.25
    n += (sg.noise(cx / 2.5, cz / 2.5) - 0.5) * 0.06
    return 1 if n > (GRASS_T if threshold is None else threshold) else 0


def build(name, z0, z1, edge_fn, wall, cell=1.0, threshold=None):
    positions, normals, uvs, indices, mats = [], [], [], [], []
    z = z0
    while z < z1 - 1e-6:
        edge = edge_fn(z + 0.5) + (sg.noise(z / 2.7, 11.0) - 0.5) * 1.6
        wall_edge = wall + (sg.noise(z / 3.3, 3.0) - 0.5) * 1.4
        lo, hi = (edge, wall_edge) if edge < wall_edge else (wall_edge, edge)
        # No gaps: every cell inside the band is built. The outline is broken by
        # how far the edge reaches at each z, and the edge cells are a quarter of
        # a metre so the break is fine instead of a staircase.
        x = lo
        while x < hi - 1e-6:
            step = 0.25 if (x - lo < 1.5 or hi - x < 1.5) else 1.0
            x1 = min(x + step, hi)
            if x1 - x < 0.05:
                break
            cx, cz = (x + x1) * 0.5, z + 0.5
            kind = cell_kind(cx, cz, threshold)
            tile = GRASS_TILE if kind else DIRT_TILE
            base = len(positions)
            for (px, pz) in ((x, z), (x1, z), (x1, z + 1.0), (x, z + 1.0)):
                positions.append((px, 0.0, pz))
                normals.append((0.0, 1.0, 0.0))
                uvs.append((px / tile, pz / tile))
            indices += [base, base + 2, base + 1, base, base + 3, base + 2]
            mats.append(kind)
            x = x1
        z += 1.0
    path = os.path.join(ROOT, 'scenes', 'materials', name + '.glb')
    sg.write_two_material_glb(path, positions, normals, uvs, indices, mats, 'dirt_floor')
    quads = len(mats)
    grass = 100.0 * sum(mats) / max(1, quads)
    print('%s  %d quads, %d triangles, grass %.1f%%, %d bytes'
          % (path, quads, quads * 2, grass, os.path.getsize(path)))
    return quads, grass


if __name__ == '__main__':
    lq, lg = build('ground-left', 60.0, 150.0, lambda z: interp(LEFT_EDGE, z), LEFT_WALL)
    rq, rg = build('ground-right', 60.0, 150.0, lambda z: interp(RIGHT_EDGE, z), RIGHT_WALL,
                   threshold=float(os.environ.get('NAWAH_GRASS_T_RIGHT', '0.323')))
    print('total %d quads, %d triangles' % (lq + rq, (lq + rq) * 2))
