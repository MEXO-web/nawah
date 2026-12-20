#!/usr/bin/env python3
"""Compose a street out of the asset library, and write it as a scene.

Nothing here is invented: every model path comes from tools/library-scale.json,
which measured the files themselves, and every scale is a target size divided by
the measured size, so a 1.29-unit building and a 0.42-unit road tile end up at
22 m and 8 m instead of one global guess.

Writes:
  scenes/lib/ground.glb          a 400 m ground plane carrying the asphalt set
  scenes/library-street.nawah    the composed scene

Run from the repository root: python3 tools/make-library-scene.py
"""
import json
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCALE_TABLE = os.path.join(ROOT, "tools", "library-scale.json")
SCENE_OUT = os.path.join(ROOT, "scenes", "library-street.nawah")
GROUND_OUT = os.path.join(ROOT, "scenes", "lib", "ground.glb")

ASPHALT = "../../Assets/Library/Textures/Asphalt/Asphalt022"


def find(rows, category, name):
    for row in rows:
        if row["category"] == category and row["path"].endswith("/" + name):
            return row
    raise SystemExit("missing %s in %s" % (name, category))


def scale_for(row, target_height):
    return round(target_height / row["size"][1], 3)


def ground_y(row, scale):
    """Lift a model so its lowest measured point sits exactly on y = 0.

    Half the library has its origin at the centre of the mesh and half at its
    base, so a constant y is how props end up floating or half buried.
    """
    return round(-row["min"][1] * scale, 3)


def write_ground():
    """A plane 400 m across, with the library's asphalt colour, normal and AO."""
    half = 200.0
    tiles = 60.0
    positions = [-half, 0.0, -half, half, 0.0, -half, half, 0.0, half, -half, 0.0, half]
    normals = [0.0, 1.0, 0.0] * 4
    uvs = [0.0, 0.0, tiles, 0.0, tiles, tiles, 0.0, tiles]
    # Wound so the face points up, matching the loader's default winding.
    indices = [0, 2, 1, 0, 3, 2]

    blob = b""
    views = []

    def add_view(data, target):
        nonlocal blob
        while len(blob) % 4:
            blob += b"\x00"
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), "target": target})
        blob += data
        return len(views) - 1

    pv = add_view(struct.pack("<12f", *positions), 34962)
    nv = add_view(struct.pack("<12f", *normals), 34962)
    uv = add_view(struct.pack("<8f", *uvs), 34962)
    iv = add_view(struct.pack("<6H", *indices), 34963)

    document = {
        "asset": {"version": "2.0", "generator": "nawah library scene"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "ground"}],
        "meshes": [{"primitives": [
            {"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}]}],
        "accessors": [
            {"bufferView": pv, "componentType": 5126, "count": 4, "type": "VEC3",
             "min": [-half, 0.0, -half], "max": [half, 0.0, half]},
            {"bufferView": nv, "componentType": 5126, "count": 4, "type": "VEC3"},
            {"bufferView": uv, "componentType": 5126, "count": 4, "type": "VEC2"},
            {"bufferView": iv, "componentType": 5123, "count": 6, "type": "SCALAR"},
        ],
        "bufferViews": views,
        "buffers": [{"byteLength": len(blob)}],
        "images": [
            {"uri": ASPHALT + "/Asphalt022_1K-PNG_Color.png"},
            {"uri": ASPHALT + "/Asphalt022_1K-PNG_NormalGL.png"},
            {"uri": ASPHALT + "/Asphalt022_1K-PNG_AmbientOcclusion.png"},
        ],
        "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}],
        "textures": [{"sampler": 0, "source": 0}, {"sampler": 0, "source": 1}, {"sampler": 0, "source": 2}],
        "materials": [{
            "name": "asphalt",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "metallicFactor": 0.0,
                "roughnessFactor": 0.92,
            },
            "normalTexture": {"index": 1, "scale": 1.0},
            "occlusionTexture": {"index": 2, "strength": 1.0},
        }],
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
    os.makedirs(os.path.dirname(GROUND_OUT), exist_ok=True)
    with open(GROUND_OUT, "wb") as handle:
        handle.write(out)
    print("wrote", os.path.relpath(GROUND_OUT, ROOT))


def main():
    table = json.load(open(SCALE_TABLE))
    rows = table["rows"]

    road = find(rows, "RoadBlockKit", "pavement-road.glb")
    building = find(rows, "CityCommercial", "building-a.glb")
    building2 = find(rows, "CityCommercial", "building-f.glb")
    tree = find(rows, "NatureKit", "tree_blocks.glb")
    tree2 = find(rows, "NatureKit", "tree_cone.glb")
    light = find(rows, "CityKitRoads", "light-curved.glb")
    sign = find(rows, "CityKitRoads", "road-sign-stop.glb")
    car = find(rows, "CarKit", "sedan.glb")

    tile = 8.0                      # one road tile, in metres
    road_scale = round(tile / road["size"][0], 3)
    building_scale = scale_for(building, 22.0)
    building2_scale = scale_for(building2, 34.0)
    tree_scale = scale_for(tree, 9.0)
    tree2_scale = scale_for(tree2, 7.0)
    light_scale = scale_for(light, 4.5)
    sign_scale = scale_for(sign, 2.4)
    car_scale = round(4.6 / car["size"][2], 3)

    lines = [
        "# A street composed from the asset library. Generated by",
        "# tools/make-library-scene.py: every path and every scale comes from",
        "# tools/library-scale.json, so this file is reproducible.",
        "name Library Street",
        "# The road surface is the asphalt set on a 400 m plane, so the ground is a",
        "# photographed material with its own normal and occlusion maps rather than",
        "# a flat colour. The kit's road tiles are not used: at any scale where the",
        "# tile is a real street width, its modelled kerb becomes a 1.7 m wall.",
        "model scenes/lib/ground.glb",
    ]

    lines += ["", "# Buildings set back from the kerb on both sides."]
    z = -64.0
    index = 0
    while z <= 64.0:
        for side in (-1.0, 1.0):
            if index % 2 == 0:
                row, scale, height = building, building_scale, 22.0
            else:
                row, scale, height = building2, building2_scale, 34.0
            x = side * (11.0 + row["size"][0] * scale * 0.5)
            lines.append("model %s at %g %g %g rot %g scale %g" % (row["path"], x, ground_y(row, scale), z,
                                                                  90.0 if side < 0 else -90.0, scale))
            index += 1
        z += 24.0

    lines += ["", "# Trees and street lights along the kerb."]
    z = -60.0
    index = 0
    while z <= 72.0:
        for side in (-1.0, 1.0):
            row, scale = (tree, tree_scale) if index % 2 == 0 else (tree2, tree2_scale)
            lines.append("model %s at %g %g %g scale %g" % (row["path"], side * 7.2, ground_y(row, scale), z, scale))
            index += 1
        if int((z + 72) / 16) % 2 == 0:
            for side in (-1.0, 1.0):
                lines.append("model %s at %g %g %g rot %g scale %g" % (light["path"], side * 5.2, ground_y(light, light_scale),
                                                                      z + 8.0, 90.0 * side, light_scale))
        z += 16.0

    lines += [
        "",
        "# One car, parked in the near lane, and a sign at the kerb.",
        "model %s at 2 %g 6 rot 180 scale %g" % (car["path"], ground_y(car, car_scale), car_scale),
        "model %s at -5.0 %g -12 rot 0 scale %g" % (sign["path"], ground_y(sign, sign_scale), sign_scale),
        "",
        "camera.position 3.2 2.2 -46",
        "camera.target 0 6 20",
        "camera.fov 55",
        "",
        "environment Assets/Library/HDRIs/urban_street_01_2k.hdr",
        "environment.intensity 0.55",
        "light.direction 0.42 -0.62 -0.66",
        "light.color 1.0 0.94 0.84",
        "light.intensity 3.6",
        "sky.zenith 0.05 0.14 0.38",
        "sky.horizon 0.42 0.52 0.62",
        "sky.ground 0.10 0.10 0.09",
        "sky.fog 0.0009",
    ]

    with open(SCENE_OUT, "w") as handle:
        handle.write("\n".join(lines) + "\n")
    print("wrote %s with %d model lines" % (os.path.relpath(SCENE_OUT, ROOT),
                                            sum(1 for line in lines if line.startswith("model "))))


if __name__ == "__main__":
    write_ground()
    main()
