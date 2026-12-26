#!/usr/bin/env python3
"""A grass strip as a .glb, from the Poly Haven material the user sent.

grass_ground (Poly Haven, CC0) is a 2.51 m tile. The strip repeats it at that
size, so the blades are the size they are in the photograph instead of being
stretched across eleven metres.

    ./tools/make-grass-strip-glb.py
"""
import importlib.util
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location('ground', os.path.join(ROOT, 'tools', 'make-ground-glb.py'))
ground = importlib.util.module_from_spec(spec)
sys.argv = [sys.argv[0], '--no-run']
spec.loader.exec_module(ground)

SRC = os.path.join(ROOT, 'scenes', 'materials', 'grass_ground')
OUT = os.path.join(ROOT, 'scenes', 'materials')
# One repeat of grass_ground is 2.51 m, and at that size the repeat is obvious
# from a walking height. The colour map is tiled 2x2 with the four quarters
# rotated, so the visible repeat is 5.02 m of texture that is not one picture
# repeated - the cheap way to break a tiling without a bigger download.
TILE = 5.02


def build(name, length, width, x_center, y):
    textures = {}
    for kind, source in (('colour', 'grass_ground_diff_2x2.jpg'),
                         ('normal', 'grass_ground_nor_gl_1k.jpg'),
                         ('rough', 'grass_ground_rough_1k.jpg')):
        textures[kind] = {'uri': '../materials/grass_ground/' + source}
    positions, normals, uvs, indices = ground.quad(length, width, length / TILE, width / TILE, y=y)
    path = os.path.join(OUT, name + '.glb')
    ground.write_glb(path, positions, normals, uvs, indices, textures, 'grass-ground',
                     roughness=1.0, metallic=0.0)
    print('%s  %.1f x %.1f m  repeats %.1f x %.1f  %d bytes' %
          (path, width, length, width / TILE, length / TILE, os.path.getsize(path)))


build('grass-strip-left', 90.0, 11.0, 0.0, 0.0)
build('grass-strip-right', 90.0, 10.0, 0.0, 0.0)
