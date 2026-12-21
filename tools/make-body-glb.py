#!/usr/bin/env python3
"""Write scenes/player/body.glb: a 0.6 x 1.8 x 0.6 block with its base at y=0.

The player body is a block because a body only has to be visible: it says where
the walker is and which way the camera is looking. Flat normals, one material,
no texture at all - the base colour factor alone, which is also the case the
Android build used to draw black.
"""
import json, struct, sys

W, H, D = 0.6, 1.8, 0.6
x0, x1 = -W / 2, W / 2
y0, y1 = 0.0, H
z0, z1 = -D / 2, D / 2
faces = [
    ((0, 0, 1), [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]),
    ((0, 0, -1), [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)]),
    ((1, 0, 0), [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)]),
    ((-1, 0, 0), [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)]),
    ((0, 1, 0), [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)]),
    ((0, -1, 0), [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)]),
]
pos, nrm, uv, idx = [], [], [], []
for n, quad in faces:
    base = len(pos)
    for i, p in enumerate(quad):
        pos.extend(p); nrm.extend(n); uv.extend([(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)][i])
    idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])

def pack(fmt, data):
    return struct.pack('<' + fmt * len(data), *data)
pos_b = pack('f', pos); nrm_b = pack('f', nrm); uv_b = pack('f', uv); idx_b = pack('H', idx)
blob = pos_b + nrm_b + uv_b + idx_b
while len(blob) % 4:
    blob += b'\0'
o_pos, o_nrm, o_uv = 0, len(pos_b), len(pos_b) + len(nrm_b)
o_idx = len(pos_b) + len(nrm_b) + len(uv_b)
count = len(pos) // 3
gltf = {
    "asset": {"version": "2.0", "generator": "tools/make-body-glb.py"},
    "scene": 0,
    "scenes": [{"nodes": [0]}],
    "nodes": [{"mesh": 0, "name": "body"}],
    "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                "indices": 3, "material": 0}]}],
    "materials": [{"name": "body", "pbrMetallicRoughness": {
        "baseColorFactor": [1.0, 0.42, 0.06, 1.0],
        "metallicFactor": 0.0, "roughnessFactor": 0.55},
        # A block is seen from every side and it is small on screen, so a face
        # lost to back-face culling is one more way for the body to vanish.
        "doubleSided": True}],
    "buffers": [{"byteLength": len(blob)}],
    "bufferViews": [
        {"buffer": 0, "byteOffset": o_pos, "byteLength": len(pos_b), "target": 34962},
        {"buffer": 0, "byteOffset": o_nrm, "byteLength": len(nrm_b), "target": 34962},
        {"buffer": 0, "byteOffset": o_uv, "byteLength": len(uv_b), "target": 34962},
        {"buffer": 0, "byteOffset": o_idx, "byteLength": len(idx_b), "target": 34963},
    ],
    "accessors": [
        {"bufferView": 0, "componentType": 5126, "count": count, "type": "VEC3",
         "min": [min(pos[0::3]), min(pos[1::3]), min(pos[2::3])],
         "max": [max(pos[0::3]), max(pos[1::3]), max(pos[2::3])]},
        {"bufferView": 1, "componentType": 5126, "count": count, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5126, "count": count, "type": "VEC2"},
        {"bufferView": 3, "componentType": 5123, "count": len(idx), "type": "SCALAR"},
    ],
}
js = json.dumps(gltf, separators=(',', ':')).encode()
while len(js) % 4:
    js += b' '
out = struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(blob))
out += struct.pack('<II', len(js), 0x4E4F534A) + js
out += struct.pack('<II', len(blob), 0x004E4942) + blob
path = sys.argv[1] if len(sys.argv) > 1 else 'scenes/player/body.glb'
open(path, 'wb').write(out)
print(path, len(out), 'bytes,', count, 'vertices,', len(idx) // 3, 'triangles')
