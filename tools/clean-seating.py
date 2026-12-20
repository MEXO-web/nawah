"""Drops the four connector plates from the modular seating prop.

The bench's own parts are fine, but the asset also carries four connector
plates - the hardware that joins one seat module to the next - and the model
places them in the air 0.3 m above the seat back rather than inside a frame.
Seen from the street they are two long thin bars floating in front of the wall,
rendering near-black, which reads as dirt on the lens rather than as a bench.

Rewriting the node's child list is enough: an unreferenced mesh is legal glTF
and the vertex data stays where it is.
"""
import json
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "scenes", "props", "seating.glb")
DST = os.path.join(ROOT, "scenes", "props", "seating-bench.glb")

DROP = {"connector_60", "connector_45", "connector_90", "connector_30"}

data = open(SRC, "rb").read()
assert data[:4] == b"glTF"
offset = 12
json_bytes = None
bin_bytes = b""
while offset < len(data):
    length, kind = struct.unpack("<II", data[offset:offset + 8])
    chunk = data[offset + 8:offset + 8 + length]
    if kind == 0x4E4F534A:
        json_bytes = chunk
    elif kind == 0x004E4942:
        bin_bytes = chunk
    offset += 8 + length

doc = json.loads(json_bytes)
dropped = []
for node in doc["nodes"]:
    kids = node.get("children")
    if not kids:
        continue
    keep = []
    for index in kids:
        name = doc["nodes"][index].get("name", "")
        if name in DROP:
            dropped.append(name)
        else:
            keep.append(index)
    node["children"] = keep

assert sorted(dropped) == sorted(DROP), dropped

json_out = json.dumps(doc, separators=(",", ":")).encode("utf-8")
json_out += b" " * ((4 - len(json_out) % 4) % 4)
bin_out = bin_bytes + b"\x00" * ((4 - len(bin_bytes) % 4) % 4)

total = 12 + 8 + len(json_out) + 8 + len(bin_out)
blob = b"glTF" + struct.pack("<II", 2, total)
blob += struct.pack("<II", len(json_out), 0x4E4F534A) + json_out
blob += struct.pack("<II", len(bin_out), 0x004E4942) + bin_out
open(DST, "wb").write(blob)
print("wrote %s, dropped %s" % (os.path.relpath(DST, ROOT), ", ".join(sorted(dropped))))
