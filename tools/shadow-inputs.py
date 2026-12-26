#!/usr/bin/env python3
"""The JSON the shadow check reads, built from the scene itself.

    ./tools/shadow-inputs.py scenes/street-avenue.nawah > /tmp/shadow.json

Shape, exactly as the check reads it:
  {"camera": {"pos": [], "target": [], "fov_y_deg": 58, "width": 1280, "height": 720},
   "sun_dir": [0, -0.9063, -0.4226],
   "objects": [{"pos": [x,y,z], "size": [w,h,l], "kind": "vehicle"}]}

sun_dir is the direction the light travels, which is what the scene's
light.direction already is. pos is the centre of each world box and size its
extent, so nothing here is invented: both come from tools/scene-manifest.py,
the same numbers the engine prints at load.
"""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAMERA = {'pos': [-6.5, 2.65, 70.0], 'target': [-6.5, 2.65, 110.0],
          'fov_y_deg': 58.0, 'width': 1280, 'height': 720}


def main():
    scene = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'scenes', 'street-avenue.nawah')
    manifest = json.loads(subprocess.run(
        [sys.executable, os.path.join(ROOT, 'tools', 'scene-manifest.py'), scene],
        capture_output=True, text=True, check=True).stdout)

    sun = None
    for line in open(scene):
        parts = line.split()
        if parts[:1] == ['light.direction']:
            sun = [float(v) for v in parts[1:4]]
    if sun is None:
        raise SystemExit('the scene names no light.direction, so the shadow cannot be measured')

    objects = []
    for n in manifest['nodes']:
        kind = None
        if re.search(r'-lite\.glb|CopCruiser\.glb', n['file']):
            kind = 'vehicle'
        elif re.search(r'packed/models/b\d\d-', n['file']):
            kind = 'building'
        if kind is None:
            continue
        lo, hi = n['box']
        objects.append({'pos': [round((lo[i] + hi[i]) / 2, 3) for i in range(3)],
                        'size': [round(hi[i] - lo[i], 3) for i in range(3)],
                        'kind': kind,
                        'name': n['name']})
    json.dump({'camera': CAMERA, 'sun_dir': sun, 'objects': objects}, sys.stdout, indent=1)
    print('', file=sys.stderr)
    print('%d objects (%d vehicles, %d buildings)' % (
        len(objects), sum(o['kind'] == 'vehicle' for o in objects),
        sum(o['kind'] == 'building' for o in objects)), file=sys.stderr)


if __name__ == '__main__':
    main()
