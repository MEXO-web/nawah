#!/usr/bin/env python3
"""Lane markings: a dashed centre line and a solid edge line each side.

The review counted 139 yellow pixels in the whole frame - the road reads as a
grey strip, not a street. These sit 5 mm above the asphalt (1.45) so they never
z-fight with it, and they are geometry, not a texture, so they stay crisp at any
distance.

    ./tools/make-markings-glb.py
"""
import json
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

Y = 0.005           # above the asphalt
CENTRE_X = -11.5    # between the two lanes
EDGE_LEFT_X = -19.1
EDGE_RIGHT_X = -3.8
Z0, Z1 = 58.0, 152.0
DASH, GAP = 3.0, 4.0
CENTRE_W, EDGE_W = 0.14, 0.12


def quad(positions, indices, x0, x1, z0, z1):
    base = len(positions)
    for px, pz in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
        positions.append((px, Y, pz))
    indices += [base, base + 2, base + 1, base, base + 3, base + 2]


def main():
    positions, indices = [], []
    z = Z0
    while z < Z1:
        zn = min(z + DASH, Z1)
        quad(positions, indices, CENTRE_X - CENTRE_W / 2, CENTRE_X + CENTRE_W / 2, z, zn)
        z = zn + GAP
    quad(positions, indices, EDGE_LEFT_X - EDGE_W / 2, EDGE_LEFT_X + EDGE_W / 2, Z0, Z1)
    quad(positions, indices, EDGE_RIGHT_X - EDGE_W / 2, EDGE_RIGHT_X + EDGE_W / 2, Z0, Z1)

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

    document = {
        'asset': {'generator': 'nawah make-markings-glb.py', 'version': '1.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': 'road-markings', 'mesh': 0}],
        'meshes': [{'name': 'road-markings', 'primitives': [
            {'attributes': {'POSITION': 0, 'NORMAL': 1}, 'indices': 2, 'material': 0}]}],
        'materials': [{'name': 'paint-yellow',
                       'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 0.9,
                                                'baseColorFactor': [0.92, 0.72, 0.10, 1.0]}}],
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
    doc = json.dumps(document, separators=(',', ':')).encode('utf-8')
    doc += b' ' * ((4 - len(doc) % 4) % 4)
    path = os.path.join(ROOT, 'scenes', 'materials', 'markings.glb')
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(doc) + 8 + len(binary)))
        f.write(struct.pack('<II', len(doc), 0x4E4F534A))
        f.write(doc)
        f.write(struct.pack('<II', len(binary), 0x004E4942))
        f.write(binary)
    print('%s  %d quads, centre x %.2f, edges %.2f and %.2f, z %.0f..%.0f'
          % (path, len(indices) // 6, CENTRE_X, EDGE_LEFT_X, EDGE_RIGHT_X, Z0, Z1))


if __name__ == '__main__':
    main()
