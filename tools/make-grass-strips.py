#!/usr/bin/env python3
"""Grass as a strip against each facade, not a carpet over the whole side.

The review's finding: the green is one flat area running from the camera to the
horizon and on under the buildings. In a street the grass is the piece between
the pavement and the wall. This builds exactly that piece: 1.8 m wide, against
the facade line, and the ground behind it stays dirt.
"""
import importlib.util
import json
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LEFT_FACE, RIGHT_FACE = -33.5, 9.4
WIDTH = 1.8
Z0, Z1 = 50.0, 160.0
STEP = 2.5
TILE = 9.0


def quad(positions, uvs, indices, x0, x1, z0, z1):
    base = len(positions)
    for px, pz in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
        positions.append((px, 0.0, pz))
        uvs.append((px / TILE, pz / TILE))
    indices += [base, base + 2, base + 1, base, base + 3, base + 2]


def main():
    for x0, x1, name in ((LEFT_FACE, LEFT_FACE + WIDTH, 'grass-left'),
                         (RIGHT_FACE, RIGHT_FACE - WIDTH, 'grass-right')):
        positions, uvs, indices = [], [], []
        z = Z0
        while z < Z1:
            zn = min(z + STEP, Z1)
            quad(positions, uvs, indices, x0, x1, z, zn)
            z = zn
        normals = [(0.0, 1.0, 0.0)] * len(positions)
        pos = b''.join(struct.pack('<3f', *p) for p in positions)
        nrm = b''.join(struct.pack('<3f', *n) for n in normals)
        uv = b''.join(struct.pack('<2f', *t) for t in uvs)
        idx = b''.join(struct.pack('<I', i) for i in indices)

        def pad(b):
            return b + b'\0' * ((4 - len(b) % 4) % 4)

        views, chunks, offset = [], [], 0
        for blob in (pos, nrm, uv, idx):
            blob = pad(blob)
            views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(blob)})
            chunks.append(blob)
            offset += len(blob)
        binary = b''.join(chunks)
        images = [{'uri': '../materials/grass006/grass006_%s_1k.jpg' % k} for k in ('diff', 'nor_gl', 'rough')]
        document = {
            'asset': {'generator': 'nawah make-grass-strips.py', 'version': '1.0'},
            'scene': 0, 'scenes': [{'nodes': [0]}],
            'nodes': [{'name': name, 'mesh': 0}],
            'meshes': [{'name': name, 'primitives': [
                {'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 3, 'material': 0}]}],
            'materials': [{'name': 'grass-ground',
                           'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0,
                                                    'baseColorTexture': {'index': 0},
                                                    'metallicRoughnessTexture': {'index': 2}},
                           'normalTexture': {'index': 1}}],
            'textures': [{'source': i} for i in range(3)],
            'images': images,
            'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
            'accessors': [
                {'bufferView': 0, 'componentType': 5126, 'count': len(positions), 'type': 'VEC3',
                 'min': [min(p[i] for p in positions) for i in range(3)],
                 'max': [max(p[i] for p in positions) for i in range(3)]},
                {'bufferView': 1, 'componentType': 5126, 'count': len(normals), 'type': 'VEC3'},
                {'bufferView': 2, 'componentType': 5126, 'count': len(uvs), 'type': 'VEC2'},
                {'bufferView': 3, 'componentType': 5125, 'count': len(indices), 'type': 'SCALAR'},
            ],
            'bufferViews': views,
            'buffers': [{'byteLength': len(binary)}],
        }
        doc = json.dumps(document, separators=(',', ':')).encode('utf-8')
        doc += b' ' * ((4 - len(doc) % 4) % 4)
        path = os.path.join(ROOT, 'scenes', 'materials', name + '.glb')
        with open(path, 'wb') as f:
            f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(doc) + 8 + len(binary)))
            f.write(struct.pack('<II', len(doc), 0x4E4F534A))
            f.write(doc)
            f.write(struct.pack('<II', len(binary), 0x004E4942))
            f.write(binary)
        print('%s  x %.1f..%.1f, z %.0f..%.0f' % (name, x0, x1, Z0, Z1))


if __name__ == '__main__':
    main()
