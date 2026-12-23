#!/usr/bin/env python3
"""Compose a random 200 x 200 m city out of the street kit, from one seed.

    python3 tools/make-city.py --seed 7

writes

    scenes/city-7.nawah          the scene the engine opens
    scenes/city-7.crowd.json     where the people and the cars are

The same seed writes the same bytes; another seed writes another city. Every
piece comes from the kit already in the repository (scenes/city, scenes/street,
scenes/packed/models, scenes/props, scenes/vehicles) and every size in this file
was measured off the .glb itself, so nothing here is a guess about the art.

How the map is laid out
-----------------------
A street is a straight run of 20 m tiles across the whole map. Its carriageway
is 5.5 m (two lanes) or 11 m (four lanes, an avenue). A pavement is the 3.84 m
kerb piece, and the building line sits 6.59 m from a street centre.

The whole layout is built so the 20 m pieces meet exactly:

* Two streets crossing leave a gap in each other's pavement exactly the width of
  the carriageway. Two streets are therefore placed ``20 k + (w1 + w2) / 2``
  apart, so the pavement run between them is always a multiple of 20 m and a
  whole number of pieces fills it with no cut and no overlap.
* A pavement run is anchored at its far end (the crossing) and tiled backwards,
  so any leftover falls at the edge of the map, where the ground plane carries
  on anyway.
* The two street directions are drawn at slightly different heights (5 mm), so
  the asphalt that overlaps inside a junction never fights for the same depth.

A block is the rectangle between four streets, inset by the pavement. Buildings
stand on the block line facing the street, shoulder to shoulder, with a party
wall at each seam; the corners are left to the first edge that reaches them, and
the middle of a deep block stays a yard.
"""
import argparse
import json
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

MAP = 200.0                      # the map is MAP x MAP metres, centred on 0,0
HALF = MAP / 2.0
TILE = 20.0                      # every run piece is 20 m long
ROAD_HALF = 2.75                 # carriageway half width of a two-lane street
PAVE_W = 3.84                    # kerb + pavement piece width
PAVE_TOP = 0.155                 # pavement top, where feet go
LANE = 1.4                       # lane centre from the street centre

# ---------------------------------------------------------------- the kit ---
# path, frontage, depth, height, lowest point (all measured from the .glb)
BUILDINGS = [
    ("scenes/packed/models/b00-brick-far.glb", 9.40, 8.55, 14.665, -0.145),
    ("scenes/packed/models/b01-plaster.glb", 5.80, 8.55, 9.870, 0.0),
    ("scenes/packed/models/b02-stone.glb", 10.30, 8.55, 18.665, -0.145),
    ("scenes/packed/models/b03-brick.glb", 6.40, 8.55, 14.665, -0.145),
    ("scenes/packed/models/b04-plaster.glb", 11.20, 8.55, 11.165, -0.145),
    ("scenes/packed/models/b05-stone.glb", 7.00, 8.55, 14.320, 0.0),
    ("scenes/packed/models/b06-brick-far.glb", 9.40, 8.55, 17.865, -0.145),
    ("scenes/packed/models/b07-plaster-far.glb", 8.50, 8.55, 14.215, -0.145),
    ("scenes/packed/models/b08-stone-far.glb", 10.30, 8.55, 11.865, -0.145),
    ("scenes/packed/models/b09-brick.glb", 6.40, 8.55, 13.520, 0.0),
    ("scenes/packed/models/b10-plaster.glb", 5.80, 8.55, 17.265, -0.145),
    ("scenes/packed/models/b11-stone.glb", 7.00, 8.55, 11.865, -0.145),
]
# a low corner shop, used to break a long row of tall blocks
CORNER_SHOP = ("scenes/packed/models/b12-corner-brick.glb", 7.54, 8.55, 3.420, 0.0)

ROAD = "scenes/city/road-20.glb"
PAVE = "scenes/packed/models/kerb-pavement-20.glb"
MARK_C = "scenes/street/markings-centre-20.glb"
MARK_E = "scenes/street/markings-edge-20.glb"
ZEBRA = "scenes/street/markings-zebra.glb"
STOP = "scenes/street/stop-bar-11.glb"
DRAIN = "scenes/street/drain-manhole.glb"
LAMP = "scenes/street/lamp-american.glb"
BOLLARD = "scenes/street/bollard.glb"
PARTY = "scenes/packed/models/party-wall-4.glb"
GROUND = "scenes/packed/models/ground.glb"
BENCH = "scenes/props/seating-bench.glb"
PLANTER = "scenes/props/planter.glb"
SHRUB = "scenes/props/shrub-02.glb"
TRASH = "scenes/props/trash-can.glb"
HYDRANT = "scenes/props/hydrant.glb"
BODY = "scenes/player/body.glb"

# model, scale, lift so the wheels sit on the road, length
CARS = [
    ("scenes/vehicles/camry_2020.glb", 1.0, 0.001, 4.89),
    ("scenes/vehicles/jeep_grand_cherokee.glb", 0.30, 0.871, 4.53),
    ("scenes/vehicles/silverado_2006.glb", 0.72, 1.296, 4.48),
]


def num(value):
    """A number the scene format reads, without a trailing .0 or 1e-05."""
    text = ("%.3f" % value).rstrip("0").rstrip(".")
    return text if text not in ("", "-0") else "0"


class Scene(object):
    def __init__(self, seed):
        self.seed = seed
        self.lines = []
        self.pieces = 0

    def comment(self, text):
        self.lines.append("# " + text)

    def place(self, model, x, y, z, rot=0, scale=None):
        line = "model %s at %s %s %s" % (model, num(x), num(y), num(z))
        if rot:
            line += " rot " + num(rot % 360)
        if scale is not None and abs(scale - 1.0) > 1e-6:
            line += " scale " + num(scale)
        self.lines.append(line)
        self.pieces += 1


class Street(object):
    """One straight street: an axis, a centre line, a width."""

    def __init__(self, axis, pos, width):
        self.axis = axis          # "x" = a vertical street at x = pos
        self.pos = pos
        self.width = width

    @property
    def half(self):
        return self.width / 2.0

    @property
    def avenue(self):
        return self.width > ROAD_HALF * 2.0 + 0.01


def lay_axis(rng):
    """Street widths and centre lines along one axis.

    The first street is placed so the pavement run to the edge of the map is a
    whole number of pieces, and each next street so the run between the two is
    too. That is what keeps every 20 m piece flush.
    """
    widths = []
    for _ in range(rng.randint(4, 6)):
        widths.append(11.0 if rng.random() < 0.22 else 5.5)

    positions = []
    pos = -HALF + widths[0] / 2.0 + TILE
    positions.append(pos)
    for i in range(1, len(widths)):
        step = (widths[i - 1] + widths[i]) / 2.0 + TILE * (2 if rng.random() < 0.62 else 3)
        pos += step
        if pos > HALF - 10.0:
            break
        positions.append(pos)
    return [Street("x", p, w) for p, w in zip(positions, widths)]


def runs(crossings, start, end):
    """The stretches of a street between the streets that cross it.

    Each crossing takes a bite out of the pavement exactly as wide as its own
    carriageway, so a run is returned as (begin, finish) with those bites taken
    off. The ends of the map are open, so the first and last run may spill.
    """
    marks = []
    for crossing in crossings:
        marks.append((crossing.pos - crossing.half, crossing.pos + crossing.half))
    marks.sort()
    out = []
    cursor = start
    for lo, hi in marks:
        if hi <= start or lo >= end:
            continue
        if lo > cursor:
            out.append((cursor, lo))
        cursor = max(cursor, hi)
    if cursor < end:
        out.append((cursor, end))
    return out


def tile_backwards(begin, finish):
    """Centres of whole 20 m pieces filling (begin, finish] from the far end."""
    length = finish - begin
    if length <= 1e-6:
        return []
    count = max(1, int(math.floor(length / TILE + 1e-6)))
    return [finish - TILE * (i + 0.5) for i in range(count)]


def pavement(scene, street, crossings):
    """The kerb piece on both sides of a street, broken at every crossing."""
    if street.axis == "x":
        for begin, finish in runs(crossings, -HALF, HALF):
            for centre in tile_backwards(begin, finish):
                scene.place(PAVE, street.pos + street.half, 0.0, centre)
                scene.place(PAVE, street.pos - street.half, 0.0, centre, rot=180)
    else:
        for begin, finish in runs(crossings, -HALF, HALF):
            for centre in tile_backwards(begin, finish):
                scene.place(PAVE, centre, 0.0, street.pos + street.half, rot=270)
                scene.place(PAVE, centre, 0.0, street.pos - street.half, rot=90)


def carriageway(scene, street, y):
    """The asphalt of a street: one tile for two lanes, two for four."""
    if street.axis == "x":
        offsets = [0.0] if not street.avenue else [-ROAD_HALF, ROAD_HALF]
        for offset in offsets:
            for i in range(int(MAP / TILE)):
                scene.place(ROAD, street.pos + offset, y, -HALF + TILE * (i + 0.5))
    else:
        offsets = [0.0] if not street.avenue else [-ROAD_HALF, ROAD_HALF]
        for offset in offsets:
            for i in range(int(MAP / TILE)):
                scene.place(ROAD, -HALF + TILE * (i + 0.5), y, street.pos + offset, rot=90)


def in_junction(centre, crossings):
    """True when a 20 m piece centred here would reach into a junction."""
    for crossing in crossings:
        if abs(centre - crossing.pos) < crossing.half + TILE / 2.0:
            return True
    return False


def markings(scene, street, crossings, y):
    """Painted lines, kept out of the junctions the way real paint is."""
    if street.axis == "x":
        centres = [-HALF + TILE * (i + 0.5) for i in range(int(MAP / TILE))]
        for centre in centres:
            if in_junction(centre, crossings):
                continue
            for offset in ([0.0] if not street.avenue else [-ROAD_HALF, 0.0, ROAD_HALF]):
                scene.place(MARK_C, street.pos + offset, y, centre)
            for side in (-1.0, 1.0):
                scene.place(MARK_E, street.pos + side * (street.half - 0.15), y, centre)
    else:
        centres = [-HALF + TILE * (i + 0.5) for i in range(int(MAP / TILE))]
        for centre in centres:
            if in_junction(centre, crossings):
                continue
            for offset in ([0.0] if not street.avenue else [-ROAD_HALF, 0.0, ROAD_HALF]):
                scene.place(MARK_C, centre, y, street.pos + offset, rot=90)
            for side in (-1.0, 1.0):
                scene.place(MARK_E, centre, y, street.pos + side * (street.half - 0.15), rot=90)


def crossings_of(others):
    """The streets of the other axis that a street actually meets."""
    return [s for s in others if -HALF < s.pos < HALF]


def junction_paint(scene, street, others, y):
    """A zebra and a stop bar on every approach to a junction."""
    for other in others:
        if not (-HALF + 6.0 < other.pos < HALF - 6.0):
            continue
        for side in (-1.0, 1.0):
            offset = other.pos + side * (other.half + 2.1)
            if abs(offset) > HALF - 4.0:
                continue
            if street.axis == "x":
                if street.avenue:
                    scene.place(ZEBRA, street.pos - ROAD_HALF, y, offset)
                    scene.place(ZEBRA, street.pos + ROAD_HALF, y, offset)
                else:
                    scene.place(ZEBRA, street.pos, y, offset)
                stop = other.pos + side * (other.half + 3.9)
                if street.avenue:
                    scene.place(STOP, street.pos - ROAD_HALF, y, stop)
                    scene.place(STOP, street.pos + ROAD_HALF, y, stop)
                else:
                    scene.place(STOP, street.pos, y, stop)
            else:
                if street.avenue:
                    scene.place(ZEBRA, offset, y, street.pos - ROAD_HALF, rot=90)
                    scene.place(ZEBRA, offset, y, street.pos + ROAD_HALF, rot=90)
                else:
                    scene.place(ZEBRA, offset, y, street.pos, rot=90)
                stop = other.pos + side * (other.half + 3.9)
                if street.avenue:
                    scene.place(STOP, stop, y, street.pos - ROAD_HALF, rot=90)
                    scene.place(STOP, stop, y, street.pos + ROAD_HALF, rot=90)
                else:
                    scene.place(STOP, stop, y, street.pos, rot=90)


def street_furniture(scene, rng, street, crossings, lamps, drains, bollards, cam):
    """Lamps on a cadence, drains at the kerb, bollards at the corners."""
    if street.axis == "x":
        for begin, finish in runs(crossings, -HALF, HALF):
            centre = begin + TILE * 0.5
            while centre < finish - 2.0:
                if rng.random() < 0.75:
                    side = 1.0 if rng.random() < 0.5 else -1.0
                    rot = 270 if side > 0 else 90
                    lx = street.pos + side * (street.half + 1.15)
                    if not near_camera(lx, centre, cam):
                        scene.place(LAMP, lx, 0.0, centre, rot=rot)
                        lamps.append((lx, centre))
                if rng.random() < 0.45:
                    side = 1.0 if rng.random() < 0.5 else -1.0
                    scene.place(DRAIN, street.pos + side * (street.half - 0.35), 0.03, centre + 3.0)
                    drains.append((street.pos + side * (street.half - 0.35), centre + 3.0))
                centre += TILE
    else:
        for begin, finish in runs(crossings, -HALF, HALF):
            centre = begin + TILE * 0.5
            while centre < finish - 2.0:
                if rng.random() < 0.75:
                    side = 1.0 if rng.random() < 0.5 else -1.0
                    rot = 0 if side > 0 else 180
                    lz = street.pos + side * (street.half + 1.15)
                    if not near_camera(centre, lz, cam):
                        scene.place(LAMP, centre, 0.0, lz, rot=rot)
                        lamps.append((centre, lz))
                if rng.random() < 0.45:
                    side = 1.0 if rng.random() < 0.5 else -1.0
                    scene.place(DRAIN, centre + 3.0, 0.03, street.pos + side * (street.half - 0.35))
                    drains.append((centre + 3.0, street.pos + side * (street.half - 0.35)))
                centre += TILE
    for crossing in crossings:
        if not (-HALF + 5.0 < crossing.pos < HALF - 5.0):
            continue
        for sx in (-1.0, 1.0):
            for sz in (-1.0, 1.0):
                bx = street.pos + sx * (street.half + 0.55)
                bz = crossing.pos + sz * (crossing.half + 0.55)
                if near_camera(bx, bz, cam, 3.0):
                    continue
                scene.place(BOLLARD, bx, 0.0, bz)
                bollards.append((bx, bz))


def near_camera(x, z, cam, radius=4.5):
    """True where the default camera stands: nothing goes there."""
    return (x - cam[0]) ** 2 + (z - cam[1]) ** 2 < radius * radius


def district_height(rng, x, z):
    """Taller in the middle of the map, shorter at the edge, with a jitter."""
    reach = max(abs(x), abs(z)) / HALF
    centre = 1.0 - reach * 0.55
    return centre * rng.uniform(0.55, 1.35)


def build_row(scene, rng, catalogue, along, fixed, face_rot, lo, hi, near, crowd_buildings):
    """A row of buildings on one edge of a block.

    ``along`` is the axis the row runs on ("x" or "z"); ``fixed`` is the
    coordinate of the block line the fronts stand on; ``face_rot`` turns the
    model so its front (its +z face) looks at the street.
    """
    cursor = lo
    last_height = None
    while hi - cursor > 5.4:
        model, width, depth, height, lowest = rng.choice(catalogue)
        # keep neighbouring buildings from being the same height, so a row of
        # blocks reads as a street rather than as a wall
        for _ in range(3):
            if last_height is None or abs(height - last_height) > 1.5:
                break
            model, width, depth, height, lowest = rng.choice(catalogue)
        scale = district_height(rng, near[0], near[1])
        scale *= rng.choice([0.62, 0.72, 0.82, 0.95, 1.0, 1.12])
        frontage = width * scale
        if frontage > hi - cursor:
            scale *= (hi - cursor) / frontage
            frontage = width * scale
            if scale < 0.45:
                break
        centre = cursor + frontage / 2.0
        y = -lowest * scale
        # the model's front face is 0.55 m in front of its origin, so the
        # origin steps back from the block line by that much
        back = 0.55 * scale
        if along == "x":
            z = fixed - back if face_rot == 0 else fixed + back
            scene.place(model, centre, y, z, rot=face_rot, scale=scale)
            crowd_buildings.append((centre, fixed, frontage, height * scale))
        else:
            x = fixed - back if face_rot == 90 else fixed + back
            scene.place(model, x, y, centre, rot=face_rot, scale=scale)
            crowd_buildings.append((fixed, centre, frontage, height * scale))
        cursor += frontage
        last_height = height
        # a party wall at the seam keeps the row from showing the sky between
        # two buildings that do not quite meet
        if cursor < hi - 5.4 and rng.random() < 0.8:
            # the wall stands between the two buildings, not in the street: it
            # is centred 4 m inside the block line
            inward = 4.0 if face_rot in (180, 270) else -4.0
            if along == "x":
                scene.place(PARTY, cursor, 0.0, fixed + inward, rot=face_rot)
            else:
                scene.place(PARTY, fixed + inward, 0.0, cursor, rot=face_rot)


def blocks(scene, rng, streets_x, streets_z, catalogue, crowd_buildings):
    """Fill every block between streets, and the strips along the map edge."""
    xs = sorted(streets_x, key=lambda s: s.pos)
    zs = sorted(streets_z, key=lambda s: s.pos)
    xs_all = [None] + xs + [None]
    zs_all = [None] + zs + [None]
    built = 0
    for i in range(len(xs_all) - 1):
        for j in range(len(zs_all) - 1):
            west, east = xs_all[i], xs_all[i + 1]
            south_st, north_st = zs_all[j], zs_all[j + 1]
            left = -HALF + 0.6 if west is None else west.pos + west.half + PAVE_W
            right = HALF - 0.6 if east is None else east.pos - east.half - PAVE_W
            south = -HALF + 0.6 if south_st is None else south_st.pos + south_st.half + PAVE_W
            north = HALF - 0.6 if north_st is None else north_st.pos - north_st.half - PAVE_W
            if right - left < 12.0 or north - south < 12.0:
                continue
            if rng.random() < 0.08:
                continue                      # a yard, a car park, a square
            depth = 8.6
            mid = ((left + right) / 2.0, (south + north) / 2.0)
            # south and north rows take the corners; the two side rows start
            # clear of them
            build_row(scene, rng, catalogue, "x", south, 180, left, right, mid, crowd_buildings)
            build_row(scene, rng, catalogue, "x", north, 0, left, right, mid, crowd_buildings)
            west_face = 90 if west is None else 270
            east_face = 270 if east is None else 90
            if north - south > 2 * depth + 8.0:
                build_row(scene, rng, catalogue, "z", left, west_face, south + depth, north - depth, mid, crowd_buildings)
                build_row(scene, rng, catalogue, "z", right, east_face, south + depth, north - depth, mid, crowd_buildings)
            # the yard behind the first row is filled back to back, the way a
            # city block is: rows standing shoulder to shoulder until the
            # middle is too small to hold another one
            row = south + depth + 0.6
            flip = 0
            while row < north - depth - 9.0:
                face = 0 if flip % 2 == 0 else 180
                build_row(scene, rng, catalogue, "x", row, face, left + depth, right - depth, mid, crowd_buildings)
                row += 9.6
                flip += 1
            if row < north - depth - 1.0:
                build_row(scene, rng, catalogue, "x", north - depth - 0.6, 180, left + depth, right - depth, mid, crowd_buildings)
            built += 1
    return built


def pavement_props(scene, rng, street, crossings, bench, plants, cam):
    """A bench, a planter, a shrub: the small things that make a pavement read."""
    if True:
        if not street.avenue:
            return
        for begin, finish in runs(crossings, -HALF, HALF):
            centre = begin + 6.0
            while centre < finish - 4.0:
                side = 1.0 if rng.random() < 0.5 else -1.0
                offset = street.half + 2.9
                if near_camera(street.pos + side * offset if street.axis == "x" else centre,
                               centre if street.axis == "x" else street.pos + side * offset, cam, 10.0):
                    centre += TILE * 2.0
                    continue
                if rng.random() < 0.5:
                    if street.axis == "x":
                        scene.place(BENCH, street.pos + side * offset, PAVE_TOP, centre,
                                    rot=0 if side > 0 else 180)
                        bench.append((street.pos + side * offset, centre))
                    else:
                        scene.place(BENCH, centre, PAVE_TOP, street.pos + side * offset,
                                    rot=270 if side > 0 else 90)
                        bench.append((centre, street.pos + side * offset))
                else:
                    if street.axis == "x":
                        scene.place(SHRUB, street.pos + side * offset, PAVE_TOP, centre + 4.0,
                                    rot=rng.uniform(0, 360))
                        plants.append((street.pos + side * offset, centre + 4.0))
                    else:
                        scene.place(SHRUB, centre + 4.0, PAVE_TOP, street.pos + side * offset,
                                    rot=rng.uniform(0, 360))
                        plants.append((centre + 4.0, street.pos + side * offset))
                if rng.random() < 0.35:
                    if street.axis == "x":
                        scene.place(TRASH, street.pos + side * (street.half + 1.0), PAVE_TOP, centre + 2.0)
                    else:
                        scene.place(TRASH, centre + 2.0, PAVE_TOP, street.pos + side * (street.half + 1.0))
                centre += TILE * 2.0


def cars(scene, rng, streets_x, streets_z, parked, driving):
    """Parked cars at the kerb, a few more standing in a lane."""
    for street in streets_x + streets_z:
        for centre in [-HALF + TILE * (i + 0.5) for i in range(int(MAP / TILE))]:
            if rng.random() > 0.26:
                continue
            model, scale, lift, length = rng.choice(CARS)
            side = 1.0 if rng.random() < 0.5 else -1.0
            offset = side * (street.half - 1.05)
            heading = 0.0 if side > 0 else 180.0
            along = centre + rng.uniform(-5.0, 5.0)
            if street.axis == "x":
                scene.place(model, street.pos + offset, lift, along, rot=heading, scale=scale)
                parked.append({"model": model, "at": [round(street.pos + offset, 3), round(lift, 3), round(along, 3)],
                                "heading_deg": heading, "scale": scale})
            else:
                rot = (heading + 90.0) % 360.0
                scene.place(model, along, lift, street.pos + offset, rot=rot, scale=scale)
                parked.append({"model": model, "at": [round(along, 3), round(lift, 3), round(street.pos + offset, 3)],
                                "heading_deg": rot, "scale": scale})
    for street in streets_x + streets_z:
        for centre in [-HALF + TILE * (i + 0.5) for i in range(int(MAP / TILE))]:
            if rng.random() > 0.12:
                continue
            model, scale, lift, length = rng.choice(CARS)
            side = 1.0 if rng.random() < 0.5 else -1.0
            offset = side * LANE
            heading = 0.0 if side > 0 else 180.0
            along = centre + rng.uniform(-6.0, 6.0)
            if street.axis == "x":
                scene.place(model, street.pos + offset, lift, along, rot=heading, scale=scale)
                driving.append({"model": model, "at": [round(street.pos + offset, 3), round(lift, 3), round(along, 3)],
                                "heading_deg": heading, "scale": scale,
                                "lane": "x", "speed_mps": round(rng.uniform(5.0, 11.0), 2)})
            else:
                rot = (heading + 90.0) % 360.0
                scene.place(model, along, lift, street.pos + offset, rot=rot, scale=scale)
                driving.append({"model": model, "at": [round(along, 3), round(lift, 3), round(street.pos + offset, 3)],
                                "heading_deg": rot, "scale": scale,
                                "lane": "z", "speed_mps": round(rng.uniform(5.0, 11.0), 2)})


def crowd(rng, streets_x, streets_z, crossings_x, crossings_z):
    """Paths and people: the pavement is where a walker goes."""
    paths = []
    pedestrians = []
    for street in streets_x + streets_z:
        others = crossings_z if street.axis == "x" else crossings_x
        for begin, finish in runs(others, -HALF, HALF):
            if finish - begin < 8.0:
                continue
            for side in (-1.0, 1.0):
                offset = side * (street.half + PAVE_W / 2.0)
                if street.axis == "x":
                    a = [round(street.pos + offset, 3), 0.0, round(begin + 1.0, 3)]
                    b = [round(street.pos + offset, 3), 0.0, round(finish - 1.0, 3)]
                else:
                    a = [round(begin + 1.0, 3), 0.0, round(street.pos + offset, 3)]
                    b = [round(finish - 1.0, 3), 0.0, round(street.pos + offset, 3)]
                path_id = "%s-%s-%.0f" % (street.axis, "east" if side > 0 else "west", street.pos)
                paths.append({"id": path_id, "kind": "pedestrian", "points": [a, b],
                              "width_m": round(PAVE_W - 0.9, 2)})
                count = rng.randint(0, 2)
                for _ in range(count):
                    t = rng.uniform(0.08, 0.92)
                    at = [round(a[0] + (b[0] - a[0]) * t, 3), PAVE_TOP,
                          round(a[2] + (b[2] - a[2]) * t, 3)]
                    heading = 0.0 if street.axis == "x" else 90.0
                    if rng.random() < 0.5:
                        heading = (heading + 180.0) % 360.0
                    pedestrians.append({"model": BODY, "at": at, "heading_deg": heading,
                                        "path": path_id, "speed_mps": round(rng.uniform(1.1, 1.5), 2)})
    return paths, pedestrians


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--out", default=None)
    parser.add_argument("--crowd", default=None)
    parser.add_argument("--camera", default="street", choices=["street", "air"])
    args = parser.parse_args()

    seed = args.seed
    rng = random.Random(seed)
    scene = Scene(seed)

    streets_x = lay_axis(rng)
    streets_z = lay_axis(rng)

    avenues = [s for s in streets_x if s.avenue] or streets_x
    hero = min(avenues, key=lambda s: abs(s.pos))
    cam = (hero.pos - hero.half - 2.6, -HALF + 12.0)

    catalogue = list(BUILDINGS)
    if rng.random() < 0.7:
        catalogue.append(CORNER_SHOP)

    scene.comment("Generated by tools/make-city.py --seed %d. Do not hand-edit." % seed)
    scene.comment("%d x %d metres, origin at the middle, +z down the map." % (MAP, MAP))
    scene.comment("Streets: %d north-south, %d east-west." % (len(streets_x), len(streets_z)))
    scene.lines.append("name City %d" % seed)
    scene.lines.append("")
    scene.place(GROUND, 0.0, 0.0, 0.0)
    scene.lines.append("material.detail asphalt 6.0 0.45")
    scene.lines.append("material.tint 0.64 0.63 0.61")
    scene.lines.append("material.roughnessFloor 0.55")
    scene.lines.append("texture.maxSize 1024")
    scene.lines.append("")

    lamps, drains, bollards, bench, plants, crowd_buildings = [], [], [], [], [], []
    parked, driving = [], []

    scene.comment("Asphalt first: the two directions sit 5 mm apart so the")
    scene.comment("overlap inside a junction never fights for the same depth.")
    for street in streets_x:
        carriageway(scene, street, 0.0)
    for street in streets_z:
        carriageway(scene, street, 0.005)

    scene.lines.append("")
    scene.comment("Pavements and kerbs, broken at every crossing.")
    for street in streets_x:
        pavement(scene, street, crossings_of(streets_z))
    for street in streets_z:
        pavement(scene, street, crossings_of(streets_x))

    scene.lines.append("")
    scene.comment("Paint, kept out of the junctions.")
    for street in streets_x:
        markings(scene, street, crossings_of(streets_z), 0.021)
    for street in streets_z:
        markings(scene, street, crossings_of(streets_x), 0.026)
    for street in streets_x:
        junction_paint(scene, street, crossings_of(streets_z), 0.022)
    for street in streets_z:
        junction_paint(scene, street, crossings_of(streets_x), 0.027)

    scene.lines.append("")
    scene.comment("Lamps, drains, bollards.")
    for street in streets_x:
        street_furniture(scene, rng, street, crossings_of(streets_z), lamps, drains, bollards, cam)
    for street in streets_z:
        street_furniture(scene, rng, street, crossings_of(streets_x), lamps, drains, bollards, cam)

    scene.lines.append("")
    scene.comment("The blocks.")
    built = blocks(scene, rng, streets_x, streets_z, catalogue, crowd_buildings)

    scene.lines.append("")
    scene.comment("The small things on the pavement.")
    for street in streets_x:
        pavement_props(scene, rng, street, crossings_of(streets_z), bench, plants, cam)
    for street in streets_z:
        pavement_props(scene, rng, street, crossings_of(streets_x), bench, plants, cam)

    scene.lines.append("")
    scene.comment("Cars.")
    cars(scene, rng, streets_x, streets_z, parked, driving)

    # A camera on the pavement of the widest street, looking along it toward
    # the middle of the map, where the buildings are tallest.
    scene.lines.append("")
    if args.camera == "air":
        scene.lines.append("camera.position 0 152 108")
        scene.lines.append("camera.target 0 0 -12")
        scene.lines.append("camera.fov 52")
    else:
        scene.lines.append("camera.position %s 1.75 %s" % (num(hero.pos - hero.half - 2.6), num(-HALF + 12.0)))
        scene.lines.append("camera.target %s 6.0 %s" % (num(hero.pos - hero.half - 1.2), num(-HALF + 90.0)))
        scene.lines.append("camera.fov 58")
    scene.lines.append("light.direction 0.42 -0.52 -0.74")
    scene.lines.append("light.color 1.0 0.94 0.85")
    scene.lines.append("light.intensity 8.5")
    scene.lines.append("sky.zenith 0.12 0.26 0.62")
    scene.lines.append("sky.horizon 0.64 0.70 0.78")
    scene.lines.append("sky.ground 0.12 0.12 0.12")
    scene.lines.append("sky.fog 0.0009")
    scene.lines.append("sky.ambient 0.55")

    out = args.out or os.path.join(ROOT, "scenes", "city-%d.nawah" % seed)
    for path in (out, crowd_out if False else out):
        folder = os.path.dirname(path)
        if folder:
            os.makedirs(folder, exist_ok=True)
    crowd_out = args.crowd or os.path.join(ROOT, "scenes", "city-%d.crowd.json" % seed)
    folder = os.path.dirname(crowd_out)
    if folder:
        os.makedirs(folder, exist_ok=True)
    with open(out, "w") as handle:
        handle.write("\n".join(scene.lines) + "\n")

    paths, pedestrians = crowd(rng, streets_x, streets_z, streets_z, streets_x)
    data = {
        "generator": "tools/make-city.py",
        "seed": seed,
        "scene": os.path.relpath(out, ROOT),
        "map_m": [MAP, MAP],
        "units": "metres; origin at the map centre; +x east, +z south",
        "pavement_top_m": PAVE_TOP,
        "kerb_height_m": PAVE_TOP,
        "carriageway_half_width_m": ROAD_HALF,
        "pavement": {"inner_m": ROAD_HALF, "outer_m": round(ROAD_HALF + PAVE_W, 3)},
        "lane_centre_m": LANE,
        "paths": paths,
        "pedestrians": pedestrians,
        "cars": {"parked": parked, "driving": driving},
    }
    with open(crowd_out, "w") as handle:
        json.dump(data, handle, indent=1, sort_keys=False)
        handle.write("\n")

    print("%s: %d pieces, %d blocks, %d buildings placed"
          % (os.path.basename(out), scene.pieces, built, len(crowd_buildings)))
    print("%s: %d paths, %d pedestrians, %d parked cars, %d driving"
          % (os.path.basename(crowd_out), len(paths), len(pedestrians), len(parked), len(driving)))
    print("streets: x=%s" % [round(s.pos, 1) for s in streets_x])
    print("         z=%s" % [round(s.pos, 1) for s in streets_z])


if __name__ == "__main__":
    main()
