#!/usr/bin/env python3
"""A flat slab as a .glb, with a base colour and no texture.

Usage: make-slab-glb.py out.glb width height depth r g b

The street kit's own road and kerb pieces name textures by a path that leaves
their own directory, which the loader refuses, so they are skipped and leave a
hole. A slab carries its own geometry and colour and always loads.
"""
import json, struct, sys

def slab(path, W, H, D, rgb):
    x0, x1 = -W / 2, W / 2
    y0, y1 = 0.0, H
    z0, z1 = -D / 2, D / 2
    # Counter-clockwise seen from outside, or the face is culled and the slab is
    # a hole you can see the ground through.
    faces = [
        ((0, 0, 1), [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]),
        ((0, 0, -1), [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)]),
        ((1, 0, 0), [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)]),
        ((-1, 0, 0), [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)]),
        # Top face, counter-clockwise seen from above: (z1 -> z1 -> z0 -> z0)
        # with x rising first gives +y. The reverse order gives -y and the face
        # is culled from above, which is how a road becomes a hole.
        ((0, 1, 0), [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)]),
        ((0, -1, 0), [(x0, y0, z1), (x1, y0, z1), (x1, y0, z0), (x0, y0, z0)]),
    ]
    pos, nrm, uv, idx = [], [], [], []
    for n, quad in faces:
        base = len(pos)
        for i, p in enumerate(quad):
            pos.extend(p); nrm.extend(n); uv.extend([(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)][i])
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    pack = lambda f, d: struct.pack('<' + f * len(d), *d)
    pb, nb, ub, ib = pack('f', pos), pack('f', nrm), pack('f', uv), pack('H', idx)
    blob = pb + nb + ub + ib
    while len(blob) % 4:
        blob += b'\0'
    g = {"asset": {"version": "2.0", "generator": "tools/make-slab-glb.py"},
         "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": "slab"}],
         "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                     "indices": 3, "material": 0, "mode": 4}]}],
         "materials": [{"name": "slab", "pbrMetallicRoughness": {
             "baseColorFactor": [rgb[0], rgb[1], rgb[2], 1.0],
             "metallicFactor": 0.0, "roughnessFactor": 0.92}}],
         "buffers": [{"byteLength": len(blob)}],
         "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(pb), "target": 34962},
                         {"buffer": 0, "byteOffset": len(pb), "byteLength": len(nb), "target": 34962},
                         {"buffer": 0, "byteOffset": len(pb) + len(nb), "byteLength": len(ub), "target": 34962},
                         {"buffer": 0, "byteOffset": len(pb) + len(nb) + len(ub), "byteLength": len(ib), "target": 34963}],
         "accessors": [{"bufferView": 0, "componentType": 5126, "count": len(pos) // 3, "type": "VEC3",
                        "min": [x0, y0, z0], "max": [x1, y1, z1]},
                       {"bufferView": 1, "componentType": 5126, "count": len(pos) // 3, "type": "VEC3"},
                       {"bufferView": 2, "componentType": 5126, "count": len(pos) // 3, "type": "VEC2"},
                       {"bufferView": 3, "componentType": 5123, "count": len(idx), "type": "SCALAR"}]}
    js = json.dumps(g, separators=(',', ':')).encode()
    while len(js) % 4:
        js += b' '
    out = struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob))
    out += struct.pack('<II', len(js), 0x4E4F534A) + js + struct.pack('<II', len(blob), 0x004E4942) + blob
    open(path, 'wb').write(out)
    print(path, len(out), 'bytes')

if __name__ == '__main__':
    a = sys.argv[1:]
    slab(a[0], float(a[1]), float(a[2]), float(a[3]), (float(a[4]), float(a[5]), float(a[6])))
