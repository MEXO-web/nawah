#!/usr/bin/env python3
"""Write a rigged person: scenes/player/person-<name>.glb.

The engine could read a skeleton and a clip before it could draw one; this file
is the other half. It builds a low-poly body out of boxes, one box per bone, with
every vertex bound to that one bone, and three clips: walk, idle and talk.

Rigid weights on purpose. A body made of boxes has no skin to bend, so a vertex
belonging to one bone is exactly right, and the result is the blocky figure this
engine already draws for the player - but with a skeleton inside it, so the legs
move.

Every box overlaps the next one at the joint, because a shoulder that is only
touching its neighbour shows the gap the moment the arm swings.

  tools/make-person-glb.py                       # writes the three default people
  tools/make-person-glb.py --out scenes/player/person-a.glb --colour 0.24 0.31 0.52
"""
import argparse
import json
import math
import struct

# ---- the skeleton -----------------------------------------------------------
# (name, parent, world position in the bind pose). The bind pose is a person
# standing with their arms down, facing +z, which is the way this engine's camera
# looks down a street.
BONES = [
    ("hips",      -1, (0.00, 0.95, 0.0)),
    ("spine",      0, (0.00, 1.10, 0.0)),
    ("chest",      1, (0.00, 1.28, 0.0)),
    ("head",       2, (0.00, 1.50, 0.0)),
    ("upperArm.L", 2, (0.26, 1.36, 0.0)),
    ("lowerArm.L", 4, (0.26, 1.06, 0.0)),
    ("upperArm.R", 2, (-0.26, 1.36, 0.0)),
    ("lowerArm.R", 6, (-0.26, 1.06, 0.0)),
    ("upperLeg.L", 0, (0.10, 0.92, 0.0)),
    ("lowerLeg.L", 8, (0.10, 0.50, 0.0)),
    ("upperLeg.R", 0, (-0.10, 0.92, 0.0)),
    ("lowerLeg.R", 10, (-0.10, 0.50, 0.0)),
]
BONE_INDEX = {name: index for index, (name, _, _) in enumerate(BONES)}

# (bone, centre, half extents). A foot is a second box on the lower leg, because
# a foot is what makes a walking figure read as walking.
BOXES = [
    ("hips",      (0.00, 0.98, 0.00), (0.170, 0.120, 0.110)),
    ("spine",     (0.00, 1.18, 0.00), (0.170, 0.110, 0.110)),
    ("chest",     (0.00, 1.38, 0.00), (0.200, 0.130, 0.120)),
    ("head",      (0.00, 1.62, 0.00), (0.100, 0.110, 0.100)),
    ("upperArm.L", (0.26, 1.21, 0.00), (0.055, 0.150, 0.055)),
    ("lowerArm.L", (0.26, 0.92, 0.00), (0.045, 0.150, 0.045)),
    ("upperArm.R", (-0.26, 1.21, 0.00), (0.055, 0.150, 0.055)),
    ("lowerArm.R", (-0.26, 0.92, 0.00), (0.045, 0.150, 0.045)),
    ("upperLeg.L", (0.10, 0.71, 0.00), (0.075, 0.210, 0.075)),
    ("lowerLeg.L", (0.10, 0.29, 0.00), (0.060, 0.210, 0.060)),
    ("upperLeg.R", (-0.10, 0.71, 0.00), (0.075, 0.210, 0.075)),
    ("lowerLeg.R", (-0.10, 0.29, 0.00), (0.060, 0.210, 0.060)),
    ("lowerLeg.L", (0.10, 0.045, 0.06), (0.065, 0.045, 0.130)),
    ("lowerLeg.R", (-0.10, 0.045, 0.06), (0.065, 0.045, 0.130)),
]

FACES = [
    ((0.0, 0.0, 1.0), [(0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]),
    ((0.0, 0.0, -1.0), [(1, 0, 0), (0, 0, 0), (0, 1, 0), (1, 1, 0)]),
    ((1.0, 0.0, 0.0), [(1, 0, 1), (1, 0, 0), (1, 1, 0), (1, 1, 1)]),
    ((-1.0, 0.0, 0.0), [(0, 0, 0), (0, 0, 1), (0, 1, 1), (0, 1, 0)]),
    ((0.0, 1.0, 0.0), [(0, 1, 1), (1, 1, 1), (1, 1, 0), (0, 1, 0)]),
    ((0.0, -1.0, 0.0), [(0, 0, 0), (1, 0, 0), (1, 0, 1), (0, 0, 1)]),
]
UV = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]


def build_mesh():
    positions, normals, uvs, joints, weights, indices = [], [], [], [], [], []
    for bone, centre, half in BOXES:
        joint = BONE_INDEX[bone]
        for normal, corners in FACES:
            base = len(positions) // 3
            for k, corner in enumerate(corners):
                positions.extend([
                    centre[0] + (half[0] if corner[0] else -half[0]),
                    centre[1] + (half[1] if corner[1] else -half[1]),
                    centre[2] + (half[2] if corner[2] else -half[2]),
                ])
                normals.extend(normal)
                uvs.extend(UV[k])
                joints.extend([joint, 0, 0, 0])
                weights.extend([1.0, 0.0, 0.0, 0.0])
            indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])
    return positions, normals, uvs, joints, weights, indices


def quat_x(degrees):
    half = math.radians(degrees) * 0.5
    return (math.sin(half), 0.0, 0.0, math.cos(half))


def quat_y(degrees):
    half = math.radians(degrees) * 0.5
    return (0.0, math.sin(half), 0.0, math.cos(half))


def clip(name, duration, tracks):
    """tracks: bone -> list of (time, quaternion)."""
    samplers, channels = [], []
    for bone, keys in tracks.items():
        times = [round(k[0], 4) for k in keys]
        values = []
        for _, q in keys:
            values.extend(q)
        samplers.append({
            "input": ("times", times),
            "output": ("vec4", values),
            "interpolation": "LINEAR",
        })
        channels.append({"sampler": len(samplers) - 1, "target": {"node": BONE_INDEX[bone], "path": "rotation"}})
    return {"name": name, "duration": duration, "samplers": samplers, "channels": channels}


def walk_clip():
    # A one second cycle: the left leg forward at t=0, the right at t=0.5, and the
    # arms opposite the legs. 22 degrees is a stride of about 0.65 m a step, which
    # is what the crowd walks at, so the feet stay where they are put.
    swing, knee, arm = 24.0, 34.0, 17.0
    tracks = {
        "upperLeg.L": [(0.0, quat_x(swing)), (0.5, quat_x(-swing)), (1.0, quat_x(swing))],
        "upperLeg.R": [(0.0, quat_x(-swing)), (0.5, quat_x(swing)), (1.0, quat_x(-swing))],
        "lowerLeg.L": [(0.0, quat_x(-4.0)), (0.25, quat_x(-knee)), (0.5, quat_x(-4.0)),
                       (0.75, quat_x(-knee * 0.25)), (1.0, quat_x(-4.0))],
        "lowerLeg.R": [(0.0, quat_x(-4.0)), (0.25, quat_x(-knee * 0.25)), (0.5, quat_x(-4.0)),
                       (0.75, quat_x(-knee)), (1.0, quat_x(-4.0))],
        "upperArm.L": [(0.0, quat_x(-arm)), (0.5, quat_x(arm)), (1.0, quat_x(-arm))],
        "upperArm.R": [(0.0, quat_x(arm)), (0.5, quat_x(-arm)), (1.0, quat_x(arm))],
        "lowerArm.L": [(0.0, quat_x(-12.0)), (0.5, quat_x(-22.0)), (1.0, quat_x(-12.0))],
        "lowerArm.R": [(0.0, quat_x(-22.0)), (0.5, quat_x(-12.0)), (1.0, quat_x(-22.0))],
        "chest": [(0.0, quat_y(4.0)), (0.5, quat_y(-4.0)), (1.0, quat_y(4.0))],
        "head": [(0.0, quat_y(-2.0)), (0.5, quat_y(2.0)), (1.0, quat_y(-2.0))],
    }
    return clip("walk", 1.0, tracks)


def idle_clip():
    tracks = {
        "chest": [(0.0, quat_x(1.5)), (1.5, quat_x(-1.0)), (3.0, quat_x(1.5))],
        "head": [(0.0, quat_y(5.0)), (1.0, quat_y(-3.0)), (2.0, quat_y(6.0)), (3.0, quat_y(5.0))],
        "upperArm.L": [(0.0, quat_x(-2.0)), (1.5, quat_x(2.0)), (3.0, quat_x(-2.0))],
        "upperArm.R": [(0.0, quat_x(2.0)), (1.5, quat_x(-2.0)), (3.0, quat_x(2.0))],
        "upperLeg.L": [(0.0, quat_x(0.0)), (3.0, quat_x(0.0))],
        "upperLeg.R": [(0.0, quat_x(0.0)), (3.0, quat_x(0.0))],
    }
    return clip("idle", 3.0, tracks)


def talk_clip():
    tracks = {
        "head": [(0.0, quat_x(6.0)), (0.4, quat_x(-4.0)), (0.8, quat_x(5.0)),
                 (1.2, quat_x(-2.0)), (1.6, quat_x(7.0)), (2.0, quat_x(0.0)), (2.4, quat_x(6.0))],
        "upperArm.R": [(0.0, quat_x(-34.0)), (0.8, quat_x(-20.0)), (1.6, quat_x(-40.0)), (2.4, quat_x(-34.0))],
        "lowerArm.R": [(0.0, quat_x(-52.0)), (0.8, quat_x(-30.0)), (1.6, quat_x(-60.0)), (2.4, quat_x(-52.0))],
        "upperArm.L": [(0.0, quat_x(-6.0)), (1.2, quat_x(4.0)), (2.4, quat_x(-6.0))],
        "chest": [(0.0, quat_y(3.0)), (1.2, quat_y(-4.0)), (2.4, quat_y(3.0))],
    }
    return clip("talk", 2.4, tracks)


class Blob:
    def __init__(self):
        self.data = bytearray()
        self.views = []

    def add(self, payload, target=None):
        while len(self.data) % 4:
            self.data.append(0)
        offset = len(self.data)
        self.data.extend(payload)
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(payload)}
        if target is not None:
            view["target"] = target
        self.views.append(view)
        return len(self.views) - 1


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="")
    parser.add_argument("--colour", nargs=3, type=float, default=[0.24, 0.31, 0.52])
    args = parser.parse_args()

    positions, normals, uvs, joints, weights, indices = build_mesh()
    blob = Blob()
    accessors = []

    def add_accessor(payload, component_type, count, kind, target=34962, minimum=None, maximum=None):
        view = blob.add(payload, target)
        accessor = {"bufferView": view, "componentType": component_type, "count": count, "type": kind}
        if minimum is not None:
            accessor["min"] = minimum
            accessor["max"] = maximum
        accessors.append(accessor)
        return len(accessors) - 1

    vertex_count = len(positions) // 3
    a_pos = add_accessor(struct.pack("<%df" % len(positions), *positions), 5126, vertex_count, "VEC3",
                         minimum=[min(positions[0::3]), min(positions[1::3]), min(positions[2::3])],
                         maximum=[max(positions[0::3]), max(positions[1::3]), max(positions[2::3])])
    a_nrm = add_accessor(struct.pack("<%df" % len(normals), *normals), 5126, vertex_count, "VEC3")
    a_uv = add_accessor(struct.pack("<%df" % len(uvs), *uvs), 5126, vertex_count, "VEC2")
    a_joints = add_accessor(struct.pack("<%dB" % len(joints), *joints), 5121, vertex_count, "VEC4")
    a_weights = add_accessor(struct.pack("<%df" % len(weights), *weights), 5126, vertex_count, "VEC4")
    a_index = add_accessor(struct.pack("<%dH" % len(indices), *indices), 5123, len(indices), "SCALAR",
                           target=34963)

    # The matrices that undo the bind pose. Every joint is a translation in the
    # bind pose, so its inverse is the same translation negated - written out as a
    # full matrix because that is what glTF stores.
    inverse_bind = []
    for _, _, position in BONES:
        inverse_bind.extend([1.0, 0.0, 0.0, 0.0,
                             0.0, 1.0, 0.0, 0.0,
                             0.0, 0.0, 1.0, 0.0,
                             -position[0], -position[1], -position[2], 1.0])
    a_inverse = add_accessor(struct.pack("<%df" % len(inverse_bind), *inverse_bind), 5126, len(BONES),
                             "MAT4")

    nodes = []
    for index, (name, parent, position) in enumerate(BONES):
        local = [position[0], position[1], position[2]]
        if parent >= 0:
            base = BONES[parent][2]
            local = [position[0] - base[0], position[1] - base[1], position[2] - base[2]]
        nodes.append({"name": name, "translation": local})
    children = {index: [] for index in range(len(BONES))}
    for index, (_, parent, _) in enumerate(BONES):
        if parent >= 0:
            children[parent].append(index)
    for index, kids in children.items():
        if kids:
            nodes[index]["children"] = kids
    mesh_node = len(nodes)
    nodes.append({"name": "body", "mesh": 0, "skin": 0})

    animations = [walk_clip(), idle_clip(), talk_clip()]
    gltf_animations = []
    for animation in animations:
        gltf_samplers = []
        for sampler in animation["samplers"]:
            _, times = sampler["input"]
            _, values = sampler["output"]
            a_time = add_accessor(struct.pack("<%df" % len(times), *times), 5126, len(times), "SCALAR",
                                  minimum=[min(times)], maximum=[max(times)])
            a_value = add_accessor(struct.pack("<%df" % len(values), *values), 5126, len(values) // 4, "VEC4")
            gltf_samplers.append({"input": a_time, "output": a_value, "interpolation": sampler["interpolation"]})
        gltf_animations.append({"name": animation["name"], "samplers": gltf_samplers,
                                "channels": animation["channels"]})

    gltf = {
        "asset": {"version": "2.0", "generator": "tools/make-person-glb.py"},
        "scene": 0,
        "scenes": [{"nodes": [0, mesh_node]}],
        "nodes": nodes,
        "meshes": [{"name": "body", "primitives": [{
            "attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv,
                           "JOINTS_0": a_joints, "WEIGHTS_0": a_weights},
            "indices": a_index, "material": 0}]}],
        "skins": [{"name": "rig", "joints": list(range(len(BONES))), "inverseBindMatrices": a_inverse,
                   "skeleton": 0}],
        "animations": gltf_animations,
        "materials": [{"name": "cloth", "pbrMetallicRoughness": {
            "baseColorFactor": [args.colour[0], args.colour[1], args.colour[2], 1.0],
            "metallicFactor": 0.0, "roughnessFactor": 0.75},
            "doubleSided": True}],
        "buffers": [{"byteLength": len(blob.data)}],
        "bufferViews": blob.views,
        "accessors": accessors,
    }

    document = json.dumps(gltf, separators=(",", ":")).encode()
    while len(document) % 4:
        document += b" "
    binary = bytes(blob.data)
    while len(binary) % 4:
        binary += b"\0"
    out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(document) + 8 + len(binary))
    out += struct.pack("<II", len(document), 0x4E4F534A) + document
    out += struct.pack("<II", len(binary), 0x004E4942) + binary

    path = args.out or "scenes/player/person.glb"
    open(path, "wb").write(out)
    print("%s %d bytes, %d vertices, %d triangles, %d joints, %d clips" %
          (path, len(out), vertex_count, len(indices) // 3, len(BONES), len(animations)))


if __name__ == "__main__":
    main()
