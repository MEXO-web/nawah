#!/usr/bin/env python3
"""The ground beside the road: dirt everywhere, grass in connected patches.

The patch mask is one large-scale noise field (a 40 m feature, not a 1 m dot),
thresholded softly, so the grass comes in areas that join up instead of
confetti. Each 1 m quad of the strip is given the material the mask picks at
its centre, which bakes the mask into the geometry: no shader change, and the
same mask everywhere the strip is used.

    ./tools/make-side-ground-glb.py brown_mud_02
"""
import importlib.util
import json
import math
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location('ground', os.path.join(ROOT, 'tools', 'make-ground-glb.py'))
ground = importlib.util.module_from_spec(spec)
sys.argv_saved = list(sys.argv)
spec.loader.exec_module(ground)

DIRT_TILE = 3.2   # metres across one repeat of the dirt
GRASS_TILE = 15.0   # metres across one repeat: fewer repeats, so distance keeps texels


def hash2(x, z):
    return (math.sin(x * 127.1 + z * 311.7) * 43758.5453) % 1.0


def noise(x, z):
    ix, iz = math.floor(x), math.floor(z)
    fx, fz = x - ix, z - iz
    fx = fx * fx * (3 - 2 * fx)
    fz = fz * fz * (3 - 2 * fz)
    a, b = hash2(ix, iz), hash2(ix + 1, iz)
    c, d = hash2(ix, iz + 1), hash2(ix + 1, iz + 1)
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz


ALL_DIRT = os.environ.get('NAWAH_ALL_DIRT') == '1'
ALL_GRASS = os.environ.get('NAWAH_ALL_GRASS') == '1'
# Two greens instead of grass and dirt: the same grass texture, one band
# shaded darker, in 40 m patches keyed on z only so the two sides get the same
# pattern. The far field stops being one flat colour without a second material.
GRASS_MIX = os.environ.get('NAWAH_GRASS_MIX') == '1'


def grass_at(x, z):
    """0 for dirt, 1 for grass. One big field plus a fine wobble on the edge."""
    if ALL_DIRT:
        return 0.0
    if GRASS_MIX:
        # Patches about 14 m across, not a stripe: two shades of the same grass
        # in irregular areas, so the far field stops being one flat colour.
        return 1.0 if (noise(x / 14.0, z / 14.0) * 0.7 + noise(x / 5.0 + 3.0, z / 5.0) * 0.3) > 0.5 else 0.0
    if ALL_GRASS:
        return 1.0
    n = noise(x / 40.0, z / 40.0) * 0.75 + noise(x / 11.0 + 5.0, z / 11.0) * 0.25
    n += (noise(x / 2.5, z / 2.5) - 0.5) * 0.06
    return 1.0 if n > 0.168 else 0.0


def edge_limit(z, width):
    """How far out from the building line the ground reaches at this z.

    Not a straight edge: the ground stops short in places (a bare pavement
    gap, a driveway mouth) and reaches its full width in others, so the band
    the eye sees has a broken, irregular outline instead of a ruled line.
    """
    n = noise(z / 9.0 + 31.0, 0.5) * 0.6 + noise(z / 3.1, 7.0) * 0.4
    return width * (0.62 + 0.38 * n)


def bed_at(x, z):
    """A planting bed or a bare patch: dirt with a ragged edge of its own."""
    n = noise(x / 7.0 + 13.0, z / 7.0) * 0.7 + noise(x / 2.3, z / 2.3 + 4.0) * 0.3
    return n > 0.76


def build(name, dirt, length, width, cell=1.0):
    positions, normals, uvs, indices = [], [], [], []
    mats = []
    nx = max(1, int(round(width / cell)))
    nz = max(1, int(round(length / cell)))
    for iz in range(nz):
        for ix in range(nx):
            x0 = -width / 2 + ix * cell
            x1 = x0 + cell
            z0 = -length / 2 + iz * cell
            z1 = z0 + cell
            cx, cz = (x0 + x1) / 2, (z0 + z1) / 2
            # Distance from the building line (the outer edge) inward.
            out = width / 2 - cx
            if out > edge_limit(cz, width):
                continue
            if bed_at(cx, cz):
                kind = 0
            else:
                kind = 1 if grass_at(cx, cz) else 0
            tile = GRASS_TILE if kind else DIRT_TILE
            base = len(positions)
            for (px, pz) in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
                positions.append((px, 0.0, pz))
                normals.append((0.0, 1.0, 0.0))
                uvs.append((px / tile, pz / tile))
            indices += [base, base + 2, base + 1, base, base + 3, base + 2]
            mats.append(kind)
    path = os.path.join(ROOT, 'scenes', 'materials', name + '.glb')
    write_two_material_glb(path, positions, normals, uvs, indices, mats, dirt)
    grass = 100.0 * sum(mats) / len(mats)
    print('%s  %d quads, grass %.1f%%, %d bytes' % (path, len(mats), grass, os.path.getsize(path)))
    return grass


def write_two_material_glb(path, positions, normals, uvs, indices, mats, dirt):
    # Split the index buffer by material: one primitive per material.
    groups = {0: [], 1: []}
    for quad, kind in enumerate(mats):
        groups[kind].extend(indices[quad * 6:quad * 6 + 6])
    pos = b''.join(struct.pack('<3f', *p) for p in positions)
    nrm = b''.join(struct.pack('<3f', *n) for n in normals)
    uv = b''.join(struct.pack('<2f', *t) for t in uvs)

    def pad(b):
        return b + b'\0' * ((4 - len(b) % 4) % 4)

    views, chunks, offset = [], [], 0
    for blob in (pos, nrm, uv, b''.join(struct.pack('<H', i) for i in groups[0]),
                 b''.join(struct.pack('<H', i) for i in groups[1])):
        blob = pad(blob)
        views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(blob)})
        chunks.append(blob)
        offset += len(blob)
    binary = b''.join(chunks)

    images = [
        {'uri': '../materials/%s/%s_diff_1k.jpg' % (dirt, dirt)},
        {'uri': '../materials/%s/%s_nor_gl_1k.jpg' % (dirt, dirt)},
        {'uri': '../materials/%s/%s_rough_1k.jpg' % (dirt, dirt)},
        {'uri': '../materials/grass006/grass006_diff_1k.jpg'},
        {'uri': '../materials/grass006/grass006_nor_gl_1k.jpg'},
        {'uri': '../materials/grass006/grass006_rough_1k.jpg'},
    ]
    materials = [
        {'name': 'dirt', 'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0,
                                                  'baseColorFactor': [0.58, 0.58, 0.58, 1.0] if not GRASS_MIX else [0.72, 0.76, 0.72, 1.0],
                                                  'baseColorTexture': {'index': 3 if GRASS_MIX else 0},
                                                  'metallicRoughnessTexture': {'index': 5 if GRASS_MIX else 2}},
         'normalTexture': {'index': 4 if GRASS_MIX else 1}},
        {'name': 'grass-ground', 'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 1.0,
                                                          'baseColorTexture': {'index': 3},
                                                          'metallicRoughnessTexture': {'index': 5}},
         'normalTexture': {'index': 4}},
    ]
    prims = []
    for m, start in ((0, 0), (1, 0)):
        count = len(groups[m])
        if not count:
            continue
        prims.append({'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2},
                      'indices': 3 + m, 'material': m})
    document = {
        'asset': {'generator': 'nawah make-side-ground-glb.py', 'version': '2.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': 'side-ground', 'mesh': 0}],
        'meshes': [{'name': 'side-ground', 'primitives': prims}],
        'materials': materials,
        'textures': [{'source': i} for i in range(len(images))],
        'images': images,
        'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
        'accessors': [
            {'bufferView': 0, 'componentType': 5126, 'count': len(positions), 'type': 'VEC3',
             'min': [min(p[i] for p in positions) for i in range(3)],
             'max': [max(p[i] for p in positions) for i in range(3)]},
            {'bufferView': 1, 'componentType': 5126, 'count': len(normals), 'type': 'VEC3'},
            {'bufferView': 2, 'componentType': 5126, 'count': len(uvs), 'type': 'VEC2'},
            {'bufferView': 3, 'componentType': 5123, 'count': len(groups[0]), 'type': 'SCALAR'},
            {'bufferView': 4, 'componentType': 5123, 'count': len(groups[1]), 'type': 'SCALAR'},
        ],
        'bufferViews': views,
        'buffers': [{'byteLength': len(binary)}],
    }
    doc = json.dumps(document, separators=(',', ':')).encode('utf-8')
    doc += b' ' * ((4 - len(doc) % 4) % 4)
    total = 12 + 8 + len(doc) + 8 + len(binary)
    with open(path, 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, total))
        f.write(struct.pack('<II', len(doc), 0x4E4F534A))
        f.write(doc)
        f.write(struct.pack('<II', len(binary), 0x004E4942))
        f.write(binary)


if __name__ == '__main__':
    dirt = sys.argv[1] if len(sys.argv) > 1 else 'brown_mud_02'
    if len(sys.argv) > 2:
        build(sys.argv[2], dirt, float(sys.argv[3]), float(sys.argv[4]))
    else:
        build('side-ground-left', dirt, 90.0, 11.3)
        build('side-ground-right', dirt, 90.0, 5.0)
