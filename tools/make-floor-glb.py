#!/usr/bin/env python3
"""Write the plain floor a new street stands on.

Not a hand-written glTF: the geometry is the ground piece the kit already draws
(scenes/packed/models/ground.glb), rewritten with a plain light material. A
generator that invents its own buffers produces a file that uploads and draws
nothing; rewriting a piece that already draws does not.

    ./tools/make-floor-glb.py
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "scenes/packed/models/ground.glb"
OUT = ROOT / "scenes/floor.glb"

# The floor's own colour. Light enough to read as a plain bright surface, dark
# enough that a shadow has somewhere to go: a near-white floor tone-maps into
# the shoulder, and the shadow of a building on it disappears.
COLOUR = [0.62, 0.63, 0.62]
if len(sys.argv) >= 4:
    COLOUR = [float(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3])]

data = SRC.read_bytes()
magic, version, total = struct.unpack("<III", data[:12])
json_len, json_type = struct.unpack("<II", data[12:20])
doc = json.loads(data[20:20 + json_len])
rest = data[20 + json_len:]

# A light, flat, matte surface: no photograph, no normal map, no occlusion.
doc["materials"] = [{
    "name": "floor",
    "pbrMetallicRoughness": {
        "baseColorFactor": COLOUR + [1.0],
        "metallicFactor": 0.0,
        "roughnessFactor": 0.95,
    },
    "doubleSided": True,
}]
for mesh in doc.get("meshes", []):
    for prim in mesh.get("primitives", []):
        prim["material"] = 0
        prim["attributes"].pop("TEXCOORD_0", None)
        prim["attributes"].pop("TANGENT", None)
for key in ("images", "textures", "samplers"):
    doc.pop(key, None)

body = json.dumps(doc, separators=(",", ":")).encode("utf-8")
body += b" " * ((4 - len(body) % 4) % 4)
head = struct.pack("<II", len(body), 0x4E4F534A)
out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(body) + len(rest)) + head + body + rest
OUT.write_bytes(out)
print(f"wrote {OUT.relative_to(ROOT)}  {len(out) / 1024:.1f} KB  colour {COLOUR}")
