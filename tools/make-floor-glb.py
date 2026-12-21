#!/usr/bin/env python3
"""Write the plain floor a new street stands on.

Not a hand-written glTF: the geometry is the ground piece the kit already draws
(scenes/packed/models/ground.glb), rewritten with a plain light material and one
generated texture - a paving joint, so a plane with nothing on it still shows
where a piece is and how far it has turned. The photograph, the normal map and
the occlusion map all go; a grid drawn by us is not a photograph.

The ground piece carries UVs 0..60 over 400 m, so one cell of the texture is
about 6.7 m of floor and a joint is about 8 cm wide.

    ./tools/make-floor-glb.py [r g b]
"""
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "scenes/packed/models/ground.glb"
OUT = ROOT / "scenes/floor.glb"
GRID = ROOT / "scenes/floor-grid.png"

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

# The joint: one cell of a paving grid, drawn by us. Light enough to read as a
# plain bright floor, dark enough that the joint is a line you see without
# looking for it. A joint that cannot be seen is not doing its job.
SIZE = 256
JOINT = 3
base = [int(round(255.0 * (c ** (1.0 / 2.2)))) for c in COLOUR]
line = [max(0, int(round(c * 0.66))) for c in base]
rows = []
for y in range(SIZE):
    row = bytearray()
    row.append(0)  # PNG filter: none
    for x in range(SIZE):
        on = x < JOINT or y < JOINT
        row.extend(line if on else base)
    rows.append(bytes(row))
raw = b"".join(rows)

import zlib

def chunk(tag, payload):
    return (struct.pack(">I", len(payload)) + tag + payload +
            struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF))

png = (b"\x89PNG\r\n\x1a\n" +
       chunk(b"IHDR", struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)) +
       chunk(b"IDAT", zlib.compress(raw, 9)) +
       chunk(b"IEND", b""))
GRID.write_bytes(png)

# A light, flat, matte surface with that one texture on it.
doc["materials"] = [{
    "name": "floor",
    "pbrMetallicRoughness": {
        "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
        "baseColorTexture": {"index": 0},
        "metallicFactor": 0.0,
        "roughnessFactor": 0.95,
    },
    "doubleSided": True,
}]
doc["images"] = [{"uri": GRID.name}]
doc["samplers"] = [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}]
doc["textures"] = [{"sampler": 0, "source": 0}]
for mesh in doc.get("meshes", []):
    for prim in mesh.get("primitives", []):
        prim["material"] = 0
        prim["attributes"].pop("TANGENT", None)

body = json.dumps(doc, separators=(",", ":")).encode("utf-8")
body += b" " * ((4 - len(body) % 4) % 4)
head = struct.pack("<II", len(body), 0x4E4F534A)
out = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(body) + len(rest)) + head + body + rest
OUT.write_bytes(out)
print(f"wrote {OUT.relative_to(ROOT)}  {len(out) / 1024:.1f} KB  colour {COLOUR}")
print(f"wrote {GRID.relative_to(ROOT)}  {SIZE}x{SIZE}  joint {line} on {base}")
