#!/usr/bin/env python3
"""Buildings that follow the road, not a straight line beside it.

The road bends: its carriageway is 13.15 m wide and its centre moves with z. The
old rows sat on fixed x, so the gap between the kerb and the wall changed with
distance and the street read as a field with boxes on it.

This walks the road's own edge (measured from the asphalt mesh, not from a box)
and drops a small building every 9-14 m, 5-10 m back from the edge, with the
varied heights and widths a row of shops has rather than a tower.

    ./tools/place-buildings.py > /tmp/buildings.nawah
"""
import collections
import json
import random
import struct
import sys

GLB = 'scenes/city/city-road-noplate.glb'
ASPHALT = {'ROAD_NEW', 'ROAD_WORNED', 'ASPHALT_BARE'}
# The repo already carries shop models: 5.8-13.2 m wide, a shopfront at street
# level. A four-storey block scaled down is still a four-storey block.
MODELS = ['shop-a', 'shop-b', 'shop-c', 'shop-d']
MODEL_DIR = 'scenes/shop'
STEP = (6.0, 8.0)
SKIP = 0.0
Z_START, Z_END = 56.0, 104.0
SETBACK = (5.0, 10.0)
# Two rows: shops at the kerb line and a second, smaller row behind them.


def load(path):
    d = open(path, 'rb').read()
    off, js, bins = 12, None, b''
    while off < len(d):
        clen, ctype = struct.unpack('<II', d[off:off + 8]); off += 8
        chunk = d[off:off + clen]; off += clen
        if ctype == 0x4E4F534A:
            js = json.loads(chunk)
        else:
            bins = chunk
    return js, bins


def node_matrix(n):
    if 'matrix' in n:
        m = n['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = n.get('translation', [0, 0, 0]); r = n.get('rotation', [0, 0, 0, 1]); s = n.get('scale', [1, 1, 1])
    x, y, z, w = r
    R = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    M = [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]
    for i in range(3):
        for j in range(3):
            M[i][j] = R[i][j] * s[j]
        M[i][3] = t[i]
    return M


def mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def apply(M, p):
    return [sum(M[i][j] * p[j] for j in range(3)) + M[i][3] for i in range(3)]


def road_edges():
    """Left and right edge of the carriageway, and its surface height, by z."""
    js, bins = load(GLB)
    acc, bv = js['accessors'], js['bufferViews']
    rows = collections.defaultdict(lambda: {'x0': 1e9, 'x1': -1e9, 'y': 1e9})

    def walk(idx, P):
        n = js['nodes'][idx]
        M = mul(P, node_matrix(n))
        if 'mesh' in n:
            for pr in js['meshes'][n['mesh']]['primitives']:
                if js['materials'][pr['material']].get('name', '') not in ASPHALT:
                    continue
                a = acc[pr['attributes']['POSITION']]
                v = bv[a['bufferView']]
                start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
                data = struct.unpack_from('<%df' % (a['count'] * 3), bins, start)
                for i in range(0, len(data), 3):
                    p = apply(M, [data[i], data[i + 1], data[i + 2]])
                    if not (-25 <= p[0] <= -5):
                        continue
                    e = rows[int(p[2])]
                    e['x0'] = min(e['x0'], p[0]); e['x1'] = max(e['x1'], p[0]); e['y'] = min(e['y'], p[1])
        for c in n.get('children', []):
            walk(c, M)

    for s in js['scenes'][js.get('scene', 0)]['nodes']:
        walk(s, [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)])
    return rows


def main():
    rows = road_edges()
    known = sorted(z for z in rows if Z_START - 4 <= z <= Z_END + 4 and rows[z]['x1'] > rows[z]['x0'])

    # The carriageway bends east as it goes north, so a fixed x band cuts it off.
    # Walk the run of asphalt that contains the centre we are already following.
    centre = None
    def edge_at(z):
        nonlocal centre
        nearest = min(known, key=lambda k: abs(k - z))
        e = rows[nearest]
        if centre is None or not (e['x0'] - 2 <= centre <= e['x1'] + 2):
            centre = 0.5 * (e['x0'] + e['x1'])
        else:
            centre = 0.5 * (max(e['x0'], centre - 6) + min(e['x1'], centre + 6))
        return e['x0'], e['x1'], e['y']

    random.seed(7)
    z = Z_START
    out = []
    index = 0
    while z < Z_END:
        left, right, y = edge_at(z)
        for side, edge in ((-1, left), (1, right)):
            if random.random() < SKIP:      # a few gaps, not a solid wall
                continue
            model = MODELS[index % len(MODELS)]
            index += 1
            setback = random.uniform(*SETBACK)
            scale = random.uniform(0.85, 1.05)
            x = edge + side * setback
            # Rotate so the facade faces the road whichever side it is on.
            rot = -90 if side > 0 else 90
            out.append('model %s/%s.glb at %.2f %.2f %.2f rot %d scale %.2f'
                       % (MODEL_DIR, model, x, y - 0.02, z, rot, scale))
        z += random.uniform(*STEP)
    print('\n'.join(out))
    print('', file=sys.stderr)
    print('%d buildings between z %.0f and %.0f' % (len(out), Z_START, Z_END), file=sys.stderr)


if __name__ == '__main__':
    main()
