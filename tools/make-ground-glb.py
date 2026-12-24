#!/usr/bin/env python3
"""Ground tiles with real materials: road, pavement, dirt, sand.

The street used to be flat colour. A road with no texture is a grey sheet
however good the light is, so these tiles carry a colour map, a normal map and
a roughness map, resampled from the asset library to the size the street can
afford and tiled at a real-world scale rather than stretched once across the
whole tile.

    ./tools/make-ground-glb.py            # writes scenes/city/*.glb and tex/

Each tile is 20 m long along Z. The texture repeat is chosen so one repeat is
about four metres on the road, two on the pavers, and four on dirt and sand -
which is what stops a 20 m tile from looking like a painted sheet.
"""
import json
import os
import struct

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'scenes', 'city')
TEX = os.path.join(OUT, 'tex')
LIB = os.path.join(ROOT, 'Assets', 'Library', 'Textures')

GLB_MAGIC = 0x46546C67
JSON_CHUNK = 0x4E4F534A
BIN_CHUNK = 0x004E4942


def resize(source, destination, size, quality):
    image = Image.open(source).convert('RGB')
    width, height = image.size
    scale = float(size) / float(max(width, height))
    if scale < 1.0:
        image = image.resize((max(1, int(round(width * scale))), max(1, int(round(height * scale)))),
                             Image.LANCZOS)
    image.save(destination, 'JPEG', quality=quality, optimize=True, progressive=True)
    return image.size


def material_files(name, colour, normal, rough, size, normal_size, rough_size):
    """Copy one material's maps into tex/ and return their URIs and sizes."""
    os.makedirs(TEX, exist_ok=True)
    made = {}
    for kind, source, target_size, quality in (
            ('colour', colour, size, 88),
            ('normal', normal, normal_size, 90),
            ('rough', rough, rough_size, 88)):
        if source is None:
            continue
        destination = os.path.join(TEX, '%s_%s.jpg' % (name, kind))
        dimensions = resize(source, destination, target_size, quality)
        made[kind] = {'uri': 'tex/%s_%s.jpg' % (name, kind),
                      'bytes': os.path.getsize(destination),
                      'size': dimensions}
    return made


def quad(length, width, repeat_u, repeat_v, y=0.0, x_center=0.0):
    """A flat tile: four vertices, two triangles, UVs in world metres."""
    x0 = x_center - width * 0.5
    x1 = x_center + width * 0.5
    z0 = -length * 0.5
    z1 = length * 0.5
    positions = [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)]
    normals = [(0.0, 1.0, 0.0)] * 4
    uvs = [(0.0, 0.0), (repeat_u, 0.0), (repeat_u, repeat_v), (0.0, repeat_v)]
    indices = [0, 2, 1, 0, 3, 2]
    return positions, normals, uvs, indices


def slab(length, width, height, repeat_u, repeat_v, x_center=0.0):
    """A pavement slab: a top face plus four sides, so the kerb edge reads."""
    half_w = width * 0.5
    half_l = length * 0.5
    x0 = x_center - half_w
    x1 = x_center + half_w
    positions = []
    normals = []
    uvs = []
    indices = []

    def add(px, py, pz, nx, ny, nz, u, v):
        positions.append((px, py, pz))
        normals.append((nx, ny, nz))
        uvs.append((u, v))
        return len(positions) - 1

    # top
    top = [add(x0, height, -half_l, 0, 1, 0, 0, 0),
           add(x1, height, -half_l, 0, 1, 0, repeat_u, 0),
           add(x1, height, half_l, 0, 1, 0, repeat_u, repeat_v),
           add(x0, height, half_l, 0, 1, 0, 0, repeat_v)]
    indices += [top[0], top[2], top[1], top[0], top[3], top[2]]
    # the two long sides, mapped in metres so the kerb face is not stretched
    side_u = repeat_u
    left = [add(x0, height, -half_l, -1, 0, 0, 0, height),
            add(x0, height, half_l, -1, 0, 0, side_u, height),
            add(x0, 0.0, half_l, -1, 0, 0, side_u, 0.0),
            add(x0, 0.0, -half_l, -1, 0, 0, 0, 0.0)]
    indices += [left[0], left[1], left[2], left[0], left[2], left[3]]
    right = [add(x1, height, half_l, 1, 0, 0, 0, height),
             add(x1, height, -half_l, 1, 0, 0, side_u, height),
             add(x1, 0.0, -half_l, 1, 0, 0, side_u, 0.0),
             add(x1, 0.0, half_l, 1, 0, 0, 0, 0.0)]
    indices += [right[0], right[1], right[2], right[0], right[2], right[3]]
    return positions, normals, uvs, indices


def write_glb(path, positions, normals, uvs, indices, textures, name, roughness=0.95,
              metallic=0.0):
    positions_bytes = b''.join(struct.pack('<3f', *p) for p in positions)
    normals_bytes = b''.join(struct.pack('<3f', *n) for n in normals)
    uvs_bytes = b''.join(struct.pack('<2f', *t) for t in uvs)
    index_bytes = b''.join(struct.pack('<H', i) for i in indices)
    # pad every view to four bytes so a reader that assumes alignment is right
    def pad(blob):
        return blob + b'\0' * ((4 - len(blob) % 4) % 4)

    views = []
    chunks = []
    offset = 0
    for blob in (positions_bytes, normals_bytes, uvs_bytes, index_bytes):
        blob = pad(blob)
        views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(blob)})
        chunks.append(blob)
        offset += len(blob)
    binary = b''.join(chunks)

    images = []
    texture_refs = {}
    for kind in ('colour', 'normal', 'rough'):
        if kind not in textures:
            continue
        images.append({'uri': textures[kind]['uri']})
        texture_refs[kind] = len(images) - 1

    material = {
        'name': name,
        'pbrMetallicRoughness': {
            'metallicFactor': metallic,
            'roughnessFactor': 1.0 if 'rough' in texture_refs else roughness,
        },
        'doubleSided': False,
    }
    if 'colour' in texture_refs:
        material['pbrMetallicRoughness']['baseColorTexture'] = {'index': texture_refs['colour']}
    if 'rough' in texture_refs:
        # the metallic-roughness map is read from the green channel
        material['pbrMetallicRoughness']['metallicRoughnessTexture'] = {'index': texture_refs['rough']}
    if 'normal' in texture_refs:
        material['normalTexture'] = {'index': texture_refs['normal']}

    document = {
        'asset': {'generator': 'nawah make-ground-glb.py', 'version': '2.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': name, 'mesh': 0}],
        'meshes': [{'name': name, 'primitives': [{
            'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2},
            'indices': 3,
            'material': 0,
        }]}],
        'materials': [material],
        'textures': [{'source': index} for index in range(len(images))],
        'images': images,
        'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
        'accessors': [
            {'bufferView': 0, 'componentType': 5126, 'count': len(positions), 'type': 'VEC3',
             'min': [min(p[i] for p in positions) for i in range(3)],
             'max': [max(p[i] for p in positions) for i in range(3)]},
            {'bufferView': 1, 'componentType': 5126, 'count': len(normals), 'type': 'VEC3'},
            {'bufferView': 2, 'componentType': 5126, 'count': len(uvs), 'type': 'VEC2'},
            {'bufferView': 3, 'componentType': 5123, 'count': len(indices), 'type': 'SCALAR'},
        ],
        'bufferViews': views,
        'buffers': [{'byteLength': len(binary)}],
    }
    # one texture per image, each pointing at the shared sampler
    for texture in document['textures']:
        texture['sampler'] = 0

    encoded = json.dumps(document, separators=(',', ':')).encode('utf-8')
    encoded += b' ' * ((4 - len(encoded) % 4) % 4)
    body = struct.pack('<II', len(encoded), JSON_CHUNK) + encoded
    body += struct.pack('<II', len(binary), BIN_CHUNK) + binary
    with open(path, 'wb') as handle:
        handle.write(struct.pack('<III', GLB_MAGIC, 2, 12 + len(body)) + body)
    return os.path.getsize(path)


def main():
    report = []

    # Road: asphalt, one texture repeat every four metres of a 20 m tile.
    road_tex = material_files(
        'road',
        os.path.join(LIB, 'Asphalt', 'PolyHaven', 'asphalt_02', 'asphalt_02_diff_4k.jpg'),
        os.path.join(LIB, 'Asphalt', 'PolyHaven', 'asphalt_02', 'asphalt_02_nor_gl_4k.png'),
        os.path.join(LIB, 'Asphalt', 'PolyHaven', 'asphalt_02', 'asphalt_02_rough_4k.jpg'),
        1024, 1024, 512)
    positions, normals, uvs, indices = quad(20.0, 5.5, 1.4, 5.0, y=0.02)
    size = write_glb(os.path.join(OUT, 'road-20.glb'), positions, normals, uvs, indices,
                     road_tex, 'asphalt-road', roughness=0.95)
    report.append(('road-20.glb', size, road_tex))

    # Pavement: interlocking pavers, a two metre repeat, with the kerb face.
    pave_tex = material_files(
        'pavement',
        os.path.join(LIB, 'Pavement', 'PolyHaven', 'pavement_01', 'pavement_01_diff_4k.jpg'),
        os.path.join(LIB, 'Pavement', 'PolyHaven', 'pavement_01', 'pavement_01_nor_gl_4k.png'),
        os.path.join(LIB, 'Pavement', 'PolyHaven', 'pavement_01', 'pavement_01_arm_4k.jpg'),
        1024, 1024, 512)
    positions, normals, uvs, indices = slab(20.0, 2.2, 0.14, 1.1, 10.0)
    size = write_glb(os.path.join(OUT, 'pavement-20.glb'), positions, normals, uvs, indices,
                     pave_tex, 'paver-pavement', roughness=0.9)
    report.append(('pavement-20.glb', size, pave_tex))

    # Packed dirt: the strip behind the pavement.
    dirt_tex = material_files(
        'dirt',
        os.path.join(LIB, 'Soil', 'Ground048', 'Ground048_2K-JPG_Color.jpg'),
        os.path.join(LIB, 'Soil', 'Ground048', 'Ground048_2K-PNG_NormalGL.png'),
        os.path.join(LIB, 'Soil', 'Ground048', 'Ground048_2K-JPG_Roughness.jpg'),
        1024, 1024, 512)
    positions, normals, uvs, indices = quad(20.0, 6.0, 1.5, 5.0, y=0.0, x_center=0.0)
    size = write_glb(os.path.join(OUT, 'dirt-20.glb'), positions, normals, uvs, indices,
                     dirt_tex, 'packed-dirt', roughness=1.0)
    report.append(('dirt-20.glb', size, dirt_tex))

    # Pale sand: the outer edge.
    sand_tex = material_files(
        'sand',
        os.path.join(LIB, 'Sand', 'Ground080', 'Ground080_2K-JPG_Color.jpg'),
        os.path.join(LIB, 'Sand', 'Ground080', 'Ground080_2K-PNG_NormalGL.png'),
        os.path.join(LIB, 'Sand', 'Ground080', 'Ground080_2K-JPG_Roughness.jpg'),
        1024, 1024, 512)
    positions, normals, uvs, indices = quad(20.0, 8.0, 2.0, 5.0, y=0.0, x_center=0.0)
    size = write_glb(os.path.join(OUT, 'sand-20.glb'), positions, normals, uvs, indices,
                     sand_tex, 'pale-sand', roughness=1.0)
    report.append(('sand-20.glb', size, sand_tex))

    total_tex = 0
    for name, size, textures in report:
        print('%-18s %7d bytes glb' % (name, size))
        for kind, info in sorted(textures.items()):
            print('    %-6s %-28s %6d bytes  %dx%d' % (kind, info['uri'], info['bytes'], *info['size']))
            total_tex += info['bytes']
    print('textures total: %d bytes' % total_tex)


if __name__ == '__main__':
    main()
