"""Splits a .glb into a .gltf plus sidecar files, so a huge embedded texture can
be downscaled and packed back. Usage: python3 tools/glb-split.py IN.glb OUTDIR
"""
import json
import os
import struct
import sys

src, outdir = sys.argv[1], sys.argv[2]
data = open(src, "rb").read()
magic, version, length = struct.unpack("<III", data[:12])
assert magic == 0x46546C67, "not a GLB"
offset = 12
doc, blob = None, b""
while offset < len(data):
    size, kind = struct.unpack("<II", data[offset:offset + 8])
    chunk = data[offset + 8:offset + 8 + size]
    if kind == 0x4E4F534A:
        doc = json.loads(chunk)
    elif kind == 0x004E4942:
        blob = chunk
    offset += 8 + size

os.makedirs(outdir, exist_ok=True)
name = os.path.splitext(os.path.basename(src))[0]
open(os.path.join(outdir, name + ".bin"), "wb").write(blob)
doc["buffers"][0]["uri"] = name + ".bin"

os.makedirs(os.path.join(outdir, "textures"), exist_ok=True)
for i, image in enumerate(doc.get("images", [])):
    view = doc["bufferViews"][image["bufferView"]]
    start = view.get("byteOffset", 0)
    raw = blob[start:start + view["byteLength"]]
    ext = ".png" if image.get("mimeType", "").endswith("png") else ".jpg"
    rel = "textures/%s_%02d%s" % (name, i, ext)
    open(os.path.join(outdir, rel), "wb").write(raw)
    image["uri"] = rel
    image.pop("bufferView", None)
    print("image %d: %d bytes -> %s" % (i, len(raw), rel))

json.dump(doc, open(os.path.join(outdir, name + ".gltf"), "w"))
print("wrote", os.path.join(outdir, name + ".gltf"))
