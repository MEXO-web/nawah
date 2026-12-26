#!/usr/bin/env python3
"""A 2 m pavement in front of every facade, with the grass strip left between it
and the wall.

The review's finding: the building wall meets the grass directly, so there is no
footway anywhere on either side. This lays a 2.0 m concrete band along each
facade line, 1.8 m out from the wall, so the order going toward the road is
wall -> 1.8 m grass -> 2.0 m pavement -> the rest of the ground.

Facade lines come from the buildings' own boxes: left x -33.5, right x 9.4.
"""
import importlib.util
import json
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

LEFT_FACE, RIGHT_FACE = -21.51, -10.36  # the asphalt's own edges, from tools/road-profile.py
GRASS_GAP = 0.0
WIDTH = 0.19   # the gap the model leaves between asphalt and pavement
Z0, Z1 = 55.0, 155.0
STEP = 2.5
TILE = 2.0

MATERIAL = 'brushed_concrete'


RAISE = 0.106  # asphalt 1.509 to pavement 1.615, measured


def quad(positions, normals, uvs, indices, x0, x1, z0, z1):
    base = len(positions)
    for px, pz in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
        positions.append((px, RAISE, pz))
        normals.append((0.0, 1.0, 0.0))
        uvs.append((px / TILE, pz / TILE))
    indices += [base, base + 2, base + 1, base, base + 3, base + 2]


def wall(positions, normals, uvs, indices, x, z0, z1, facing):
    """The vertical face of the kerb. Vertical geometry takes the sun at a
    glancing angle, so the edge reads as a darker line instead of a colour step."""
    base = len(positions)
    for py, pz in ((0.0, z0), (RAISE, z0), (RAISE, z1), (0.0, z1)):
        positions.append((x, py, pz))
        normals.append((facing, 0.0, 0.0))
        uvs.append((pz / TILE, py / TILE))
    # Both windings: the engine culls back faces, and which way a vertical quad
    # faces depends on which side of the pavement the camera is on.
    indices += [base, base + 2, base + 1, base, base + 3, base + 2]
    indices += [base, base + 1, base + 2, base, base + 2, base + 3]


def main():
    """One file per pavement. Two meshes in one file share a vertex buffer, so
    each mesh's box comes back as the box of both bands - the merged box spans
    the road, and every vehicle then reads as parked on a pavement."""
    # Left side: the wall is at -33.5, so the pavement runs from -31.7 to -29.7.
    lx1 = LEFT_FACE + GRASS_GAP
    lx0 = lx1 + WIDTH
    # Right side: the wall is at 9.4, so the pavement runs from 7.6 to 5.6.
    rx0 = RIGHT_FACE - GRASS_GAP
    rx1 = rx0 - WIDTH
    for x0, x1, name in ((lx1, lx0, 'kerb-left'), (rx1, rx0, 'kerb-right')):
        positions, normals, uvs, indices = [], [], [], []
        wallIndices = []
        z = Z0
        while z < Z1:
            zn = min(z + STEP, Z1)
            quad(positions, normals, uvs, indices, x0, x1, z, zn)
            # Both long faces, so the step shows whichever side the camera is on.
            wall(positions, normals, uvs, wallIndices, x0, z, zn, -1.0 if x0 < x1 else 1.0)
            wall(positions, normals, uvs, wallIndices, x1, z, zn, 1.0 if x0 < x1 else -1.0)
            z = zn
        write(positions, normals, uvs, indices, wallIndices, name)
        print('%s  x %.1f..%.1f, z %.0f..%.0f' % (name, x0, x1, Z0, Z1))


def write(positions, normals, uvs, indices, wallIndices, name):
    pos = b''.join(struct.pack('<3f', *p) for p in positions)
    nrm = b''.join(struct.pack('<3f', *n) for n in normals)
    uv = b''.join(struct.pack('<2f', *t) for t in uvs)
    idx = b''.join(struct.pack('<I', i) for i in indices)
    widx = b''.join(struct.pack('<I', i) for i in wallIndices)

    def pad(b):
        return b + b'\0' * ((4 - len(b) % 4) % 4)

    views, chunks, offset = [], [], 0
    for blob in (pos, nrm, uv, idx, widx):
        blob = pad(blob)
        views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(blob)})
        chunks.append(blob)
        offset += len(blob)
    binary = b''.join(chunks)

    images = [{'uri': '../materials/%s/%s_%s_1k.jpg' % (MATERIAL, MATERIAL, k)}
              for k in ('diff', 'nor_gl', 'rough')]
    document = {
        'asset': {'generator': 'nawah make-kerb-glb.py', 'version': '1.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': name, 'mesh': 0}],
        'meshes': [{'name': name, 'primitives': [
            {'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 3, 'material': 0},
            {'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2}, 'indices': 4, 'material': 1}]}],
        'materials': [{'name': 'pavement',
                       'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0,
                                                'baseColorTexture': {'index': 0},
                                                'metallicRoughnessTexture': {'index': 2}},
                       'normalTexture': {'index': 1}},
                      {'name': 'kerb-face',
                       'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0,
                                                'baseColorFactor': [0.15, 0.15, 0.15, 1.0],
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
            {'bufferView': 4, 'componentType': 5125, 'count': len(wallIndices), 'type': 'SCALAR'},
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


if __name__ == '__main__':
    main()
