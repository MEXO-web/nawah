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
    # The library plaster is a smooth painted wall: four levels of luminance
    # spread, so it reads as one flat value however large it is drawn. This
    # set is that photograph with trowel mottling and a height-derived
    # normal added, built by tools/make-plaster-maps.py.
    "plaster": ("Plaster/PolyHaven/nawah_plaster", "nawah_plaster", True),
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

# Set NAWAH_FACADE_DEBUG=1 to build the kit with the glass materials in flat
# identification colours. A frame built this way says which surface in the
# picture belongs to which material, which is the only way to tell a pane that
# is reflecting something from a pane that is a different material entirely.
DEBUG = bool(os.environ.get("NAWAH_FACADE_DEBUG"))

PLINTH_H = 0.35
GRIME_H = 1.75
WALL_T = 0.30
DEPTH = 8.0
SILL_Y = 0.90
WIN_H = 1.45
REVEAL = 0.22



def face_normal(corners):
    """The outward normal of a quad, from its winding."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = corners[0], corners[1], corners[2]
    ux, uy, uz = bx - ax, by - ay, bz - az
    vx, vy, vz = cx - ax, cy - ay, cz - az
    nx, ny, nz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    length = (nx * nx + ny * ny + nz * nz) ** 0.5 or 1.0
    return (nx / length, ny / length, nz / length)

def h(*parts):
    """A stable 32-bit hash of a few integers, so a choice made per opening is
    the same on every build and can be read off the code rather than a table."""
    v = 2166136261
    for p in parts:
        v = ((v ^ (int(p) & 0xffffffff)) * 16777619) & 0xFFFFFFFF
    return v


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

    def quad_uv(self, material, corners, normal, uvs):
        """A quad whose texture lands on it exactly once - for a sign, whose
        image is the whole board, not a material sampled at a real size."""
        g = self.groups.setdefault(material, {"positions": [], "normals": [], "uvs": [], "indices": []})
        base = len(g["positions"]) // 3
        for c, uv in zip(corners, uvs):
            g["positions"] += list(c)
            g["normals"] += list(normal)
            g["uvs"] += list(uv)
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


def window_room(acc, mats, x0, x1, sill, top, v):
    """What stands behind one window.

    A window is a way into a room, and the room has to have something in it at
    a distance from the glass or the pane reads as a panel painted on the wall.
    A row of identical bare rooms is as flat as a row of identical panels, so
    which thing is there is chosen per opening from the building, storey and
    bay. Each variant puts a surface at a different depth behind the glass -
    just behind it, half a metre in, two metres in - and that difference in
    depth is what the eye reads as a room.
    """
    blind, curtain, lit, dark = mats
    z = -REVEAL
    w = x1 - x0
    hh = top - sill
    k = v % 7
    if k == 1:
        # A roller blind pulled a third down, just behind the glass.
        acc.quad(blind, [(x0, top - hh * 0.34, z - 0.07), (x1, top - hh * 0.34, z - 0.07),
                         (x1, top, z - 0.07), (x0, top, z - 0.07)], (0, 0, 1), 1.0)
    elif k == 2:
        # A blind pulled nearly shut, the room behind it only a glow at the
        # bottom. Two of these in a row of windows is what a lived-in upper
        # floor looks like.
        acc.quad(blind, [(x0, sill + hh * 0.10, z - 0.09), (x1, sill + hh * 0.10, z - 0.09),
                         (x1, top, z - 0.09), (x0, top, z - 0.09)], (0, 0, 1), 1.0)
    elif k == 3:
        # Curtains at the sides, hanging half a metre into the room.
        cw = w * 0.26
        for cx0 in (x0, x1 - cw):
            acc.quad(curtain, [(cx0, sill - 0.12, -0.62), (cx0 + cw, sill - 0.12, -0.62),
                               (cx0 + cw, top, -0.62), (cx0, top, -0.62)], (0, 0, 1), 1.0)
    elif k == 4:
        # A lit room: a wall two metres in, brighter than the shadowed street.
        acc.quad(lit, [(x0 - 0.08, sill, -2.25), (x1 + 0.08, sill, -2.25),
                       (x1 + 0.08, top, -2.25), (x0 - 0.08, top, -2.25)], (0, 0, 1), 1.0)
    elif k == 5:
        # Something standing in the room, silhouetted against the back wall.
        acc.box(dark, (x0 + w * 0.14, sill + 0.02, -1.60), (x0 + w * 0.86, sill + 0.98, -1.16), 1.0)
    elif k == 6:
        # A table under the window, with the top edge catching the light.
        acc.box(dark, (x0 + w * 0.10, sill - 0.34, -0.90), (x1 - w * 0.10, sill - 0.28, -0.52), 1.0)
    # k == 0 is the bare room: the storey slab above and below and the back
    # wall are the room, which is what a vacant upper floor looks like.


def building(name, family, bays, storeys, ground, acc_note="", width=None, storey_h=None, far=False, seed=0):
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
        # The row across the junction used to get an opaque pale pane, on the
        # reasoning that at forty metres a dark window is a black rectangle and
        # nothing else. It is not: an opaque pale pane makes every window a flat
        # rectangle with a frame, uniformly bright, with no reveal and no room -
        # which reads as a different material set from the rows either side of
        # it, because it is one. At forty metres what a window needs is value
        # variation, and the only thing that gives it is the room behind it. The
        # far row gets the same glass as the near rows, a little more reflective
        # because it is read against the sky.
        glass = piece.material("glass", None, colour=[0.040, 0.042, 0.048, 1.0], roughness=0.10, alpha=0.40, specular=0.45)
    else:
        # A pane's look is what it reflects and what shows through it. At
        # roughness 0.35 the reflection was a blurred average of the sky, the
        # same value across the whole pane, so every window was a flat panel -
        # pale where the sky reflected and black where it did not. At 0.10 the
        # probe is sampled sharply and the pane carries the row opposite it: a
        # gradient, a silhouette, a lamp head. Alpha 0.45 lets the room through
        # without letting the street see the back of the shop.
        glass = piece.material("glass", None, colour=[0.040, 0.042, 0.048, 1.0], roughness=0.10, alpha=0.40, specular=0.30)
        if DEBUG:
            glass = piece.material("glass-debug", None, colour=[0.00, 0.80, 0.10, 1.0], roughness=0.95)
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
    interior = piece.material("interior", None, colour=[0.18, 0.16, 0.14, 1.0], roughness=0.95, unlit=True)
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
    # What is behind an upper window, one variant per opening.
    blind = piece.material("blind", None, colour=[0.46, 0.44, 0.38, 1.0], roughness=1.0, unlit=True)
    curtain = piece.material("curtain", None, colour=[0.16, 0.12, 0.10, 1.0], roughness=1.0, unlit=True)
    lit_room = piece.material("room-lit", None, colour=[0.24, 0.21, 0.17, 1.0], roughness=1.0, unlit=True)
    window_mats = (blind, curtain, lit_room, upper_room)
    # A shopfront in the row across the junction, seen from forty metres: a lit
    # window in a dark wall, not a room. Without it the far row's whole ground
    # floor was a black band, because the only thing behind its glass was a room
    # too far away to resolve.
    shop_lit = piece.material("shop-lit", None, colour=[0.58, 0.54, 0.46, 1.0], roughness=1.0, unlit=True)
    shop_shut = piece.material("shop-shut", None, colour=[0.055, 0.050, 0.046, 1.0], roughness=1.0, unlit=True)
    shop_recess = piece.material("shop-recess", None, colour=[0.135, 0.120, 0.105, 1.0], roughness=1.0, unlit=True)
    # A lobby behind a residential door is a dark box with one lit opening at
    # the back of it. Both of its walls being pale was why the doorway read as a
    # flat pale rectangle: the depth was there and had nothing to say.
    lobby = piece.material("lobby", None, colour=[0.085, 0.075, 0.065, 1.0], roughness=1.0, unlit=True)
    # What stands in a shop window. Values, not colours: a bright thing, a mid
    # thing and a dark thing at three distances, so the opening has form at any
    # angle of view.
    display_a = piece.material("display-a", None, colour=[0.32, 0.26, 0.19, 1.0], roughness=1.0, unlit=True)
    display_b = piece.material("display-b", None, colour=[0.16, 0.14, 0.12, 1.0], roughness=1.0, unlit=True)
    display_lit = piece.material("display-lit", None, colour=[0.60, 0.56, 0.48, 1.0], roughness=1.0, unlit=True)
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
    shop_glass = piece.material("glass-shop", None, colour=[0.050, 0.052, 0.058, 1.0], roughness=0.10, alpha=0.20, specular=0.22)
    if DEBUG:
        shop_glass = piece.material("glass-shop-debug", None, colour=[0.85, 0.00, 0.85, 1.0], roughness=0.95, alpha=0.45)
    if ground == "shop":
        # A shopfront is not one sheet of glass across the whole frontage: it
        # is a run of openings between piers, each with its own contents, and
        # the entrance is one of them. One pane across fifteen metres reflected
        # one sky at one angle and read as a flat panel - and it was the largest
        # surface in the right of the frame. A run of openings, each with its
        # own depth and its own contents behind it, cannot do that: no two of
        # them hold the same thing.
        acc.box(trim, (-half, 0.0, 0.0), (half, 0.36, 0.09), trim_tile)          # plinth
        acc.box(trim, (-half, gh - 0.85, 0.0), (half, gh, 0.12), trim_tile)       # fascia band
        # The sign. A street with no writing on it reads as a model of a street.
        # This is a texture on a board that lies flat on the fascia, not extruded
        # letters: at this camera the lettering is 130 pixels tall and reads, and
        # at forty metres it is still a word rather than a smudge. The board is
        # set to the shape of the lettering rather than stretched across the
        # whole frontage, which is how a painted fascia actually works - the
        # lettering is the sign, and the fascia runs on past it.
        sign_index = (seed * 7 + bays * 3) % 10
        lit = (seed - 1) in LIT_BUILDINGS
        sign_tex = "../street/tex/sign-%02d%s.png" % (sign_index, "-lit" if lit else "")
        # One shop in seven has its sign lit, so the eye has somewhere to go down
        # the row. Unlit is the whole point: an emissive board is the one thing
        # in a daytime street that is brighter than the sky.
        sign = piece.material("sign-%02d%s" % (sign_index, "-lit" if lit else ""), None,
                              colour=[1.0, 1.0, 1.0, 1.0], roughness=0.72,
                              unlit=lit, image=sign_tex)
        sign_h = 0.66
        sign_w = min(width - 0.7, sign_h * (1024.0 / 192.0))
        sx = sign_w * 0.5
        sy0, sy1 = gh - 0.80, gh - 0.80 + sign_h
        acc.quad_uv(sign, [(-sx, sy0, 0.125), (sx, sy0, 0.125), (sx, sy1, 0.125), (-sx, sy1, 0.125)],
                    (0, 0, 1), [(0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)])
        pier = 0.34
        lo, hi = 0.36, gh - 0.85
        door_bay = bays // 2
        for b in range(bays):
            bx0 = -half + b * bay
            bx1 = bx0 + bay
            ox0, ox1 = bx0 + pier * 0.5, bx1 - pier * 0.5
            # The pier, full height of the shopfront, and the end walls.
            acc.quad(body, (bx0, lo, 0.0), (ox0, lo, 0.0), (ox0, hi, 0.0), (bx0, hi, 0.0), (0, 0, 1), tile)
            acc.quad(body, (ox1, lo, 0.0), (bx1, lo, 0.0), (bx1, hi, 0.0), (ox1, hi, 0.0), (0, 0, 1), tile)
            # The reveal round the opening, so the wall shows its thickness.
            acc.quad(trim, (ox0, lo, 0.0), (ox0, lo, -0.34), (ox0, hi, -0.34), (ox0, hi, 0.0), (1, 0, 0), trim_tile)
            acc.quad(trim, (ox1, lo, 0.0), (ox1, lo, -0.34), (ox1, hi, -0.34), (ox1, hi, 0.0), (-1, 0, 0), trim_tile)
            acc.quad(trim, (ox0, hi, 0.0), (ox0, hi, -0.34), (ox1, hi, -0.34), (ox1, hi, 0.0), (0, -1, 0), trim_tile)
            acc.quad(trim, (ox0, lo, 0.0), (ox0, lo, -0.34), (ox1, lo, -0.34), (ox1, lo, 0.0), (0, 1, 0), trim_tile)
            if b == door_bay:
                # The entrance: a glazed leaf set back in the opening, a step,
                # and the transom over it. This is the one opening you can see
                # straight through, so it is the one that shows the room.
                acc.box(trim, (ox0, lo - 0.02, 0.0), (ox1, lo + 0.06, 0.46), trim_tile)
                acc.box(trim, (ox0 + 0.05, lo, -0.30), (ox0 + 0.13, 2.60, -0.22), 1.0)
                acc.box(trim, (ox1 - 0.13, lo, -0.30), (ox1 - 0.05, 2.60, -0.22), 1.0)
                acc.box(trim, (ox0 + 0.05, 2.52, -0.30), (ox1 - 0.05, 2.60, -0.22), 1.0)
                acc.quad(shop_glass, (ox0 + 0.13, lo, -0.26), (ox1 - 0.13, lo, -0.26),
                         (ox1 - 0.13, 2.52, -0.26), (ox0 + 0.13, 2.52, -0.26), (0, 0, 1), 1.0)
                acc.box(trim, ((ox0 + ox1) * 0.5 - 0.03, lo, -0.30), ((ox0 + ox1) * 0.5 + 0.03, 2.52, -0.22), 1.0)
                acc.box(trim, (ox0 + 0.06, 1.05, -0.36), (ox0 + 0.14, 1.32, -0.18), 1.0)   # pull handle
                acc.quad(shop_glass, (ox0 + 0.05, 2.60, -0.34), (ox1 - 0.05, 2.60, -0.34),
                         (ox1 - 0.05, hi, -0.34), (ox0 + 0.05, hi, -0.34), (0, 0, 1), 1.0)
            else:
                acc.quad(shop_glass, (ox0, lo, -0.34), (ox1, lo, -0.34), (ox1, hi, -0.34), (ox0, hi, -0.34), (0, 0, 1), 1.0)
                acc.box(trim, (ox0, hi - 0.62, -0.31), (ox1, hi - 0.50, -0.25), 1.0)      # transom bar
            v = h(seed, b + 31)
            if far:
                # At forty metres you cannot build a room, and a bright panel
                # is not a lit shop - it is a blank board, brighter than the
                # wall above it. What a lit shop window looks like from across a
                # junction is a dark opening with a bright irregular shape
                # inside it. So: a recess with its own dark sides and head, the
                # light falling off toward the back of it, something dark across
                # its lower third, and one opening in three shut.
                x0f, x1f = ox0 + 0.06, ox1 - 0.06
                y0f, y1f = 0.62, hi - 0.22
                zr, zb = -0.34, -1.05
                acc.quad(shop_shut, (x0f, y0f, zr), (x0f, y0f, zb), (x0f, y1f, zb), (x0f, y1f, zr), (1, 0, 0), 1.0)
                acc.quad(shop_shut, (x1f, y0f, zb), (x1f, y0f, zr), (x1f, y1f, zr), (x1f, y1f, zb), (-1, 0, 0), 1.0)
                acc.quad(shop_shut, (x0f, y1f, zr), (x0f, y1f, zb), (x1f, y1f, zb), (x1f, y1f, zr), (0, -1, 0), 1.0)
                acc.quad(shop_shut, (x0f, y0f, zr), (x0f, y0f, zb), (x1f, y0f, zb), (x1f, y0f, zr), (0, 1, 0), 1.0)
                if v % 3 == 0:
                    # Shut: the recess is empty and dark.
                    acc.quad(shop_shut, (x0f, y0f, zb + 0.02), (x1f, y0f, zb + 0.02), (x1f, y1f, zb + 0.02), (x0f, y1f, zb + 0.02), (0, 0, 1), 1.0)
                else:
                    # Open and lit: bright above, dim below, with a dark mass
                    # across the lower third so the shape inside is irregular.
                    mid = y0f + (y1f - y0f) * 0.52
                    acc.quad(shop_lit, (x0f, mid, zb + 0.02), (x1f, mid, zb + 0.02), (x1f, y1f, zb + 0.02), (x0f, y1f, zb + 0.02), (0, 0, 1), 1.0)
                    acc.quad(shop_recess, (x0f, y0f, zb + 0.02), (x1f, y0f, zb + 0.02), (x1f, mid, zb + 0.02), (x0f, mid, zb + 0.02), (0, 0, 1), 1.0)
                    acc.box(shop_shut, (x0f + 0.12, y0f, zb + 0.06), (x1f - 0.16, y0f + 0.42, zb + 0.52), 1.0)
            elif b != door_bay:
                # The light over the window: shops have their fittings on in
                # daylight, and the bright band at the head of the opening with
                # the dark floor under it is what a shop window looks like from
                # across a street. Without it every opening is one value from
                # top to bottom, which is the other half of reading as a panel.
                acc.quad(lamp, (ox0 + 0.06, hi - 0.26, -0.62), (ox1 - 0.06, hi - 0.26, -0.62),
                         (ox1 - 0.06, hi - 0.02, -0.62), (ox0 + 0.06, hi - 0.02, -0.62), (0, 0, 1), 1.0)
                # What is in this window, and at what distance. Everything the
                # room holds is three metres back, so each opening gets its own
                # display a hand's width off the glass: a platform, three goods
                # on it, and on some openings a shelf above at head height. The
                # depths are what the eye reads, not the goods.
                pod = 0.40 + 0.12 * (v % 3)
                acc.box(display_b, (ox0 + 0.08, lo, -0.98), (ox1 - 0.08, lo + pod, -0.58), 1.0)
                for j in range(3):
                    gx = ox0 + 0.14 + j * (ox1 - ox0 - 0.28) / 3.0
                    gw = (ox1 - ox0 - 0.36) / 3.0
                    tone = display_a if (v + j) % 3 else display_lit
                    acc.box(tone, (gx, lo + pod, -0.94), (gx + gw, lo + pod + 0.20 + 0.13 * ((v + j) % 3), -0.62), 1.0)
                if v % 4 == 1:
                    acc.box(trim, (ox0 + 0.06, 1.72, -1.24), (ox1 - 0.06, 1.78, -0.98), 1.0)
                    for j in range(2):
                        gx = ox0 + 0.18 + j * (ox1 - ox0) * 0.44
                        acc.box(display_a if j else display_lit, (gx, 1.78, -1.20), (gx + (ox1 - ox0) * 0.26, 2.02, -1.00), 1.0)
                if v % 5 == 2:
                    # A shop with its blind half down: the top of the opening is
                    # shut and the bottom shows the display.
                    acc.quad(blind, (ox0, hi - 1.05, -0.40), (ox1, hi - 1.05, -0.40), (ox1, hi, -0.40), (ox0, hi, -0.40), (0, 0, 1), 1.0)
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
                # A doorway is a way into a building, not a pane set in the wall.
                # Behind the leaf there was nothing but the room seven metres
                # back, so the opening read as a flat pale rectangle with no
                # depth whatever its colour. A lobby: side walls, a ceiling at
                # the head, an inner wall with a lit opening in it, and a lamp.
                vd = -2.60
                acc.quad(lobby, [(dx0, 0.0, 0.0), (dx0, 0.0, vd), (dx0, door_top, vd), (dx0, door_top, 0.0)], (1, 0, 0), 2.0)
                acc.quad(lobby, [(dx1, 0.0, vd), (dx1, 0.0, 0.0), (dx1, door_top, 0.0), (dx1, door_top, vd)], (-1, 0, 0), 2.0)
                acc.quad(lobby, [(dx0, door_top, vd), (dx1, door_top, vd), (dx1, door_top, 0.0), (dx0, door_top, 0.0)], (0, 1, 0), 2.0)
                acc.quad(lobby, [(dx0, 0.0, vd), (dx1, 0.0, vd), (dx1, door_top, vd), (dx0, door_top, vd)], (0, 0, 1), 2.0)
                # The inner opening, lit, with the first tread of the stair in
                # it: the eye follows the light and the depth, and the doorway
                # stops being a rectangle.
                iw = 1.00
                acc.quad(lit_room, (cx - iw * 0.5, 0.0, vd + 0.03), (cx + iw * 0.5, 0.0, vd + 0.03),
                         (cx + iw * 0.5, door_top - 0.30, vd + 0.03), (cx - iw * 0.5, door_top - 0.30, vd + 0.03), (0, 0, 1), 1.0)
                acc.box(fitting, (cx - iw * 0.5, 0.0, vd + 0.04), (cx + iw * 0.5, 0.34, vd + 0.42), 1.0)
                acc.box(fitting, (cx - iw * 0.5, 0.34, vd + 0.04), (cx + iw * 0.5, 0.62, vd + 0.26), 1.0)
                acc.box(lamp, (cx - 0.22, door_top - 0.06, -1.30), (cx + 0.22, door_top - 0.02, -1.00), 1.0)
            else:
                window_bay(acc, m, bx0, bx1, x0, x1, 0.0, storey, SILL_Y, SILL_Y + WIN_H, tile, trim_tile, bar=0.025)
                window_room(acc, window_mats, x0, x1, SILL_Y, SILL_Y + WIN_H, h(seed, 0, b))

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
            window_room(acc, window_mats, x0, x1, sill, top, h(seed, s, b))

    height = gh + (storeys - 1) * storey

    # A plinth. The wall used to meet the pavement as a bare edge, which is the
    # first thing the eye catches at street level: nothing at the base to catch
    # the light and nothing to stop the pavement at. 35 cm of stone, 6 cm proud
    # of the wall on every side, so the base has a shadow line and a change of
    # material. It runs through the door openings on purpose - a step up into a
    # shop is what the pavement does here anyway.
    plinth = piece.material("plinth", "stone", roughness=0.92)
    acc.box(plinth, (-half - 0.06, -0.15, -DEPTH - 0.06), (half + 0.06, PLINTH_H, 0.06), 0.9)

    # Splash and drip. No plaster map in the library carries staining - all
    # three are smooth painted plaster, four levels of luminance spread out of
    # 255 - so the wall gets its dirt from geometry instead: a band of coverage
    # standing 12 mm proud of the wall, dense at the ground and gone by 1.75 m,
    # with blotches and the drips that run down from every sill. The colour is
    # the material's own, so the same map darkens brick, stone and plaster.
    grime = piece.material("grime", None, colour=[0.30, 0.27, 0.23, 1.0], roughness=0.96,
                           image="tex/wall-grime.png")
    gx, gz = half + 0.012, 0.012
    def grime_band(corners, horizontals):
        uvs = [(u / 3.0, 1.0 - c[1] / GRIME_H) for c, u in zip(corners, horizontals)]
        acc.quad_uv(grime, corners, face_normal(corners), uvs)
    y0, y1 = 0.0, GRIME_H
    grime_band([(-gx, y0, gz), (gx, y0, gz), (gx, y1, gz), (-gx, y1, gz)], [-gx, gx, gx, -gx])
    grime_band([(gx, y0, -DEPTH - gz), (-gx, y0, -DEPTH - gz), (-gx, y1, -DEPTH - gz), (gx, y1, -DEPTH - gz)],
               [gx, -gx, -gx, gx])
    grime_band([(gx, y0, -DEPTH - gz), (gx, y0, gz), (gx, y1, gz), (gx, y1, -DEPTH - gz)],
               [-DEPTH - gz, gz, gz, -DEPTH - gz])
    grime_band([(-gx, y0, gz), (-gx, y0, -DEPTH - gz), (-gx, y1, -DEPTH - gz), (-gx, y1, gz)],
               [gz, -DEPTH - gz, -DEPTH - gz, gz])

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
        # The window display. Everything in the room was three and four metres
        # back - counter, shelving, stock - so the metre behind the glass was
        # empty and the pane read as a flat panel with a glow behind it. A
        # platform a hand's width off the glass with goods on it at eye height
        # puts a surface just behind the pane, and the counter and the back wall
        # behind that: three depths, which is what reads as a shop.
        for b in range(bays):
            cx = -half + (b + 0.5) * bay
            v = h(seed, b + 31)
            pod = 0.42 + 0.10 * (v % 3)
            acc.box(fitting, (cx - bay * 0.34, 0.36, -0.98), (cx + bay * 0.34, 0.36 + pod, -0.60), 1.0)
            for j in range(3):
                gx = cx - bay * 0.28 + j * bay * 0.28
                top_y = 0.36 + pod
                tone = stock_a if (v + j) % 2 == 0 else stock_b
                acc.box(tone, (gx, top_y, -0.94), (gx + bay * 0.17, top_y + 0.16 + 0.11 * ((v + j) % 3), -0.64), 1.0)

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
# Every ground floor that faces the street is a shopfront. The three "plain"
# buildings used to be bare wall at street level, and one of them (b03) is the
# nearest building on the left of the hero camera: ten metres of blank grey
# wall in the foreground of the shot, with all the writing twenty metres down
# the row. A street reads by the writing along it, so the ground floors are
# shops, and every shop carries a named fascia.
PLAN = [
    ("brick",   3, 4, "shop"),
    ("plaster", 2, 3, "door"),
    ("stone",   3, 5, "shop"),
    ("brick",   2, 4, "shop"),
    ("plaster", 4, 3, "shop"),
    ("stone",   2, 4, "door"),
    ("brick",   3, 5, "shop"),
    ("plaster", 3, 4, "shop"),
    ("stone",   3, 3, "shop"),
    ("brick",   2, 4, "door"),
    ("plaster", 2, 5, "shop"),
    ("stone",   2, 3, "shop"),
]

# Which shopfronts have their sign lit. One in the near field on the right, so
# the eye has somewhere to go in the hero frame; the rest are painted boards.
LIT_BUILDINGS = {4}
SETBACK = [0.00, 0.35, 0.10, 0.50, 0.00, 0.25, 0.15, 0.45, 0.05, 0.30, 0.20, 0.00]


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    rows = []
    for i, (family, bays, storeys, ground) in enumerate(PLAN):
        name = "b%02d-%s.glb" % (i, family)
        path, width, height = building(name, family, bays, storeys, ground, seed=i + 1)
        rows.append((i, name, width, height, SETBACK[i]))
        print("wrote %-22s %5.1f m wide  %5.1f m tall  %-6s" % (name, width, height, ground))

    # The corner lot: the gap between the end of the row and Balboa's south
    # face is 7.14 m of frontage. Built as a single-storey neighbour so a metre
    # of Balboa's pale end wall still shows above its roof, and cut to that exact
    # width rather than a bay multiple because it has to meet the corner store
    # flush.
    path, width, height = building("b12-corner-brick.glb", "brick", 2, 1, "door", width=7.14, storey_h=2.70, seed=21)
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
        building(name, family, bays, storeys, ground, far=True, seed=i + 41)
    building("b12-corner-brick-far.glb", "brick", 2, 1, "door", width=7.14, storey_h=2.70, far=True, seed=61)
    print("wrote the far-row variants")


if __name__ == "__main__":
    main()
