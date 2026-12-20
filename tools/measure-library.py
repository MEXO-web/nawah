#!/usr/bin/env python3
"""Measure every model in the asset library and write a scale table.

Why this exists: the library mixes sources, and they are not authored at one
unit. The CityKit road blocks are 1x1 units and only become a street when a
scene scales them; other kits arrive at real-world metres. Guessing one global
scale is how a scene ends up with a seven-metre car.

What it reads: the POSITION accessor min/max of every primitive in each .glb,
which is what the file itself declares. Node transforms are not applied, so a
model whose geometry sits away from its own origin (a kit that places pieces
with node translations) reports the union of its raw part bounds. That is fine
for "how big is this thing" and not fine for "where does its origin sit".

Writes: tools/library-scale.json, one row per model:
  path, category, size (x y z metres as authored), min (y floor), triangles

Run from the repository root:  python3 tools/measure-library.py
"""
import json
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIBRARY = os.path.join(ROOT, "Assets", "Library")
OUT = os.path.join(ROOT, "tools", "library-scale.json")


def read_gltf_json(path):
    with open(path, "rb") as handle:
        data = handle.read()
    magic, _version, length = struct.unpack("<III", data[:12])
    if magic != 0x46546C67:  # 'glTF'
        raise ValueError("not a GLB")
    offset = 12
    while offset < length:
        chunk_length, chunk_type = struct.unpack("<II", data[offset:offset + 8])
        chunk = data[offset + 8:offset + 8 + chunk_length]
        offset += 8 + chunk_length
        if chunk_type == 0x4E4F534A:  # 'JSON'
            return json.loads(chunk)
    raise ValueError("no JSON chunk")


def bounds_of(document):
    low = [float("inf")] * 3
    high = [float("-inf")] * 3
    triangles = 0
    accessors = document.get("accessors", [])
    for mesh in document.get("meshes", []):
        for primitive in mesh.get("primitives", []):
            index = primitive.get("attributes", {}).get("POSITION")
            if index is None or index >= len(accessors):
                continue
            accessor = accessors[index]
            low_values = accessor.get("min")
            high_values = accessor.get("max")
            if not low_values or not high_values:
                continue
            for axis in range(3):
                low[axis] = min(low[axis], low_values[axis])
                high[axis] = max(high[axis], high_values[axis])
            indices = primitive.get("indices")
            if indices is not None and indices < len(accessors):
                triangles += accessors[indices].get("count", 0) // 3
    if low[0] == float("inf"):
        return None
    return low, high, triangles


def category_of(relative):
    parts = relative.split(os.sep)
    # Models/<Kit>/<file>.glb  ->  <Kit>; anything deeper keeps its folder name.
    if len(parts) >= 2:
        return parts[-2]
    return "unknown"


def main():
    if not os.path.isdir(LIBRARY):
        sys.exit("no Assets/Library in %s" % ROOT)
    rows = []
    failed = []
    for base, _dirs, files in os.walk(os.path.join(LIBRARY, "Models")):
        for name in sorted(files):
            if not name.lower().endswith(".glb"):
                continue
            full = os.path.join(base, name)
            relative = os.path.relpath(full, ROOT)
            try:
                document = read_gltf_json(full)
                measured = bounds_of(document)
            except Exception as error:  # a broken file is a row, not a crash
                failed.append({"path": relative, "error": str(error)})
                continue
            if measured is None:
                failed.append({"path": relative, "error": "no POSITION bounds"})
                continue
            low, high, triangles = measured
            rows.append({
                "path": relative,
                "category": category_of(relative),
                "size": [round(high[axis] - low[axis], 3) for axis in range(3)],
                "min": [round(value, 3) for value in low],
                "triangles": triangles,
            })

    by_category = {}
    for row in rows:
        entry = by_category.setdefault(row["category"], {"count": 0, "sizes": []})
        entry["count"] += 1
        entry["sizes"].append(row["size"])

    summary = {}
    for category, entry in sorted(by_category.items()):
        sizes = entry["sizes"]
        widest = max(size[0] for size in sizes)
        tallest = max(size[1] for size in sizes)
        deepest = max(size[2] for size in sizes)
        summary[category] = {
            "count": entry["count"],
            "largest": [round(widest, 2), round(tallest, 2), round(deepest, 2)],
        }

    payload = {"source": "Assets/Library/Models", "models": len(rows),
               "failed": failed, "categories": summary, "rows": rows}
    with open(OUT, "w") as handle:
        json.dump(payload, handle, indent=1, sort_keys=True)

    print("measured %d models, %d failed" % (len(rows), len(failed)))
    for category, entry in sorted(summary.items()):
        print("  %-20s %4d  largest %s" % (category, entry["count"], entry["largest"]))
    print("wrote %s" % os.path.relpath(OUT, ROOT))


if __name__ == "__main__":
    main()
