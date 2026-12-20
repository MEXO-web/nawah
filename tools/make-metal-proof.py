#!/usr/bin/env python3
"""Write a GLB with three metal spheres of different roughness.

Why: metal has no diffuse colour. What it looks like is entirely its reflection,
so three spheres at roughness 0.05, 0.35 and 0.8 show whether the environment
cubemap is reaching the shader and whether the mip chain blurs with roughness.
If image-based specular were missing, all three would be flat grey.

Usage: python3 tools/make-metal-proof.py /tmp/nmtex/metal.glb
"""
import json
import math
import struct
import sys

SEGMENTS = 48
RINGS = 24


def sphere(radius, center):
    positions = []
    normals = []
    uvs = []
    indices = []
    for ring in range(RINGS + 1):
        v = ring / RINGS
        theta = v * math.pi
        for segment in range(SEGMENTS + 1):
            u = segment / SEGMENTS
            phi = u * 2.0 * math.pi
            nx = math.sin(theta) * math.cos(phi)
            ny = math.cos(theta)
            nz = math.sin(theta) * math.sin(phi)
            positions += [center[0] + nx * radius, center[1] + ny * radius, center[2] + nz * radius]
            normals += [nx, ny, nz]
            uvs += [u, v]
    for ring in range(RINGS):
        for segment in range(SEGMENTS):
            a = ring * (SEGMENTS + 1) + segment
            b = a + SEGMENTS + 1
            indices += [a, b, a + 1, a + 1, b, b + 1]
    return positions, normals, uvs, indices


def main():
    target = sys.argv[1] if len(sys.argv) > 1 else "/tmp/nmtex/metal.glb"
    positions = []
    normals = []
    uvs = []
    per_sphere = []
    offset = 0
    for x in (-2.4, 0.0, 2.4):
        p, n, t, i = sphere(1.0, (x, 1.0, 0.0))
        positions += p
        normals += n
        uvs += t
        per_sphere.append([value + offset for value in i])
        offset += len(p) // 3

    blob = b""
    views = []

    def add_view(data, target_kind=None):
        nonlocal blob
        while len(blob) % 4:
            blob += b"\x00"
        view = {"buffer": 0, "byteOffset": len(blob), "byteLength": len(data)}
        if target_kind:
            view["target"] = target_kind
        blob += data
        views.append(view)
        return len(views) - 1

    position_view = add_view(struct.pack("<%df" % len(positions), *positions), 34962)
    normal_view = add_view(struct.pack("<%df" % len(normals), *normals), 34962)
    uv_view = add_view(struct.pack("<%df" % len(uvs), *uvs), 34962)
    # One index view per sphere: the loader reads a bufferView from its start,
    # so three primitives cannot share one view with different offsets.
    index_views = [add_view(struct.pack("<%dI" % len(chunk), *chunk), 34963) for chunk in per_sphere]

    accessors = [
        {"bufferView": position_view, "componentType": 5126, "count": len(positions) // 3, "type": "VEC3",
         "min": [min(positions[0::3]), min(positions[1::3]), min(positions[2::3])],
         "max": [max(positions[0::3]), max(positions[1::3]), max(positions[2::3])]},
        {"bufferView": normal_view, "componentType": 5126, "count": len(normals) // 3, "type": "VEC3"},
        {"bufferView": uv_view, "componentType": 5126, "count": len(uvs) // 2, "type": "VEC2"},
        {"bufferView": index_views[0], "componentType": 5125, "count": len(per_sphere[0]), "type": "SCALAR"},
        {"bufferView": index_views[1], "componentType": 5125, "count": len(per_sphere[1]), "type": "SCALAR"},
        {"bufferView": index_views[2], "componentType": 5125, "count": len(per_sphere[2]), "type": "SCALAR"},
    ]

    document = {
        "asset": {"version": "2.0", "generator": "nawah metal proof"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "metal spheres"}],
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0},
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 4, "material": 1},
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 5, "material": 2},
        ]}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(blob)}],
        "materials": [
            {"name": "polished metal", "pbrMetallicRoughness": {
                "baseColorFactor": [0.95, 0.95, 0.97, 1.0], "metallicFactor": 1.0, "roughnessFactor": 0.05}},
            {"name": "brushed metal", "pbrMetallicRoughness": {
                "baseColorFactor": [0.95, 0.95, 0.97, 1.0], "metallicFactor": 1.0, "roughnessFactor": 0.35}},
            {"name": "rough metal", "pbrMetallicRoughness": {
                "baseColorFactor": [0.95, 0.95, 0.97, 1.0], "metallicFactor": 1.0, "roughnessFactor": 0.80}},
        ],
    }

    json_chunk = json.dumps(document, separators=(",", ":")).encode("utf-8")
    while len(json_chunk) % 4:
        json_chunk += b" "
    while len(blob) % 4:
        blob += b"\x00"
    total = 12 + 8 + len(json_chunk) + 8 + len(blob)
    out = struct.pack("<III", 0x46546C67, 2, total)
    out += struct.pack("<II", len(json_chunk), 0x4E4F534A) + json_chunk
    out += struct.pack("<II", len(blob), 0x004E4942) + blob
    with open(target, "wb") as handle:
        handle.write(out)
    print("wrote", target)


if __name__ == "__main__":
    main()
