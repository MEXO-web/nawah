#!/usr/bin/env python3
"""Write a car: scenes/player/car-<name>.glb.

A box car for the road the crowd walks beside: a body, a cabin, four wheels and
a windscreen, 1.8 m wide and 4.3 m long, facing +z like everything else here.
Two materials - paint and glass/tyre - so it reads as a car at fifty metres
without a texture or a downloaded model.

  tools/make-car-glb.py
  tools/make-car-glb.py --out scenes/player/car-b.glb --colour 0.62 0.15 0.13
"""
import argparse
import json
import math
import struct

WHEEL_RADIUS = 0.33


def box(centre, half):
    faces = [
        ((0.0, 0.0, 1.0), [(0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]),
        ((0.0, 0.0, -1.0), [(1, 0, 0), (0, 0, 0), (0, 1, 0), (1, 1, 0)]),
        ((1.0, 0.0, 0.0), [(1, 0, 1), (1, 0, 0), (1, 1, 0), (1, 1, 1)]),
        ((-1.0, 0.0, 0.0), [(0, 0, 0), (0, 0, 1), (0, 1, 1), (0, 1, 0)]),
        ((0.0, 1.0, 0.0), [(0, 1, 1), (1, 1, 1), (1, 1, 0), (0, 1, 0)]),
        ((0.0, -1.0, 0.0), [(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)]),
    ]
    out = []
    for normal, corners in faces:
        quad = []
        for corner in corners:
            quad.append((centre[0] + (half[0] if corner[0] else -half[0]),
                         centre[1] + (half[1] if corner[1] else -half[1]),
                         centre[2] + (half[2] if corner[2] else -half[2])))
        out.append((normal, quad))
    return out


def wheel(centre, radius, width, sides=10):
    """A cylinder lying on its side, so the round face points along x."""
    out = []
    for i in range(sides):
        a0 = 2.0 * math.pi * i / sides
        a1 = 2.0 * math.pi * (i + 1) / sides
        p0 = (centre[0] - width * 0.5, centre[1] + radius * math.sin(a0), centre[2] + radius * math.cos(a0))
        p1 = (centre[0] - width * 0.5, centre[1] + radius * math.sin(a1), centre[2] + radius * math.cos(a1))
        p2 = (centre[0] + width * 0.5, centre[1] + radius * math.sin(a1), centre[2] + radius * math.cos(a1))
        p3 = (centre[0] + width * 0.5, centre[1] + radius * math.sin(a0), centre[2] + radius * math.cos(a0))
        nx = math.cos((a0 + a1) * 0.5)
        out.append(((0.0, math.sin((a0 + a1) * 0.5), nx), [p0, p1, p2, p3]))
    return out


def build(paint):
    # One vertex set, two primitives: paint and the dark parts.
    positions, normals, uvs = [], [], []
    groups = {0: [], 1: []}

    def add(normal, quad, group):
        base = len(positions) // 3
        for k, corner in enumerate(quad):
            positions.extend(corner)
            normals.extend(normal)
            uvs.extend([(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)][k])
        groups[group].extend([base, base + 1, base + 2, base, base + 2, base + 3])

    # The paint: body, cabin roof, bonnet.
    for normal, quad in box((0.0, 0.62, 0.0), (0.90, 0.34, 2.15)):      # body
        add(normal, quad, 0)
    for normal, quad in box((0.0, 1.16, -0.15), (0.78, 0.28, 1.05)):    # cabin
        add(normal, quad, 0)
    # The dark parts: the glasshouse, the windscreen and the wheels.
    #
    # Without a glasshouse the car is two painted boxes, and at four metres a
    # two-box car is a pale slab: that is what the traffic car looked like from
    # the pavement, a low wall standing in the road. A dark band wrapped round
    # the cabin, with painted roof above it, is what makes the same silhouette
    # read as a car.
    for normal, quad in box((0.0, 1.14, -0.15), (0.795, 0.17, 1.07)):   # glasshouse
        add(normal, quad, 1)
    for normal, quad in box((0.0, 1.16, 0.95), (0.74, 0.22, 0.10)):     # windscreen
        add(normal, quad, 1)
    for x in (-0.86, 0.86):
        for z in (-1.42, 1.42):
            for normal, quad in wheel((x, WHEEL_RADIUS, z), WHEEL_RADIUS, 0.20):
                add(normal, quad, 1)
    return positions, normals, uvs, groups


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="scenes/player/car-a.glb")
    parser.add_argument("--colour", nargs=3, type=float, default=[0.32, 0.34, 0.38])
    args = parser.parse_args()

    positions, normals, uvs, groups = build(args.colour)
    blob = bytearray()
    views = []

    def add_view(payload, target=None):
        while len(blob) % 4:
            blob.append(0)
        offset = len(blob)
        blob.extend(payload)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        views.append(view)
        return len(views) - 1

    accessors = []

    def add_accessor(view, component_type, count, kind, minimum=None, maximum=None):
        accessor = {"bufferView": view, "componentType": component_type, "count": count, "type": kind}
        if minimum is not None:
            accessor["min"] = minimum
            accessor["max"] = maximum
        accessors.append(accessor)
        return len(accessors) - 1

    count = len(positions) // 3
    a_pos = add_accessor(add_view(struct.pack("<%df" % len(positions), *positions), 34962), 5126, count, "VEC3",
                         [min(positions[0::3]), min(positions[1::3]), min(positions[2::3])],
                         [max(positions[0::3]), max(positions[1::3]), max(positions[2::3])])
    a_nrm = add_accessor(add_view(struct.pack("<%df" % len(normals), *normals), 34962), 5126, count, "VEC3")
    a_uv = add_accessor(add_view(struct.pack("<%df" % len(uvs), *uvs), 34962), 5126, count, "VEC2")

    primitives = []
    for group, indices in groups.items():
        a_index = add_accessor(add_view(struct.pack("<%dH" % len(indices), *indices), 34963), 5123,
                               len(indices), "SCALAR")
        primitives.append({"attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv},
                           "indices": a_index, "material": group})

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/make-car-glb.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "car", "mesh": 0}],
        "meshes": [{"name": "car", "primitives": primitives}],
        "materials": [
            {"name": "paint", "pbrMetallicRoughness": {
                "baseColorFactor": [args.colour[0], args.colour[1], args.colour[2], 1.0],
                "metallicFactor": 0.35, "roughnessFactor": 0.35}},
            {"name": "dark", "pbrMetallicRoughness": {
                "baseColorFactor": [0.06, 0.07, 0.08, 1.0],
                "metallicFactor": 0.1, "roughnessFactor": 0.7}},
        ],
        "buffers": [{"byteLength": len(blob)}],
        "bufferViews": views,
        "accessors": accessors,
    }

    document = json.dumps(gltf, separators=(",", ":")).encode()
    while len(document) % 4:
        document += b" "
    binary = bytes(blob)
    while len(binary) % 4:
        binary += b"\0"
    out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(document) + 8 + len(binary))
    out += struct.pack("<II", len(document), 0x4E4F534A) + document
    out += struct.pack("<II", len(binary), 0x004E4942) + binary
    open(args.out, "wb").write(out)
    print("%s %d bytes, %d vertices, %d triangles" % (args.out, len(out), count, len(positions) // 9))


if __name__ == "__main__":
    main()
