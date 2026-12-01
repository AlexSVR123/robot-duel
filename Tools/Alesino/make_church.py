"""The church of the Nativity of Christ in Alesino, modelled from the photograph on spadchyna.info (architectural
reference only; the geometry and every texture here are made for the game):

  red facing brick with light joints; a bright blue metal roof: barrel vaults behind four round gables, the west one
  carrying a large fan light; an eight-sided blue drum under a big gilded onion dome with an Orthodox cross; small
  gilded domes on thin blue drums at the corners; light bands round the arches and the round-headed windows; broad
  steps and a dark wrought-iron canopy over the west door; a small side porch.

Only the west front and part of the south side are on the photograph: the north side mirrors the south, the east end
(the apse) follows the usual arrangement of such churches. Not a survey.

Local frame (cm): +X toward the altar (east end), the entrance at -X, Y across, Z up from the ground. The walls of
the main body are built in the map code from the unit panels below (they break like every house's walls); the roof,
drum, domes, apse and porch are real-size meshes that fall with the roof.

  python -I Tools/Alesino/make_church.py [preview]
"""
import math, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from meshlib import *

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'meshes')
PRE = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'preview')

# ---- the body (cm)
XW, XE = -650.0, 450.0          # west and east faces of the main body
HY = 460.0                      # half width
PLINTH = 90.0                   # floor level above the ground
WALL = 540.0                    # top of the walls (the cornice)
XC = -100.0                     # centre of the crossing (under the drum)
RB = 320.0                      # radius of the barrel vaults and round gables
BRICK, WHITE, BLUE, GOLD, GLASS, IRON, STONE, DOOR, SMOKE, INNER, POT = ('MI_AL_ChurchBrick', 'MI_AL_ChurchWhite', 'MI_AL_ChurchBlue', 'MI_AL_Gold', 'MI_AL_ChurchGlass',
                                                                       'MI_AL_ChurchIron', 'MI_AL_ChurchStone', 'MI_AL_ChurchDoor', 'MI_AL_ChurchSmoke', 'MI_AL_ChurchInner', 'MI_AL_Clay')
PAL = {BRICK: (190, 84, 56), WHITE: (238, 236, 228), BLUE: (30, 70, 190), GOLD: (228, 178, 60), GLASS: (60, 90, 120), IRON: (28, 28, 30), STONE: (176, 170, 158),
       DOOR: (84, 56, 40), SMOKE: (70, 70, 76), INNER: (220, 214, 200), POT: (190, 110, 70), 'wall': (190, 84, 56), 'inner': (220, 214, 200), 'trim': (238, 236, 228),
       'glass': (60, 90, 120), 'door': (84, 56, 40)}

ONION = [(0.45, 0.0), (0.62, 0.08), (0.82, 0.2), (0.95, 0.34), (1.0, 0.48), (0.96, 0.62), (0.84, 0.76), (0.66, 0.9), (0.47, 1.03), (0.31, 1.16), (0.19, 1.3), (0.1, 1.45), (0.04, 1.6), (0.004, 1.72)]


def arc(r, a0, a1, n):
    return [(r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def ring_band(m, plane, pos, cy, cz, r0, r1, a0, a1, depth, slot, n=24, facing=1):
    """a flat band between radii r0 and r1 (an arch moulding) standing `depth` proud of a wall.
    plane 'x': the wall is the plane x = pos, band in (y, z) about (cy, cz), facing +/-X."""
    o = arc(r1, a0, a1, n); i = arc(r0, a0, a1, n)

    def P3(p, d):
        return (pos + d * facing, cy + p[0], cz + p[1]) if plane == 'x' else (cy + p[0], pos + d * facing, cz + p[1])
    for k in range(n):
        q = [P3(i[k], depth), P3(i[k + 1], depth), P3(o[k + 1], depth), P3(o[k], depth)]
        if (plane == 'x') == (facing > 0): m.quad(q[0], q[1], q[2], q[3], slot=slot)
        else: m.quad(q[3], q[2], q[1], q[0], slot=slot)
        for (pa, pb, outer) in ((o[k], o[k + 1], True), (i[k], i[k + 1], False)):
            e = [P3(pa, 0), P3(pb, 0), P3(pb, depth), P3(pa, depth)]
            m.quad(*e, slot=slot, two=True)


def half_disc(m, plane, pos, cy, cz, r, slot, n=24, facing=1, hole=0.0, thick=0.0, back_slot=None):
    """a semicircular wall (the round gable); `hole` leaves a semicircular opening of that radius at its base"""
    pts = arc(r, 0, 180, n); inner = arc(hole, 0, 180, n) if hole > 0 else None

    def P3(p, d=0.0):
        return (pos + d, cy + p[0], cz + p[1]) if plane == 'x' else (cy + p[0], pos + d, cz + p[1])
    for side, d in ((facing, 0.0), (-facing, -facing * thick)) if thick > 0 else ((facing, 0.0),):
        s = slot if side == facing else (back_slot or slot)
        for k in range(n):
            if inner: q = [P3(inner[k], d), P3(pts[k], d), P3(pts[k + 1], d), P3(inner[k + 1], d)]
            else: q = [P3((0, 0), d), P3(pts[k], d), P3(pts[k + 1], d)]
            flip = ((plane == 'x') != (side > 0))
            if len(q) == 4:
                if flip: m.quad(q[3], q[2], q[1], q[0], slot=s)
                else: m.quad(*q, slot=s)
            else:
                n3 = (side, 0, 0) if plane == 'x' else (0, side, 0)
                ids = [m.vert(p, n3) for p in (q[::-1] if flip else q)]
                m.tri(ids[0], ids[1], ids[2], s)


def fan_window(m, plane, pos, cy, cz, r, facing, recess=14.0):
    """a semicircular light with radial bars, set back in the gable"""
    d = -facing * recess
    n = 20
    pts = arc(r, 0, 180, n)

    def P3(p, dd):
        return (pos + dd, cy + p[0], cz + p[1]) if plane == 'x' else (cy + p[0], pos + dd, cz + p[1])
    nrm3 = (facing, 0, 0) if plane == 'x' else (0, facing, 0)
    c = m.vert(P3((0, 0), d), nrm3, (0.5, 0.0))
    ids = [m.vert(P3(p, d), nrm3, (0.5 + p[0] / (2 * r), p[1] / r)) for p in pts]
    for k in range(n):
        if (plane == 'x') == (facing > 0): m.tri(c, ids[k], ids[k + 1], GLASS)
        else: m.tri(c, ids[k + 1], ids[k], GLASS)
    # the reveal and the bars
    for k in range(n):
        q = [P3(pts[k], 0), P3(pts[k + 1], 0), P3(pts[k + 1], d), P3(pts[k], d)]
        m.quad(*q, slot=WHITE, two=True)
    ring_band(m, plane, pos + d, cy, cz, r * 0.94, r, 0, 180, 4.0, WHITE, n, facing)
    ring_band(m, plane, pos + d, cy, cz, r * 0.42, r * 0.47, 0, 180, 4.0, WHITE, 12, facing)
    for a in (30, 60, 90, 120, 150):
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        p0, p1 = (ca * r * 0.45, sa * r * 0.45), (ca * r * 0.95, sa * r * 0.95)
        w = 3.2
        side = (-sa * w, ca * w)
        q = [P3((p0[0] - side[0], p0[1] - side[1]), d + facing * 4), P3((p0[0] + side[0], p0[1] + side[1]), d + facing * 4),
             P3((p1[0] + side[0], p1[1] + side[1]), d + facing * 4), P3((p1[0] - side[0], p1[1] - side[1]), d + facing * 4)]
        m.quad(*q, slot=WHITE, two=True)
    base = [P3((-r, 0), d + facing * 4), P3((r, 0), d + facing * 4), P3((r, 5), d + facing * 4), P3((-r, 5), d + facing * 4)]
    m.quad(*base, slot=WHITE, two=True)


def cross(m, base, h, slot=GOLD, yaxis=True):
    """a three-bar Orthodox cross on a ball; the bars lie along Y (so the cross faces west / east)"""
    x, y, z = base
    t = h * 0.045
    m.lathe([(0.01, 0), (h * 0.075, h * 0.02), (h * 0.1, h * 0.07), (h * 0.075, h * 0.12), (0.01, h * 0.14)], sides=10, slot=m.slot(slot), centre=(x, y, z))
    z0 = z + h * 0.12
    m.box((x - t, y - t, z0), (x + t, y + t, z0 + h * 0.9), slot=m.slot(slot))
    for (zz, half) in ((0.78, 0.13), (0.62, 0.3)):
        m.box((x - t, y - h * half, z0 + h * zz - t), (x + t, y + h * half, z0 + h * zz + t), slot=m.slot(slot))
    # the slanted foot bar
    a = math.radians(22.0); hl = h * 0.17
    p = [(x - t, y - hl, z0 + h * 0.3 + hl * math.tan(a)), (x - t, y + hl, z0 + h * 0.3 - hl * math.tan(a))]
    for sx in (-t, t):
        pass
    m.quad((x + t, y - hl, z0 + h * 0.3 + hl * math.tan(a) - t), (x + t, y + hl, z0 + h * 0.3 - hl * math.tan(a) - t), (x + t, y + hl, z0 + h * 0.3 - hl * math.tan(a) + t), (x + t, y - hl, z0 + h * 0.3 + hl * math.tan(a) + t), slot=slot, two=True)
    m.quad((x - t, y - hl, z0 + h * 0.3 + hl * math.tan(a) - t), (x - t, y + hl, z0 + h * 0.3 - hl * math.tan(a) - t), (x - t, y + hl, z0 + h * 0.3 - hl * math.tan(a) + t), (x - t, y - hl, z0 + h * 0.3 + hl * math.tan(a) + t), slot=slot, two=True)
    m.quad((x - t, y - hl, z0 + h * 0.3 + hl * math.tan(a) + t), (x + t, y - hl, z0 + h * 0.3 + hl * math.tan(a) + t), (x + t, y + hl, z0 + h * 0.3 - hl * math.tan(a) + t), (x - t, y + hl, z0 + h * 0.3 - hl * math.tan(a) + t), slot=slot, two=True)


def onion(m, centre, r, slot=GOLD, sides=20, uwraps=10.0):
    prof = [(p[0] * r, p[1] * r) for p in ONION]
    m.lathe(prof, sides=sides, slot=m.slot(slot), centre=centre, vscale=1.0 / max(1.0, r * 0.35), uwraps=uwraps)
    return centre[2] + ONION[-1][1] * r


def octagon(r, a0=22.5): return [(r * math.cos(math.radians(a0 + 45.0 * k)), r * math.sin(math.radians(a0 + 45.0 * k))) for k in range(8)]


def prism(m, c, r0, r1, z0, z1, slot, n=8, a0=22.5, cap=True, uv_h=1.0):
    """an n-sided frustum with flat faces"""
    b = [(c[0] + r0 * math.cos(math.radians(a0 + 360.0 / n * k)), c[1] + r0 * math.sin(math.radians(a0 + 360.0 / n * k))) for k in range(n)]
    t = [(c[0] + r1 * math.cos(math.radians(a0 + 360.0 / n * k)), c[1] + r1 * math.sin(math.radians(a0 + 360.0 / n * k))) for k in range(n)]
    for k in range(n):
        k2 = (k + 1) % n
        m.quad((b[k][0], b[k][1], z0), (b[k2][0], b[k2][1], z0), (t[k2][0], t[k2][1], z1), (t[k][0], t[k][1], z1), slot=slot, uv=((0, 0), (1, 0), (1, uv_h), (0, uv_h)))
    if cap: m.poly([(p[0], p[1], z1) for p in t], slot=m.slot(slot))


# ------------------------------------------------------------------ the roof: vaults, gables, shoulders, cornice
def roof():
    m = Mesh('SM_AL_ChurchRoof', [BLUE, BRICK, WHITE, GLASS, INNER])
    n = 20
    OV = 16.0                                   # the roofing oversails the gables
    # the long vault (west gable to east gable) and the cross vault
    prof = arc(RB + 6, 0, 180, n)
    for k in range(n):
        (ya, za), (yb, zb) = prof[k], prof[k + 1]
        na, nb = nrm((0, ya, za)), nrm((0, yb, zb))
        u0, u1 = k / n * 10.0, (k + 1) / n * 10.0
        m.quad((XE + OV, ya, WALL + za), (XE + OV, yb, WALL + zb), (XW - OV, yb, WALL + zb), (XW - OV, ya, WALL + za), slot=BLUE, n=[na, nb, nb, na], uv=((0, u0), (0, u1), (11.3, u1), (11.3, u0)))
        (xa, za), (xb, zb) = prof[k], prof[k + 1]
        na, nb = nrm((xa, 0, za)), nrm((xb, 0, zb))
        m.quad((XC + xa, -HY - OV, WALL + za), (XC + xb, -HY - OV, WALL + zb), (XC + xb, HY + OV, WALL + zb), (XC + xa, HY + OV, WALL + za), slot=BLUE, n=[na, nb, nb, na], uv=((0, u0), (0, u1), (9.5, u1), (9.5, u0)))
    # the edge of the roofing over each gable (a blue rim), the gables themselves
    for (plane, pos, cy, facing) in (('x', XW, 0.0, -1), ('x', XE, 0.0, 1), ('y', -HY, XC, -1), ('y', HY, XC, 1)):
        ring_band(m, plane, pos + facing * OV, cy, WALL, RB - 2, RB + 6, 0, 180, 0.0, BLUE, n, facing)
        west = plane == 'x' and facing < 0
        half_disc(m, plane, pos, cy, WALL, RB, BRICK, n, facing, hole=190.0 if west else 0.0)
        half_disc(m, plane, pos - facing * 40.0, cy, WALL, RB, INNER, n, -facing)
        ring_band(m, plane, pos, cy, WALL, RB - 44, RB - 8, 0, 180, 5.0, WHITE, n, facing)             # the light band under the roof's edge
        if west:
            ring_band(m, plane, pos, cy, WALL, 190.0, 222.0, 0, 180, 6.0, WHITE, n, facing)
            fan_window(m, plane, pos, cy, WALL + 4, 190.0, facing)
        else:
            # a small round-headed light in the other gables
            ring_band(m, plane, pos, cy, WALL + 60, 70.0, 92.0, 0, 360, 5.0, WHITE, 20, facing)
            ring_band(m, plane, pos, cy, WALL + 60, 0.5, 70.0, 0, 360, -6.0, GLASS, 20, facing)
    # the shoulders: low hipped roofs over the four corners, rising to the vaults
    for sx in (-1, 1):
        for sy in (-1, 1):
            x_out = XW - OV if sx < 0 else XE + OV
            x_in = XC + sx * RB
            y_out, y_in = sy * (HY + OV), sy * RB
            z0, z1 = WALL + 6, WALL + 96
            apex = (x_in, y_in, z1)
            a, b, c = (x_out, y_out, z0), (x_in, y_out, z0), (x_out, y_in, z0)
            # two sloping faces and the flat strip to the vaults
            q1 = [a, b, (x_in, y_in, z1), (x_out, y_in, z1 * 0 + z0 + 60)]
            if sx * sy > 0: m.quad(a, b, apex, (x_out, y_in, z0 + 70), slot=BLUE)
            else: m.quad(b, a, (x_out, y_in, z0 + 70), apex, slot=BLUE)
            m.box((min(x_out, x_in), min(y_out, y_in), WALL - 2), (max(x_out, x_in), max(y_out, y_in), WALL + 6), slot=m.slot(BLUE))
    # the cornice: a white band with dentils under the eaves all round
    for (x0, y0, x1, y1) in ((XW - 10, -HY - 10, XE + 10, -HY + 2), (XW - 10, HY - 2, XE + 10, HY + 10), (XW - 10, -HY - 10, XW + 2, HY + 10), (XE - 2, -HY - 10, XE + 10, HY + 10)):
        m.box((x0, y0, WALL - 26), (x1, y1, WALL), slot=m.slot(WHITE))
    for i in range(int((XE - XW) / 34)):
        x = XW + 17 + i * 34
        for sy in (-1, 1): m.box((x - 7, sy * HY - (0 if sy < 0 else -2) - (14 if sy < 0 else 0), WALL - 40), (x + 7, sy * HY + (14 if sy > 0 else 0) + (0 if sy > 0 else -2) + (0), WALL - 26), slot=m.slot(WHITE))
    for i in range(int(2 * HY / 34)):
        y = -HY + 17 + i * 34
        m.box((XW - 14, y - 7, WALL - 40), (XW, y + 7, WALL - 26), slot=m.slot(WHITE)); m.box((XE, y - 7, WALL - 40), (XE + 14, y + 7, WALL - 26), slot=m.slot(WHITE))
    m.flags = F_COLLIDE_COMPLEX
    return m


def drum():
    """the eight-sided drum, its skirt on the crossing, the collar, the great onion dome and its cross"""
    m = Mesh('SM_AL_ChurchDrum', [BLUE, GOLD, WHITE])
    c = (XC, 0.0)
    z0 = WALL + RB * 0.74
    prism(m, c, 300.0, 190.0, z0, z0 + 130, BLUE, cap=False)                    # the skirt (a low eight-sided tent)
    prism(m, c, 196.0, 196.0, z0 + 130, z0 + 144, BLUE, cap=False)
    zd = z0 + 144
    prism(m, c, 160.0, 160.0, zd, zd + 240, BLUE, cap=False, uv_h=2.0)          # the drum
    # panel frames on the drum's faces, a gilded cross on the west face
    oc = octagon(161.5)
    for k in range(8):
        a, b = oc[k], oc[(k + 1) % 8]
        mid = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
        out = nrm((mid[0], mid[1], 0)); tang = nrm((b[0] - a[0], b[1] - a[1], 0))
        wl = math.hypot(b[0] - a[0], b[1] - a[1]) * 0.36
        for (t0, t1, za, zb) in ((-wl, -wl + 5, 26, 214), (wl - 5, wl, 26, 214), (-wl, wl, 26, 31), (-wl, wl, 209, 214)):
            p = [np.array([c[0] + mid[0], c[1] + mid[1], 0.0]) + tang * t + out * 1.5 for t in (t0, t1)]
            m.quad((p[0][0], p[0][1], zd + za), (p[1][0], p[1][1], zd + za), (p[1][0], p[1][1], zd + zb), (p[0][0], p[0][1], zd + zb), slot=BLUE, two=True)
        if out[0] < -0.9:
            cx0 = np.array([c[0] + mid[0], c[1] + mid[1], 0.0]) + out * 2.5
            for (t0, t1, za, zb) in ((-4, 4, 70, 170), (-22, 22, 130, 138), (-12, 12, 150, 156)):
                p = [cx0 + tang * t for t in (t0, t1)]
                m.quad((p[0][0], p[0][1], zd + za), (p[1][0], p[1][1], zd + za), (p[1][0], p[1][1], zd + zb), (p[0][0], p[0][1], zd + zb), slot=GOLD, two=True)
    zt = zd + 240
    prism(m, c, 160.0, 186.0, zt, zt + 18, BLUE, cap=False)                      # the flared collar
    prism(m, c, 186.0, 186.0, zt + 18, zt + 30, BLUE, cap=True)
    m.lathe([(150, zt + 30), (150, zt + 44), (96, zt + 52), (84, zt + 60)], sides=20, slot=m.slot(GOLD), centre=(c[0], c[1], 0))
    top = onion(m, (c[0], c[1], zt + 58), 186.0, GOLD, 24, 14.0)
    cross(m, (c[0], c[1], top - 6), 190.0)
    m.flags = F_COLLIDE_COMPLEX
    return m


def small_dome():
    """a corner dome: a thin blue drum on a block, a gilded onion and cross; pivot on the roof under it"""
    m = Mesh('SM_AL_ChurchDomeSmall', [BLUE, GOLD])
    prism(m, (0, 0), 46.0, 40.0, 0, 30, BLUE, n=8, cap=True)
    m.lathe([(27, 30), (27, 176), (34, 180), (34, 190), (24, 196)], sides=10, slot=m.slot(BLUE))
    top = onion(m, (0, 0, 194), 52.0, GOLD, 14, 6.0)
    cross(m, (0, 0, top - 3), 70.0)
    m.flags = F_COLLIDE_COMPLEX
    return m


def apse():
    """the altar apse at the east end: a half-round brick wall with two lights and a half-cone blue roof.
    Pivot on the ground at the middle of the body's east face; +X points east."""
    m = Mesh('SM_AL_ChurchApse', [BRICK, WHITE, BLUE, GLASS, STONE, INNER])
    R, Hh = 300.0, 470.0
    n = 16
    pts = arc(R, -90, 90, n)
    for k in range(n):
        (xa, ya), (xb, yb) = pts[k], pts[k + 1]
        na, nb = nrm((xa, ya, 0)), nrm((xb, yb, 0))
        m.quad((xa, ya, 0), (xb, yb, 0), (xb, yb, PLINTH), (xa, ya, PLINTH), slot=STONE, n=[na, nb, nb, na])
        m.quad((xa * 0.985, ya * 0.985, PLINTH), (xb * 0.985, yb * 0.985, PLINTH), (xb * 0.985, yb * 0.985, Hh), (xa * 0.985, ya * 0.985, Hh), slot=BRICK, n=[na, nb, nb, na],
               uv=((k / n * 9.4, 0), ((k + 1) / n * 9.4, 0), ((k + 1) / n * 9.4, 3.8), (k / n * 9.4, 3.8)))
        m.quad((xa, ya, Hh - 24), (xb, yb, Hh - 24), (xb, yb, Hh), (xa, ya, Hh), slot=WHITE, n=[na, nb, nb, na])
        m.quad((xa * 1.03, ya * 1.03, Hh), (xb * 1.03, yb * 1.03, Hh), (0, 0, Hh + 150), (0, 0, Hh + 150), slot=BLUE, n=[nrm((xa, ya, R * 0.6)), nrm((xb, yb, R * 0.6)), (0, 0, 1), (0, 0, 1)])
    for a in (-48.0, 48.0):                                # two round-headed lights
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        out = np.array([ca, sa, 0.0]); tang = np.array([-sa, ca, 0.0])
        c0 = out * (R * 0.99)
        for (t0, t1, za, zb, slot, d) in ((-34, 34, 230, 372, GLASS, 0.5), (-46, -34, 218, 372, WHITE, 2.5), (34, 46, 218, 372, WHITE, 2.5), (-46, 46, 206, 218, WHITE, 2.5)):
            p0, p1 = c0 + tang * t0 + out * d, c0 + tang * t1 + out * d
            m.quad((p0[0], p0[1], za), (p1[0], p1[1], za), (p1[0], p1[1], zb), (p0[0], p0[1], zb), slot=slot, two=True)
        hc = c0 + out * 2.5
        prev = None
        for i in range(9):
            ang = math.radians(i * 22.5)
            p_in = hc + tang * (34 * math.cos(ang)) + np.array([0, 0, 372 + 34 * math.sin(ang)])
            p_out = hc + tang * (46 * math.cos(ang)) + np.array([0, 0, 372 + 46 * math.sin(ang)])
            if prev: m.quad(prev[0], p_in, p_out, prev[1], slot=WHITE, two=True)
            prev = (p_in, p_out)
    m.flags = F_COLLIDE_COMPLEX
    return m


def porch():
    """the west steps and landing with their side walls and flower pots, the wrought-iron canopy and railings.
    Pivot on the ground at the middle of the west face; -X runs out toward the street."""
    m = Mesh('SM_AL_ChurchPorch', [STONE, IRON, SMOKE, POT, BRICK])
    half = 250.0
    land = 130.0
    m.box((-land, -half, 0), (0, half, PLINTH), slot=m.slot(STONE))
    nstep = 6
    for i in range(nstep):
        z1 = PLINTH - (i + 1) * (PLINTH / nstep)
        m.box((-land - (i + 1) * 30.0, -half + 34, 0), (-land - i * 30.0, half - 34, z1 + PLINTH / nstep), slot=m.slot(STONE))
    for s in (-1, 1):                                       # the cheek walls beside the steps, a pot on each end
        m.box((-land - nstep * 30.0, s * half - (34 if s > 0 else 0), 0), (-land, s * half + (0 if s > 0 else 34), PLINTH * 0.55), slot=m.slot(STONE))
        for x in (-land - nstep * 30.0 + 18, -land - 30):
            m.lathe([(9, 0), (15, 22), (17, 26), (0.01, 26)], sides=10, slot=m.slot(POT), centre=(x, s * (half - 17), PLINTH * 0.55))
    # the canopy: a segmental barrel of smoked sheet on two arched iron trusses, four posts
    span, rise, depth = 460.0, 150.0, 250.0
    rad = (span * span / 4 + rise * rise) / (2 * rise)
    a_half = math.degrees(math.asin(span / 2 / rad))
    zc = PLINTH + 250.0 + rise - rad
    n = 14
    prof = [(rad * math.sin(math.radians(-a_half + 2 * a_half * i / n)), zc + rad * math.cos(math.radians(-a_half + 2 * a_half * i / n))) for i in range(n + 1)]
    for k in range(n):
        (ya, za), (yb, zb) = prof[k], prof[k + 1]
        na, nb = nrm((0, ya, za - zc)), nrm((0, yb, zb - zc))
        m.quad((-depth, yb, zb), (-depth, ya, za), (6, ya, za), (6, yb, zb), slot=SMOKE, n=[nb, na, na, nb], two=True)
    for x in (-depth, -depth * 0.5, 0.0):
        m.tube([(x, p[0], p[1]) for p in prof], [2.6] * len(prof), sides=5, slot=m.slot(IRON), cap=False)
    # the front truss: a second, flatter arch under the first with lattice between them
    prof2 = [(p[0], PLINTH + 250.0 + (p[1] - PLINTH - 250.0) * 0.55 - 6) for p in prof]
    m.tube([(-depth, p[0], p[1]) for p in prof2], [2.2] * len(prof2), sides=5, slot=m.slot(IRON), cap=False)
    for k in range(1, n):
        m.tube([(-depth, prof[k][0], prof[k][1]), (-depth, prof2[k - 1 if k % 2 else k + 0][0], prof2[k - 1 if k % 2 else k + 0][1])], [1.3, 1.3], sides=4, slot=m.slot(IRON), cap=False)
    for (x, s) in ((-depth, -1), (-depth, 1), (-8, -1), (-8, 1)):
        m.tube([(x, s * span / 2, PLINTH if x > -land - 1 else 0.0), (x, s * span / 2, PLINTH + 250.0)], [3.4, 3.4], sides=6, slot=m.slot(IRON))
    for a in ((-depth, prof), ):
        pass
    for s in (-1, 1):                                       # the ties along the sides
        m.tube([(-depth, s * span / 2, PLINTH + 250.0), (6, s * span / 2, PLINTH + 250.0)], [2.4, 2.4], sides=5, slot=m.slot(IRON))
        # railings down the steps: a sloping rail on balusters with a scroll between each pair
        top = [(-land + 0, PLINTH + 92.0), (-land - nstep * 30.0, PLINTH * 0.0 + 92.0 + 8)]
        y = s * (half - 40)
        m.tube([(top[0][0] + 110, y, top[0][1]), (top[0][0], y, top[0][1]), (top[1][0], y, top[1][1])], [2.2, 2.2, 2.2], sides=5, slot=m.slot(IRON))
        for i in range(9):
            t = i / 8.0
            x = top[0][0] + 110 - (110 + nstep * 30.0) * t
            zt = top[0][1] if x > top[0][0] else top[0][1] + (top[1][1] - top[0][1]) * ((top[0][0] - x) / (nstep * 30.0))
            zb = PLINTH if x > -land else max(0.0, PLINTH - math.ceil((-land - x) / 30.0 - 1e-6) * (PLINTH / nstep))
            m.tube([(x, y, zb), (x, y, zt)], [1.2, 1.2], sides=4, slot=m.slot(IRON), cap=False)
            if i < 8:
                xm = x - (110 + nstep * 30.0) / 16.0
                sc = [(xm + 9 * math.cos(q * 0.9), y, (zb + zt) / 2 + 13 * math.sin(q * 0.9) - (4 if x <= top[0][0] else 0)) for q in range(8)]
                m.tube(sc, [0.9] * len(sc), sides=3, slot=m.slot(IRON), cap=False)
    m.boxes = [(-land / 2, 0, PLINTH / 2, land / 2, half, PLINTH / 2), (-land - nstep * 15.0, 0, PLINTH / 4, nstep * 15.0, half, PLINTH / 4)]
    return m


def side_porch():
    """the small south door's shelter: a blue lean-to roof on two iron posts with a railing, three steps.
    Pivot on the ground at the wall; +Y runs out from the wall."""
    m = Mesh('SM_AL_ChurchSidePorch', [BLUE, IRON, STONE])
    m.box((-80, 0, 0), (80, 110, PLINTH), slot=m.slot(STONE))
    for i in range(3): m.box((-80, 110 + i * 30, 0), (80, 140 + i * 30, PLINTH - (i + 1) * 30.0), slot=m.slot(STONE))
    m.quad((-95, 0, PLINTH + 262), (-95, 150, PLINTH + 236), (95, 150, PLINTH + 236), (95, 0, PLINTH + 262), slot=BLUE, two=True)
    m.box((-95, 146, PLINTH + 226), (95, 150, PLINTH + 236), slot=m.slot(BLUE))
    for s in (-1, 1):
        m.tube([(s * 86, 140, PLINTH), (s * 86, 140, PLINTH + 236)], [2.8, 2.8], sides=6, slot=m.slot(IRON))
        m.tube([(s * 86, 0, PLINTH + 92), (s * 86, 140, PLINTH + 92)], [1.8, 1.8], sides=5, slot=m.slot(IRON))
        for q in range(5):
            y = 14 + q * 28
            m.tube([(s * 86, y, PLINTH), (s * 86, y, PLINTH + 92)], [1.0, 1.0], sides=4, slot=m.slot(IRON), cap=False)
        m.tube([(s * 86, 140, PLINTH + 200), (s * 86, 100, PLINTH + 236), (s * 86, 60, PLINTH + 244)], [1.4, 1.4, 1.4], sides=4, slot=m.slot(IRON), cap=False)
    m.boxes = [(0, 55, PLINTH / 2, 80, 55, PLINTH / 2)]
    return m


# ------------------------------------------------------------------ wall panels (unit: 50 thick, 280 wide, 450 high)
CT, CW, CH = 50.0, 280.0, 450.0


def unit(m):
    m.transform(t=(0, 0, -CH / 2)); m.transform(s=(100.0 / CT, 100.0 / CW, 100.0 / CH))
    m.boxes = [(0, 0, 0, 50, 50, 50)]
    return m


def arched_hole_face(m, x, hw, z0, zs, slot, front):
    """the plane x = const of the panel with a round-headed opening hw half wide from z0, springing at zs"""
    y0, y1 = -CW / 2, CW / 2

    def q(p0, p1, p2, p3):
        if front: m.quad(p0, p1, p2, p3, slot=slot)
        else: m.quad(p3, p2, p1, p0, slot=slot)
    q((x, y0, 0), (x, -hw, 0), (x, -hw, CH), (x, y0, CH)); q((x, hw, 0), (x, y1, 0), (x, y1, CH), (x, hw, CH))
    if z0 > 0: q((x, -hw, 0), (x, hw, 0), (x, hw, z0), (x, -hw, z0))
    n = 12
    pts = [(hw * math.cos(math.radians(180.0 - 180.0 * i / n)), zs + hw * math.sin(math.radians(180.0 - 180.0 * i / n))) for i in range(n + 1)]
    for i in range(n):
        (ya, za), (yb, zb) = pts[i], pts[i + 1]
        q((x, ya, za), (x, yb, zb), (x, yb, CH), (x, ya, CH))
    return pts


def church_wall():
    m = Mesh('SM_AL_U_ChurchWall', ['wall', 'inner', 'trim'])
    m.box((-CT / 2, -CW / 2, 0), (CT / 2, CW / 2, CH), slots={'X': m.slot('wall'), 'x': m.slot('inner'), 'Y': m.slot('wall'), 'y': m.slot('wall'), 'Z': m.slot('wall'), 'z': m.slot('wall')})
    return unit(m)


def church_window():
    """a tall round-headed window in a light surround"""
    m = Mesh('SM_AL_U_ChurchWindow', ['wall', 'inner', 'trim', 'glass'])
    hw, z0, zs = 56.0, 130.0, 300.0
    pts = arched_hole_face(m, CT / 2, hw, z0, zs, 'wall', True)
    arched_hole_face(m, -CT / 2, hw, z0, zs, 'inner', False)
    m.box((-CT / 2, -CW / 2, 0), (CT / 2, CW / 2, CH), faces='YyZz', slot=m.slot('wall'))
    # the reveal
    m.quad((CT / 2, -hw, z0), (-CT / 2, -hw, z0), (-CT / 2, -hw, zs), (CT / 2, -hw, zs), slot='trim')
    m.quad((-CT / 2, hw, z0), (CT / 2, hw, z0), (CT / 2, hw, zs), (-CT / 2, hw, zs), slot='trim')
    m.quad((-CT / 2, -hw, z0), (CT / 2, -hw, z0), (CT / 2, hw, z0), (-CT / 2, hw, z0), slot='trim')
    for i in range(len(pts) - 1):
        (ya, za), (yb, zb) = pts[i], pts[i + 1]
        m.quad((CT / 2, ya, za), (-CT / 2, ya, za), (-CT / 2, yb, zb), (CT / 2, yb, zb), slot='trim')
    # the surround: a band round the opening standing 5 cm proud, the sill
    xo = CT / 2
    for s in (-1, 1): m.box((xo, s * (hw + 11) - 11, z0 - 14), (xo + 5, s * (hw + 11) + 11, zs), slot=m.slot('trim'))
    ring_band(m, 'x', xo, 0.0, zs, hw, hw + 22, 0, 180, 5.0, 'trim', 14, 1)
    m.box((xo - 4, -hw - 28, z0 - 26), (xo + 9, hw + 28, z0 - 12), slot=m.slot('trim'))
    # the sash: glass 18 cm back, a frame, a transom at the springing, glazing bars
    xg = CT / 2 - 18.0
    m.quad((xg, -hw, z0), (xg, hw, z0), (xg, hw, zs), (xg, -hw, zs), slot='glass')
    c = m.vert((xg, 0, zs), (1, 0, 0), (0.5, 0.5))
    ids = [m.vert((xg, p[0], p[1]), (1, 0, 0)) for p in pts]
    for i in range(len(ids) - 1): m.tri(c, ids[i + 1], ids[i], 'glass')
    m.quad((xg - 2, hw, z0), (xg - 2, -hw, z0), (xg - 2, -hw, zs + hw * 0.9), (xg - 2, hw, zs + hw * 0.9), slot='glass')
    for (ya, yb, za, zb) in ((-hw, -hw + 6, z0, zs), (hw - 6, hw, z0, zs), (-hw, hw, z0, z0 + 6), (-hw, hw, zs - 3, zs + 3), (-3, 3, z0, zs + hw - 4), (-hw, hw, (z0 + zs) / 2 - 2.5, (z0 + zs) / 2 + 2.5)):
        m.box((xg, ya, za), (xg + 5, yb, zb), slot=m.slot('trim'))
    ring_band(m, 'x', xg, 0.0, zs, hw - 6, hw, 0, 180, 5.0, 'trim', 12, 1)
    return unit(m)


def church_door():
    """the west door: a pair of panelled leaves under a glazed round head, in a light surround, an icon above"""
    m = Mesh('SM_AL_U_ChurchDoor', ['wall', 'inner', 'trim', 'glass', 'door'])
    hw, z0, zs = 88.0, 0.0, 226.0
    pts = arched_hole_face(m, CT / 2, hw, z0, zs, 'wall', True)
    arched_hole_face(m, -CT / 2, hw, z0, zs, 'inner', False)
    m.box((-CT / 2, -CW / 2, 0), (CT / 2, CW / 2, CH), faces='YyZz', slot=m.slot('wall'))
    m.quad((CT / 2, -hw, 0), (-CT / 2, -hw, 0), (-CT / 2, -hw, zs), (CT / 2, -hw, zs), slot='trim')
    m.quad((-CT / 2, hw, 0), (CT / 2, hw, 0), (CT / 2, hw, zs), (-CT / 2, hw, zs), slot='trim')
    for i in range(len(pts) - 1):
        (ya, za), (yb, zb) = pts[i], pts[i + 1]
        m.quad((CT / 2, ya, za), (-CT / 2, ya, za), (-CT / 2, yb, zb), (CT / 2, yb, zb), slot='trim')
    xo = CT / 2
    for s in (-1, 1): m.box((xo, s * (hw + 12) - 12, 0), (xo + 5, s * (hw + 12) + 12, zs), slot=m.slot('trim'))
    ring_band(m, 'x', xo, 0.0, zs, hw, hw + 24, 0, 180, 5.0, 'trim', 14, 1)
    xg = CT / 2 - 16.0
    for s in (-1, 1):
        ya, yb = (s * 1.0, s * (hw - 6)) if s > 0 else (s * (hw - 6), s * 1.0)
        m.box((xg - 5, ya, 2), (xg, yb, zs - 4), slot=m.slot('door'))
        for (pa, pb) in ((22, 96), (112, 204)):
            m.box((xg, ya + 12, pa), (xg + 2.0, yb - 12, pb), slot=m.slot('door'), faces='XYyZz')
            m.box((xg + 2.0, ya + 20, pa + 8), (xg + 3.2, yb - 20, pb - 8), slot=m.slot('door'), faces='XYyZz')
        m.box((xg, s * 8.0 - 1.5, 100), (xg + 7, s * 8.0 + 1.5, 126), slot=m.slot('trim'))
    m.box((xg - 6, -hw, zs - 4), (xg + 2, hw, zs + 4), slot=m.slot('trim'))
    c = m.vert((xg - 2, 0, zs + 4), (1, 0, 0))
    ids = [m.vert((xg - 2, p[0] * 0.94, zs + 4 + (p[1] - zs) * 0.94), (1, 0, 0)) for p in pts]
    for i in range(len(ids) - 1): m.tri(c, ids[i + 1], ids[i], 'glass')
    for a in (45, 90, 135):
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        m.quad((xg, -sa * 2.2, zs + 4 + ca * 2.2 * 0), (xg, sa * 2.2 * 0 + ca * (hw - 8) * 0 - 2.2 * sa * 0, zs + 4), (xg, ca * (hw - 8) + 2.2 * sa, zs + 4 + sa * (hw - 8)), (xg, ca * (hw - 8) - 2.2 * sa, zs + 4 + sa * (hw - 8)), slot='trim', two=True)
    # the icon over the door: a small gabled frame
    m.box((xo, -26, zs + hw + 44), (xo + 4, 26, zs + hw + 108), slot=m.slot('trim'))
    m.box((xo + 4, -20, zs + hw + 50), (xo + 5, 20, zs + hw + 102), slot=m.slot('glass'), faces='X')
    return unit(m)


def build():
    return [roof(), drum(), small_dome(), apse(), porch(), side_porch(), church_wall(), church_window(), church_door()]


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); os.makedirs(PRE, exist_ok=True)
    ms = build()
    n = write_rdm(os.path.join(OUT, 'church.rdm'), ms)
    print('church: %d meshes, %d bytes' % (len(ms), n))
    for m in ms:
        lo, hi = m.bounds()
        print('  %-26s tris %5d  bounds (%.0f %.0f %.0f) .. (%.0f %.0f %.0f)' % (m.name, m.tris(), lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]))
    if len(sys.argv) > 1 and sys.argv[1] == 'preview':
        # the whole church assembled the way the map code will: panels along the walls, the plinth, the pieces on top
        by = {m.name: m for m in ms}
        asm = Mesh('church', [])
        asm.add(by['SM_AL_ChurchRoof']); asm.add(by['SM_AL_ChurchDrum'])
        asm.add(by['SM_AL_ChurchApse'], t=(XE, 0, 0)); asm.add(by['SM_AL_ChurchPorch'], t=(XW, 0, 0))
        asm.add(by['SM_AL_ChurchSidePorch'], R=rot_z(0.0), t=(250.0, HY, 0))
        for sx in (-1, 1):
            for sy in (-1, 1):
                asm.add(by['SM_AL_ChurchDomeSmall'], t=(XC + sx * (RB + 96) if sx < 0 else XC + sx * (RB + 96), sy * (HY - 86), WALL + 60))
        asm.box((XW, -HY, 0), (XE, HY, PLINTH), slot=asm.slot(STONE))
        Hp = WALL - PLINTH

        def panel(mesh, centre, yaw, width):
            p = Mesh('p', mesh.slots); p.add(mesh)
            p.transform(s=(CT / 100.0, width / 100.0, Hp / 100.0))
            p.transform(rot_z(yaw), (centre[0], centre[1], PLINTH + Hp / 2))
            asm.add(p)
        wl = (XE - XW) / 4
        for i, kind in enumerate(('SM_AL_U_ChurchWindow', 'SM_AL_U_ChurchWall', 'SM_AL_U_ChurchWindow', 'SM_AL_U_ChurchWall')):
            for sy in (-1, 1): panel(by[kind], (XW + wl * (i + 0.5), sy * (HY - CT / 2)), 90.0 * sy, wl)
        ww = (2 * HY - 2 * CT) / 3
        for i, kind in enumerate(('SM_AL_U_ChurchWall', 'SM_AL_U_ChurchDoor', 'SM_AL_U_ChurchWall')):
            panel(by[kind], (XW + CT / 2, -HY + CT + ww * (i + 0.5)), 180.0, ww)
            panel(by['SM_AL_U_ChurchWall'], (XE - CT / 2, -HY + CT + ww * (i + 0.5)), 0.0, ww)
        for nm, yaw, pitch in (('church_west', 198.0, 6.0), ('church_southwest', 232.0, 14.0), ('church_southeast', 320.0, 16.0), ('church_top', 205.0, 55.0)):
            preview(asm, os.path.join(PRE, nm + '.png'), size=900, yaw=yaw, pitch=pitch, palette=PAL)
        print('previews in', PRE)
