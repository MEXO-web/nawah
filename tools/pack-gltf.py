"""Packs a glTF that references sidecar files (.bin, textures) into one .glb.

The library's photographed props ship as .gltf with a separate buffer and a
textures folder; the engine reads only binary glTF, so this rewrites each one
into a single file. With --ground it also shifts the model so its footprint sits
on y = 0 and its centre on x = z = 0, which is what a scene placement expects.

Usage: python3 tools/pack-gltf.py SRC.gltf DST.glb [--ground]
"""
import json
import os
import struct
import sys


def mat_mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def node_matrix(node):
    if "matrix" in node:
        m = node["matrix"]
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    t = node.get("translation", [0.0, 0.0, 0.0])
    q = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    x, y, z, w = q
    r = [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0.0],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0.0],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0.0],
        [0.0, 0.0, 0.0, 1.0],
    ]
    for i in range(3):
        for j in range(3):
            r[i][j] *= s[j]
    for i in range(3):
        r[i][3] = t[i]
    return r


def world_bounds(doc):
    """Axis-aligned bounds of the whole model in its own space, walking node
    transforms. Several library props are an array of parts, so the accessor
    bounds alone understate them: the shrub is three shrubs in a row."""
    lo = [1e9] * 3
    hi = [-1e9] * 3
    nodes = doc.get("nodes", [])

    def visit(index, parent):
        node = nodes[index]
        m = mat_mul(parent, node_matrix(node))
        if "mesh" in node:
            for prim in doc["meshes"][node["mesh"]]["primitives"]:
                acc = doc["accessors"][prim["attributes"]["POSITION"]]
                if "min" not in acc:
                    continue
                for corner in range(8):
                    p = [acc["min"][i] if corner & (1 << i) else acc["max"][i] for i in range(3)]
                    w = [sum(m[r][c] * p[c] for c in range(3)) + m[r][3] for r in range(3)]
                    for i in range(3):
                        lo[i] = min(lo[i], w[i])
                        hi[i] = max(hi[i], w[i])
        for child in node.get("children", []):
            visit(child, m)

    ident = [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]
    for root in doc["scenes"][doc.get("scene", 0)].get("nodes", []):
        visit(root, ident)
    return lo, hi


def local_file(base, uri):
    """A sidecar path from the glTF, resolved under the directory it came from.

    The uris in a glTF are written by whoever exported it, and this tool runs over
    files that arrive from outside. Only a relative path that stays inside the
    source directory is opened; an absolute path, a path that climbs out, or a
    path that is not a file is refused before anything is read.
    """
    if not uri or os.path.isabs(uri) or uri.startswith("~"):
        raise SystemExit("%s: refusing an absolute path" % uri)
    root = os.path.realpath(base)
    full = os.path.realpath(os.path.join(root, uri))
    if os.path.commonpath([root, full]) != root:
        raise SystemExit("%s: refusing a path outside the source directory" % uri)
    if not os.path.isfile(full):
        raise SystemExit("%s: no such file next to the source" % uri)
    return full


def pack(src, dst, ground=False):
    base = os.path.dirname(os.path.abspath(src))
    doc = json.load(open(src))

    # A glTF may name more than one buffer file, and a .glb may carry only one
    # binary chunk. Every sidecar is appended to that chunk and its bufferViews
    # are moved to the one buffer; leaving the second file as a uri would write a
    # .glb that still needs a file next to it, which is the thing this tool
    # exists to prevent.
    buffers = doc.setdefault("buffers", [{"byteLength": 0}])
    blob = bytearray()
    views = doc.setdefault("bufferViews", [])
    offsets = []
    for buffer in buffers:
        uri = buffer.get("uri")
        if uri is None:
            raise SystemExit("%s: buffer already embedded" % src)
        while len(blob) % 4:
            blob.append(0)
        offsets.append(len(blob))
        blob.extend(open(local_file(base, uri), "rb").read())
        buffer.pop("uri", None)
    while len(blob) % 4:
        blob.append(0)
    for view in views:
        index = view.get("buffer", 0)
        if index != 0:
            view["byteOffset"] = view.get("byteOffset", 0) + offsets[index]
            view["buffer"] = 0

    for image in doc.get("images", []):
        u = image.get("uri")
        if u is None:
            continue
        data = open(local_file(base, u), "rb").read()
        offset = len(blob)
        blob.extend(data)
        while len(blob) % 4:
            blob.append(0)
        views.append({"buffer": 0, "byteOffset": offset, "byteLength": len(data)})
        image.pop("uri")
        image["bufferView"] = len(views) - 1
        ext = os.path.splitext(u)[1].lower()
        image["mimeType"] = "image/png" if ext == ".png" else "image/jpeg"

    del buffers[1:]
    buffers[0]["byteLength"] = len(blob)

    if ground:
        lo, hi = world_bounds(doc)
        shift = [-(lo[0] + hi[0]) * 0.5, -lo[1], -(lo[2] + hi[2]) * 0.5]
        # A wrapper node carries the shift, so the model's own node transforms
        # (several props are arrays of parts) stay exactly as authored.
        nodes = doc.setdefault("nodes", [])
        roots = list(doc["scenes"][doc.get("scene", 0)].get("nodes", []))
        nodes.append({"name": "ground", "translation": shift, "children": roots})
        doc["scenes"][doc.get("scene", 0)]["nodes"] = [len(nodes) - 1]
        print("  bounds %.3f %.3f %.3f .. %.3f %.3f %.3f  size %.3f x %.3f x %.3f" %
              (lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]))

    js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    while len(js) % 4:
        js += b" "
    total = 12 + 8 + len(js) + 8 + len(blob)
    with open(dst, "wb") as fh:
        fh.write(struct.pack("<III", 0x46546C67, 2, total))
        fh.write(struct.pack("<II", len(js), 0x4E4F534A))
        fh.write(js)
        fh.write(struct.pack("<II", len(blob), 0x004E4942))
        fh.write(blob)
    return len(blob)


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    ground = "--ground" in sys.argv
    if len(args) != 2:
        raise SystemExit(__doc__)
    print(os.path.basename(args[0]))
    pack(args[0], args[1], ground)
    print("  wrote", args[1], os.path.getsize(args[1]) // 1024, "KB")
