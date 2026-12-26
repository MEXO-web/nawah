#!/usr/bin/env python3
"""Normalise a downloaded car or street model so a scene can place it.

Sketchfab exports arrive in whatever space the author left them in: metres or
centimetres, centred or parked ten metres off the origin, facing +X or +Z, with
the wheels below or above y=0. The scene file can only say `at x y z rot deg
scale s`, so a model that is not centred on its own origin and not standing on
its own y=0 cannot be placed: the placement lands where the model's origin is,
not where the car is.

This wraps the file in one extra root node that centres the model on x and z,
puts its lowest point on y=0, turns it to face +Z, and scales it to a given
length. Nothing inside the model is touched, so the author's materials, nodes
and skinning stay exactly as they were.

    python3 tools/prep-car-glb.py IN.glb OUT.glb --length 4.5 [--face +Z|+X]
    python3 tools/prep-car-glb.py IN.glb OUT.glb --length 4.5 --max-texture 1024

--max-texture re-encodes every embedded image larger than that to a JPEG of the
given size, which is what makes a 64 MB export into something a phone will
download. It is opt-in because it changes the pixels.

Run it with the repository root as the working directory.
"""
import argparse
import io
import json
import os
import struct
import sys

import numpy as np


def read_glb(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, version, length = struct.unpack('<III', data[:12])
    if magic != 0x46546C67:
        raise SystemExit(f"{path}: not a GLB (magic {magic:#x})")
    offset = 12
    chunks = []
    while offset < length:
        clen, ctype = struct.unpack('<II', data[offset:offset + 8])
        body = data[offset + 8:offset + 8 + clen]
        chunks.append((ctype, body))
        offset += 8 + clen
    gltf = json.loads(chunks[0][1])
    binary = chunks[1][1] if len(chunks) > 1 else b''
    return gltf, binary


def write_glb(path, gltf, binary):
    js = json.dumps(gltf, separators=(',', ':')).encode('utf-8')
    js += b' ' * ((4 - len(js) % 4) % 4)
    out = bytearray()
    total = 12 + 8 + len(js) + (8 + len(binary) if binary else 0)
    out += struct.pack('<III', 0x46546C67, 2, total)
    out += struct.pack('<II', len(js), 0x4E4F534A) + js
    if binary:
        pad = (4 - len(binary) % 4) % 4
        bin_chunk = binary + b'\0' * pad
        out += struct.pack('<II', len(bin_chunk), 0x004E4942) + bin_chunk
    with open(path, 'wb') as f:
        f.write(out)


def node_matrix(n):
    if 'matrix' in n:
        return np.array(n['matrix'], dtype=float).reshape(4, 4).T
    m = np.eye(4)
    if 'scale' in n:
        m = np.diag(list(n['scale']) + [1.0]) @ m
    if 'rotation' in n:
        x, y, z, w = n['rotation']
        r = np.array([
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0],
            [0, 0, 0, 1]])
        m = r @ m
    if 'translation' in n:
        t = np.eye(4)
        t[:3, 3] = n['translation']
        m = t @ m
    return m


def world_bounds(gltf):
    lo = np.array([1e30] * 3)
    hi = np.array([-1e30] * 3)
    nodes = gltf.get('nodes', [])
    scene = gltf.get('scenes', [{}])[gltf.get('scene', 0)]

    def walk(index, parent):
        nonlocal lo, hi
        n = nodes[index]
        m = parent @ node_matrix(n)
        if 'mesh' in n:
            for prim in gltf['meshes'][n['mesh']].get('primitives', []):
                acc = gltf['accessors'][prim['attributes']['POSITION']]
                if 'min' not in acc:
                    continue
                a = np.array(acc['min'])
                b = np.array(acc['max'])
                for cx in (a[0], b[0]):
                    for cy in (a[1], b[1]):
                        for cz in (a[2], b[2]):
                            w = m @ np.array([cx, cy, cz, 1.0])
                            lo = np.minimum(lo, w[:3])
                            hi = np.maximum(hi, w[:3])
        for c in n.get('children', []):
            walk(c, m)

    for r in scene.get('nodes', []):
        walk(r, np.eye(4))
    return lo, hi


def shrink_images(gltf, binary, max_size):
    from PIL import Image
    views = gltf.get('bufferViews', [])
    image_views = {image['bufferView'] for image in gltf.get('images', []) if 'bufferView' in image}

    def raw_of(index):
        view = views[index]
        start = view.get('byteOffset', 0)
        return binary[start:start + view['byteLength']]

    before = sum(len(raw_of(i)) for i in image_views)
    after = 0
    # Geometry keeps its bytes; the images are re-encoded and appended after it,
    # so every view is rewritten with a fresh offset in one pass.
    rebuilt = bytearray()
    pending_images = []
    for i, view in enumerate(views):
        if i in image_views:
            continue
        while len(rebuilt) % 4:
            rebuilt.append(0)
        view['byteOffset'] = len(rebuilt)
        rebuilt += raw_of(i)
    for image in gltf.get('images', []):
        if 'bufferView' not in image:
            continue
        raw = raw_of(image['bufferView'])
        try:
            im = Image.open(io.BytesIO(raw))
            im.load()
            if max(im.size) > max_size:
                im.thumbnail((max_size, max_size), Image.LANCZOS)
            buf = io.BytesIO()
            im.convert('RGB').save(buf, 'JPEG', quality=88)
            raw = buf.getvalue()
            image['mimeType'] = 'image/jpeg'
        except Exception:
            pass
        after += len(raw)
        pending_images.append((image['bufferView'], raw))
    for index, raw in pending_images:
        while len(rebuilt) % 4:
            rebuilt.append(0)
        view = views[index]
        view['byteOffset'] = len(rebuilt)
        view['byteLength'] = len(raw)
        rebuilt += raw
    gltf['buffers'] = [{'byteLength': len(rebuilt)}]
    return gltf, bytes(rebuilt), before, after


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src')
    ap.add_argument('dst')
    ap.add_argument('--length', type=float, required=True,
                    help='the length the model should end up, in metres')
    ap.add_argument('--face', default='+Z', choices=['+Z', '+X', '-Z', '-X'],
                    help='which way the model already faces; it is turned to face +Z')
    ap.add_argument('--max-texture', type=int, default=0,
                    help='re-encode embedded images down to this many pixels')
    args = ap.parse_args()

    gltf, binary = read_glb(args.src)
    if args.max_texture:
        gltf, binary, before, after = shrink_images(gltf, binary, args.max_texture)
        print(f"  textures {before/1e6:.1f} MB -> {after/1e6:.1f} MB")

    lo, hi = world_bounds(gltf)
    size = hi - lo
    # The model's length is its longest horizontal axis.
    length_axis = 2 if size[2] >= size[0] else 0
    current = size[length_axis]
    if current <= 0:
        raise SystemExit(f"{args.src}: the model has no size")
    scale = args.length / current

    turn = {'+Z': 0.0, '+X': -90.0, '-Z': 180.0, '-X': 90.0}[args.face]
    theta = np.radians(turn)
    # Rotate about Y so the model's own length axis ends up on Z.
    rot = np.array([[np.cos(theta), 0, np.sin(theta)],
                    [0, 1, 0],
                    [-np.sin(theta), 0, np.cos(theta)]])
    centre = (lo + hi) / 2.0
    # The wrapper is translation * rotation * scale, so the centre and the floor
    # both move by the scale before the translation cancels them.
    moved = scale * (rot @ np.array([centre[0], 0.0, centre[2]]))
    translation = [-moved[0], -scale * lo[1], -moved[2]]
    quaternion = [0.0, np.sin(theta / 2), 0.0, np.cos(theta / 2)]

    nodes = gltf.setdefault('nodes', [])
    scenes = gltf.setdefault('scenes', [{}])
    root_children = scenes[0].get('nodes', [])
    wrapper = {
        'name': 'nawah-normalised-root',
        'translation': [float(v) for v in translation],
        'rotation': [float(v) for v in quaternion],
        'scale': [scale, scale, scale],
        'children': root_children,
    }
    nodes.append(wrapper)
    scenes[0]['nodes'] = [len(nodes) - 1]
    gltf['scene'] = 0

    write_glb(args.dst, gltf, binary)
    print(f"{os.path.basename(args.dst)}: {size[0]:.2f} x {size[1]:.2f} x {size[2]:.2f} m "
          f"-> scale {scale:.3f}, {args.length} m long, facing +Z, {os.path.getsize(args.dst)/1e6:.1f} MB")


if __name__ == '__main__':
    main()
