#!/usr/bin/env python3
"""A date palm, built in code: trunk, crown of fronds, dead skirt, dates.

No palm in the asset library, and a palm modelled as a cylinder with a green
box on top reads as a wooden toy. What makes a date palm recognisable is the
silhouette: a slightly leaning trunk with the diamond leaf-scar pattern, a
crown of long fronds that arc up and then droop, a ragged skirt of dead fronds
hanging under them, and a cluster of dates at the crown base.

The whole tree is one mesh with one material, so it costs one draw call. The
material is an atlas: bark on the left half, frond green top right, dead brown
bottom right. UVs are picked from those three regions.

    ./tools/make-palm-glb.py
"""
import json
import math
import os
import random
import struct

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'scenes', 'city')
TEX = os.path.join(OUT, 'tex')
LIB = os.path.join(ROOT, 'Assets', 'Library', 'Textures')

GLB_MAGIC = 0x46546C67
JSON_CHUNK = 0x4E4F534A
BIN_CHUNK = 0x004E4942

# atlas regions, as (u0, v0, u1, v1); v is flipped because images are written
# top-down while glTF puts v=0 at the top of the image
BARK = (0.005, 0.0, 0.495, 1.0)
GREEN = (0.505, 0.5, 0.995, 1.0)
BROWN = (0.505, 0.0, 0.995, 0.5)


def build_atlas(path):
    """Bark photograph on the left, a frond green and a dead brown on the right."""
    atlas = Image.new('RGB', (1024, 512), (120, 120, 120))

    bark_path = None
    for name in ('bark_brown_01_diff_4k.jpg', 'bark_brown_01_diff_2k.jpg'):
        candidate = os.path.join(LIB, 'Bark', 'PolyHaven', 'bark_brown_01', name)
        if os.path.exists(candidate):
            bark_path = candidate
            break
    if bark_path is None:
        folder = os.path.join(LIB, 'Bark', 'PolyHaven', 'bark_brown_01')
        for entry in sorted(os.listdir(folder)):
            if 'diff' in entry and entry.lower().endswith(('.jpg', '.png')):
                bark_path = os.path.join(folder, entry)
                break
    bark = Image.open(bark_path).convert('RGB').resize((512, 512), Image.LANCZOS)
    # palm trunks are paler and greyer than forest bark
    bark = Image.blend(bark, Image.new('RGB', bark.size, (150, 138, 120)), 0.35)
    atlas.paste(bark, (0, 0))

    # frond green: a gradient from a dark base to a yellower tip, with veins
    green = Image.new('RGB', (512, 256))
    pixels = green.load()
    rng = random.Random(7)
    for y in range(256):
        t = y / 255.0
        for x in range(512):
            vein = 0.10 * math.sin(x * 0.55) * (0.4 + 0.6 * t)
            base = (58 + 60 * t + 34 * vein, 96 + 42 * t + 40 * vein, 44 + 10 * t + 18 * vein)
            pixels[x, y] = tuple(max(0, min(255, int(c + rng.uniform(-4, 4)))) for c in base)
    atlas.paste(green, (512, 256))

    # dead frond brown
    brown = Image.new('RGB', (512, 256))
    pixels = brown.load()
    for y in range(256):
        for x in range(512):
            shade = 0.85 + 0.15 * math.sin(x * 0.35 + y * 0.11)
            pixels[x, y] = (int(112 * shade), int(88 * shade), int(56 * shade))
    atlas.paste(brown, (512, 0))

    os.makedirs(TEX, exist_ok=True)
    atlas.save(path, 'JPEG', quality=88, optimize=True, progressive=True)
    return path


class Mesh:
    def __init__(self):
        self.positions = []
        self.normals = []
        self.uvs = []
        self.indices = []

    def add_triangle(self, a, b, c, uva, uvb, uvc, normal=None, both=False):
        if normal is None:
            normal = face_normal(a, b, c)
        base = len(self.positions)
        for point, uv in ((a, uva), (b, uvb), (c, uvc)):
            self.positions.append(point)
            self.normals.append(normal)
            self.uvs.append(uv)
        self.indices += [base, base + 1, base + 2]
        if both:
            base = len(self.positions)
            back = (-normal[0], -normal[1], -normal[2])
            for point, uv in ((a, uva), (c, uvc), (b, uvb)):
                self.positions.append(point)
                self.normals.append(back)
                self.uvs.append(uv)
            self.indices += [base, base + 1, base + 2]

    def add_quad(self, a, b, c, d, region, both=False):
        """a-b-c-d counter-clockwise; region gives the atlas box for the quad."""
        u0, v0, u1, v1 = region
        uva, uvb, uvc, uvd = (u0, v0), (u1, v0), (u1, v1), (u0, v1)
        self.add_triangle(a, b, c, uva, uvb, uvc, both=both)
        self.add_triangle(a, c, d, uva, uvc, uvd, both=both)

    def add_ring_strip(self, ring_a, ring_b, region, uv_scale=(1.0, 1.0)):
        """A strip of quads between two rings of equal length."""
        count = len(ring_a)
        u0, v0, u1, v1 = region
        for i in range(count):
            j = (i + 1) % count
            a, b, c, d = ring_a[i], ring_b[i], ring_b[j], ring_a[j]
            ua = u0 + (u1 - u0) * (i / float(count)) * uv_scale[0]
            ub = u0 + (u1 - u0) * ((i + 1) / float(count)) * uv_scale[0]
            base = len(self.positions)
            normal = face_normal(a, b, c)
            for point, uv in ((a, (ua, v0)), (b, (ua, v1)), (c, (ub, v1)), (d, (ub, v0))):
                self.positions.append(point)
                self.normals.append(normal)
                self.uvs.append(uv)
            self.indices += [base, base + 1, base + 2, base, base + 2, base + 3]


def face_normal(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    return (nx / length, ny / length, nz / length)


def lerp(a, b, t):
    return a + (b - a) * t


def trunk(mesh, rng, height=8.6, rings=54, segments=12):
    """A leaning trunk with the diamond leaf-scar pattern and a flared base."""
    lean_x, lean_z = 0.62, -0.18
    spine = []
    for ring in range(rings + 1):
        t = ring / float(rings)
        y = height * t
        x = lean_x * t * t
        z = lean_z * t * t
        radius = lerp(0.30, 0.175, t) + 0.13 * math.exp(-t * 16.0)
        spine.append((x, y, z, radius, t))

    ring_points = []
    for index, (x, y, z, radius, t) in enumerate(spine):
        points = []
        for segment in range(segments):
            angle = 2.0 * math.pi * segment / segments
            # the scar pattern: the radius ripples around the ring, and the
            # ripple slides with height, which is what reads as diamond bosses
            ripple = 1.0 + 0.055 * math.sin(2.0 * math.pi * (index * 0.5 + segment / float(segments)))
            r = radius * ripple
            points.append((x + math.cos(angle) * r, y, z + math.sin(angle) * r))
        ring_points.append(points)

    for index in range(rings):
        v0 = index / float(rings)
        v1 = (index + 1) / float(rings)
        u0, vv0, u1, vv1 = BARK
        a_ring, b_ring = ring_points[index], ring_points[index + 1]
        for segment in range(segments):
            j = (segment + 1) % segments
            a, b, c, d = a_ring[segment], b_ring[segment], b_ring[j], a_ring[j]
            ua = u0 + (u1 - u0) * (segment / float(segments)) * 2.0
            ub = u0 + (u1 - u0) * ((segment + 1) / float(segments)) * 2.0
            base = len(mesh.positions)
            for point, uv in ((a, (ua, lerp(vv0, vv1, v0))), (b, (ua, lerp(vv0, vv1, v1))),
                              (c, (ub, lerp(vv0, vv1, v1))), (d, (ub, lerp(vv0, vv1, v0)))):
                mesh.positions.append(point)
                mesh.uvs.append(uv)
                mesh.normals.append((0.0, 1.0, 0.0))
            mesh.indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    # the crown top: close the trunk so nothing shows through from above
    top = spine[-1]
    centre = (top[0], top[1], top[2])
    ring = ring_points[-1]
    for segment in range(segments):
        j = (segment + 1) % segments
        mesh.add_triangle(centre, ring[j], ring[segment],
                          (0.7, 0.9), (0.6, 0.95), (0.75, 0.95),
                          normal=(0.0, 1.0, 0.0))
    return (lean_x, height, lean_z)


def frond(mesh, rng, origin, azimuth, elevation, length, scale=1.0, dead=False):
    """One frond: a midrib that arcs up and droops, with leaflets either side."""
    steps = 11
    x, y, z = origin
    # a frond starts pointing up and out, and bends over as it goes
    pitch = elevation
    points = []
    for step in range(steps + 1):
        t = step / float(steps)
        points.append((x, y, z))
        droop = -1.9 * t * t if not dead else -2.4 * t * t
        heading = pitch + droop
        step_len = length / steps
        x += math.cos(azimuth) * math.cos(heading) * step_len
        z += math.sin(azimuth) * math.cos(heading) * step_len
        y += math.sin(heading) * step_len

    region = BROWN if dead else GREEN
    width = 0.05 * scale if not dead else 0.035 * scale
    # midrib
    for step in range(steps):
        a, b = points[step], points[step + 1]
        side = (math.cos(azimuth + math.pi / 2), 0.0, math.sin(azimuth + math.pi / 2))
        a0 = (a[0] - side[0] * width, a[1], a[2] - side[2] * width)
        a1 = (a[0] + side[0] * width, a[1], a[2] + side[2] * width)
        b0 = (b[0] - side[0] * width * 0.7, b[1], b[2] - side[2] * width * 0.7)
        b1 = (b[0] + side[0] * width * 0.7, b[1], b[2] + side[2] * width * 0.7)
        mesh.add_quad(a0, a1, b1, b0, region, both=True)

    # leaflets, longest in the middle of the frond, swept back towards the tip
    for step in range(1, steps):
        t = step / float(steps)
        profile = math.sin(math.pi * min(1.0, t * 1.12)) ** 0.7
        leaf_len = length * 0.30 * profile * scale
        if leaf_len < 0.05:
            continue
        base_point = points[step]
        nxt = points[min(step + 1, steps)]
        prev = points[step - 1]
        tx, ty, tz = nxt[0] - prev[0], nxt[1] - prev[1], nxt[2] - prev[2]
        tlen = math.sqrt(tx * tx + ty * ty + tz * tz) or 1.0
        tx, ty, tz = tx / tlen, ty / tlen, tz / tlen
        for side_sign in (-1.0, 1.0):
            spread = math.radians(58.0 + 10.0 * math.sin(step * 1.7))
            # leaflet direction: the tangent turned out to the side, then dropped
            cx = tx * math.cos(spread) + (-tz) * math.sin(spread) * side_sign
            cz = tz * math.cos(spread) + (tx) * math.sin(spread) * side_sign
            cy = ty - (0.55 + 0.35 * t)
            clen = math.sqrt(cx * cx + cy * cy + cz * cz) or 1.0
            cx, cy, cz = cx / clen, cy / clen, cz / clen
            tip = (base_point[0] + cx * leaf_len,
                   base_point[1] + cy * leaf_len,
                   base_point[2] + cz * leaf_len)
            # a leaflet is a triangle: two base corners and a point, doubled
            side = (math.cos(azimuth + math.pi / 2) * 0.045 * scale, 0.0,
                    math.sin(azimuth + math.pi / 2) * 0.045 * scale)
            a = (base_point[0] - side[0] * side_sign, base_point[1], base_point[2] - side[2] * side_sign)
            b = (base_point[0] + side[0] * side_sign * 0.35, base_point[1], base_point[2] + side[2] * side_sign * 0.35)
            u0, v0, u1, v1 = region
            mesh.add_triangle(a, b, tip,
                              (u0 + (u1 - u0) * 0.15, v0 + (v1 - v0) * 0.1),
                              (u0 + (u1 - u0) * 0.55, v0 + (v1 - v0) * 0.1),
                              (u0 + (u1 - u0) * 0.9, v0 + (v1 - v0) * 0.9),
                              both=True)


def dates(mesh, rng, centre):
    """A cluster of dates under the crown, low poly spheres."""
    cx, cy, cz = centre
    for index in range(14):
        angle = rng.uniform(0, 2 * math.pi)
        radius = rng.uniform(0.12, 0.34)
        ox = cx + math.cos(angle) * radius
        oz = cz + math.sin(angle) * radius
        oy = cy - rng.uniform(0.05, 0.45)
        r = rng.uniform(0.045, 0.07)
        segments = 6
        rings = 4
        points = []
        for ring in range(rings + 1):
            phi = math.pi * ring / rings
            row = []
            for segment in range(segments):
                theta = 2 * math.pi * segment / segments
                row.append((ox + r * math.sin(phi) * math.cos(theta),
                            oy + r * math.cos(phi),
                            oz + r * math.sin(phi) * math.sin(theta)))
            points.append(row)
        u0, v0, u1, v1 = BROWN
        for ring in range(rings):
            for segment in range(segments):
                j = (segment + 1) % segments
                a, b, c, d = points[ring][segment], points[ring + 1][segment], points[ring + 1][j], points[ring][j]
                mesh.add_quad(a, d, c, b, (u0 + 0.02, v0 + 0.02, u1 - 0.02, v1 - 0.02))


def write_glb(path, mesh, texture_uri, name):
    positions_bytes = b''.join(struct.pack('<3f', *p) for p in mesh.positions)
    normals_bytes = b''.join(struct.pack('<3f', *n) for n in mesh.normals)
    uvs_bytes = b''.join(struct.pack('<2f', *t) for t in mesh.uvs)
    index_bytes = b''.join(struct.pack('<H', i) for i in mesh.indices)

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

    document = {
        'asset': {'generator': 'nawah make-palm-glb.py', 'version': '2.0'},
        'scene': 0,
        'scenes': [{'nodes': [0]}],
        'nodes': [{'name': name, 'mesh': 0}],
        'meshes': [{'name': name, 'primitives': [{
            'attributes': {'POSITION': 0, 'NORMAL': 1, 'TEXCOORD_0': 2},
            'indices': 3,
            'material': 0,
        }]}],
        'materials': [{
            'name': name,
            'pbrMetallicRoughness': {
                'baseColorTexture': {'index': 0},
                'metallicFactor': 0.0,
                'roughnessFactor': 0.92,
            },
            'doubleSided': False,
        }],
        'textures': [{'sampler': 0, 'source': 0}],
        'images': [{'uri': texture_uri}],
        'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}],
        'accessors': [
            {'bufferView': 0, 'componentType': 5126, 'count': len(mesh.positions), 'type': 'VEC3',
             'min': [min(p[i] for p in mesh.positions) for i in range(3)],
             'max': [max(p[i] for p in mesh.positions) for i in range(3)]},
            {'bufferView': 1, 'componentType': 5126, 'count': len(mesh.normals), 'type': 'VEC3'},
            {'bufferView': 2, 'componentType': 5126, 'count': len(mesh.uvs), 'type': 'VEC2'},
            {'bufferView': 3, 'componentType': 5123, 'count': len(mesh.indices), 'type': 'SCALAR'},
        ],
        'bufferViews': views,
        'buffers': [{'byteLength': len(binary)}],
    }
    encoded = json.dumps(document, separators=(',', ':')).encode('utf-8')
    encoded += b' ' * ((4 - len(encoded) % 4) % 4)
    body = struct.pack('<II', len(encoded), JSON_CHUNK) + encoded
    body += struct.pack('<II', len(binary), BIN_CHUNK) + binary
    with open(path, 'wb') as handle:
        handle.write(struct.pack('<III', GLB_MAGIC, 2, 12 + len(body)) + body)
    return os.path.getsize(path)


def main():
    os.makedirs(OUT, exist_ok=True)
    atlas = build_atlas(os.path.join(TEX, 'palm_atlas.jpg'))
    rng = random.Random(11)
    mesh = Mesh()
    lean_x, height, lean_z = trunk(mesh, rng)

    crown = (lean_x, height - 0.25, lean_z)
    fronds = 17
    for index in range(fronds):
        azimuth = 2.0 * math.pi * index / fronds + rng.uniform(-0.12, 0.12)
        # lower fronds start flatter, upper ones stand up; all of them droop
        elevation = math.radians(rng.uniform(24.0, 62.0))
        length = rng.uniform(3.0, 3.9)
        frond(mesh, rng, crown, azimuth, elevation, length)
    # the dead skirt, hanging below the crown
    for index in range(7):
        azimuth = 2.0 * math.pi * index / 7.0 + 0.4
        frond(mesh, rng, (crown[0], crown[1] - 0.35, crown[2]), azimuth,
              math.radians(-8.0), rng.uniform(2.2, 2.8), scale=0.85, dead=True)
    dates(mesh, rng, (crown[0], crown[1] - 0.45, crown[2]))

    size = write_glb(os.path.join(OUT, 'palm.glb'), mesh, 'tex/palm_atlas.jpg', 'palm')
    triangles = len(mesh.indices) // 3
    print('palm.glb %d bytes, %d triangles, atlas %d bytes'
          % (size, triangles, os.path.getsize(atlas)))


if __name__ == '__main__':
    main()
