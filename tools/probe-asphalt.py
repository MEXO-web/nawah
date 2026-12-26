#!/usr/bin/env python3
"""Where is the asphalt, really?

The road model's boxes are not the road: the scene comment puts the carriageway
at x -19.4..-3.5 and the frame shows asphalt around x -4..-2 at z 75, because the
road bends. This drops thin red strips at known x and reports what each one sits
on, so a line can be placed against what is drawn rather than against a box.

    ./tools/probe-asphalt.py            # writes /tmp/probe.glb and a scene
    NAWAH_FRAMES=1 NAWAH_OUT=/tmp/pr ./build-native/nawah_native /tmp/probe.nawah
    ./tools/probe-asphalt.py --read /tmp/pr-0000.ppm

Known limitation: a probe is only visible where the road model does not cover
it, so a probe that is missing from the frame may be under the road rather than
off the road. That is the next thing to fix in this tool.
"""
import json
import math
import struct
import sys

XS = [-22, -18, -14, -10, -6, -2, 2, 6]
Z0, Z1, WIDTH, Y = 68.0, 115.0, 0.20, 0.02
CAM = (-6.5, 2.65, 70.0)


def build():
    positions, indices = [], []
    for x in XS:
        base = len(positions)
        for px, pz in ((x - WIDTH / 2, Z0), (x + WIDTH / 2, Z0), (x + WIDTH / 2, Z1), (x - WIDTH / 2, Z1)):
            positions.append((px, Y, pz))
        indices += [base, base + 2, base + 1, base, base + 3, base + 2]
    normals = [(0.0, 1.0, 0.0)] * len(positions)
    pos = b''.join(struct.pack('<3f', *p) for p in positions)
    nrm = b''.join(struct.pack('<3f', *n) for n in normals)
    idx = b''.join(struct.pack('<I', i) for i in indices)

    def pad(b):
        return b + b'\0' * ((4 - len(b) % 4) % 4)

    views, chunks, offset = [], [], 0
    for blob in (pos, nrm, idx):
        blob = pad(blob)
        views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(blob)})
        chunks.append(blob)
        offset += len(blob)
    binary = b''.join(chunks)
    doc = {
        'asset': {'generator': 'nawah probe-asphalt.py', 'version': '1.0'},
        'scene': 0, 'scenes': [{'nodes': [0]}],
        'nodes': [{'name': 'probe', 'mesh': 0}],
        'meshes': [{'name': 'probe', 'primitives': [
            {'attributes': {'POSITION': 0, 'NORMAL': 1}, 'indices': 2, 'material': 0}]}],
        'materials': [{'name': 'probe-red', 'pbrMetallicRoughness': {
            'metallicFactor': 0.0, 'roughnessFactor': 1.0, 'baseColorFactor': [1.0, 0.0, 0.0, 1.0]}}],
        'accessors': [
            {'bufferView': 0, 'componentType': 5126, 'count': len(positions), 'type': 'VEC3',
             'min': [min(p[i] for p in positions) for i in range(3)],
             'max': [max(p[i] for p in positions) for i in range(3)]},
            {'bufferView': 1, 'componentType': 5126, 'count': len(normals), 'type': 'VEC3'},
            {'bufferView': 2, 'componentType': 5125, 'count': len(indices), 'type': 'SCALAR'},
        ],
        'bufferViews': views,
        'buffers': [{'byteLength': len(binary)}],
    }
    data = json.dumps(doc, separators=(',', ':')).encode('utf-8')
    data += b' ' * ((4 - len(data) % 4) % 4)
    with open('/tmp/probe.glb', 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(data) + 8 + len(binary)))
        f.write(struct.pack('<II', len(data), 0x4E4F534A))
        f.write(data)
        f.write(struct.pack('<II', len(binary), 0x004E4942))
        f.write(binary)
    print('/tmp/probe.glb: strips at x ' + ', '.join(str(x) for x in XS))


def read(path):
    from PIL import Image
    import numpy as np
    a = np.asarray(Image.open(path).convert('RGB')).astype(int)
    H, W, _ = a.shape
    tv = math.tan(math.radians(29)); th = tv * W / H
    R, G, B = a[:, :, 0], a[:, :, 1], a[:, :, 2]
    red = (R > 120) & (G < 60) & (B < 60)
    green = (G - R > 18) & (G > B)
    asphalt = (0.299 * R + 0.587 * G + 0.114 * B < 115) & ((a.max(2) - a.min(2)) < 45)
    seen = {}
    for sy in range(380, 700, 4):
        xs = np.nonzero(red[sy])[0]
        if not len(xs):
            continue
        start = prev = xs[0]
        clusters = []
        for x in xs[1:]:
            if x - prev > 4:
                clusters.append((start, prev)); start = x
            prev = x
        clusters.append((start, prev))
        for s, e in clusters:
            mid = (s + e) // 2
            ny = (sy - H / 2) / (H / 2)
            if abs(ny) < 1e-6:
                continue
            dz = (CAM[1] - 1.45) / (ny * tv)
            if dz <= 0:
                continue
            wx = CAM[0] + ((mid - W / 2) / (W / 2)) * th * dz
            key = min(XS, key=lambda v: abs(v - wx))
            beside = list(range(max(0, s - 8), s)) + list(range(e + 1, min(W, e + 9)))
            g = float(np.mean([green[sy, i] for i in beside])) if beside else 0.0
            asp = float(np.mean([asphalt[sy, i] for i in beside])) if beside else 0.0
            seen.setdefault(key, []).append((round(g, 2), round(asp, 2)))
    for x in XS:
        rows = seen.get(x)
        if not rows:
            print('x %5.1f  not visible (off frame, or under the road)' % x)
        else:
            g = sum(r[0] for r in rows) / len(rows); asp = sum(r[1] for r in rows) / len(rows)
            print('x %5.1f  green %.2f  asphalt %.2f  -> %s' % (x, g, asp, 'asphalt' if asp > g else 'grass'))


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == '--read':
        read(sys.argv[2])
    else:
        build()
