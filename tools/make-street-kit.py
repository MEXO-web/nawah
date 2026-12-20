#!/usr/bin/env python3
"""Generate modular street pieces at real-world dimensions, as GLB files.

The pieces are meant to be laid down and joined: each one has its origin on the
road surface at the centre of its own footprint, so placing one is a position and
a quarter turn, not a fit.

Dimensions are the ones asked for, in metres:
  road-straight-20    7.00 carriageway (2 x 3.50 lanes) x 20.00
  kerb-pavement-20    2.00 pavement, 0.15 kerb face, 20.00 long, origin at the
                      road edge with the pavement running towards +X
  junction-4way       7.00 x 7.00 carriageway square with 5.00 m corner fillets
  markings-centre-20  dashes 3.00 on, 6.00 off, 0.15 wide, laid on a 20.00 piece
  markings-zebra      0.50 stripes on 0.50 gaps across the 7.00 carriageway
  drain-manhole       0.60 x 0.60 plate, 0.008 above the road

Surfaces use the photographed sets already in the library. There is no dedicated
road-marking set in the library, so markings use a plain white material and say
so here rather than pretending otherwise.

Run from the repository root: python3 tools/make-street-kit.py
"""
import json
import math
import os
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "scenes", "street")
TEXTURE_ROOT = "../../Assets/Library/Textures"

SETS = {
    "asphalt": ("Asphalt/Asphalt022", "Asphalt022", True),
    "concrete": ("Concrete/Concrete040", "Concrete040", True),
    "metal": ("Metal/SheetMetal002", "SheetMetal002", False),
    "pavers": ("Stone/PolyHaven/stone_pavers", "stone_pavers", True),
    "brick": ("Brick/Bricks101", "Bricks101", True),
    # The surface batch the library checked, at the sizes its own handoff gives.
    "red-brick": ("Brick/PolyHaven/red_brick", "red_brick", True),
    "dark-brick": ("Brick/PolyHaven/dark_brick_wall", "dark_brick_wall", True),
    "concrete-wall": ("Concrete/PolyHaven/concrete_wall_008", "concrete_wall_008", True),
    "painted-plaster": ("Plaster/PolyHaven/painted_plaster_wall", "painted_plaster_wall", True),
    "blue-plaster": ("Plaster/PolyHaven/blue_plaster_wall", "blue_plaster_wall", True),
    "pavement": ("Pavement/PolyHaven/pavement_01", "pavement_01", True),
}

# Which file-name convention a set uses. ambientCG writes stem_1K-PNG_Color.png,
# Poly Haven writes stem_diff_4k.jpg; both are photographed sets and the kit
# should not care which site they came from.
POLYHAVEN = "polyhaven"

ROAD_WIDTH = 5.5   # half width: 11 m kerb to kerb, a two-way street with parking
PIECE_LENGTH = 20.0
PAVEMENT_WIDTH = 4.0
KERB_HEIGHT = 0.15
LANE_WIDTH = 2.6
TILE_METRES = 4.0          # one texture tile every 4 m
MARK_WIDTH = 0.15
MARK_ON = 3.0
# The dash cycle has to divide the 20 m piece exactly, or the gap at every
# join is a different size from the gaps inside the piece and the line reads as
# irregular. 3 m of paint and 7 m of gap is a 10 m cycle, two per piece.
MARK_OFF = 7.0


class Piece:
    """Collects primitives and materials for one GLB."""

    def __init__(self):
        self.primitives = []
        self.materials = []
        self._material_index = {}

    def material(self, name, set_name=None, colour=None, roughness=0.9, metallic=0.0, alpha=1.0, unlit=False,
                 specular=1.0, image=None):
        if name in self._material_index:
            return self._material_index[name]
        entry = {"name": name, "roughness": roughness, "metallic": metallic, "set": set_name,
                 "colour": colour, "alpha": alpha, "unlit": unlit, "specular": specular,
                 "image": image}
        self.materials.append(entry)
        index = len(self.materials) - 1
        self._material_index[name] = index
        return index

    def quad(self, corners, uv_scale, material, normal=(0.0, 1.0, 0.0), flip_u=False):
        """corners: four (x, y, z) in order around the face, counter-clockwise seen from the normal."""
        positions = []
        normals = []
        uvs = []
        # UVs are metres / tile size, so a texture tiles at a real size. The two
        # axes have to follow the face, not the ground: a vertical face used to
        # get u = x, v = z, which is constant along the face's own height and
        # collapsed a wall texture into stripes. Horizontal faces keep the plan
        # mapping, vertical faces run v up the wall, and a face looking along x
        # runs u along z.
        axis = max(range(3), key=lambda i: abs(normal[i]))
        u_axis, v_axis = {0: (2, 1), 1: (0, 2), 2: (0, 1)}[axis]
        us = [c[u_axis] / uv_scale for c in corners]
        if flip_u:
            # A face looking down -z is seen with world +x running to the left of
            # the image, so u = x prints its lettering back to front.
            us = [-u for u in us]
        vs = [c[v_axis] / uv_scale for c in corners]
        for corner, u, v in zip(corners, us, vs):
            positions += list(corner)
            normals += list(normal)
            uvs += [u, v]
        indices = [0, 2, 1, 0, 3, 2]
        self.primitives.append({"positions": positions, "normals": normals, "uvs": uvs,
                                "indices": indices, "material": material})

    def quad_uv(self, corners, uvs, material, normal=(0.0, 1.0, 0.0)):
        """A quad whose texture lands on it exactly once."""
        positions, normals, flat_uvs = [], [], []
        for corner, uv in zip(corners, uvs):
            positions += list(corner)
            normals += list(normal)
            flat_uvs += list(uv)
        self.primitives.append({"positions": positions, "normals": normals, "uvs": flat_uvs,
                                "indices": [0, 2, 1, 0, 3, 2], "material": material})

    def box(self, min_corner, max_corner, material, top_material=None, uv_scale=TILE_METRES):
        x0, y0, z0 = min_corner
        x1, y1, z1 = max_corner
        top = top_material if top_material is not None else material
        # Each face passes its own normal: quad() picks the UV axes from it, and
        # without it every face would be mapped as if it were the top one.
        self.quad([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], uv_scale, top, (0, 1, 0))
        self.quad([(x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (x1, y0, z0)], uv_scale, material, (0, -1, 0))
        self.quad([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], uv_scale, material, (0, 0, 1))
        self.quad([(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], uv_scale, material, (0, 0, -1))
        self.quad([(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], uv_scale, material, (-1, 0, 0))
        self.quad([(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], uv_scale, material, (1, 0, 0))

    def save(self, path):
        blob = b""
        views = []
        accessors = []
        images = []
        textures = []
        image_index = {}

        def add_view(data, target):
            nonlocal blob
            while len(blob) % 4:
                blob += b"\x00"
            views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), "target": target})
            blob += data
            return len(views) - 1

        for entry in self.materials:
            if entry.get("image"):
                # A map of its own, written next to the piece. The alpha channel
                # is the point of it: a contact shadow is a soft edge, and the
                # only way to get one without a map is a stack of nested quads
                # that bands.
                if entry["image"] not in image_index:
                    image_index[entry["image"]] = len(images)
                    images.append({"uri": entry["image"]})
                textures.append({"sampler": 0, "source": image_index[entry["image"]]})
            if entry["set"] is None:
                continue
            folder, stem, has_ao = SETS[entry["set"]]
            if "PolyHaven" in folder:
                files = [(stem + "_diff_4k.jpg", "base"), (stem + "_nor_gl_4k.png", "normal")]
                if has_ao:
                    files.append((stem + "_ao_4k.jpg", "occlusion"))
            else:
                files = [(stem + "_1K-PNG_Color.png", "base"), (stem + "_1K-PNG_NormalGL.png", "normal")]
                if has_ao:
                    files.append((stem + "_1K-PNG_AmbientOcclusion.png", "occlusion"))
            for filename, role in files:
                key = (entry["set"], role)
                if key not in image_index:
                    image_index[key] = len(images)
                    images.append({"uri": "%s/%s/%s" % (TEXTURE_ROOT, folder, filename)})
                textures.append({"sampler": 0, "source": image_index[key]})

        primitives = []
        for entry in self.primitives:
            pv = add_view(struct.pack("<%df" % len(entry["positions"]), *entry["positions"]), 34962)
            nv = add_view(struct.pack("<%df" % len(entry["normals"]), *entry["normals"]), 34962)
            uv = add_view(struct.pack("<%df" % len(entry["uvs"]), *entry["uvs"]), 34962)
            iv = add_view(struct.pack("<%dH" % len(entry["indices"]), *entry["indices"]), 34963)
            base = len(accessors)
            xs = entry["positions"][0::3]
            ys = entry["positions"][1::3]
            zs = entry["positions"][2::3]
            accessors += [
                {"bufferView": pv, "componentType": 5126, "count": len(xs), "type": "VEC3",
                 "min": [min(xs), min(ys), min(zs)], "max": [max(xs), max(ys), max(zs)]},
                {"bufferView": nv, "componentType": 5126, "count": len(xs), "type": "VEC3"},
                {"bufferView": uv, "componentType": 5126, "count": len(xs), "type": "VEC2"},
                {"bufferView": iv, "componentType": 5123, "count": len(entry["indices"]), "type": "SCALAR"},
            ]
            primitives.append({"attributes": {"POSITION": base, "NORMAL": base + 1, "TEXCOORD_0": base + 2},
                               "indices": base + 3, "material": entry["material"]})

        materials = []
        texture_cursor = 0
        for entry in self.materials:
            pbr = {"metallicFactor": entry["metallic"], "roughnessFactor": entry["roughness"]}
            material = {"name": entry["name"], "pbrMetallicRoughness": pbr}
            if entry["set"] is not None:
                # A colour on a textured material is a paint coat: the factor
                # multiplies the photographed map rather than replacing it.
                if entry["colour"] is not None:
                    # A paint coat: rgb only, alpha stays 1 so a tinted map is
                    # not silently made translucent.
                    pbr["baseColorFactor"] = list(entry["colour"][:3]) + [1.0]
                pbr["baseColorTexture"] = {"index": texture_cursor}
                texture_cursor += 1
                material["normalTexture"] = {"index": texture_cursor, "scale": 1.0}
                texture_cursor += 1
                if SETS[entry["set"]][2]:
                    material["occlusionTexture"] = {"index": texture_cursor, "strength": 1.0}
                    texture_cursor += 1
            elif entry.get("image"):
                # Colour from the factor, coverage from the map's alpha.
                if entry["colour"] is not None:
                    pbr["baseColorFactor"] = list(entry["colour"][:3]) + [1.0]
                pbr["baseColorTexture"] = {"index": texture_cursor}
                texture_cursor += 1
                material["alphaMode"] = "BLEND"
            elif entry["colour"] is not None:
                # glTF wants exactly four components here. Appending alpha to a
                # four-component colour made a five-component factor, which the
                # loader reads as alpha 1.0 - so every translucent pane came out
                # opaque and nothing behind it was ever drawn.
                pbr["baseColorFactor"] = list(entry["colour"][:3]) + [entry.get("alpha", 1.0)]
            # Glass is drawn see-through: the pane keeps its reflection and the
            # room behind it is what a window shows, not a black rectangle.
            if entry.get("alpha", 1.0) < 1.0:
                material["alphaMode"] = "BLEND"
            # KHR_materials_unlit: the surface carries its own light. A shop
            # interior seen through a pane is lit by its own fittings, and no
            # amount of sky ambient in an enclosed room will ever say that.
            if entry.get("unlit"):
                material["extensions"] = {"KHR_materials_unlit": {}}
            # A surface that reflects less than its surroundings. Glass is the
            # reason this exists: a flat pane at a grazing angle reflects the
            # sky back as a bright wash and stops reading as a window.
            if entry.get("specular", 1.0) != 1.0:
                material["extras"] = {"specularScale": entry["specular"]}
            materials.append(material)

        document = {
            "asset": {"version": "2.0", "generator": "nawah street kit"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": os.path.basename(path)}],
            "meshes": [{"primitives": primitives}],
            "accessors": accessors,
            "bufferViews": views,
            "buffers": [{"byteLength": len(blob)}],
            "materials": materials,
        }
        if images:
            document["images"] = images
            document["textures"] = textures
            document["samplers"] = [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}]

        json_chunk = json.dumps(document, separators=(",", ":")).encode("utf-8")
        while len(json_chunk) % 4:
            json_chunk += b" "
        while len(blob) % 4:
            blob += b"\x00"
        total = 12 + 8 + len(json_chunk) + 8 + len(blob)
        out = struct.pack("<III", 0x46546C67, 2, total)
        out += struct.pack("<II", len(json_chunk), 0x4E4F534A) + json_chunk
        out += struct.pack("<II", len(blob), 0x004E4942) + blob
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as handle:
            handle.write(out)
        return path


def road_straight():
    piece = Piece()
    asphalt = piece.material("asphalt", "asphalt", roughness=0.92)
    half = ROAD_WIDTH * 0.5
    z0, z1 = -PIECE_LENGTH * 0.5, PIECE_LENGTH * 0.5
    piece.quad([(-half, 0.0, z0), (half, 0.0, z0), (half, 0.0, z1), (-half, 0.0, z1)], TILE_METRES, asphalt)
    return piece.save(os.path.join(OUT_DIR, "road-straight-20.glb"))


def kerb_pavement(length=PIECE_LENGTH, name="kerb-pavement-20.glb"):
    """Kerb stone, pavement, and the joints that stop it reading as a grey band.

    The kerb is its own stone with its own material, set five millimetres proud
    of the pavement behind it, so its top edge catches the light and its face
    reads as a vertical plane rather than as the side of a slab. The pavement is
    scored with transverse joints every 1.5 m plus one longitudinal joint, which
    is what a poured concrete sidewalk actually has.
    """
    piece = Piece()
    # An American sidewalk is poured concrete, not paving stones: the same
    # photographed concrete set as the kerb face, cooled and greyed with a paint
    # coat so it does not come out warm, tiled at a metre like a slab.
    concrete = piece.material("concrete", "concrete", roughness=0.9)
    # The photographed concrete is warm; American sidewalk concrete is a cool
    # grey, so the tint pulls the hue back towards blue-grey.
    # Painted rather than photographed: see tools/make-pavement-texture.py. The
    # photographed concrete is a flat field with a grid on it, and the pavement is
    # the largest surface in every frame of this street.
    top = piece.material("pavement-top", None, colour=[0.235, 0.255, 0.28, 1.0], roughness=0.90,
                         image="tex/pavement.png")
    kerb = piece.material("kerb-stone", "concrete", colour=[0.66, 0.66, 0.64, 1.0], roughness=0.62)
    # A scored joint is a groove, so it is near-black: at this sun intensity a
    # mid grey reads as a light line, which looks drawn rather than cut.
    joint = piece.material("pavement-joint", None, colour=[0.085, 0.085, 0.090, 1.0], roughness=0.95)
    z0, z1 = -length * 0.5, length * 0.5
    kerb_width = 0.16
    # Origin at the road edge: the kerb face is the step at x = 0.
    # The map tiles at 1.5 m, the same rhythm as the scored joints. Measured,
    # Concrete040 carries no slab line of its own: its row and column means are
    # flat across the whole tile and the only structure is the first and last
    # two pixels, about 40% darker, which is 3 mm of a 1.5 m tile. Because the
    # tiling starts at the same origin as the joints, that edge falls inside the
    # scored groove rather than beside it, which is why the two never fight.
    piece.box((kerb_width, 0.0, z0), (PAVEMENT_WIDTH - kerb_width, KERB_HEIGHT, z1), concrete,
              top_material=top, uv_scale=TILE_METRES)
    piece.box((0.0, 0.0, z0), (kerb_width, KERB_HEIGHT + 0.005, z1), kerb, top_material=kerb, uv_scale=1.0)
    # No scored joints as geometry any more. They were laid as strips of a
    # near-black material, which under this sun renders *lighter* than the
    # pavement beside them - 0.085 albedo still comes back brighter than a 0.30
    # tint on a concrete map - so for as long as they existed the pavement read
    # as a pale table top with a grid drawn on it. The joints are in the
    # texture now, at the same metre rhythm, and a groove in a texture is a
    # groove.
    return piece.save(os.path.join(OUT_DIR, name))


def junction():
    piece = Piece()
    asphalt = piece.material("asphalt", "asphalt", roughness=0.92)
    concrete = piece.material("concrete", "concrete", roughness=0.9)
    half = ROAD_WIDTH * 0.5
    # The carriageway square where the two roads cross.
    piece.quad([(-half, 0.0, -half), (half, 0.0, -half), (half, 0.0, half), (-half, 0.0, half)], TILE_METRES, asphalt)
    # Four corner fillets: a quarter ring of pavement, inner radius 5 m, which is
    # the corner radius the geometry uses.
    inner = 5.0
    outer = inner + PAVEMENT_WIDTH
    segments = 12
    for corner in range(4):
        for step in range(segments):
            a0 = (math.pi * 0.5) * (step / segments)
            a1 = (math.pi * 0.5) * ((step + 1) / segments)
            for radius_pair in ((inner, outer),):
                r0, r1 = radius_pair
                def point(radius, angle):
                    dx = math.cos(angle) * radius
                    dz = math.sin(angle) * radius
                    sx = 1.0 if corner in (0, 1) else -1.0
                    sz = 1.0 if corner in (0, 3) else -1.0
                    return (dx * sx, KERB_HEIGHT, dz * sz)
                piece.quad([point(r0, a0), point(r1, a0), point(r1, a1), point(r0, a1)], TILE_METRES, concrete)
    return piece.save(os.path.join(OUT_DIR, "junction-4way.glb"))


def centre_markings(length=PIECE_LENGTH, name="markings-centre-20.glb"):
    piece = Piece()
    white = piece.material("marking-white", None, colour=(0.86, 0.86, 0.83), roughness=0.65)
    z = -length * 0.5
    y = 0.006
    half = MARK_WIDTH * 0.5
    while z < length * 0.5:
        end = min(z + MARK_ON, length * 0.5)
        if end > z:
            piece.quad([(-half, y, z), (half, y, z), (half, y, end), (-half, y, end)], TILE_METRES, white)
        z += MARK_ON + MARK_OFF
    return piece.save(os.path.join(OUT_DIR, name))


def edge_markings(length=PIECE_LENGTH, name="markings-edge-20.glb"):
    """The solid line that separates the parking lane from the travel lane.

    It runs the full length of the piece with no gap, because that is what the
    line does on a real street: the dash cycle belongs to the centre line only.
    """
    piece = Piece()
    white = piece.material("marking-white", None, colour=(0.86, 0.86, 0.83), roughness=0.65)
    half = MARK_WIDTH * 0.5
    y = 0.006
    z0, z1 = -length * 0.5, length * 0.5
    piece.quad([(-half, y, z0), (half, y, z0), (half, y, z1), (-half, y, z1)], TILE_METRES, white)
    return piece.save(os.path.join(OUT_DIR, name))


def zebra():
    piece = Piece()
    white = piece.material("marking-white", None, colour=(0.88, 0.88, 0.85), roughness=0.6)
    y = 0.006
    stripe = 0.5
    depth = 3.0
    half = ROAD_WIDTH * 0.5
    x = -half + stripe * 0.5
    while x < half:
        piece.quad([(x - stripe * 0.5, y, -depth * 0.5), (x + stripe * 0.5, y, -depth * 0.5),
                    (x + stripe * 0.5, y, depth * 0.5), (x - stripe * 0.5, y, depth * 0.5)], TILE_METRES, white)
        x += stripe * 2.0
    return piece.save(os.path.join(OUT_DIR, "markings-zebra.glb"))


def stop_bar():
    """The solid bar a car stops behind at the stop line, across the carriageway."""
    piece = Piece()
    white = piece.material("marking-white", None, colour=(0.88, 0.88, 0.85), roughness=0.6)
    y = 0.006
    depth = 0.45
    half = ROAD_WIDTH * 0.5
    piece.quad([(-half, y, -depth * 0.5), (half, y, -depth * 0.5),
                (half, y, depth * 0.5), (-half, y, depth * 0.5)], TILE_METRES, white)
    return piece.save(os.path.join(OUT_DIR, "stop-bar-11.glb"))


def drain():
    """A drain is a hole with a cover in it, not a plate on the road.

    The cover sits below the road surface inside a cast-iron frame, with four
    recess walls down to it, so there is a shadow line at the edge and the cover
    catches light differently from the asphalt around it.
    """
    piece = Piece()
    # Cast iron in a gutter is near-black and matte. The sheet-metal map is a
    # bright galvanised finish and read as white paint, so this is a flat dark
    # iron instead, with the frame geometry doing the work.
    iron = piece.material("cast-iron", None, colour=[0.030, 0.028, 0.026, 1.0], roughness=0.80)
    dark = piece.material("drain-dark", None, colour=[0.02, 0.02, 0.022, 1.0], roughness=1.0)
    outer = 0.30
    inner = 0.24
    road = 0.0
    # The road is a plane with no hole in it, so the recess is built up rather
    # than cut down: a rim stands 20 mm proud of the asphalt and the cover sits
    # just above the surface inside it, with dark walls between the two.
    rim = 0.020
    cover = 0.004

    piece.quad([(-outer, rim, -outer), (outer, rim, -outer), (outer, rim, -inner), (-outer, rim, -inner)], 0.3, iron)
    piece.quad([(-outer, rim, inner), (outer, rim, inner), (outer, rim, outer), (-outer, rim, outer)], 0.3, iron)
    piece.quad([(-outer, rim, -inner), (-inner, rim, -inner), (-inner, rim, inner), (-outer, rim, inner)], 0.3, iron)
    piece.quad([(inner, rim, -inner), (outer, rim, -inner), (outer, rim, inner), (inner, rim, inner)], 0.3, iron)

    # Outer face of the rim, so it has a visible edge from the side.
    piece.quad([(-outer, road, -outer), (-outer, road, outer), (-outer, rim, outer), (-outer, rim, -outer)], 0.3, iron)
    piece.quad([(outer, road, -outer), (outer, road, outer), (outer, rim, outer), (outer, rim, -outer)], 0.3, iron)
    piece.quad([(-outer, road, -outer), (outer, road, -outer), (outer, rim, -outer), (-outer, rim, -outer)], 0.3, iron)
    piece.quad([(-outer, road, outer), (outer, road, outer), (outer, rim, outer), (-outer, rim, outer)], 0.3, iron)

    # The shadow line: the inner walls of the rim, from the rim down to the cover.
    piece.quad([(-inner, cover, -inner), (-inner, rim, -inner), (-inner, rim, inner), (-inner, cover, inner)], 0.3, dark)
    piece.quad([(inner, cover, -inner), (inner, rim, -inner), (inner, rim, inner), (inner, cover, inner)], 0.3, dark)
    piece.quad([(-inner, cover, -inner), (-inner, rim, -inner), (inner, rim, -inner), (inner, cover, -inner)], 0.3, dark)
    piece.quad([(-inner, cover, inner), (-inner, rim, inner), (inner, rim, inner), (inner, cover, inner)], 0.3, dark)

    piece.quad([(-inner, cover, -inner), (inner, cover, -inner), (inner, cover, inner), (-inner, cover, inner)], 0.3, iron)

    return piece.save(os.path.join(OUT_DIR, "drain-manhole.glb"))


def _ring(piece, material, y0, y1, r0, r1, sides=8, uv=1.0, rot=None):
    """One tapered section of an octagonal column.

    Eight faces instead of four, because a square section with one flat colour
    is a stripe drawn on the frame at three metres and an octagon is a column:
    the sun lands on two or three of its faces and the rest fall away, which is
    the highlight and the dark edge a round steel pole has. The taper does the
    same for the silhouette - a straight edge and a slanted one.
    """
    if rot is None:
        rot = math.pi / sides
    step = 2.0 * math.pi / sides
    for i in range(sides):
        a0 = rot + i * step
        a1 = a0 + step
        p0 = (r0 * math.cos(a0), r0 * math.sin(a0))
        p1 = (r0 * math.cos(a1), r0 * math.sin(a1))
        q0 = (r1 * math.cos(a0), r1 * math.sin(a0))
        q1 = (r1 * math.cos(a1), r1 * math.sin(a1))
        piece.quad([(p1[0], y0, p1[1]), (p0[0], y0, p0[1]),
                    (q0[0], y1, q0[1]), (q1[0], y1, q1[1])], uv, material)


def american_lamp():
    """An American street light: a tapered steel pole with a cast base, a
    single cobra arm and a shoebox head, not a Victorian lantern. That
    difference is what country the street reads as."""
    piece = Piece()
    # Painted steel, not a flat colour: enough metal to hold a highlight down
    # one edge and enough roughness that it is paint over steel.
    # Painted steel is a mid-dark value with a bright edge, not a light value
    # with a slightly brighter edge: at 0.45 metallic the sky reflection alone
    # took the column up to the value of the plaster behind it and it vanished
    # into the wall. Paint is a dielectric, so the metal factor comes down and
    # the sun does the highlight on the two faces that face it.
    paint = piece.material("lamp-paint", None, colour=[0.028, 0.040, 0.033, 1.0], roughness=0.30, metallic=0.12)
    # The base is cast and painted a shade darker, so the joint reads as a joint.
    base = piece.material("lamp-base", None, colour=[0.020, 0.028, 0.023, 1.0], roughness=0.55, metallic=0.10)
    glass = piece.material("lamp-glass", None, colour=[0.90, 0.86, 0.72, 1.0], roughness=0.30)
    door = piece.material("lamp-door", None, colour=[0.022, 0.030, 0.026, 1.0], roughness=0.55, metallic=0.35)
    height = 8.4
    # Flange on the pavement, a chamfer, the cast base, a collar, the shaft.
    _ring(piece, base, 0.000, 0.045, 0.30, 0.30, uv=0.4)
    _ring(piece, base, 0.045, 0.075, 0.30, 0.26, uv=0.4)
    _ring(piece, base, 0.075, 0.300, 0.26, 0.215, uv=0.6)
    _ring(piece, base, 0.300, 0.560, 0.215, 0.185, uv=0.6)
    _ring(piece, base, 0.560, 0.640, 0.185, 0.150, uv=0.6)
    _ring(piece, paint, 0.640, 0.700, 0.150, 0.132, uv=0.8)
    _ring(piece, paint, 0.700, 4.600, 0.132, 0.098, uv=2.0)
    _ring(piece, paint, 4.600, height, 0.098, 0.074, uv=2.0)
    _ring(piece, paint, height, height + 0.14, 0.074, 0.060, uv=0.6)
    # The handhole: the plate every one of these has at hip height. Two quads
    # just proud of the shaft, a dark one inset, so the column has a seam.
    piece.quad([(0.128, 0.86, -0.075), (0.128, 0.86, 0.075), (0.128, 1.16, 0.070), (0.128, 1.16, -0.070)], 0.3, door)
    piece.quad([(0.126, 0.90, -0.048), (0.126, 0.90, 0.048), (0.126, 1.12, 0.044), (0.126, 1.12, -0.044)], 0.3, base)
    # The arm and the head.
    piece.box((-0.055, height + 0.06, 0.0), (0.055, height + 0.18, 1.10), paint, uv_scale=1.0)
    piece.box((-0.055, height - 0.02, 1.10), (0.055, height + 0.18, 2.10), paint, uv_scale=1.0)
    piece.box((-0.19, height - 0.14, 1.85), (0.19, height + 0.04, 2.75), paint, uv_scale=1.0)
    piece.box((-0.16, height - 0.18, 1.90), (0.16, height - 0.14, 2.70), glass, uv_scale=1.0)
    return piece.save(os.path.join(OUT_DIR, "lamp-american.glb"))


def contact_shadow():
    """The soft dark a car puts on the road under it.

    A car with nothing under its tyres floats: the eye reads the gap between the
    rubber and the asphalt as air, however good the car is. This is a quad with
    a soft-edged alpha map, placed at road level under each vehicle. It has to
    be a lit material rather than an unlit one, because the unlit path writes
    alpha 1.0 and an unlit shadow would be an opaque black rectangle.
    """
    piece = Piece()
    shadow = piece.material("contact-shadow", None, colour=[0.030, 0.030, 0.034, 1.0],
                            roughness=1.0, image="tex/contact-shadow.png")
    # Bigger than the car, not the same size as it. The strong middle of the
    # gradient has to fall under the tyres and still be strong where it shows
    # past the body, or the only part anyone sees is the tail.
    w, d, y = 3.40, 6.60, 0.004
    corners = [(-w * 0.5, y, -d * 0.5), (w * 0.5, y, -d * 0.5), (w * 0.5, y, d * 0.5), (-w * 0.5, y, d * 0.5)]
    uvs = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
    positions, normals, uv = [], [], []
    for corner, t in zip(corners, uvs):
        positions += list(corner)
        normals += [0.0, 1.0, 0.0]
        uv += list(t)
    piece.primitives.append({"positions": positions, "normals": normals, "uvs": uv,
                             "indices": [0, 2, 1, 0, 3, 2], "material": shadow})
    return piece.save(os.path.join(OUT_DIR, "contact-shadow.glb"))



def surface_patch(name, width, depth, colour, alpha_softness=1.0):
    """A patch of something laid on a pavement: a repair, a stain, a spill.

    The pavement is the largest surface in every frame and a texture cannot
    carry a mark that reads, because at a grazing angle the sampler averages
    whatever is under a pixel along the view. A patch is geometry, so it is the
    same size on screen however far away it is, and its edge is an alpha map so
    it has no cut-out silhouette.
    """
    piece = Piece()
    material = piece.material("patch", None, colour=colour, roughness=0.95,
                              image="tex/soft-rect.png")
    w, d, y = width * 0.5, depth * 0.5, 0.008
    corners = [(-w, y, -d), (w, y, -d), (w, y, d), (-w, y, d)]
    uvs = [(0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)]
    positions, normals, uv = [], [], []
    for corner, t in zip(corners, uvs):
        positions += list(corner)
        normals += [0.0, 1.0, 0.0]
        uv += list(t)
    piece.primitives.append({"positions": positions, "normals": normals, "uvs": uv,
                             "indices": [0, 2, 1, 0, 3, 2], "material": material})
    return piece.save(os.path.join(OUT_DIR, name))


def blade_sign(name="blade-sign.glb"):
    """A projecting sign: the kind that makes a street read at an angle.

    A fascia sign faces straight out and is seen edge-on from anywhere but in
    front of it. A blade hangs off the wall perpendicular to it, so it faces down
    the street and is the one piece of lettering a camera at eye level can read
    from a distance. The board runs out from the wall into the street, both its
    faces carry the name, and the origin is at the wall so placing one is a
    position and a turn.
    """
    piece = Piece()
    face = piece.material("blade", None, colour=[1.0, 1.0, 1.0, 1.0], roughness=0.72,
                          image="tex/sign-blade.png")
    face_back = piece.material("blade-back", None, colour=[1.0, 1.0, 1.0, 1.0], roughness=0.72,
                               image="tex/sign-blade-back.png")
    bracket = piece.material("blade-bracket", None, colour=[0.045, 0.045, 0.050, 1.0],
                             roughness=0.55, metallic=0.7)
    reach, height, thick = 1.05, 1.70, 0.06
    y0, y1 = 2.80, 2.80 + height
    # The board projects from the wall at x = 0 out to x = -reach, so its faces
    # look down the street in both directions.
    piece.quad_uv([(0.0, y0, 0.0), (-reach, y0, 0.0), (-reach, y1, 0.0), (0.0, y1, 0.0)],
                  [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)], face, (0, 0, -1))
    piece.quad_uv([(-reach, y0, thick), (0.0, y0, thick), (0.0, y1, thick), (-reach, y1, thick)],
                  [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)], face_back, (0, 0, 1))
    # The edges of the board, so it is a board and not two sheets of paper.
    piece.quad([(-reach, y0, 0.0), (-reach, y0, thick), (-reach, y1, thick), (-reach, y1, 0.0)], 1.0, bracket, (-1, 0, 0))
    piece.quad([(0.0, y1, 0.0), (-reach, y1, 0.0), (-reach, y1, thick), (0.0, y1, thick)], 1.0, bracket, (0, 1, 0))
    piece.quad([(0.0, y0, 0.0), (-reach, y0, 0.0), (-reach, y0, thick), (0.0, y0, thick)], 1.0, bracket, (0, -1, 0))
    # The bracket back into the wall.
    piece.box((0.0, y1 - 0.12, -0.10), (0.05, y1 - 0.02, 0.16), bracket, uv_scale=1.0)
    piece.box((0.0, y1 - 0.12, thick - 0.16), (0.05, y1 - 0.02, thick + 0.10), bracket, uv_scale=1.0)
    return piece.save(os.path.join(OUT_DIR, name))


def street_plate(name="street-plate.glb"):
    """The green plate on the corner: the one piece of writing on a street that
    tells you where you are."""
    piece = Piece()
    plate = piece.material("street-plate", None, colour=[1.0, 1.0, 1.0, 1.0], roughness=0.6,
                           image="tex/street-plate.png")
    w, h = 1.15, 0.30
    piece.quad_uv([(-w * 0.5, 0.0, 0.0), (w * 0.5, 0.0, 0.0), (w * 0.5, h, 0.0), (-w * 0.5, h, 0.0)],
                  [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)], plate, (0, 0, 1))
    return piece.save(os.path.join(OUT_DIR, name))


def _post(piece, material, x, z, r0, r1, y0, y1, sides=8, uv=0.6):
    """A tapered octagonal post standing at (x, z). Every piece of street
    furniture here is a post with something on top of it, which is what these
    things are."""
    step = 2.0 * math.pi / sides
    rot = math.pi / sides
    for i in range(sides):
        a0 = rot + i * step
        a1 = a0 + step
        p0 = (x + r0 * math.cos(a0), z + r0 * math.sin(a0))
        p1 = (x + r0 * math.cos(a1), z + r0 * math.sin(a1))
        q0 = (x + r1 * math.cos(a0), z + r1 * math.sin(a0))
        q1 = (x + r1 * math.cos(a1), z + r1 * math.sin(a1))
        piece.quad([(p1[0], y0, p1[1]), (p0[0], y0, p0[1]),
                    (q0[0], y1, q0[1]), (q1[0], y1, q1[1])], uv, material)


def furniture():
    """The small things a pavement has that carry a person's scale.

    All of it is posts, boxes and rings, and none of it is a figure. A posed
    human in a scene where nothing else moves is fine in a still and wrong the
    moment it is playable, and a badly made figure at street scale is the worst
    thing in any frame. A meter, a bin, a bollard and a rack carry the same
    information about how big a person is, honestly, because they are the size
    a person is.

    Every dimension here is the real one: a US parking meter head sits at
    1.25 m, a bollard is 0.9 m, a bike rack hoop is 0.85 m, a newspaper box is
    1.07 m to the top of the door. They are what makes the pavement read at the
    right height.
    """
    written = []

    # Parking meter: a slim post with a head on top, and a coin slot face.
    piece = Piece()
    steel = piece.material("meter-steel", None, colour=[0.055, 0.058, 0.062, 1.0], roughness=0.45, metallic=0.35)
    head = piece.material("meter-head", None, colour=[0.075, 0.080, 0.085, 1.0], roughness=0.42, metallic=0.30)
    face = piece.material("meter-face", None, colour=[0.30, 0.32, 0.34, 1.0], roughness=0.30, metallic=0.20)
    _post(piece, steel, 0.0, 0.0, 0.045, 0.045, 0.0, 1.02, uv=0.3)
    piece.box((-0.10, 1.02, -0.07), (0.10, 1.30, 0.07), head, uv_scale=0.4)
    piece.box((-0.075, 1.05, 0.07), (0.075, 1.24, 0.085), face, uv_scale=0.3)
    written.append(piece.save(os.path.join(OUT_DIR, "parking-meter.glb")))

    # Litter bin: a drum with a rim, a slot band and a domed lid.
    piece = Piece()
    paint = piece.material("bin-paint", None, colour=[0.045, 0.062, 0.048, 1.0], roughness=0.50, metallic=0.15)
    trim = piece.material("bin-trim", None, colour=[0.085, 0.090, 0.095, 1.0], roughness=0.40, metallic=0.30)
    _post(piece, paint, 0.0, 0.0, 0.23, 0.21, 0.0, 0.86, sides=12, uv=0.6)
    _post(piece, trim, 0.0, 0.0, 0.235, 0.235, 0.74, 0.82, sides=12, uv=0.6)
    _post(piece, trim, 0.0, 0.0, 0.235, 0.215, 0.86, 0.93, sides=12, uv=0.6)
    _post(piece, trim, 0.0, 0.0, 0.10, 0.02, 0.93, 0.97, sides=12, uv=0.6)
    written.append(piece.save(os.path.join(OUT_DIR, "litter-bin.glb")))

    # Bollard: 0.9 m, domed top, one reflective band, which is what stops it
    # being a post and makes it read as a bollard.
    piece = Piece()
    iron = piece.material("bollard-iron", None, colour=[0.040, 0.042, 0.045, 1.0], roughness=0.55, metallic=0.20)
    band = piece.material("bollard-band", None, colour=[0.55, 0.55, 0.52, 1.0], roughness=0.35, metallic=0.10)
    _post(piece, iron, 0.0, 0.0, 0.085, 0.075, 0.0, 0.80, sides=10, uv=0.4)
    _post(piece, band, 0.0, 0.0, 0.077, 0.077, 0.80, 0.855, sides=10, uv=0.4)
    _post(piece, iron, 0.0, 0.0, 0.075, 0.030, 0.855, 0.905, sides=10, uv=0.4)
    written.append(piece.save(os.path.join(OUT_DIR, "bollard.glb")))

    # Bike rack: an inverted hoop, 0.75 m wide and 0.85 m tall, in 48 mm tube.
    piece = Piece()
    tube = piece.material("rack-tube", None, colour=[0.35, 0.36, 0.37, 1.0], roughness=0.35, metallic=0.55)
    for x in (-0.375, 0.375):
        _post(piece, tube, x, 0.0, 0.024, 0.024, 0.0, 0.80, uv=0.2)
    piece.box((-0.399, 0.80, -0.024), (0.399, 0.848, 0.024), tube, uv_scale=0.2)
    written.append(piece.save(os.path.join(OUT_DIR, "bike-rack.glb")))

    # Newspaper box: a box on four short legs with a door, a window and a
    # coin box. 1.07 m to the top, which is the number that matters.
    piece = Piece()
    body = piece.material("news-body", None, colour=[0.055, 0.105, 0.185, 1.0], roughness=0.45, metallic=0.20)
    glass = piece.material("news-glass", None, colour=[0.16, 0.18, 0.20, 1.0], roughness=0.20, metallic=0.10)
    leg = piece.material("news-leg", None, colour=[0.035, 0.035, 0.038, 1.0], roughness=0.60, metallic=0.15)
    for lx in (-0.19, 0.19):
        for lz in (-0.15, 0.15):
            piece.box((lx - 0.018, 0.0, lz - 0.018), (lx + 0.018, 0.12, lz + 0.018), leg, uv_scale=0.2)
    piece.box((-0.225, 0.12, -0.19), (0.225, 1.00, 0.19), body, uv_scale=0.5)
    piece.box((-0.225, 1.00, -0.19), (0.225, 1.07, 0.19), body, uv_scale=0.5)
    piece.box((-0.155, 0.62, 0.19), (0.155, 0.92, 0.205), glass, uv_scale=0.3)
    written.append(piece.save(os.path.join(OUT_DIR, "news-box.glb")))

    # Signpost: a pole with a parking plate and a street blade on it.
    piece = Piece()
    pole = piece.material("sign-pole", None, colour=[0.30, 0.31, 0.32, 1.0], roughness=0.38, metallic=0.55)
    plate = piece.material("sign-plate", None, colour=[0.62, 0.63, 0.60, 1.0], roughness=0.40, metallic=0.15)
    plate2 = piece.material("sign-plate-2", None, colour=[0.055, 0.115, 0.28, 1.0], roughness=0.40, metallic=0.15)
    _post(piece, pole, 0.0, 0.0, 0.030, 0.030, 0.0, 2.85, uv=0.3)
    piece.box((-0.15, 2.10, -0.012), (0.15, 2.52, 0.012), plate, uv_scale=0.3)
    piece.box((-0.15, 2.52, -0.012), (0.15, 2.66, 0.012), plate, uv_scale=0.3)
    piece.box((-0.38, 2.70, -0.010), (0.38, 2.88, 0.010), plate2, uv_scale=0.3)
    written.append(piece.save(os.path.join(OUT_DIR, "signpost.glb")))

    return written


def party_wall(height=12.0, name="party-wall.glb"):
    """A plain brick party wall: the end of a terrace, so a cut end of a scan or
    a row of buildings reads as a wall instead of a shell."""
    piece = Piece()
    brick = piece.material("brick", "brick", roughness=0.85)
    piece.box((-0.18, 0.0, -4.0), (0.18, height, 4.0), brick, uv_scale=1.0)
    return piece.save(os.path.join(OUT_DIR, name))


def scene():
    lines = [
        "# A short street laid out from the generated pieces in scenes/street.",
        "# Every piece has its origin on the road surface at the centre of its",
        "# footprint, so a placement is a position and a quarter turn.",
        "name Street Kit",
        "",
    ]
    # Three 20 m segments, joined end to end along +Z.
    for index in range(2):
        z = index * PIECE_LENGTH + PIECE_LENGTH * 0.5
        lines.append("model scenes/street/road-straight-20.glb at 0 0 %g" % z)
        lines.append("model scenes/street/markings-centre-20.glb at 0 0 %g" % z)
        lines.append("model scenes/street/markings-edge-20.glb at %g 0 %g" % (LANE_WIDTH, z))
        lines.append("model scenes/street/markings-edge-20.glb at %g 0 %g" % (-LANE_WIDTH, z))
        lines.append("model scenes/street/kerb-pavement-20.glb at %g 0 %g" % (ROAD_WIDTH * 0.5, z))
        lines.append("model scenes/street/kerb-pavement-20.glb at %g 0 %g rot 180" % (-ROAD_WIDTH * 0.5, z))
    lines.append("")
    lines.append("model scenes/street/junction-4way.glb at 0 0 %g" % (2 * PIECE_LENGTH + 3.5))
    lines.append("model scenes/street/markings-zebra.glb at 0 0 7.0")
    lines.append("model scenes/street/drain-manhole.glb at 2.4 0 9.0")
    lines.append("")
    lines.append("camera.position 0.9 1.65 -3.0")
    lines.append("camera.target 0 0.7 18")
    lines.append("camera.fov 58")
    lines.append("")
    lines.append("environment Assets/Library/HDRIs/urban_street_01_2k.hdr")
    lines.append("environment.intensity 0.75")
    lines.append("light.direction 0.35 -0.55 -0.76")
    lines.append("light.color 1.0 0.95 0.87")
    lines.append("light.intensity 3.2")
    lines.append("sky.zenith 0.05 0.14 0.38")
    lines.append("sky.horizon 0.45 0.55 0.66")
    lines.append("sky.ground 0.10 0.10 0.10")
    lines.append("sky.fog 0.0011")
    path = os.path.join(ROOT, "scenes", "street-kit.nawah")
    with open(path, "w") as handle:
        handle.write("\n".join(lines) + "\n")
    return path


if __name__ == "__main__":
    blade_sign()
    street_plate()
    surface_patch("pavement-repair.glb", 1.90, 1.30, [0.150, 0.155, 0.160, 1.0])
    surface_patch("pavement-stain.glb", 1.30, 0.95, [0.070, 0.066, 0.060, 1.0])

    for maker in (road_straight, kerb_pavement,
                  lambda: kerb_pavement(11.0, "kerb-pavement-11.glb"),
                  lambda: kerb_pavement(14.0, "kerb-pavement-14.glb"),
                  junction, centre_markings,
                  lambda: centre_markings(11.0, "markings-centre-11.glb"),
                  lambda: centre_markings(14.0, "markings-centre-14.glb"),
                  edge_markings,
                  lambda: edge_markings(11.0, "markings-edge-11.glb"),
                  lambda: edge_markings(14.0, "markings-edge-14.glb"),
                  zebra, stop_bar, drain, american_lamp, contact_shadow, party_wall,
                  lambda: party_wall(4.2, "party-wall-4.glb")):
        print("wrote", os.path.relpath(maker(), ROOT))
    for path in furniture():
        print("wrote", os.path.relpath(path, ROOT))
    print("wrote", os.path.relpath(scene(), ROOT))
