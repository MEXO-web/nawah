#!/usr/bin/env python3
"""Build the glTF fixtures the tests read. Generated, not committed: the bytes
are the point of the test, and a binary in the tree is a binary nobody can read."""
import json, os, struct, sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/nawah-tests"


def glb(path, js, bin_=b""):
    jsb = json.dumps(js).encode()
    jsb += b" " * ((4 - len(jsb) % 4) % 4)
    binb = bin_ + b"\0" * ((4 - len(bin_) % 4) % 4)
    total = 12 + 8 + len(jsb) + (8 + len(binb) if binb else 0)
    data = struct.pack("<III", 0x46546C67, 2, total)
    data += struct.pack("<II", len(jsb), 0x4E4F534A) + jsb
    if binb:
        data += struct.pack("<II", len(binb), 0x004E4942) + binb
    open(path, "wb").write(data)


def cube():
    pos = []
    for x in (-1, 1):
        for y in (-1, 1):
            for z in (-1, 1):
                pos += [x * 0.5, y * 0.5, z * 0.5]
    idx = [0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
           2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3]
    bin_ = struct.pack("<%df" % len(pos), *pos) + struct.pack("<%dH" % len(idx), *idx)
    js = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": 8, "type": "VEC3"},
            {"bufferView": 1, "componentType": 5123, "count": 36, "type": "SCALAR"}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": len(pos) * 4},
                        {"buffer": 0, "byteOffset": len(pos) * 4, "byteLength": len(idx) * 2}],
        "buffers": [{"byteLength": len(bin_)}]}
    return js, bin_


def interleaved():
    verts = [(-0.5, 0, -0.5), (0.5, 0, -0.5), (0.5, 0, 0.5), (-0.5, 0, 0.5)]
    n = (0.0, 1.0, 0.0)
    bin_ = b"".join(struct.pack("<6f", *p, *n) for p in verts)
    bin_ += struct.pack("<6H", 0, 1, 2, 0, 2, 3)
    js = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "indices": 2}]}],
        "accessors": [
            {"bufferView": 0, "byteOffset": 0, "componentType": 5126, "count": 4, "type": "VEC3"},
            {"bufferView": 0, "byteOffset": 12, "componentType": 5126, "count": 4, "type": "VEC3"},
            {"bufferView": 1, "componentType": 5123, "count": 6, "type": "SCALAR"}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": 0, "byteLength": 96, "byteStride": 24},
            {"buffer": 0, "byteOffset": 96, "byteLength": 12}],
        "buffers": [{"byteLength": len(bin_)}]}
    return js, bin_


def main():
    os.makedirs(OUT, exist_ok=True)
    js, b = cube()
    glb(os.path.join(OUT, "cube.glb"), js, b)

    js, b = interleaved()
    glb(os.path.join(OUT, "interleaved.glb"), js, b)

    js, b = cube()
    js["scenes"][0]["nodes"] = [7]
    glb(os.path.join(OUT, "bad-root.glb"), js, b)

    js, b = cube()
    js["bufferViews"][0] = {"buffer": 0, "byteOffset": 100000, "byteLength": 4096}
    glb(os.path.join(OUT, "bad-view.glb"), js, b)

    js, b = cube()
    js["images"] = [{"bufferView": 2, "mimeType": "image/png"}]
    js["textures"] = [{"source": 0}]
    js["materials"] = [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]
    js["meshes"][0]["primitives"][0]["material"] = 0
    js["bufferViews"].append({"buffer": 0, "byteOffset": 90000, "byteLength": 500})
    glb(os.path.join(OUT, "bad-image.glb"), js, b)

    js, b = cube()
    js["extensionsUsed"] = ["KHR_materials_unlit"]
    js["extensionsRequired"] = ["KHR_materials_unlit"]
    js["materials"] = [{"name": "baked", "extensions": {"KHR_materials_unlit": {}}}]
    js["meshes"][0]["primitives"][0]["material"] = 0
    glb(os.path.join(OUT, "unlit.glb"), js, b)

    js, b = cube()
    js["extensionsUsed"] = ["KHR_draco_mesh_compression"]
    js["extensionsRequired"] = ["KHR_draco_mesh_compression"]
    glb(os.path.join(OUT, "draco.glb"), js, b)

    js, b = cube()
    js["accessors"][0]["sparse"] = {"count": 1, "indices": {"bufferView": 0, "componentType": 5123},
                                    "values": {"bufferView": 0}}
    glb(os.path.join(OUT, "sparse.glb"), js, b)

    js, b = cube()
    del js["meshes"][0]["primitives"][0]["attributes"]["POSITION"]
    glb(os.path.join(OUT, "no-position.glb"), js, b)

    print("fixtures in", OUT)


if __name__ == "__main__":
    main()
