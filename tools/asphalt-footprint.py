#!/usr/bin/env python3
"""The asphalt's real footprint, measured from the material.

The road model's boxes are not the road. With the model's pavement, sidewalk and
grass meshes removed, whatever renders is asphalt, and its screen extent per row
unprojects to a world band. Run:

    ./tools/asphalt-footprint.py build      # writes /tmp/asphalt-only.glb + /tmp/ao.nawah
    NAWAH_FRAMES=1 NAWAH_OUT=/tmp/ao ./build-native/nawah_native /tmp/ao.nawah
    ./tools/asphalt-footprint.py read /tmp/ao-0000.ppm

Camera used for the unprojection: -6.5 2.65 70 looking at -6.5 2.65 110, fov 58,
1280x720, ground at y 1.45. Change CAM/ROW if the frame changes.
"""
import json
import math
import struct
import sys

DROP = {'GENERIC_SIDEWALKS', 'OLD_SIDEWALK_TRIMSHEET', 'GRASS', 'ROAD_WEAR_TRANSPARENT'}
CAM = (-6.5, 2.65, 70.0)
GROUND = 1.45
FOV_Y = 58.0


def build():
    d = open('scenes/city/city-road.glb', 'rb').read()
    off, js, bins = 12, None, b''
    while off < len(d):
        clen, ctype = struct.unpack('<II', d[off:off + 8]); off += 8
        chunk = d[off:off + clen]; off += clen
        if ctype == 0x4E4F534A:
            js = json.loads(chunk)
        else:
            bins = chunk
    drop = []
    for i, n in enumerate(js['nodes']):
        if 'mesh' not in n:
            continue
        if all(js['materials'][pr['material']].get('name') in DROP
               for pr in js['meshes'][n['mesh']]['primitives']):
            drop.append(i)
    for n in js['nodes']:
        if 'children' in n:
            n['children'] = [c for c in n['children'] if c not in drop]
    print('removed %d meshes: %s' % (len(drop), ', '.join(js['nodes'][i]['name'] for i in drop)))
    out = json.dumps(js, separators=(',', ':')).encode()
    out += b' ' * ((4 - len(out) % 4) % 4)
    blob = bins + b'\0' * ((4 - len(bins) % 4) % 4)
    with open('/tmp/asphalt-only.glb', 'wb') as f:
        f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(out) + 8 + len(blob)))
        f.write(struct.pack('<II', len(out), 0x4E4F534A))
        f.write(out)
        f.write(struct.pack('<II', len(blob), 0x004E4942))
        f.write(blob)
    scene = ['name Asphalt Only', 'model /tmp/asphalt-only.glb at 0 0 0',
             'camera.position %.2f %.2f %.2f' % CAM, 'camera.target -6.5 2.65 110',
             'camera.fov %.0f' % FOV_Y, 'light.direction 0.0000 -0.9063 -0.4226',
             'light.color 1.0 0.94 0.85', 'light.intensity 2.4', 'sky.ambient 1.0',
             'sky.zenith 0.07 0.18 0.45', 'sky.horizon 0.66 0.62 0.54',
             'sky.ground 0.42 0.35 0.27', 'sky.fog 0.0022']
    open('/tmp/ao.nawah', 'w').write('\n'.join(scene) + '\n')
    print('/tmp/asphalt-only.glb and /tmp/ao.nawah written')


def read(path):
    from PIL import Image
    import numpy as np
    a = np.asarray(Image.open(path).convert('RGB')).astype(int)
    H, W, _ = a.shape
    tv = math.tan(math.radians(FOV_Y / 2)); th = tv * W / H
    sky = np.array([180, 174, 163])
    body = (np.abs(a - sky).max(2) > 12)
    print('%8s %8s %10s %10s %8s' % ('row', 'z', 'x_min', 'x_max', 'width'))
    for sy in range(370, H, 25):
        xs = np.nonzero(body[sy])[0]
        if not len(xs):
            continue
        ny = (sy - H / 2) / (H / 2)
        if abs(ny) < 1e-6:
            continue
        dz = (CAM[1] - GROUND) / (ny * tv)
        if dz <= 0:
            continue
        x0 = CAM[0] + ((xs.min() - W / 2) / (W / 2)) * th * dz
        x1 = CAM[0] + ((xs.max() - W / 2) / (W / 2)) * th * dz
        print('%8d %8.1f %10.2f %10.2f %8.2f' % (sy, CAM[2] + dz, x0, x1, x1 - x0))


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == 'read':
        read(sys.argv[2])
    else:
        build()
