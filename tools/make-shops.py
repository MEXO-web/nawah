"""Builds shops from parts, one GLB per shop, from a list of specs.

A shop is not a downloaded building. It is our wall panels with a real material
map, a shopfront at ground level (stall riser, glazing, mullions, fascia band
and sign board), an entrance, upper storeys of windows, and a party wall each
side. Which parts a shop gets is the spec, so two shops differ because their
parts differ.

The spec list is scenes/shops.txt, one line per shop:

    name family bays storeys front entrance
    front:    open | shuttered
    entrance: left | centre | right

Run from the repository root: python3 tools/make-shops.py
It writes scenes/shop/<name>.glb and rewrites the block between the SHOP markers
in scenes/street-real.nawah, so adding a shop is adding a line and running it.
"""
import importlib.util
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
spec = importlib.util.spec_from_file_location("facadekit", os.path.join(ROOT, "tools", "make-facade-kit.py"))
fk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(fk)

OUT_DIR = os.path.join(ROOT, "scenes", "shop")
LIST = os.path.join(ROOT, "scenes", "shops.txt")
SCENE = os.path.join(ROOT, "scenes", "street-real.nawah")

STALL = 0.55          # stall riser under the shop glazing
SHOP_HEAD = 3.05      # head of the shopfront glazing
FASCIA_TOP = 3.75     # top of the fascia band
DEPTH = 8.0


def shop(name, family, bays, storeys, front, entrance):
    f = fk.FAMILY[family]
    bay, storey, tile, win_f = f["bay"], f["storey"], f["tile"], f["win"]
    trim_tile = 1.0
    win_w = bay * win_f

    piece = fk.Piece()
    body = piece.material(family, family, roughness=0.85)
    trim = piece.material("trim", "concrete", roughness=0.75)
    glass = piece.material("glass", None, colour=[0.05, 0.06, 0.065, 1.0], roughness=0.08)
    metal = piece.material("metal", None, colour=[0.16, 0.17, 0.18, 1.0], roughness=0.45)
    sign = piece.material("sign", None, colour=[0.10, 0.11, 0.12, 1.0], roughness=0.6)
    m = (body, trim, glass)
    acc = fk.Acc()

    width = bays * bay
    half = width * 0.5
    gh = FASCIA_TOP

    # --- ground floor: shopfront -------------------------------------------
    acc.box(trim, (-half, 0.0, 0.0), (half, STALL, 0.10), trim_tile)              # stall riser
    acc.box(trim, (-half, SHOP_HEAD, 0.0), (half, FASCIA_TOP, 0.14), trim_tile)    # fascia band
    acc.box(sign, (-half + 0.30, SHOP_HEAD + 0.10, 0.14), (half - 0.30, FASCIA_TOP - 0.12, 0.19), 1.0)  # sign board

    door_centre = {"left": -half + bay * 0.5, "centre": 0.0, "right": half - bay * 0.5}[entrance]
    door_w = 1.15
    dx0, dx1 = door_centre - door_w * 0.5, door_centre + door_w * 0.5

    if front == "shuttered":
        # A closed shop: the glazing is behind a roller shutter, so the whole
        # opening is one flat metal face with a guide rail each side.
        acc.quad(metal, (-half + 0.12, STALL, -0.06), (half - 0.12, STALL, -0.06),
                 (half - 0.12, SHOP_HEAD, -0.06), (-half + 0.12, SHOP_HEAD, -0.06), (0, 0, 1), 1.0)
        acc.box(trim, (-half + 0.06, STALL, 0.0), (-half + 0.16, SHOP_HEAD, 0.06), trim_tile)
        acc.box(trim, (half - 0.16, STALL, 0.0), (half - 0.06, SHOP_HEAD, 0.06), trim_tile)
    else:
        # Glazing, split into panes by mullions, set back behind the frame.
        panes = max(2, bays * 2)
        span = width - 0.30
        pane_w = span / panes
        for p in range(panes):
            px0 = -half + 0.15 + p * pane_w
            px1 = px0 + pane_w
            if px1 > dx0 and px0 < dx1:
                continue   # the entrance takes this pane
            acc.quad(glass, (px0 + 0.05, STALL, -0.10), (px1 - 0.05, STALL, -0.10),
                     (px1 - 0.05, SHOP_HEAD, -0.10), (px0 + 0.05, SHOP_HEAD, -0.10), (0, 0, 1), 1.0)
            acc.box(metal, (px0, STALL, -0.10), (px0 + 0.05, SHOP_HEAD, 0.0), 1.0)
        acc.box(metal, (half - 0.20, STALL, -0.10), (half - 0.15, SHOP_HEAD, 0.0), 1.0)
        acc.box(metal, (-half + 0.15, SHOP_HEAD - 0.12, -0.10), (half - 0.15, SHOP_HEAD, 0.0), 1.0)
        # Entrance: a dark reveal with a metal frame, so it reads as a way in.
        acc.quad(glass, (dx0, 0.0, -0.16), (dx1, 0.0, -0.16), (dx1, SHOP_HEAD - 0.15, -0.16), (dx0, SHOP_HEAD - 0.15, -0.16), (0, 0, 1), 1.0)
        acc.quad(trim, (dx0, 0.0, 0.0), (dx0, 0.0, -0.16), (dx0, SHOP_HEAD - 0.15, -0.16), (dx0, SHOP_HEAD - 0.15, 0.0), (1, 0, 0), trim_tile)
        acc.quad(trim, (dx1, 0.0, 0.0), (dx1, 0.0, -0.16), (dx1, SHOP_HEAD - 0.15, -0.16), (dx1, SHOP_HEAD - 0.15, 0.0), (-1, 0, 0), trim_tile)
        acc.box(metal, (dx0 - 0.06, SHOP_HEAD - 0.15, 0.0), (dx1 + 0.06, SHOP_HEAD - 0.02, 0.08), 1.0)
        acc.box(trim, (dx0 - 0.25, 0.0, 0.0), (dx1 + 0.25, 0.12, 0.40), trim_tile)   # step

    # Wall either side of the fascia up to the first floor.
    acc.quad(body, (-half, FASCIA_TOP, 0.0), (half, FASCIA_TOP, 0.0), (half, gh + storey, 0.0), (-half, gh + storey, 0.0), (0, 0, 1), tile)

    # --- upper storeys ------------------------------------------------------
    for s in range(1, storeys):
        base = gh + (s - 1) * storey
        sill = base + fk.SILL_Y
        top = sill + fk.WIN_H
        for b in range(bays):
            cx = -half + b * bay + bay * 0.5
            x0, x1 = cx - win_w * 0.5, cx + win_w * 0.5
            fk.window_bay(acc, m, x0, x1, base, base + storey, sill, top, tile, trim_tile)

    height = gh + (storeys - 1) * storey

    acc.quad(body, (-half, 0.0, -DEPTH), (-half, 0.0, 0.0), (-half, height, 0.0), (-half, height, -DEPTH), (-1, 0, 0), tile)
    acc.quad(body, (half, 0.0, 0.0), (half, 0.0, -DEPTH), (half, height, -DEPTH), (half, height, 0.0), (1, 0, 0), tile)
    acc.quad(body, (-half, 0.0, -DEPTH), (half, 0.0, -DEPTH), (half, height, -DEPTH), (-half, height, -DEPTH), (0, 0, -1), tile)
    acc.quad(body, (-half, height, 0.0), (half, height, 0.0), (half, height, -DEPTH), (-half, height, -DEPTH), (0, 1, 0), tile)

    for sx in (-1.0, 1.0):
        x = sx * half
        acc.box(trim, (x - 0.09, 0.0, 0.0), (x + 0.09, height, 0.07), trim_tile)
    acc.box(trim, (-half - 0.20, height, 0.0), (half + 0.20, height + 0.26, 0.24), trim_tile)
    acc.box(body, (-half - 0.06, height + 0.26, 0.0), (half + 0.06, height + 0.72, 0.16), tile)

    for material, g in sorted(acc.groups.items()):
        piece.primitives.append({"positions": g["positions"], "normals": g["normals"], "uvs": g["uvs"],
                                 "indices": g["indices"], "material": material})
    path = os.path.join(OUT_DIR, name + ".glb")
    piece.save(path)
    return path, width, height


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    entries = []
    for line in open(LIST):
        line = line.split("#")[0].strip()
        if not line:
            continue
        name, family, bays, storeys, front, entrance = line.split()
        path, width, height = shop(name, family, int(bays), int(storeys), front, entrance)
        entries.append((name, width, height))
        print("wrote %-14s %5.1f m wide  %5.1f m tall" % (name, width, height))

    lines = []
    z = 6.0
    for i, (name, width, height) in enumerate(entries):
        side = 1.0   # the shops stand in a row on the right; the left is frontage
        setback = 0.05 + 0.10 * (i % 3)
        lines.append("model scenes/shop/%s.glb at %.2f 0.15 %.2f rot %d" % (name, side * (9.10 + setback), z + width * 0.5, -90 if side > 0 else 90))
        z += width

    scene = open(SCENE).read().splitlines()
    out, inside = [], False
    for l in scene:
        if l.startswith("# BEGIN SHOPS"):
            out.append(l)
            out.extend(lines)
            inside = True
            continue
        if l.startswith("# END SHOPS"):
            inside = False
        if not inside:
            out.append(l)
    open(SCENE, "w").write("\n".join(out) + "\n")
    print("placed %d shops, %.1f m of frontage" % (len(lines), z - 6.0))


if __name__ == "__main__":
    main()
