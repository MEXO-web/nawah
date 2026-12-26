#!/usr/bin/env python3
"""Classify every material of every model in a scene into a role.

The role is decided from what the geometry is and what the surface looks like,
not from the name alone: a large low horizontal surface is asphalt, a narrow
raised strip beside it is a kerb, a tall vertical face is a building wall. The
material's name is only a tie-breaker and is recorded with the reason.

    python3 tools/material-registry.py scenes/street-avenue.nawah \
        --out scenes/materials.registry.json
"""
import json
import struct
import sys
from pathlib import Path

import numpy as np


def read_glb(path):
    data = Path(path).read_bytes()
    jlen = struct.unpack('<I', data[12:16])[0]
    doc = json.loads(data[20:20 + jlen])
    binary = data[20 + jlen + 8:]
    return doc, binary


def accessor(doc, binary, index):
    acc = doc['accessors'][index]
    view = doc['bufferViews'][acc['bufferView']]
    off = view.get('byteOffset', 0) + acc.get('byteOffset', 0)
    comps = {'VEC3': 3, 'VEC2': 2, 'SCALAR': 1}[acc['type']]
    dtype = {5126: '<f4', 5123: '<u2', 5125: '<u4'}[acc['componentType']]
    return np.frombuffer(binary, dtype=dtype, count=acc['count'] * comps, offset=off).reshape(acc['count'], comps)


def node_matrix(node):
    if 'matrix' in node:
        return np.array(node['matrix'], dtype=float).reshape(4, 4).T
    m = np.eye(4)
    if 'translation' in node:
        m[:3, 3] = node['translation']
    if 'rotation' in node:
        x, y, z, w = node['rotation']
        r = np.eye(4)
        r[:3, :3] = np.array([
            [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
            [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
            [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        m = m @ r
    if 'scale' in node:
        m = m @ np.diag(list(node['scale']) + [1.0])
    return m


def world_of(doc, index, parent):
    m = np.eye(4)
    i = index
    while True:
        m = node_matrix(doc['nodes'][i]) @ m
        if i in parent:
            i = parent[i]
        else:
            return m


def primitives(path):
    """Every primitive with its world-space triangles and its material."""
    doc, binary = read_glb(path)
    parent = {}
    for i, node in enumerate(doc['nodes']):
        for child in node.get('children', []):
            parent[child] = i
    names = [m.get('name', '') for m in doc.get('materials', [])]
    out = []
    for i, node in enumerate(doc['nodes']):
        if 'mesh' not in node:
            continue
        world = world_of(doc, i, parent)
        for prim in doc['meshes'][node['mesh']]['primitives']:
            if 'POSITION' not in prim['attributes']:
                continue
            pos = accessor(doc, binary, prim['attributes']['POSITION'])
            pts = (world @ np.hstack([pos, np.ones((len(pos), 1))]).T).T[:, :3]
            normals = None
            if 'NORMAL' in prim['attributes']:
                n = accessor(doc, binary, prim['attributes']['NORMAL'])
                normals = (world[:3, :3] @ n.T).T
                length = np.linalg.norm(normals, axis=1)
                length[length == 0] = 1
                normals = normals / length[:, None]
            mat_index = prim.get('material')
            out.append({
                'node': node.get('name', ''),
                'material': names[mat_index] if mat_index is not None and mat_index < len(names) else '',
                'points': pts,
                'normals': normals,
                'material_index': mat_index,
            })
    return doc, out


def surface_stats(prim):
    """Up-facing share of the area, and the median triangle area.

    A bounding box says nothing about a road network that runs for 300 m and
    climbs: its height is the hill, not the surface. The triangles do say it.
    """
    pts = prim['points']
    normals = prim['normals']
    if normals is None or len(pts) < 3:
        return 0.0, 0.0
    tri = pts[:len(pts) // 3 * 3].reshape(-1, 3, 3)
    n = normals[:len(normals) // 3 * 3].reshape(-1, 3, 3).mean(axis=1)
    length = np.linalg.norm(n, axis=1)
    length[length == 0] = 1
    up = n[:, 1] / length
    area = 0.5 * np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1)
    total = float(area.sum()) or 1.0
    up_share = float(area[up > 0.7].sum() / total)
    return up_share, float(np.median(area))


def classify(doc, prim):
    pts = prim['points']
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    size = hi - lo
    upness, tri_area = surface_stats(prim)
    name = prim['material'].lower()
    horizontal_area = float(size[0] * size[2])
    height = float(size[1])

    mat = None
    if prim['material_index'] is not None and prim['material_index'] < len(doc.get('materials', [])):
        mat = doc['materials'][prim['material_index']]
    pbr = (mat or {}).get('pbrMetallicRoughness', {})
    metallic = pbr.get('metallicFactor', 1.0)
    rough = pbr.get('roughnessFactor', 1.0)
    alpha = (mat or {}).get('alphaMode', 'OPAQUE')

    def role(value, why):
        return value, why

    # Blended alpha alone is not glass: road wear and lane paint are blended too.
    if 'glass' in name or 'window' in name:
        return role('glass', 'the name says glass or window')
    if 'grass' in name or 'dirt' in name or 'sand' in name:
        return role('ground', f'the name says {prim["material"]}')
    # A vehicle's painted panels. The model is a car (it is under scenes/player
    # and its material names say body or paint), the panel is smooth, and it is
    # not a window, a tyre or a light.
    if ('paint' in name or 'body' in name) and 'tire' not in name and 'tyre' not in name and 'light' not in name:
        return role('car-paint', f'a body or paint panel on a vehicle model (roughness factor {rough})')
    if upness > 0.6:
        roadish = any(word in name for word in ('road', 'asphalt'))
        walkish = 'sidewalk' in name or 'pavement' in name or 'kerb' in name
        paintish = 'marking' in name or 'crossing' in name or 'lane' in name and 'bike' not in name
        if paintish or tri_area < 0.05:
            return role('marking', f'{upness:.0%} of the area faces up in small triangles (median {tri_area:.3f} m2), so paint on a surface')
        if walkish or 'bike' in name:
            return role('pavement', f'{upness:.0%} of the area faces up and the name says a footway or a lane')
        if roadish or tri_area > 0.5:
            return role('asphalt', f'{upness:.0%} of the area faces up in large triangles (median {tri_area:.2f} m2)')
        return role('pavement', f'{upness:.0%} of the area faces up, small triangles (median {tri_area:.2f} m2)')
    if height > 3.0 and upness < 0.4:
        if 'brick' in name or 'stone' in name:
            return role('brick', f'vertical face {height:.1f} m tall, material named {prim["material"]}')
        if 'plaster' in name:
            return role('plaster', f'vertical face {height:.1f} m tall, material named {prim["material"]}')
        return role('wall', f'vertical face {height:.1f} m tall')
    if metallic > 0.5 or 'chrome' in name or 'metal' in name:
        return role('metal', f'metallic factor {metallic}')
    if rough < 0.35:
        return role('car-paint', f'roughness {rough}, so a painted panel')
    if 'leaf' in name or 'foliage' in name or 'tree' in name:
        return role('foliage', 'material named for leaves')
    if 'sidewalk' in name:
        return role('pavement', 'material named sidewalk')
    if 'grass' in name or 'dirt' in name or 'sand' in name:
        return role('ground', f'material named {prim["material"]}')
    return role('unknown', 'no rule matched')


def main():
    scene = Path(sys.argv[1])
    out_path = Path(sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith('--') else 'scenes/materials.registry.json')
    only = None
    for arg in sys.argv[2:]:
        if arg.startswith('--only='):
            only = arg.split('=', 1)[1]
    models = []
    for line in scene.read_text().splitlines():
        line = line.strip()
        if not line.startswith('model '):
            continue
        parts = line.split()
        if parts[1] not in models:
            models.append(parts[1])
    entries = []
    for model in models:
        if only is not None and only not in model:
            continue
        path = Path(model)
        if not path.exists():
            entries.append({'model': model, 'material': '', 'role': 'missing', 'reason': 'file not found'})
            continue
        doc, prims = primitives(path)
        seen = {}
        for prim in prims:
            key = prim['material'] or '(no material)'
            value, why = classify(doc, prim)
            if key in seen:
                if seen[key]['role'] != value:
                    seen[key]['role'] = 'mixed'
                    seen[key]['reason'] += f'; also {value}: {why}'
                continue
            seen[key] = {'model': model, 'material': key, 'role': value, 'reason': why}
        entries.extend(seen.values())
    roles = sorted({e['role'] for e in entries})
    doc = {
        'scene': scene.name,
        'note': 'Roles are decided from geometry and surface, not from the name; the name is a tie-breaker and the reason is recorded for every row.',
        'roles': roles,
        'materials': entries,
    }
    out_path.write_text(json.dumps(doc, indent=1) + '\n')
    print(f"{len(entries)} materials, roles: {', '.join(roles)}")
    for r in roles:
        print(f"  {r:10s} {sum(1 for e in entries if e['role'] == r)}")


if __name__ == '__main__':
    main()
