"""Builds the facade kit: a street of individual buildings, each a solid block
of wall with real openings cut through it and real photographed material maps.

Two rules drive the shape of this file:

  * One primitive per material per building. The earlier version emitted one
    primitive per quad, eleven per bay-storey, and the renderer drew a
    brick/white checkerboard out of them. A bay cannot alternate if a whole
    building is a single draw.
  * Buildings, not a terrace. A row of forty identical bays is a barracks. Each
    building here has its own width, height, family, ground floor and party
    wall, so the frontage steps and the roofline breaks.

Run from the repository root: python3 tools/make-facade-kit.py
"""
import importlib.util
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "scenes", "facade")

# Reuse the street kit's GLB writer and its material-set plumbing rather than
# growing a second one.
spec = importlib.util.spec_from_file_location("streetkit", os.path.join(ROOT, "tools", "make-street-kit.py"))
streetkit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(streetkit)
Piece = streetkit.Piece

# The wall sets, and the tile each is mapped at. The tile is measured from the
# texture rather than taken from a table: a brick map carries a known number of
# courses, so the tile that puts a course at 7.5 cm is courses x 0.075 m. That
# is 10.0 courses for red_brick, which is 0.75 m, and 11.9 for dark_brick_wall,
# 0.89 m. The stone family was mapped with stone_pavers, a paving map, which is
# what put 35 cm slabs on a wall and made it read as a retaining wall; it now
# uses a wall map at the size the library authored it at.
streetkit.SETS.update({
    "brick": ("Brick/PolyHaven/red_brick", "red_brick", True),
    "plaster": ("Plaster/PolyHaven/painted_plaster_wall", "painted_plaster_wall", True),
    "stone": ("Concrete/PolyHaven/concrete_wall_008", "concrete_wall_008", True),
})
SETS = streetkit.SETS

# Per family: bay width, storey height and texture tile. Varying the bay width
# by family is what stops two neighbours sharing a window rhythm.
FAMILY = {
    # tile is metres per texture repeat, measured from each map's own coursing.
    "brick":   {"bay": 3.00, "storey": 3.20, "tile": 0.75, "win": 0.42},
    "plaster": {"bay": 2.70, "storey": 3.05, "tile": 2.00, "win": 0.44},
    "stone":   {"bay": 3.30, "storey": 3.40, "tile": 2.71, "win": 0.40},
}

WALL_T = 0.30
DEPTH = 8.0
SILL_Y = 0.90
WIN_H = 1.45
REVEAL = 0.22


class Acc:
    """Collects quads into one buffer per material, so each material becomes a
    single primitive."""

    def __init__(self):
        self.groups = {}

    def quad(self, material, *rest):
        """quad(material, [c0, c1, c2, c3], normal, tile) or the same corners
        passed loose, which reads better for four explicit points."""
        if len(rest) == 3:
            corners, normal, tile = rest
        else:
            corners, normal, tile = list(rest[:-2]), rest[-2], rest[-1]
        g = self.groups.setdefault(material, {"positions": [], "normals": [], "uvs": [], "indices": []})
        xs = [c[0] for c in corners]
        ys = [c[1] for c in corners]
        zs = [c[2] for c in corners]
        span = [max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs)]
        flat = span.index(min(span))
        # UV axes follow the face: a wall maps its texture across the wall and up
        # its height, a floor maps it across the plan. Taking the two remaining
        # axes in ascending order turned every side wall's texture on its side.
        u_axis, v_axis = {0: (2, 1), 1: (0, 2), 2: (0, 1)}[flat]
        base = len(g["positions"]) // 3
        for c in corners:
            g["positions"] += list(c)
            g["normals"] += list(normal)
            g["uvs"] += [c[u_axis] / tile, c[v_axis] / tile]
        g["indices"] += [base, base + 1, base + 2, base, base + 2, base + 3]

    def box(self, material, lo, hi, tile):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        self.quad(material, [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], (0, 1, 0), tile)
        self.quad(material, [(x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (x1, y0, z0)], (0, -1, 0), tile)
        self.quad(material, [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], (0, 0, 1), tile)
        self.quad(material, [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], (0, 0, -1), tile)
        self.quad(material, [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], (-1, 0, 0), tile)
        self.quad(material, [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], (1, 0, 0), tile)


def window_bay(acc, m, bx0, bx1, x0, x1, base, top, sill, win_top, tile, trim_tile, bar=0.0125):
    """The wall around one opening, plus its reveal, sill and lintel.

    The wall is four pieces: a band under the sill and a band over the head,
    each running the full bay from boundary to boundary, and a pier from each
    bay boundary to the edge of the opening. They are sized from the bay, not
    from a fixed pier width, because a fixed width leaves a slot of missing
    wall wherever the opening is narrower than the bay - which is everywhere,
    and it is what let the sky through between the windows.
    """
    body, trim, glass = m
    acc.quad(body, [(bx0, base, 0.0), (bx1, base, 0.0), (bx1, sill, 0.0), (bx0, sill, 0.0)], (0, 0, 1), tile)
    acc.quad(body, [(bx0, win_top, 0.0), (bx1, win_top, 0.0), (bx1, top, 0.0), (bx0, top, 0.0)], (0, 0, 1), tile)
    acc.quad(body, [(bx0, sill, 0.0), (x0, sill, 0.0), (x0, win_top, 0.0), (bx0, win_top, 0.0)], (0, 0, 1), tile)
    acc.quad(body, [(x1, sill, 0.0), (bx1, sill, 0.0), (bx1, win_top, 0.0), (x1, win_top, 0.0)], (0, 0, 1), tile)
    # Reveal: the sides and head of the hole, then the dark room behind it.
    acc.quad(trim, [(x0, sill, 0.0), (x0, sill, -REVEAL), (x0, win_top, -REVEAL), (x0, win_top, 0.0)], (1, 0, 0), trim_tile)
    acc.quad(trim, [(x1, sill, 0.0), (x1, sill, -REVEAL), (x1, win_top, -REVEAL), (x1, win_top, 0.0)], (-1, 0, 0), trim_tile)
    acc.quad(trim, [(x0, win_top, 0.0), (x0, win_top, -REVEAL), (x1, win_top, -REVEAL), (x1, win_top, 0.0)], (0, -1, 0), trim_tile)
    acc.quad(trim, [(x0, sill, 0.0), (x0, sill, -REVEAL), (x1, sill, -REVEAL), (x1, sill, 0.0)], (0, 1, 0), trim_tile)
    acc.quad(glass, [(x0, sill, -REVEAL), (x1, sill, -REVEAL), (x1, win_top, -REVEAL), (x0, win_top, -REVEAL)], (0, 0, 1), 1.0)
    # Glazing bars: one upright and one transom across the pane. Without them a
    # window is a single dark rectangle with nothing in it, which at street
    # level reads as a hole punched through the wall rather than as a window.
    cx = (x0 + x1) * 0.5
    my = (sill + win_top) * 0.5
    # Half-thickness, so a bar is 25 mm on the upper floors and 50 mm where the
    # window is at eye height and the bar is close enough to read as joinery.
    acc.box(trim, (cx - bar, sill, -REVEAL - 0.015), (cx + bar, win_top, -REVEAL + 0.015), 1.0)
    acc.box(trim, (x0, my - bar, -REVEAL - 0.015), (x1, my + bar, -REVEAL + 0.015), 1.0)
    # Sill and lintel project past the wall face; a sill that drips, a lintel
    # over the head, and a frame inside the opening, so the wall shows its
    # thickness instead of just a hole.
    acc.box(trim, (x0 - 0.14, sill - 0.09, 0.0), (x1 + 0.14, sill + 0.03, 0.20), 1.0)
    acc.box(trim, (x0 - 0.12, sill - 0.13, 0.02), (x1 + 0.12, sill - 0.09, 0.16), 1.0)
    acc.box(trim, (x0 - 0.14, win_top, 0.0), (x1 + 0.14, win_top + 0.18, 0.16), 1.0)
    acc.box(trim, (x0, sill, -0.05), (x0 + 0.05, win_top, 0.02), 1.0)
    acc.box(trim, (x1 - 0.05, sill, -0.05), (x1, win_top, 0.02), 1.0)
    acc.box(trim, (x0, win_top - 0.05, -0.05), (x1, win_top, 0.02), 1.0)


def building(name, family, bays, storeys, ground, acc_note="", width=None, storey_h=None, far=False):
    """One building: solid block, its own ground floor, party walls, cornice and
    parapet. Width runs along local x, the front face sits on local z = 0 and
    faces +z; the street placement rotates it."""
    f = FAMILY[family]
    bay, storey, tile, win_f = f["bay"], f["storey"], f["tile"], f["win"]
    # A lot is as wide as the lot, and a low neighbour is as tall as it is.
    # Passing a width splits it into the same number of bays, so the last
    # building of a row can be cut to the gap it has to fill instead of the row
    # being laid out around the kit's bay widths; passing a storey height lets
    # one building be deliberately low without scaling the whole family.
    if storey_h is not None:
        storey = storey_h
    if width is not None:
        bay = width / bays
    win_w = bay * win_f
    trim_tile = 1.0

    piece = Piece()
    body = piece.material(family, family, roughness=0.85)
    trim = piece.material("trim", "concrete", roughness=0.75)
    # A storefront pane in daylight is mostly its own dark reflection, with the
    # room behind it only faintly showing. At 0.45 the pane was clear enough
    # that the bare interior geometry behind it read as scratches on the glass,
    # which is the brightest thing in a street-level frame. 0.80 keeps the
    # reflection and puts the room behind it where it belongs.
    if far:
        # The row across the junction is read at 40 m, where a dark pane is a
        # black rectangle and nothing else: nine of them across the mouth of the
        # street, in the most-examined part of the frame. An opaque pale pane
        # reads as daylight on glass at that distance, which is all the eye needs
        # from a shopfront it cannot walk up to, and it needs no room behind it.
        glass = piece.material("glass", None, colour=[0.34, 0.37, 0.42, 1.0], roughness=0.30)
    else:
        glass = piece.material("glass", None, colour=[0.040, 0.042, 0.048, 1.0], roughness=0.35, alpha=0.70)
    # A dim room behind the frontage: floor, back wall, and for a shopfront a
    # counter and shelving. It needs no detail - a window is a way into a space,
    # and the depth is what stops the glass reading as a hole.
    # The room is lit by its own fittings, not by the sky: an enclosed shop in
    # daylight is a bright warm box seen through a dark pane. Unlit is the honest
    # way to say that - the surface carries its own light - and it means the
    # interior reads from the street instead of being a hole.
    # The room is painted white and lit from above, which is what a shop is. A
    # lit material rather than an unlit one, because the sky ambient already
    # falls on it by normal: the floor sees the whole sky and comes up bright,
    # the walls see half of it, the ceiling sees the ground and stays dim. That
    # shading is the room, and it costs nothing.
    interior = piece.material("interior", None, colour=[0.30, 0.27, 0.23, 1.0], roughness=0.95, unlit=True)
    # The fitting itself carries its own light, so there is something in the
    # room that is brighter than the room.
    lamp = piece.material("ceiling-lamp", None, colour=[1.00, 0.97, 0.90, 1.0], roughness=0.5, unlit=True)
    # A room reads as a room because its surfaces are at different values: the
    # floor is darker than the wall, the back wall darker than the sides, and
    # what is in the shop is darker than the wall behind it. One tone for all of
    # it is a card, however bright.
    shop_floor = piece.material("shop-floor", None, colour=[0.20, 0.18, 0.16, 1.0], roughness=0.9, unlit=True)
    shop_back = piece.material("shop-back", None, colour=[0.44, 0.40, 0.34, 1.0], roughness=0.95, unlit=True)
    # An upper room is dim: the street has bright shopfronts at eye level, and
    # dark rectangles above them are what make the upper floors read as flat. A
    # dim room with a floor line in it is enough to stop that.
    upper_room = piece.material("upper-room", None, colour=[0.105, 0.098, 0.090, 1.0], roughness=1.0, unlit=True)
    # A shop with its lights on spills onto its own threshold. There is no bounce
    # in the renderer to gather it, so the pool of light on the pavement in front
    # of the opening is drawn: the first half metre only, and dim, so it reads as
    # spill rather than a decal.
    glow = piece.material("shop-glow", None, colour=[0.255, 0.235, 0.205, 1.0], roughness=1.0, unlit=True)
    stock_a = piece.material("stock-a", None, colour=[0.30, 0.20, 0.12, 1.0], roughness=0.85)
    stock_b = piece.material("stock-b", None, colour=[0.14, 0.17, 0.21, 1.0], roughness=0.85)
    # The counter and the shelving stay lit by the room's ambient, so they
    # silhouette against the back wall and the room has depth rather than being
    # one flat card.
    fitting = piece.material("fitting", None, colour=[0.10, 0.085, 0.07, 1.0], roughness=0.9)
    m = (body, trim, glass)
    acc = Acc()

    width = bays * bay
    half = width * 0.5
    gh = 4.20 if ground == "shop" else storey

    # Ground floor.
    # Shopfront glass is thinner-looking than a window pane: a shopfront is a
    # big single sheet and you are meant to see the room through it. At the
    # window glass's 0.95 alpha the lit room behind contributed five per cent
    # and the pane read as an opaque panel.
    shop_glass = piece.material("glass-shop", None, colour=[0.050, 0.052, 0.058, 1.0], roughness=0.32, alpha=0.28)
    if ground == "shop":
        # A shopfront: plinth, glazing, mullions, a door leaf and the fascia over
        # it. One dark pane across the whole frontage reads as a hole in the
        # building, which is what the far row looked like from down the street.
        acc.box(trim, (-half, 0.0, 0.0), (half, 0.36, 0.09), trim_tile)          # plinth
        px0, px1 = -half + 0.45, half - 0.45
        front_lo, front_hi = 0.36, gh - 0.85
        acc.quad(shop_glass, [(px0, front_lo, -0.34), (px1, front_lo, -0.34), (px1, front_hi, -0.34), (px0, front_hi, -0.34)], (0, 0, 1), 1.0)
        acc.quad(trim, (px0, front_lo, 0.0), (px0, front_lo, -0.24), (px0, front_hi, -0.24), (px0, front_hi, 0.0), (1, 0, 0), trim_tile)
        acc.quad(trim, (px1, front_lo, 0.0), (px1, front_lo, -0.24), (px1, front_hi, -0.24), (px1, front_hi, 0.0), (-1, 0, 0), trim_tile)
        acc.quad(trim, (px0, front_hi, 0.0), (px0, front_hi, -0.24), (px1, front_hi, -0.24), (px1, front_hi, 0.0), (0, -1, 0), trim_tile)
        acc.quad(trim, (px0, front_lo, 0.0), (px0, front_lo, -0.24), (px1, front_lo, -0.24), (px1, front_lo, 0.0), (0, 1, 0), trim_tile)
        # Mullions on a 1.6 m rhythm, and a transom across the head.
        x = px0 + 1.6
        while x < px1 - 0.3:
            acc.box(trim, (x - 0.055, front_lo, -0.30), (x + 0.055, front_hi, -0.24), 1.0)
            x += 1.6
        acc.box(trim, (px0, front_hi - 0.55, -0.30), (px1, front_hi - 0.43, -0.24), 1.0)
        # A door leaf, set back, at the right-hand end of the frontage.
        dx0, dx1 = px1 - 1.15, px1 - 0.05
        acc.box(trim, (dx0, 0.0, -0.38), (dx1, front_hi - 0.55, -0.30), 1.0)
        acc.box(trim, (dx0 - 0.06, 0.0, -0.32), (dx0 + 0.02, front_hi - 0.50, -0.20), 1.0)
        acc.box(trim, (dx1 - 0.02, 0.0, -0.32), (dx1 + 0.06, front_hi - 0.50, -0.20), 1.0)
        acc.box(trim, (-half, gh - 0.85, 0.0), (half, gh, 0.12), trim_tile)       # fascia band
        acc.quad(body, (-half, gh - 0.85, 0.0), (-half + 0.45, gh - 0.85, 0.0), (-half + 0.45, gh, 0.0), (-half, gh, 0.0), (0, 0, 1), tile)
        acc.quad(body, (half - 0.45, gh - 0.85, 0.0), (half, gh - 0.85, 0.0), (half, gh, 0.0), (half - 0.45, gh, 0.0), (0, 0, 1), tile)
    else:
        for b in range(bays):
            bx0 = -half + b * bay
            bx1 = bx0 + bay
            cx = bx0 + bay * 0.5
            x0, x1 = cx - win_w * 0.5, cx + win_w * 0.5
            if ground == "door" and b == bays // 2:
                # A doorway with steps, the one thing that makes a ground floor
                # read as a way in rather than another window.
                dw = 1.15
                dx0, dx1 = cx - dw * 0.5, cx + dw * 0.5
                door_top = 2.35
                acc.quad(body, (bx0, 0.0, 0.0), (dx0, 0.0, 0.0), (dx0, storey, 0.0), (bx0, storey, 0.0), (0, 0, 1), tile)
                acc.quad(body, (dx1, 0.0, 0.0), (bx1, 0.0, 0.0), (bx1, storey, 0.0), (dx1, storey, 0.0), (0, 0, 1), tile)
                acc.quad(body, (dx0, door_top, 0.0), (dx1, door_top, 0.0), (dx1, storey, 0.0), (dx0, storey, 0.0), (0, 0, 1), tile)
                acc.quad(shop_glass, (dx0, 0.0, -0.22), (dx1, 0.0, -0.22), (dx1, door_top, -0.22), (dx0, door_top, -0.22), (0, 0, 1), 1.0)
                acc.quad(trim, (dx0, 0.0, 0.0), (dx0, 0.0, -0.22), (dx0, door_top, -0.22), (dx0, door_top, 0.0), (1, 0, 0), trim_tile)
                acc.quad(trim, (dx1, 0.0, 0.0), (dx1, 0.0, -0.22), (dx1, door_top, -0.22), (dx1, door_top, 0.0), (-1, 0, 0), trim_tile)
                acc.quad(trim, (dx0, door_top, 0.0), (dx0, door_top, -0.22), (dx1, door_top, -0.22), (dx1, door_top, 0.0), (0, -1, 0), trim_tile)
                acc.box(trim, (dx0 - 0.18, door_top, 0.0), (dx1 + 0.18, door_top + 0.16, 0.10), trim_tile)
                acc.box(trim, (dx0 - 0.55, 0.0, 0.0), (dx1 + 0.55, 0.16, 0.55), trim_tile)
                acc.box(trim, (dx0 - 0.40, 0.16, 0.0), (dx1 + 0.40, 0.30, 0.30), trim_tile)
            else:
                window_bay(acc, m, bx0, bx1, x0, x1, 0.0, storey, SILL_Y, SILL_Y + WIN_H, tile, trim_tile, bar=0.025)

    # Upper storeys.
    for s in range(1, storeys):
        base = gh + (s - 1) * storey
        sill = base + SILL_Y
        top = sill + WIN_H
        for b in range(bays):
            bx0 = -half + b * bay
            bx1 = bx0 + bay
            cx = bx0 + bay * 0.5
            x0, x1 = cx - win_w * 0.5, cx + win_w * 0.5
            window_bay(acc, m, bx0, bx1, x0, x1, base, base + storey, sill, top, tile, trim_tile)

    height = gh + (storeys - 1) * storey

    # The room behind the frontage, seen through the openings.
    room = DEPTH - 1.0
    acc.quad(shop_floor, [(-half, 0.02, -room), (half, 0.02, -room), (half, 0.02, 0.0), (-half, 0.02, 0.0)], (0, 1, 0), 2.0)
    acc.quad(shop_back, [(-half, 0.0, -room), (half, 0.0, -room), (half, height, -room), (-half, height, -room)], (0, 0, 1), 2.0)
    # A slab at each storey line, and a dim back wall a couple of metres in, so
    # an upper window has a floor above it and a ceiling below it instead of one
    # shaft from the pavement to the roof.
    for k in range(1, storeys):
        y = gh + (k - 1) * storey
        acc.quad(upper_room, [(-half, y, -room), (half, y, -room), (half, y, 0.0), (-half, y, 0.0)], (0, 1, 0), 2.0)
        acc.quad(upper_room, [(-half, y, -2.4), (half, y, -2.4), (half, y + storey, -2.4), (-half, y + storey, -2.4)], (0, 0, 1), 2.0)

    # Inset from the block's own side walls. They used to sit at exactly the
    # same x, coplanar over seven metres of depth, and the two surfaces fought
    # for the depth buffer: seen through the glass at a grazing angle that is
    # the row of bright vertical scratches on every shopfront pane.
    room_in = half - 0.03
    acc.quad(interior, [(-room_in, 0.0, -room), (-room_in, 0.0, 0.0), (-room_in, height, 0.0), (-room_in, height, -room)], (1, 0, 0), 2.0)
    acc.quad(interior, [(room_in, 0.0, 0.0), (room_in, 0.0, -room), (room_in, height, -room), (room_in, height, 0.0)], (-1, 0, 0), 2.0)
    if ground == "shop":
        # Counter at the front, shelving against the back wall.
        acc.box(fitting, (-half * 0.55, 0.0, -2.6), (half * 0.55, 1.05, -1.9), 1.0)
        acc.box(fitting, (-half * 0.85, 0.0, -4.7), (half * 0.85, 2.10, -4.2), 1.0)
        # Shelves on the back wall, so the room has something in it at eye
        # height rather than a flat back wall behind a counter.
        for k in range(3):
            y = 0.55 + k * 0.55
            acc.box(fitting, (-half * 0.8, y, -4.15), (half * 0.8, y + 0.05, -3.95), 1.0)
        # Stock on the shelves, two tones and three depths, so the back wall is
        # broken up and the room has things at different distances in it.
        for k in range(3):
            y = 0.55 + k * 0.55
            for j in range(4):
                x = -half * 0.7 + j * (half * 0.46)
                m = stock_a if (k + j) % 2 == 0 else stock_b
                acc.box(m, (x, y + 0.05, -4.10), (x + half * 0.30, y + 0.42, -3.72), 1.0)
        # A stack of goods on the floor at the near end, closer than the counter.
        acc.box(stock_a, (-half * 0.75, 0.0, -1.45), (-half * 0.35, 0.55, -1.10), 1.0)
        acc.box(stock_b, (-half * 0.72, 0.55, -1.40), (-half * 0.42, 0.95, -1.14), 1.0)
        # Spill on the pavement in front of the opening, in the block's own frame.
        acc.quad(glow, [(-half + 0.2, -0.145, 0.02), (half - 0.2, -0.145, 0.02), (half - 0.2, -0.145, 0.55), (-half + 0.2, -0.145, 0.55)], (0, 1, 0), 1.0)
        # A ceiling strip light down the middle of the room.
        acc.box(lamp, (-half * 0.45, gh - 0.10, -2.4), (half * 0.45, gh - 0.04, -1.7), 1.0)

    # Sides, back and roof, so the block is solid in the gaps and at the ends.
    acc.quad(body, (-half, 0.0, -DEPTH), (-half, 0.0, 0.0), (-half, height, 0.0), (-half, height, -DEPTH), (-1, 0, 0), tile)
    acc.quad(body, (half, 0.0, 0.0), (half, 0.0, -DEPTH), (half, height, -DEPTH), (half, height, 0.0), (1, 0, 0), tile)
    acc.quad(body, (-half, 0.0, -DEPTH), (half, 0.0, -DEPTH), (half, height, -DEPTH), (-half, height, -DEPTH), (0, 0, -1), tile)
    acc.quad(body, (-half, height, 0.0), (half, height, 0.0), (half, height, -DEPTH), (-half, height, -DEPTH), (0, 1, 0), tile)

    # Party walls: a pier standing proud of the face at each end, so two
    # neighbours meet on a visible joint instead of merging into one run.
    for sx in (-1.0, 1.0):
        x = sx * half
        acc.box(trim, (x - 0.09, 0.0, 0.0), (x + 0.09, height, 0.07), trim_tile)

    # Cornice and parapet, per building.
    acc.box(trim, (-half - 0.20, height, 0.0), (half + 0.20, height + 0.26, 0.24), trim_tile)
    acc.box(body, (-half - 0.06, height + 0.26, 0.0), (half + 0.06, height + 0.72, 0.16), tile)

    for material, g in sorted(acc.groups.items()):
        piece.primitives.append({"positions": g["positions"], "normals": g["normals"], "uvs": g["uvs"],
                                 "indices": g["indices"], "material": material})
    path = os.path.join(OUT_DIR, name)
    piece.save(path)
    return path, width, height


# The composition, building by building. Written out rather than randomised so
# it can be read, argued with and changed.
PLAN = [
    ("brick",   3, 4, "shop"),
    ("plaster", 2, 3, "door"),
    ("stone",   3, 5, "shop"),
    ("brick",   2, 4, "plain"),
    ("plaster", 4, 3, "shop"),
    ("stone",   2, 4, "door"),
    ("brick",   3, 5, "shop"),
    ("plaster", 3, 4, "plain"),
    ("stone",   3, 3, "shop"),
    ("brick",   2, 4, "door"),
    ("plaster", 2, 5, "shop"),
    ("stone",   2, 3, "plain"),
]
SETBACK = [0.00, 0.35, 0.10, 0.50, 0.00, 0.25, 0.15, 0.45, 0.05, 0.30, 0.20, 0.00]


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    rows = []
    for i, (family, bays, storeys, ground) in enumerate(PLAN):
        name = "b%02d-%s.glb" % (i, family)
        path, width, height = building(name, family, bays, storeys, ground)
        rows.append((i, name, width, height, SETBACK[i]))
        print("wrote %-22s %5.1f m wide  %5.1f m tall  %-6s" % (name, width, height, ground))

    # The corner lot: the gap between the end of the row and Balboa's south
    # face is 7.14 m of frontage. Built as a single-storey neighbour so a metre
    # of Balboa's pale end wall still shows above its roof, and cut to that exact
    # width rather than a bay multiple because it has to meet the corner store
    # flush.
    path, width, height = building("b12-corner-brick.glb", "brick", 2, 1, "door", width=7.14, storey_h=2.70)
    print("wrote %-22s %5.1f m wide  %5.1f m tall  corner" % ("b12-corner-brick.glb", width, height))

    # Frontage placement, right side then left, so the scene file is generated
    # from the same numbers the models were built from.
    lines = []
    z = 6.0
    for i, name, width, height, setback in rows:
        lines.append("model scenes/facade/%s at %.2f 0.15 %.2f rot -90" % (name, 9.10 + setback, z + width * 0.5))
        z += width
    lines.append("")
    z = 6.0
    for i, name, width, height, setback in reversed(rows):
        s = SETBACK[(i + 5) % len(SETBACK)]
        lines.append("model scenes/facade/%s at -%.2f 0.15 %.2f rot 90" % (name, 9.10 + s, z + width * 0.5))
        z += width
    out = os.path.join(OUT_DIR, "placements.txt")
    with open(out, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    print("wrote", os.path.relpath(out, ROOT), "(%d buildings, %.1f m a side)" % (len(rows), z - 6.0))

    # The same buildings again with the far pane, for the row that closes the
    # junction. Only the glass differs, so the two rows still read as one kit.
    for i, (family, bays, storeys, ground) in enumerate(PLAN):
        name = "b%02d-%s-far.glb" % (i, family)
        building(name, family, bays, storeys, ground, far=True)
    building("b12-corner-brick-far.glb", "brick", 2, 1, "door", width=7.14, storey_h=2.70, far=True)
    print("wrote the far-row variants")


if __name__ == "__main__":
    main()
