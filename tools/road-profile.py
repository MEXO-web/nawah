#!/usr/bin/env python3
"""Why the road looked like it tapered to a point.

The frame showed asphalt narrowing to nothing around z 72.5, which reads as a
broken mesh. The mesh is fine: the carriageway is a constant 13.15 m wide. What
happens at that z is that OLD_SIDEWALK_TRIMSHEET - a 16.25 m flat sheet at the
road's own height (1.509) - covers it, and the sheet's edge is what the frame
showed.

    ./tools/road-profile.py            # width against z for the asphalt materials
    ./tools/road-profile.py 74         # every material's extent in the z slice

Read the numbers, not the render: a pixel measurement unprojected onto the wrong
ground height reports a taper that does not exist.
"""
import collections
import json
import struct
import sys

GLB = 'scenes/city/city-road.glb'
ASPHALT = {'ROAD_NEW', 'ROAD_GENERIC', 'ASPHALT_BARE', 'ROAD_WORNED'}
SLICE = 2.0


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


def vertices(js, bins):
    """Every vertex in world space, with the material it belongs to."""
    acc, bv = js['accessors'], js['bufferViews']
    out = []

    def walk(idx, P):
        n = js['nodes'][idx]
        M = mul(P, node_matrix(n))
        if 'mesh' in n:
            for pr in js['meshes'][n['mesh']]['primitives']:
                name = js['materials'][pr['material']].get('name', '')
                a = acc[pr['attributes']['POSITION']]
                v = bv[a['bufferView']]
                start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
                data = struct.unpack_from('<%df' % (a['count'] * 3), bins, start)
                for i in range(0, len(data), 3):
                    out.append((name, apply(M, [data[i], data[i + 1], data[i + 2]])))
        for c in n.get('children', []):
            walk(c, M)

    for s in js['scenes'][js.get('scene', 0)]['nodes']:
        walk(s, [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)])
    return out


def main():
    js, bins = load(GLB)
    pts = vertices(js, bins)
    if len(sys.argv) > 1:
        z = float(sys.argv[1])
        res = collections.defaultdict(lambda: {'x0': 1e9, 'x1': -1e9, 'y0': 1e9, 'y1': -1e9, 'n': 0})
        for name, p in pts:
            if not (z - 2 <= p[2] <= z + 2):
                continue
            e = res[name]
            e['x0'] = min(e['x0'], p[0]); e['x1'] = max(e['x1'], p[0])
            e['y0'] = min(e['y0'], p[1]); e['y1'] = max(e['y1'], p[1]); e['n'] += 1
        print('z %g: material extents' % z)
        print('%-26s %9s %9s %8s %8s' % ('material', 'x_min', 'x_max', 'y_min', 'y_max'))
        for name, e in sorted(res.items(), key=lambda kv: kv[1]['x0']):
            print('%-26s %9.2f %9.2f %8.3f %8.3f' % (name, e['x0'], e['x1'], e['y0'], e['y1']))
        return
    prof = collections.defaultdict(lambda: {'x0': 1e9, 'x1': -1e9, 'y0': 1e9, 'y1': -1e9, 'n': 0})
    for name, p in pts:
        if name not in ASPHALT or not (-30 <= p[0] <= 0):
            continue
        e = prof[int(p[2] // SLICE) * int(SLICE)]
        e['x0'] = min(e['x0'], p[0]); e['x1'] = max(e['x1'], p[0])
        e['y0'] = min(e['y0'], p[1]); e['y1'] = max(e['y1'], p[1]); e['n'] += 1
    print('%6s %9s %9s %8s %8s' % ('z', 'x_min', 'x_max', 'width', 'y'))
    for z in sorted(prof):
        if z < 55 or z > 110:
            continue
        e = prof[z]
        if not e['n']:
            continue
        print('%6d %9.2f %9.2f %8.2f %8.3f' % (z, e['x0'], e['x1'], e['x1'] - e['x0'], e['y0']))


if __name__ == '__main__':
    main()
