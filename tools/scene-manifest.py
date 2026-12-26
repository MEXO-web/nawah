#!/usr/bin/env python3
"""Dump the loaded scene as a manifest the audit can reason about.

The engine is C++ with no JS scene graph, so the audit's providers are fed from
this: every node the scene file places, its world box, and the world box of each
material inside it (the road model is one file with ROAD_*/GENERIC_SIDEWALKS/
GRASS materials inside, and the audit needs those separately).

    ./tools/scene-manifest.py scenes/street-avenue.nawah > /tmp/manifest.json
"""
import json
import math
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = {}


def load_glb(path):
    if path in CACHE:
        return CACHE[path]
    d = open(path, 'rb').read()
    off, js, bins = 12, None, b''
    while off < len(d):
        clen, ctype = struct.unpack('<II', d[off:off + 8]); off += 8
        chunk = d[off:off + clen]; off += clen
        if ctype == 0x4E4F534A:
            js = json.loads(chunk)
        else:
            bins = chunk
    CACHE[path] = js
    return js


def mat4_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def ident():
    return [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]


def node_mat(n):
    if 'matrix' in n:
        m = n['matrix']
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = n.get('translation', [0, 0, 0]); r = n.get('rotation', [0, 0, 0, 1]); s = n.get('scale', [1, 1, 1])
    x, y, z, w = r
    R = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    M = ident()
    for i in range(3):
        for j in range(3):
            M[i][j] = R[i][j] * s[j]
        M[i][3] = t[i]
    return M


def apply(M, p):
    return [sum(M[i][j] * p[j] for j in range(3)) + M[i][3] for i in range(3)]


def placement_matrix(pos, rot_deg, scale):
    c, s = math.cos(math.radians(rot_deg)), math.sin(math.radians(rot_deg))
    M = ident()
    M[0][0], M[0][2] = c * scale, s * scale
    M[2][0], M[2][2] = -s * scale, c * scale
    M[1][1] = scale
    M[0][3], M[1][3], M[2][3] = pos
    return M


def collect(js, root_matrix):
    """Every mesh node in the glb, with its world matrix and material name."""
    out = []
    acc = js['accessors']

    def walk(idx, P):
        n = js['nodes'][idx]
        M = mat4_mul(P, node_mat(n))
        if 'mesh' in n:
            mi = n['mesh']
            for pr in js['meshes'][mi]['primitives']:
                name = ''
                if 'material' in pr:
                    name = js['materials'][pr['material']].get('name', '')
                a = acc[pr['attributes']['POSITION']]
                lo, hi = [1e30] * 3, [-1e30] * 3
                for corner in range(8):
                    p = [a['min'][0] if corner & 1 else a['max'][0],
                         a['min'][1] if corner & 2 else a['max'][1],
                         a['min'][2] if corner & 4 else a['max'][2]]
                    w = apply(M, p)
                    for i in range(3):
                        lo[i] = min(lo[i], w[i]); hi[i] = max(hi[i], w[i])
                out.append({'node': n.get('name', ''), 'material': name,
                            'local': [lo, hi], 'tris': acc[pr['indices']]['count'] // 3 if 'indices' in pr else 0})
        for c in n.get('children', []):
            walk(c, M)

    for sc in js['scenes'][js.get('scene', 0)]['nodes']:
        walk(sc, root_matrix)
    return out


LINE = re.compile(r'^model\s+(\S+)(.*)$')


def main():
    scene_path = sys.argv[1]
    nodes = []
    counts = {}
    for raw in open(scene_path):
        line = raw.split('#')[0].strip()
        if not line:
            continue
        m = LINE.match(line)
        if not m:
            continue
        path, rest = m.group(1), m.group(2)
        pos, rot, scale, name = [0.0, 0.0, 0.0], 0.0, 1.0, ''
        tok = rest.split()
        i = 0
        while i < len(tok):
            if tok[i] == 'at':
                pos = [float(tok[i + 1]), float(tok[i + 2]), float(tok[i + 3])]; i += 4
            elif tok[i] == 'rot':
                rot = float(tok[i + 1]); i += 2
            elif tok[i] == 'scale':
                scale = float(tok[i + 1]); i += 2
            elif tok[i] == 'name':
                name = tok[i + 1]; i += 2
            elif tok[i] == 'mode':
                i += 2
            else:
                i += 1
        full = path if os.path.isabs(path) else os.path.join(ROOT, path)
        if not os.path.exists(full):
            continue
        js = load_glb(full)
        root = placement_matrix(pos, rot, scale)
        parts = collect(js, root)
        if name == '':
            counts[path] = counts.get(path, 0) + 1
            name = '%s#%d' % (path, counts[path] - 1)
        lo = [min(p['local'][0][i] for p in parts) for i in range(3)]
        hi = [max(p['local'][1][i] for p in parts) for i in range(3)]
        nodes.append({'name': name, 'file': path, 'position': pos, 'rotation': rot, 'scale': scale,
                      'box': [lo, hi],
                      'parts': [{'node': p['node'], 'name': p['material'], 'box': p['local'], 'tris': p['tris']}
                                for p in parts],
                      'materials': [{'name': p['material'], 'box': p['local'], 'tris': p['tris']} for p in parts]})
    json.dump({'scene': scene_path, 'nodes': nodes}, sys.stdout)
    print('', file=sys.stderr)
    print('manifest: %d nodes' % len(nodes), file=sys.stderr)


if __name__ == '__main__':
    main()
