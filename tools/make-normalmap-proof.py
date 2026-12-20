#!/usr/bin/env python3
"""Write a two-quad GLB that proves a normal map is doing something.

Left quad: asphalt colour, no normal map. Right quad: same colour, same light,
with the Asphalt022 normal map. Same geometry, same material otherwise, so any
difference in the picture is the normal map alone.

Usage: python3 tools/make-normalmap-proof.py /tmp/nmtex/proof.glb
The textures are copied next to the GLB by the caller; this only writes the file.
"""
import json
import os
import struct
import sys


def build():
    # Two 4 m quads on the ground, side by side along X, tiled 4x4 so the
    # surface has detail to bend.
    positions = []
    normals = []
    uvs = []
    indices = []
    for quad in range(2):
        x0 = quad * 5.0
        x1 = x0 + 4.0
        base = quad * 4
        positions += [x0, 0.0, 0.0, x1, 0.0, 0.0, x1, 0.0, 4.0, x0, 0.0, 4.0]
        normals += [0.0, 1.0, 0.0] * 4
        uvs += [0.0, 0.0, 4.0, 0.0, 4.0, 4.0, 0.0, 4.0]
        indices += [base, base + 2, base + 1, base, base + 3, base + 2]

    blob = b""
    views = []

    def add_view(data, target=None):
        nonlocal blob
        while len(blob) % 4:
            blob += b"\x00"
        view = {"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)}
        if target:
            view["target"] = target
        blob += data
        views.append(view)
        return len(views) - 1

    pos_view = add_view(struct.pack("<%df" % len(positions), *positions), 34962)
    nrm_view = add_view(struct.pack("<%df" % len(normals), *normals), 34962)
    uv_view = add_view(struct.pack("<%df" % len(uvs), *uvs), 34962)
    # One index view per quad: the loader reads a bufferView from its start, so
    # two primitives sharing one view with a byteOffset would draw the same quad.
    idx_view0 = add_view(struct.pack("<6H", *indices[0:6]), 34963)
    idx_view1 = add_view(struct.pack("<6H", *indices[6:12]), 34963)

    accessors = [
        {"bufferView": pos_view, "componentType": 5126, "count": 8, "type": "VEC3",
         "min": [0.0, 0.0, 0.0], "max": [9.0, 0.0, 4.0]},
        {"bufferView": nrm_view, "componentType": 5126, "count": 8, "type": "VEC3"},
        {"bufferView": uv_view, "componentType": 5126, "count": 8, "type": "VEC2"},
        {"bufferView": idx_view0, "componentType": 5123, "count": 6, "type": "SCALAR"},
        {"bufferView": idx_view1, "componentType": 5123, "count": 6, "type": "SCALAR"},
    ]

    mode = os.environ.get("PROOF_MODE", "normal")
    if mode == "occlusion":
        images = [{"uri": "color.png"}, {"uri": "occlusion.png"}]
        materials = [
            {"name": "no occlusion", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.9}},
            {"name": "occlusion map", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.9},
             "occlusionTexture": {"index": 1, "strength": 1.0}},
        ]
    elif mode == "metalrough":
        images = [{"uri": "color.png"}, {"uri": os.environ.get("PROOF_MR_IMAGE", "metalrough.png")}]
        materials = [
            {"name": "flat roughness factor", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.9}},
            {"name": "metalness map", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 1.0, "roughnessFactor": 1.0,
                "metallicRoughnessTexture": {"index": 1}}},
        ]
    else:
        images = [{"uri": "color.png"}, {"uri": "normal.png"}]
        materials = [
            {"name": "asphalt flat", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.9}},
            {"name": "asphalt normal mapped", "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0}, "metallicFactor": 0.0, "roughnessFactor": 0.9},
             "normalTexture": {"index": 1, "scale": 1.0}},
        ]

    document = {
        "asset": {"version": "2.0", "generator": "nawah normal map proof"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "proof"}],
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
             "indices": 3, "material": 0},
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
             "indices": 4, "material": 1},
        ]}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(blob)}],
        "images": images,
        "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
        "textures": [{"sampler": 0, "source": 0}, {"sampler": 0, "source": 1}],
        "materials": materials,
    }

    # Each primitive keeps the index accessor written above: 3 for the flat quad,
    # 4 for the normal-mapped one. (An earlier version of this script forced both
    # to 3 here, which drew the flat quad twice and hid the comparison.)

    json_chunk = json.dumps(document, separators=(",", ":")).encode("utf-8")
    while len(json_chunk) % 4:
        json_chunk += b" "
    while len(blob) % 4:
        blob += b"\x00"
    total = 12 + 8 + len(json_chunk) + 8 + len(blob)
    out = struct.pack("<III", 0x46546C67, 2, total)
    out += struct.pack("<II", len(json_chunk), 0x4E4F534A) + json_chunk
    out += struct.pack("<II", len(blob), 0x004E4942) + blob
    return out


if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "/tmp/nmtex/proof.glb"
    with open(target, "wb") as handle:
        handle.write(build())
    print("wrote", target)
