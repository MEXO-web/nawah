"""Builds the facade kit: modular wall pieces at metre dimensions, with real
openings cut through them and real photographed material maps.

The point is not photogrammetry. A city street is modular boxes with real
material maps and real openings, and the test is that a person looking at it
does not see a box: a window has to be a hole with a reveal, a sill and a
lintel, not a painted rectangle.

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

# The writer resolves a material's set through the street kit's own table, so
# the new families are added to that table rather than to a copy of it.
streetkit.SETS.update({
    "brick": ("Brick/Bricks101", "Bricks101", True),
    "plaster": ("Plaster/Plaster001", "Plaster001", False),   # this set has no AO map
    "stone": ("Stone/PolyHaven/stone_pavers", "stone_pavers", True),
})
SETS = streetkit.SETS

TILE = 2.0
WALL_W = 3.0
STOREY = 3.2
WALL_T = 0.30
WIN_W = 1.20
WIN_H = 1.40
SILL_Y = 0.90


def quad(piece, corners, normal, material, tile=TILE):
    """A quad whose uv comes from whichever two axes vary, so a vertical wall is
    not textured with a stretched horizontal mapping."""
    xs = [c[0] for c in corners]
    ys = [c[1] for c in corners]
    zs = [c[2] for c in corners]
    span = [max(xs) - min(xs), max(ys) - min(ys), max(zs) - min(zs)]
    flat = span.index(min(span))
    u_axis, v_axis = [i for i in (0, 1, 2) if i != flat]
    positions, normals, uvs = [], [], []
    for c in corners:
        positions += list(c)
        normals += list(normal)
        uvs += [c[u_axis] / tile, c[v_axis] / tile]
    piece.primitives.append({"positions": positions, "normals": normals, "uvs": uvs,
                             "indices": [0, 1, 2, 0, 2, 3], "material": material})


def box(piece, lo, hi, material, tile=TILE):
    x0, y0, z0 = lo
    x1, y1, z1 = hi
    quad(piece, [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], (0, 1, 0), material, tile)
    quad(piece, [(x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (x1, y0, z0)], (0, -1, 0), material, tile)
    quad(piece, [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], (0, 0, 1), material, tile)
    quad(piece, [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], (0, 0, -1), material, tile)
    quad(piece, [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], (-1, 0, 0), material, tile)
    quad(piece, [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], (1, 0, 0), material, tile)


def wall_module(family, name):
    """One storey of wall, 3 m wide, with a window cut through it."""
    piece = Piece()
    body = piece.material(family, family, roughness=0.85)
    trim = piece.material("trim", "concrete", roughness=0.75)
    dark = piece.material("recess", None, colour=[0.03, 0.03, 0.035, 1.0], roughness=1.0)

    half = WALL_W * 0.5
    win_half = WIN_W * 0.5
    win_top = SILL_Y + WIN_H
    back = -WALL_T

    # Four bands: below the opening, above it, and one each side. Between them
    # they leave exactly the opening, and each band runs the full width or the
    # full height of the wall so there is no gap to see the sky through.
    quad(piece, [(-half, 0.0, 0.0), (half, 0.0, 0.0), (half, SILL_Y, 0.0), (-half, SILL_Y, 0.0)], (0, 0, 1), body)
    quad(piece, [(-half, win_top, 0.0), (half, win_top, 0.0), (half, STOREY, 0.0), (-half, STOREY, 0.0)], (0, 0, 1), body)
    quad(piece, [(-half, SILL_Y, 0.0), (-win_half, SILL_Y, 0.0), (-win_half, win_top, 0.0), (-half, win_top, 0.0)], (0, 0, 1), body)
    quad(piece, [(win_half, SILL_Y, 0.0), (half, SILL_Y, 0.0), (half, win_top, 0.0), (win_half, win_top, 0.0)], (0, 0, 1), body)

    reveal = 0.18
    quad(piece, [(-win_half, SILL_Y, 0.0), (-win_half, SILL_Y, -reveal), (-win_half, win_top, -reveal), (-win_half, win_top, 0.0)], (1, 0, 0), trim)
    quad(piece, [(win_half, SILL_Y, 0.0), (win_half, SILL_Y, -reveal), (win_half, win_top, -reveal), (win_half, win_top, 0.0)], (-1, 0, 0), trim)
    quad(piece, [(-win_half, win_top, 0.0), (-win_half, win_top, -reveal), (win_half, win_top, -reveal), (win_half, win_top, 0.0)], (0, -1, 0), trim)
    quad(piece, [(-win_half, SILL_Y, 0.0), (-win_half, SILL_Y, -reveal), (win_half, SILL_Y, -reveal), (win_half, SILL_Y, 0.0)], (0, 1, 0), trim)
    quad(piece, [(-win_half, SILL_Y, -reveal), (win_half, SILL_Y, -reveal), (win_half, win_top, -reveal), (-win_half, win_top, -reveal)], (0, 0, 1), dark)

    box(piece, (-win_half - 0.10, SILL_Y - 0.06, 0.0), (win_half + 0.10, SILL_Y + 0.02, 0.12), trim, 1.0)
    box(piece, (-win_half - 0.10, win_top, 0.0), (win_half + 0.10, win_top + 0.14, 0.09), trim, 1.0)

    quad(piece, [(-half, 0.0, back), (-half, 0.0, 0.0), (-half, STOREY, 0.0), (-half, STOREY, back)], (-1, 0, 0), body)
    quad(piece, [(half, 0.0, 0.0), (half, 0.0, back), (half, STOREY, back), (half, STOREY, 0.0)], (1, 0, 0), body)
    quad(piece, [(-half, STOREY, 0.0), (half, STOREY, 0.0), (half, STOREY, back), (-half, STOREY, back)], (0, 1, 0), body)
    quad(piece, [(-half, 0.0, back), (half, 0.0, back), (half, 0.0, 0.0), (-half, 0.0, 0.0)], (0, -1, 0), body)
    quad(piece, [(half, 0.0, back), (-half, 0.0, back), (-half, STOREY, back), (half, STOREY, back)], (0, 0, -1), body)

    path = os.path.join(OUT_DIR, name)
    piece.save(path)
    return path


def facade_row(family, bays, storeys, name):
    """A whole terrace in one piece: `bays` window bays wide and `storeys` tall.

    One model rather than one per module, because every model uploads its own
    copy of the material set and thirty of them would be a gigabyte of texture
    for the same four photographs.
    """
    piece = Piece()
    body = piece.material(family, family, roughness=0.85)
    trim = piece.material("trim", "concrete", roughness=0.75)
    dark = piece.material("recess", None, colour=[0.03, 0.03, 0.035, 1.0], roughness=1.0)
    back = -WALL_T
    win_half = WIN_W * 0.5
    reveal = 0.18
    width = bays * WALL_W
    height = storeys * STOREY
    half = width * 0.5

    for storey in range(storeys):
        base = storey * STOREY
        sill = base + SILL_Y
        top = sill + WIN_H
        for bay in range(bays):
            cx = -half + bay * WALL_W + WALL_W * 0.5
            x0, x1 = cx - win_half, cx + win_half
            pier = WIN_W * 0.75
            quad(piece, [(x0 - pier, base, 0.0), (x0, base, 0.0), (x0, sill, 0.0), (x0 - pier, sill, 0.0)], (0, 0, 1), body)
            quad(piece, [(x1, base, 0.0), (x1 + pier, base, 0.0), (x1 + pier, sill, 0.0), (x1, sill, 0.0)], (0, 0, 1), body)
            quad(piece, [(x0, top, 0.0), (x1, top, 0.0), (x1, base + STOREY, 0.0), (x0, base + STOREY, 0.0)], (0, 0, 1), body)
            quad(piece, [(x1, sill, 0.0), (x1 + pier, sill, 0.0), (x1 + pier, top, 0.0), (x1, top, 0.0)], (0, 0, 1), body)
            quad(piece, [(x0, sill, 0.0), (x0, sill, -reveal), (x0, top, -reveal), (x0, top, 0.0)], (1, 0, 0), trim)
            quad(piece, [(x1, sill, 0.0), (x1, sill, -reveal), (x1, top, -reveal), (x1, top, 0.0)], (-1, 0, 0), trim)
            quad(piece, [(x0, top, 0.0), (x0, top, -reveal), (x1, top, -reveal), (x1, top, 0.0)], (0, -1, 0), trim)
            quad(piece, [(x0, sill, 0.0), (x0, sill, -reveal), (x1, sill, -reveal), (x1, sill, 0.0)], (0, 1, 0), trim)
            quad(piece, [(x0, sill, -reveal), (x1, sill, -reveal), (x1, top, -reveal), (x0, top, -reveal)], (0, 0, 1), dark)
            box(piece, (x0 - 0.10, sill - 0.06, 0.0), (x1 + 0.10, sill + 0.02, 0.12), trim, 1.0)
            box(piece, (x0 - 0.10, top, 0.0), (x1 + 0.10, top + 0.14, 0.09), trim, 1.0)

    quad(piece, [(-half, 0.0, back), (-half, 0.0, 0.0), (-half, height, 0.0), (-half, height, back)], (-1, 0, 0), body)
    quad(piece, [(half, 0.0, 0.0), (half, 0.0, back), (half, height, back), (half, height, 0.0)], (1, 0, 0), body)
    quad(piece, [(half, 0.0, back), (-half, 0.0, back), (-half, height, back), (half, height, back)], (0, 0, -1), body)
    box(piece, (-half - 0.12, height, back), (half + 0.12, height + 0.55, 0.18), trim, 1.0)

    path = os.path.join(OUT_DIR, name)
    piece.save(path)
    return path


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    written = []
    for family in ("brick", "plaster", "stone"):
        written.append(wall_module(family, "wall-%s.glb" % family))
    for family in ("brick", "plaster", "stone"):
        written.append(facade_row(family, 10, 4, "row-%s.glb" % family))
    for path in written:
        print("wrote", os.path.relpath(path, ROOT))


if __name__ == "__main__":
    main()
