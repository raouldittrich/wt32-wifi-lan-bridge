# SPDX-FileCopyrightText: 2026 raouldittrich
# SPDX-License-Identifier: MIT
"""Slim inline enclosure for WT32-ETH01 + LM2596 (see README.md).

Rear: DC input. Front: RJ45 with the DC output below it.
Usage:   python enclosure.py [hole diameter of the DC jack in mm]
Creates: STL and STEP files in the current folder.
Coordinates: the interior starts at (0,0,0); x=0 is the inside of the front wall.
"""
import sys
import cadquery as cq

# ---------------- adjustable dimensions (mm) ----------------
DC_HOLE = float(sys.argv[1]) if len(sys.argv) > 1 else 8.2      # 7.8 mm thread
OUT_Z, IN_Z = 6.2, 25.5            # height of the DC jacks front / rear
WT_W = 26.0                        # WT32-ETH01 board width
WT_LEN = 58.3                      # board length without RJ45 overhang
RJ_OVER = 4.5                      # RJ45 overhang beyond the board
WT_UNDER = 15.5                    # space below the board (DC jack, pins)
RJ_W = 16.6                        # opening for the RJ45 jack
LM_L, LM_W = 43.5, 21.0            # LM2596 board
LM_UP = 6.0                        # standoff height
LM_PILOT = 2.1                     # pilot hole for M2.5 straight into plastic
# LM2596 mounting holes, measured from corner OUT+ (x towards IN, y towards OUT-)
LM_HOLES = ((5.9, 18.4), (37.7, 1.8))
LM_X = 72.0                        # start of the LM2596 (distance to antenna)
WALL, FLOOR, LID = 2.4, 2.0, 2.0
CHAMFER = 0.4                      # chamfer on all outer edges
L, W, H = 123.0, 27.0, 33.5        # interior dimensions
# -------------------------------------------------------

MID = W / 2
WT_L, WT_R = MID - WT_W / 2 - .3, MID + WT_W / 2 + .3
BOSSES = ((L - 3.4, 3.4), (L - 3.4, W - 3.4))  # screw posts beside the DC jack
WT_X = RJ_OVER - WALL                          # board edge, RJ45 flush with the outside
SLOTS = (WT_X + WT_LEN + .2, WT_X + WT_LEN + 2.45)  # stopper; 1 = nominal, 2 = spare
HOOKS = ((0.6, 4.0), (W - 4.0, W - 0.6))
HOOK_Z = (H - 2.6, H - 1.0)


def box(x0, x1, y0, y1, z0, z1):
    return (cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False)
            .translate((x0, y0, z0)))


def cyl(x, y, z0, z1, d):
    return cq.Workplane("XY", origin=(x, y, z0)).circle(d / 2).extrude(z1 - z0)


def cyl_x(x0, x1, y, z, d):
    return cq.Workplane("YZ", origin=(x0, 0, 0)).center(y, z).circle(d / 2).extrude(x1 - x0)


def lm_mount(x0, y0, z0):
    """Two screw standoffs plus two supports on the other diagonal."""
    m = box(x0 + 21, x0 + 26, y0 - .8, y0 + 1.5, z0, z0 + LM_UP)
    m = m.union(box(x0 + 32, x0 + 37, y0 + LM_W - 1.5, y0 + LM_W + .8, z0, z0 + LM_UP))
    for x, y in LM_HOLES:
        m = m.union(cyl(x0 + x, y0 + y, z0, z0 + LM_UP, 6))
    return m


def make_test():
    """Fit test: LM2596 standoffs and DC jack hole."""
    t = box(-1, LM_L + 4, -1.5, LM_W + 1.5, 0, 2).union(lm_mount(0, 0, 2))
    t = t.union(box(LM_L + 1.6, LM_L + 4, 3, 18, 0, 17))
    t = t.cut(cyl_x(LM_L, LM_L + 6, 10.5, 9.5, DC_HOLE))
    for x, y in LM_HOLES:
        t = t.cut(cyl(x, y, 1, 12, LM_PILOT))
    return t


def make_base():
    b = box(-WALL, L + WALL, -WALL, W + WALL, -FLOOR, H).edges("|Z").fillet(3)
    b = b.faces("<Z or >Z").chamfer(CHAMFER)
    b = b.cut(box(0, L, 0, W, 0, H + 1))
    # board ledges at the RJ45 end (no pins there)
    b = b.union(box(0, 14, 0, WT_L + 1.4, 0, WT_UNDER))
    b = b.union(box(0, 14, WT_R - 1.4, W, 0, WT_UNDER))
    # front stops left and right of the RJ45 jack
    b = b.union(box(0, WT_X, 0, 4.8, 0, WT_UNDER + 4))
    b = b.union(box(0, WT_X, W - 4.8, W, 0, WT_UNDER + 4))
    # rear centre support between the pin rows
    b = b.union(box(51, 56, MID - 4, MID + 4, 0, WT_UNDER))
    # guides for the adjustable stopper
    for y0, y1 in ((0, 2.6), (W - 2.6, W)):
        b = b.union(box(SLOTS[0] - 1, SLOTS[-1] + 3, y0, y1, 0, WT_UNDER - .5))
    for x in SLOTS:
        b = b.cut(box(x, x + 1.9, 0.8, W - .8, 1.0, H))
    b = b.union(lm_mount(LM_X, MID - LM_W / 2, 0))
    for x, y in LM_HOLES:
        b = b.cut(cyl(LM_X + x, MID - LM_W / 2 + y, -1, LM_UP + 1, LM_PILOT))
    # screw posts for the lid
    for i, (x, y) in enumerate(BOSSES):
        b = b.union(cyl(x, y, 0, H, 6.8)).union(box(x, L, 0 if i == 0 else y, y if i == 0 else W, 0, H))
        b = b.union(box(x - 3.4, x, 0 if i == 0 else y, y if i == 0 else W, 0, H))
        b = b.cut(cyl(x, y, H - 12, H + 1, 2.7))
    # front: RJ45 (open at the top, closed by the lid) and DC output; rear: DC input
    b = b.cut(box(-WALL - 1, .01, MID - RJ_W / 2, MID + RJ_W / 2, WT_UNDER + 1.1, H + 1))
    b = b.cut(cyl_x(-WALL - 1, .01, MID, OUT_Z, DC_HOLE))
    b = b.cut(cyl_x(L - .01, L + WALL + 1, MID, IN_Z, DC_HOLE))
    for y0, y1 in HOOKS:                        # pockets for the lid hooks
        b = b.cut(box(-1.4, .01, y0 - .3, y1 + .3, HOOK_Z[0] - .2, HOOK_Z[1] + .3))
    for i in range(8):                          # vents in both side walls
        b = b.cut(box(22 + 4 * i, 24 + 4 * i, -WALL - 1, W + WALL + 1, WT_UNDER + 4.5, WT_UNDER + 12.5))
    return b


def make_lid():
    d = box(-WALL, L + WALL, -WALL, W + WALL, H, H + LID).edges("|Z").fillet(3)
    d = d.faces("<Z or >Z").chamfer(CHAMFER)
    c = .25
    for y0 in (c, W - c - 1.6):
        d = d.union(box(8, L - 8, y0, y0 + 1.6, H - 3, H))
    for y0, y1 in HOOKS:                        # web + hook
        d = d.union(box(c, c + 1.8, y0, y1, HOOK_Z[0], H))
        d = d.union(box(-1.1, c + .1, y0, y1, HOOK_Z[0], HOOK_Z[1]))
    for x, y in BOSSES:
        d = d.cut(cyl(x, y, H - 1, H + LID + 1, 3.4))
        d = d.cut(cq.Workplane("XY", origin=(x, y, H + LID - 1.6)).circle(1.7)
                  .workplane(offset=1.61).circle(3.2).loft())
    for x0, n in ((22, 8), (76, 8)):            # vents above ESP32 and LM2596
        for i in range(n):
            d = d.cut(box(x0 + 4 * i, x0 + 2 + 4 * i, 5, W - 5, H - 1, H + LID + 1))
    for txt, x in (("LAN", 4), ("18V OUT", 11), ("18V IN", L - 9.5)):
        d = d.cut(cq.Workplane("XY", origin=(x, MID, H + LID - .4))
                  .transformed(rotate=(0, 0, -90)).text(txt, 4.6, 1, kind="bold"))
    return d


def make_stop():
    # open at the bottom so the cables can pass to the front
    return box(0, 1.6, 1.0, W - 1.0, 1.2, WT_UNDER + 6.5).cut(box(-1, 3, 5, W - 5, 0, 11))


if __name__ == "__main__":
    parts = {
        "base": make_base(),
        "lid": make_lid().rotate((0, 0, 0), (1, 0, 0), 180),
        "stopper": make_stop().rotate((0, 0, 0), (0, 1, 0), 90),
        "fit_test": make_test(),
    }
    for name, p in parts.items():
        bb = p.val().BoundingBox()
        p = p.translate((-bb.xmin, -bb.ymin, -bb.zmin))
        cq.exporters.export(p, name + ".stl", tolerance=.05, angularTolerance=.2)
        cq.exporters.export(p, name + ".step")
        print(f"{name}: {bb.xlen:.1f} x {bb.ylen:.1f} x {bb.zlen:.1f} mm, solids: {p.solids().size()}")
