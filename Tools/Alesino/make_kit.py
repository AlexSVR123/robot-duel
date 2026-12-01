"""Alesino building kit, greenhouse, fences, cars, poles and yard props (generated, no downloaded data).

Unit pieces (prefix U_) follow the engine cube's convention: their nominal box is the 100 uu cube about the origin,
so the map code scales them with the piece's size in metres exactly as it scaled cubes (X thickness, Y along the
wall, Z height) and the destruction code keeps working. Details may stick out of the unit box.
Everything else is real size (cm), pivot on the ground at the middle of the footprint.

  python -I Tools/Alesino/make_kit.py [preview]
"""
import math, os, random, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from meshlib import *

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'meshes')
PRE = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'preview')
PAL = {'wall': (196, 150, 110), 'inner': (215, 208, 190), 'trim': (240, 240, 236), 'glass': (70, 100, 130), 'door': (96, 62, 44), 'shutter': (70, 110, 150),
       'roof': (60, 110, 130), 'soffit': (230, 228, 220), 'fascia': (235, 235, 230), 'metal': (120, 125, 130), 'poly': (220, 232, 238), 'wood': (140, 105, 70),
       'brick': (165, 80, 60), 'cap': (90, 90, 95), 'paint': (170, 40, 36), 'tyre': (30, 30, 32), 'hub': (180, 182, 186), 'plastic': (40, 42, 46),
       'lamp': (250, 245, 220), 'tail': (160, 20, 20), 'dark': (20, 20, 22), 'concrete': (150, 150, 146), 'wire': (20, 20, 20), 'hay': (200, 170, 90),
       'bark': (90, 70, 55), 'endgrain': (190, 160, 110), 'plate': (235, 235, 235), 'soil': (70, 52, 40), 'rust': (120, 70, 40)}


def unit(m, t, w, h, z0=0.0):
    """nominal box (t thick, w wide, h high, standing on z0) -> the unit cube"""
    m.transform(t=(0, 0, -(z0 + h / 2.0)))
    m.transform(s=(100.0 / t, 100.0 / w, 100.0 / h))
    m.boxes = [(0, 0, 0, 50, 50, 50)]
    return m


def holed_face(m, x, y0, y1, z0, z1, hy0, hy1, hz0, hz1, slot, front=True):
    """the plane x = const over y0..y1, z0..z1 with a rectangular hole; front = facing +X"""
    def q(a0, b0, a1, b1):
        if a1 - a0 < 1e-6 or b1 - b0 < 1e-6: return
        if front: m.quad((x, a0, b0), (x, a1, b0), (x, a1, b1), (x, a0, b1), slot=slot)
        else: m.quad((x, a1, b0), (x, a0, b0), (x, a0, b1), (x, a1, b1), slot=slot)
    q(y0, z0, hy0, z1); q(hy1, z0, y1, z1); q(hy0, z0, hy1, hz0); q(hy0, hz1, hy1, z1)


def wall_shell(m, T, W, H, hole=None):
    """the wall slab, optionally with a hole (hy0, hy1, hz0, hz1); +X outside ('wall'), -X inside ('inner')"""
    x0, x1, y0, y1 = -T / 2, T / 2, -W / 2, W / 2
    if hole is None:
        m.box((x0, y0, 0), (x1, y1, H), slots={'X': m.slot('wall'), 'x': m.slot('inner'), 'Y': m.slot('wall'), 'y': m.slot('wall'), 'Z': m.slot('wall'), 'z': m.slot('wall')})
        return
    hy0, hy1, hz0, hz1 = hole
    holed_face(m, x1, y0, y1, 0, H, hy0, hy1, hz0, hz1, 'wall', True)
    holed_face(m, x0, y0, y1, 0, H, hy0, hy1, hz0, hz1, 'inner', False)
    m.box((x0, y0, 0), (x1, y1, H), faces='YyZz', slot=m.slot('wall'))
    # the reveal: four faces looking into the hole
    m.quad((x1, hy0, hz0), (x0, hy0, hz0), (x0, hy0, hz1), (x1, hy0, hz1), slot='wall')
    m.quad((x0, hy1, hz0), (x1, hy1, hz0), (x1, hy1, hz1), (x0, hy1, hz1), slot='wall')
    m.quad((x0, hy0, hz0), (x1, hy0, hz0), (x1, hy1, hz0), (x0, hy1, hz0), slot='wall')
    m.quad((x1, hy0, hz1), (x0, hy0, hz1), (x0, hy1, hz1), (x1, hy1, hz1), slot='wall')


def frame_bars(m, x0, x1, y0, y1, z0, z1, bar, slot, mull_v=(), mull_h=()):
    """a rectangular frame of bars (bar wide) in the x0..x1 slab; mullions at the given y / z"""
    m.box((x0, y0, z0), (x1, y0 + bar, z1), slot=m.slot(slot)); m.box((x0, y1 - bar, z0), (x1, y1, z1), slot=m.slot(slot))
    m.box((x0, y0 + bar, z0), (x1, y1 - bar, z0 + bar), slot=m.slot(slot)); m.box((x0, y0 + bar, z1 - bar), (x1, y1 - bar, z1), slot=m.slot(slot))
    for y in mull_v: m.box((x0, y - bar * 0.4, z0 + bar), (x1, y + bar * 0.4, z1 - bar), slot=m.slot(slot))
    for z in mull_h: m.box((x0, y0 + bar, z - bar * 0.4), (x1, y1 - bar, z + bar * 0.4), slot=m.slot(slot))


def glass(m, x, y0, y1, z0, z1):
    m.quad((x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1), slot='glass', uv=((0, 0), (1, 0), (1, 1), (0, 1)))
    m.quad((x - 1.5, y1, z0), (x - 1.5, y0, z0), (x - 1.5, y0, z1), (x - 1.5, y1, z1), slot='glass', uv=((1, 0), (0, 0), (0, 1), (1, 1)))


# ------------------------------------------------------------------ wall panels (nominal 30 x 300 x 255 cm)
T, W, H = 30.0, 300.0, 255.0


def wall_plain():
    m = Mesh('U_WallPlain', ['wall', 'inner'])
    wall_shell(m, T, W, H)
    return unit(m, T, W, H)


def wall_window_modern(name='U_WallWindowA', ww=135.0, wh=140.0, sill=85.0, split=True):
    m = Mesh(name, ['wall', 'inner', 'trim', 'glass'])
    y0, y1, z0, z1 = -ww / 2, ww / 2, sill, sill + wh
    wall_shell(m, T, W, H, (y0, y1, z0, z1))
    xf = T / 2 - 13.0                      # the frame sits 13 cm back from the outer face
    frame_bars(m, xf - 6, xf, y0, y1, z0, z1, 6.5, 'trim', mull_v=(0.0,) if split else ())
    if split: frame_bars(m, xf - 5, xf + 1.2, y0 + 5, -2.5, z0 + 5, z1 - 5, 5.0, 'trim')   # the opening sash stands a little proud
    glass(m, xf - 3, y0 + 5, y1 - 5, z0 + 5, z1 - 5)
    # the metal drip sill outside, the board inside
    m.box((xf - 1, y0 - 4, z0 - 3.5), (T / 2 + 4.5, y1 + 4, z0), slot=m.slot('trim'))
    m.box((-T / 2 - 6, y0 - 5, z0 - 4), (xf - 6, y1 + 5, z0), slot=m.slot('trim'))
    return unit(m, T, W, H)


def wall_window_old():
    """an old wooden window with a carved surround (nalichnik) and open shutters"""
    m = Mesh('U_WallWindowB', ['wall', 'inner', 'trim', 'glass', 'shutter'])
    ww, wh, sill = 98.0, 124.0, 92.0
    y0, y1, z0, z1 = -ww / 2, ww / 2, sill, sill + wh
    wall_shell(m, T, W, H, (y0, y1, z0, z1))
    xf = T / 2 - 9.0
    frame_bars(m, xf - 6, xf, y0, y1, z0, z1, 6.0, 'trim', mull_v=(0.0,), mull_h=(z0 + wh * 0.68,))
    glass(m, xf - 3, y0 + 5, y1 - 5, z0 + 5, z1 - 5)
    xo = T / 2
    # surround: side boards, a head board with a peaked crown, an apron with a cut lower edge
    for s in (-1, 1):
        m.box((xo, s * (ww / 2 + 13) - 6.5, z0 - 6), (xo + 3.0, s * (ww / 2 + 13) + 6.5, z1 + 6), slot=m.slot('trim'))
    m.box((xo, y0 - 24, z1 + 6), (xo + 3.6, y1 + 24, z1 + 24), slot=m.slot('trim'))
    m.extrude([(y0 - 30, z1 + 24), (y1 + 30, z1 + 24), (y1 + 22, z1 + 30), (0, z1 + 46), (y0 - 22, z1 + 30)], xo, xo + 4.4, slot=m.slot('trim'))
    m.box((xo, y0 - 20, z0 - 12), (xo + 3.6, y1 + 20, z0 - 6), slot=m.slot('trim'))
    teeth = [(y0 - 20, z0 - 12)]
    n = 7
    for i in range(n):
        ya = y0 - 20 + (ww + 40) * i / n; yb = y0 - 20 + (ww + 40) * (i + 1) / n
        teeth += [((ya + yb) / 2, z0 - 30)]
        teeth += [(yb, z0 - 12)]
    m.extrude([(y1 + 20, z0 - 12)] + [(y0 - 20, z0 - 12)] + teeth[1:-1], xo, xo + 3.0, slot=m.slot('trim'))
    # shutters folded back flat against the wall, two boards and battens each
    for s in (-1, 1):
        ya = s * (ww / 2 + 22); yb = s * (ww / 2 + 22 + 47)
        m.box((xo, min(ya, yb), z0 - 2), (xo + 2.6, max(ya, yb), z1 + 2), slot=m.slot('shutter'))
        for zb in (z0 + 16, z1 - 16):
            m.box((xo + 2.6, min(ya, yb) + 3, zb - 4), (xo + 4.4, max(ya, yb) - 3, zb + 4), slot=m.slot('shutter'))
    return unit(m, T, W, H)


def wall_door(name='U_WallDoorA', dw=96.0, dh=206.0, plank=False):
    m = Mesh(name, ['wall', 'inner', 'trim', 'door', 'metal'])
    y0, y1 = -dw / 2, dw / 2
    wall_shell(m, T, W, H, (y0, y1, 0.0, dh))
    xf = T / 2 - 9.0
    m.box((xf - 7, y0, 0), (xf, y0 + 6, dh), slot=m.slot('trim')); m.box((xf - 7, y1 - 6, 0), (xf, y1, dh), slot=m.slot('trim'))
    m.box((xf - 7, y0 + 6, dh - 6), (xf, y1 - 6, dh), slot=m.slot('trim'))
    xl = xf - 2.0
    m.box((xl - 4.5, y0 + 6, 1.0), (xl, y1 - 6, dh - 6), slot=m.slot('door'))
    if plank:
        for i in range(1, 6):
            y = y0 + 6 + (dw - 12) * i / 6
            m.box((xl, y - 0.7, 2), (xl + 0.5, y + 0.7, dh - 7), slot=m.slot('dark') if 'dark' in m.slots else m.slot('door'))
        for zb in (30, dh - 40): m.box((xl, y0 + 8, zb - 5), (xl + 2.2, y1 - 8, zb + 5), slot=m.slot('door'))
    else:
        for (pa, pb) in (((-30, 18), (30, 92)), ((-30, 108), (30, 186))):
            frame_bars(m, xl, xl + 1.6, pa[0], pb[0], pa[1], pb[1], 5.0, 'door')
    m.box((xl, y1 - 20, 98), (xl + 6, y1 - 17, 112), slot=m.slot('metal'))          # the handle
    m.box((xf, y0 - 6, 0), (T / 2 + 14, y1 + 6, 3.0), slot=m.slot('trim'))            # the threshold
    return unit(m, T, W, H)


def wall_gate():
    """a garage or shed gate: a sectional steel door in a wide opening"""
    m = Mesh('U_WallGate', ['wall', 'inner', 'trim', 'door'])
    gw, gh = 236.0, 212.0
    y0, y1 = -gw / 2, gw / 2
    wall_shell(m, T, W, H, (y0, y1, 0.0, gh))
    xf = T / 2 - 10.0
    n = 5
    for i in range(n):
        za, zb = gh * i / n, gh * (i + 1) / n
        m.box((xf - 4, y0, za + 0.8), (xf, y1, zb - 0.8), slot=m.slot('door'))
        m.box((xf, y0 + 4, za + 9), (xf + 0.9, y1 - 4, zb - 9), slot=m.slot('door'))
    m.box((xf - 4, y0, 0), (xf - 3, y1, gh), slot=m.slot('trim'))
    return unit(m, T, W, H)


def wall_broken(seed=5, name='U_WallBroken'):
    """what a panel is swapped for once it has been hit: a ragged-topped stub (it is then scaled down in steps)"""
    rng = random.Random(seed)
    m = Mesh(name, ['wall', 'inner'])
    top = []
    n = 9
    for i in range(n + 1):
        y = W / 2 - W * i / n
        z = H * rng.uniform(0.62, 1.0) if 0 < i < n else H * rng.uniform(0.75, 0.95)
        top.append((y + (rng.uniform(-9, 9) if 0 < i < n else 0.0), z))
    outline = [(-W / 2, 0.0), (W / 2, 0.0)] + top[1:-1] if False else [(-W / 2, 0.0), (W / 2, 0.0)] + top
    # front and back as fans from the base centre, the broken edge as a strip
    base = (0.0, 0.0)
    for x, slot, front in ((T / 2, 'wall', True), (-T / 2, 'inner', False)):
        c = m.vert((x, base[0], base[1]), (1 if front else -1, 0, 0))
        ids = [m.vert((x, p[0], p[1]), (1 if front else -1, 0, 0)) for p in outline]
        for i in range(len(ids) - 1):
            if front: m.tri(c, ids[i], ids[i + 1], slot)
            else: m.tri(c, ids[i + 1], ids[i], slot)
    for i in range(len(outline) - 1):
        a, b = outline[i], outline[i + 1]
        if i == 0: continue
        m.quad((T / 2, a[0], a[1]), (T / 2, b[0], b[1]), (-T / 2, b[0], b[1]), (-T / 2, a[0], a[1]), slot='wall')
    m.quad((T / 2, -W / 2, 0), (-T / 2, -W / 2, 0), (-T / 2, -W / 2, top[-1][1]), (T / 2, -W / 2, top[-1][1]), slot='wall')
    m.quad((-T / 2, W / 2, 0), (T / 2, W / 2, 0), (T / 2, W / 2, top[0][1]), (-T / 2, W / 2, top[0][1]), slot='wall')
    return unit(m, T, W, H)


def gable(name='U_Gable', vent=True):
    """a gable end: a triangle of wall, nominal 600 wide x 250 high x 25 thick, with a small attic light"""
    GW, GH, GT = 600.0, 250.0, 25.0
    m = Mesh(name, ['wall', 'inner', 'trim', 'glass'])
    for x, slot, front in ((GT / 2, 'wall', True), (-GT / 2, 'inner', False)):
        p = [(x, -GW / 2, 0), (x, GW / 2, 0), (x, 0, GH)]
        if front: m.poly(p, slot=m.slot(slot))
        else: m.poly(p[::-1], slot=m.slot(slot))
    m.quad((GT / 2, GW / 2, 0), (-GT / 2, GW / 2, 0), (-GT / 2, 0, GH), (GT / 2, 0, GH), slot='wall')
    m.quad((-GT / 2, -GW / 2, 0), (GT / 2, -GW / 2, 0), (GT / 2, 0, GH), (-GT / 2, 0, GH), slot='wall')
    if vent:
        x = GT / 2
        frame_bars(m, x, x + 2.4, -30, 30, 60, 128, 6.0, 'trim', mull_v=(0.0,))
        m.quad((x + 0.6, -24, 66), (x + 0.6, 24, 66), (x + 0.6, 24, 122), (x + 0.6, -24, 122), slot='glass')
    return unit(m, GT, GW, GH)


def roof_sheet():
    """one slope of a roof: the covering on top, a boarded soffit below, fascia boards round the edge.
    Nominal 500 (down the slope, X) x 1000 (along the ridge, Y) x 16."""
    m = Mesh('U_RoofSheet', ['roof', 'soffit', 'fascia'])
    m.box((-250, -500, 0), (250, 500, 16), slots={'Z': m.slot('roof'), 'z': m.slot('soffit'), 'X': m.slot('fascia'), 'x': m.slot('fascia'), 'Y': m.slot('fascia'), 'y': m.slot('fascia')})
    return unit(m, 500.0, 1000.0, 16.0)


def ridge_cap():
    m = Mesh('U_RidgeCap', ['roof'])
    prof = [(math.cos(math.radians(a)) * 50.0, math.sin(math.radians(a)) * 50.0) for a in range(0, 181, 30)]
    for i in range(len(prof) - 1):
        (xa, za), (xb, zb) = prof[i], prof[i + 1]
        na, nb = nrm((xa, 0, za)), nrm((xb, 0, zb))
        m.quad((xa, -50, za), (xa, 50, za), (xb, 50, zb), (xb, -50, zb), slot=0, n=[na, na, nb, nb])
    m.transform(t=(0, 0, -25)); m.transform(s=(1, 1, 2))
    m.boxes = []; m.flags = F_NO_COLLISION
    return m


def gutter():
    m = Mesh('U_Gutter', ['metal'])
    prof = [(math.cos(math.radians(a)) * 50.0, -math.sin(math.radians(a)) * 50.0) for a in range(0, 181, 30)]
    for i in range(len(prof) - 1):
        (xa, za), (xb, zb) = prof[i], prof[i + 1]
        m.quad((xa, -50, za), (xb, -50, zb), (xb, 50, zb), (xa, 50, za), slot=0, two=True)
    m.transform(t=(0, 0, 25)); m.transform(s=(1, 1, 2))
    m.flags = F_NO_COLLISION | F_NO_DF
    return m


def chimney(name='U_Chimney', pot=True):
    m = Mesh(name, ['brick', 'cap'])
    m.box((-30, -30, 0), (30, 30, 190), slot=0)
    m.box((-36, -36, 190), (36, 36, 198), slot=m.slot('cap'))
    m.box((-33, -33, 150), (33, 33, 156), slot=0)
    if pot: m.lathe([(13, 198), (14, 232), (17, 236), (0.01, 236)], sides=10, slot=m.slot('cap'))
    else:
        for sx in (-1, 1):
            for sy in (-1, 1): m.box((sx * 30 - 3, sy * 30 - 3, 198), (sx * 30 + 3, sy * 30 + 3, 222), slot=m.slot('cap'))
        m.box((-40, -40, 222), (40, 40, 228), slot=m.slot('cap'))
    return unit(m, 60.0, 60.0, 236.0 if pot else 228.0)


def porch_canopy():
    """a small pitched canopy over a door on two brackets: nominal 110 deep x 190 wide x 60 high"""
    m = Mesh('U_PorchCanopy', ['roof', 'fascia', 'wood'])
    for s in (-1, 1):
        m.quad((0, s * 95, 22), (110, s * 95, 22), (110, 0, 58), (0, 0, 58), slot='roof') if s < 0 else m.quad((110, s * 95, 22), (0, s * 95, 22), (0, 0, 58), (110, 0, 58), slot='roof')
        m.quad((110, s * 95, 16), (0, s * 95, 16), (0, 0, 52), (110, 0, 52), slot='fascia') if s < 0 else m.quad((0, s * 95, 16), (110, s * 95, 16), (110, 0, 52), (0, 0, 52), slot='fascia')
        m.quad((110, s * 95, 16), (110, 0, 52), (110, 0, 58), (110, s * 95, 22), slot='fascia', two=True)
        # bracket: a diagonal strut and its rail
        m.box((0, s * 80 - 3.5, 0), (7, s * 80 + 3.5, 30), slot=m.slot('wood'))
        m.tube([(4, s * 80, 2), (92, s * 80, 22)], [3.2, 3.2], sides=4, slot=m.slot('wood'))
        m.box((0, s * 80 - 3.5, 16), (104, s * 80 + 3.5, 23), slot=m.slot('wood'))
    m.transform(t=(-55, 0, -30)); m.transform(s=(100.0 / 110, 100.0 / 190, 100.0 / 60))
    m.flags = F_NO_COLLISION
    return m


def steps():
    """three concrete steps: nominal 100 deep x 160 wide x 45 high, the top step at the wall (-X)"""
    m = Mesh('U_Steps', ['concrete'])
    for i in range(3):
        m.box((-50 + 0, -80, 0), (-50 + 100 - i * 30, 80, 15 * (i + 1) if False else 15), slot=0) if False else None
    for i in range(3):
        m.box((-50, -80, 15 * i), (50 - i * 30, 80, 15 * (i + 1)), slot=0)
    m.transform(t=(0, 0, -22.5)); m.transform(s=(1, 100.0 / 160, 100.0 / 45))
    m.boxes = [(0, 0, 0, 50, 50, 50)]
    return m


# ------------------------------------------------------------------ greenhouse (unit: X width, Y length, Z height)
def arch_pts(n=12, wall=0.22):
    """half-width 1, height 1: short straight sides and an elliptical arch"""
    pts = [(-1.0, 0.0), (-1.0, wall)]
    for i in range(1, n):
        a = math.pi * i / n
        pts.append((-math.cos(a), wall + (1.0 - wall) * math.sin(a)))
    pts += [(1.0, wall), (1.0, 0.0)]
    return pts


def gh_segment():
    """one bay of a polycarbonate tunnel: nominal 540 wide x 400 long x 290 high"""
    GW, GL, GH = 540.0, 400.0, 290.0
    m = Mesh('U_GreenhouseBay', ['poly', 'metal', 'wood'])
    pts = [(x * GW / 2, z * GH) for x, z in arch_pts()]
    for i in range(len(pts) - 1):
        (xa, za), (xb, zb) = pts[i], pts[i + 1]
        n = nrm((zb - za, 0, -(xb - xa)))
        if n[2] < 0 and abs(xa) < GW / 2 - 1: n = -n
        u0, u1 = i / (len(pts) - 1), (i + 1) / (len(pts) - 1)
        out = nrm(((xa + xb) / 2, 0, (za + zb) / 2 - GH * 0.25))
        if np.dot(n, out) < 0: n = -n
        m.quad((xa, -GL / 2, za), (xb, -GL / 2, zb), (xb, GL / 2, zb), (xa, GL / 2, za), slot='poly', n=n, two=True,
               uv=((u0 * 5, 0), (u1 * 5, 0), (u1 * 5, 4), (u0 * 5, 4)))
    # hoops every 1 m, purlins, the base boards
    for y in (-GL / 2 + 2, -GL / 6, GL / 6, GL / 2 - 2):
        m.tube([(p[0] * 0.992, y, p[1] * 0.992) for p in pts], [2.0] * len(pts), sides=4, slot=m.slot('metal'), cap=False)
    for k in (3, 7, 11):
        m.tube([(pts[k][0] * 0.985, -GL / 2, pts[k][1] * 0.985), (pts[k][0] * 0.985, GL / 2, pts[k][1] * 0.985)], [1.5, 1.5], sides=4, slot=m.slot('metal'), cap=False)
    for s in (-1, 1):
        m.box((s * GW / 2 - 2.5, -GL / 2, 0), (s * GW / 2 + 2.5, GL / 2, 22), slot=m.slot('wood'))
    m.transform(t=(0, 0, -GH / 2)); m.transform(s=(100.0 / GW, 100.0 / GL, 100.0 / GH))
    m.boxes = [(0, 0, 0, 50, 50, 50)]
    m.flags = F_NO_DF
    return m


def gh_end():
    """the end wall of a tunnel with its door and a vent flap: nominal 540 wide x 290 high, thin (unit X = thickness 8)"""
    GW, GH = 540.0, 290.0
    m = Mesh('U_GreenhouseEnd', ['poly', 'metal', 'wood'])
    pts = [(x * GW / 2, z * GH) for x, z in arch_pts()]
    c = m.vert((0, 0, GH * 0.4), (1, 0, 0), (0.5, 0.4))
    ids = [m.vert((0, p[0], p[1]), (1, 0, 0), (p[0] / GW + 0.5, p[1] / GH)) for p in pts]
    for i in range(len(ids) - 1): m.tri(c, ids[i], ids[i + 1], 'poly')
    c2 = m.vert((0, 0, GH * 0.4), (-1, 0, 0), (0.5, 0.4))
    ids2 = [m.vert((0, p[0], p[1]), (-1, 0, 0), (p[0] / GW + 0.5, p[1] / GH)) for p in pts]
    for i in range(len(ids2) - 1): m.tri(c2, ids2[i + 1], ids2[i], 'poly')
    m.tube([(0, p[0], p[1]) for p in pts], [2.4] * len(pts), sides=4, slot=m.slot('metal'), cap=False)
    frame_bars(m, -2.5, 2.5, -45, 45, 0, 196, 4.0, 'metal', mull_h=(100.0,))
    frame_bars(m, -2.0, 2.0, -40, 40, 206, 250, 3.0, 'metal')
    m.box((-3, -GW / 2, 0), (3, GW / 2, 20), slot=m.slot('wood'))
    m.transform(t=(0, 0, -GH / 2)); m.transform(s=(100.0 / 8.0, 100.0 / GW, 100.0 / GH))
    m.boxes = [(0, 0, 0, 50, 50, 50)]
    m.flags = F_NO_DF
    return m


# ------------------------------------------------------------------ fences (unit: X thickness, Y length, Z height)
def fence_picket():
    """wooden pickets on two rails: nominal 8 x 300 x 120"""
    m = Mesh('U_FencePicket', ['wood'])
    n = 20
    for i in range(n):
        y = -150 + 300 * (i + 0.5) / n
        h = 118 + (4 if i % 2 else 0)
        m.box((0, y - 5.2, 6), (2.4, y + 5.2, h - 8), slot=0, faces='XxYy')
        m.extrude([(y - 5.2, h - 8), (y + 5.2, h - 8), (y, h)], 0, 2.4, slot=0)
    for z in (32, 92): m.box((-4, -150, z - 3.5), (0, 150, z + 3.5), slot=0)
    m.transform(t=(0.8, 0, -60)); m.transform(s=(100.0 / 8, 100.0 / 300, 100.0 / 120))
    m.boxes = [(0, 0, 0, 50, 50, 50)]; m.flags = F_NO_DF
    return m


def fence_rail():
    """a pasture fence: three poles between posts: nominal 12 x 300 x 120"""
    m = Mesh('U_FenceRail', ['wood'])
    for z in (38, 76, 110):
        m.tube([(0, -152, z), (0, 0, z + 1.5), (0, 152, z)], [3.4, 3.2, 3.0], sides=6, slot=0)
    m.tube([(0, -150, 0), (0, -150, 122)], [5, 4.4], sides=6, slot=0)
    m.transform(t=(0, 0, -60)); m.transform(s=(100.0 / 12, 100.0 / 300, 100.0 / 120))
    m.boxes = [(0, 0, 0, 50, 50, 50)]; m.flags = F_NO_DF
    return m


# ------------------------------------------------------------------ cars (real size, +X forward, wheels on z = 0)
def loft(m, stations, slot, glass_from=None, cols=None, close_ends=True, seg=8, roof_slot=None):
    """stations: (x, half_width, z_bottom, z_top, corner radius, tumblehome). A closed superelliptic section each;
    glass_from = z above which the side faces use the 'glass' slot"""
    rings = []
    for (x, hw, z0, z1, r, tumble) in stations:
        ring = []
        # outline counter-clockwise seen from +X: bottom-left ... (y right)
        corners = [(-hw, z0), (hw, z0), (hw - tumble, z1), (-(hw - tumble), z1)]
        pts = []
        for ci, (cy, cz) in enumerate(corners):
            py, pz = corners[ci - 1]; ny, nz = corners[(ci + 1) % 4]
            d0 = nrm((py - cy, pz - cz, 0))[:2]; d1 = nrm((ny - cy, nz - cz, 0))[:2]
            rr = min(r if ci >= 2 else r * 0.6, math.hypot(py - cy, pz - cz) * 0.45, math.hypot(ny - cy, nz - cz) * 0.45)
            for k in range(3):
                t = k / 2.0
                a = (cy + d0[0] * rr * (1 - t) * (1 - t) + d1[0] * rr * t * t, cz + d0[1] * rr * (1 - t) * (1 - t) + d1[1] * rr * t * t)
                pts.append(a)
        rings.append((x, pts))
    for i in range(len(rings) - 1):
        (xa, pa), (xb, pb) = rings[i], rings[i + 1]
        n = len(pa)
        for k in range(n):
            a0, a1 = pa[k], pa[(k + 1) % n]; b0, b1 = pb[k], pb[(k + 1) % n]
            zmid = (a0[1] + a1[1] + b0[1] + b1[1]) / 4
            top_face = (k in (7, 8, 9, 10)) or False
            s = slot
            side = abs((a0[0] + a1[0]) / 2) > 1e-3 and not (min(a0[1], a1[1]) > max(z for _, z in pa) - 1e-3)
            if glass_from is not None and zmid > glass_from and k in (3, 4, 5, 9, 10, 11): s = 'glass'
            if roof_slot and k in (6, 7, 8): s = roof_slot
            m.quad((xa, a0[0], a0[1]), (xa, a1[0], a1[1]), (xb, b1[0], b1[1]), (xb, b0[0], b0[1]), slot=s)
    if close_ends:
        for (x, pts), front in ((rings[0], False), (rings[-1], True)):
            cy = sum(p[0] for p in pts) / len(pts); cz = sum(p[1] for p in pts) / len(pts)
            c = m.vert((x, cy, cz), (1 if front else -1, 0, 0))
            ids = [m.vert((x, p[0], p[1]), (1 if front else -1, 0, 0)) for p in pts]
            for k in range(len(ids)):
                if front: m.tri(c, ids[k], ids[(k + 1) % len(ids)], slot)
                else: m.tri(c, ids[(k + 1) % len(ids)], ids[k], slot)


def wheel(m, x, y, r=31.0, w=19.0):
    s = 1 if y > 0 else -1
    prof = [(r * 0.55, -w / 2), (r * 0.92, -w / 2), (r, -w * 0.3), (r, w * 0.3), (r * 0.92, w / 2), (r * 0.55, w / 2)]
    base = len(m.P)
    m.lathe(prof, sides=14, slot=m.slot('tyre'))
    m.lathe([(0.01, w / 2 + 0.5), (r * 0.56, w / 2 - 1.0)], sides=10, slot=m.slot('hub'))
    m.lathe([(r * 0.56, -w / 2 + 1.0), (0.01, -w / 2 - 0.5)], sides=10, slot=m.slot('dark'))
    R = rot_x(-90.0 * s)
    m.transform(R, (x, y, r), 1.0, base)


def car(name, kind, crushed=False, seed=1):
    """kind 0 saloon, 1 hatchback, 2 van, 3 pickup. Generic shapes, no real make."""
    m = Mesh(name, ['paint', 'glass', 'tyre', 'hub', 'plastic', 'lamp', 'tail', 'dark', 'plate'])
    if kind == 0:   L, Wd, wb = 430.0, 168.0, 255.0
    elif kind == 1: L, Wd, wb = 395.0, 166.0, 245.0
    elif kind == 2: L, Wd, wb = 480.0, 186.0, 290.0
    else:           L, Wd, wb = 470.0, 176.0, 290.0
    hw = Wd / 2; x0, x1 = -L / 2, L / 2
    sill, belt = 22.0, 88.0 if kind < 2 else 100.0
    # the lower body
    body = [(x0, hw * 0.86, sill + 14, belt - 10, 14, 4), (x0 + 16, hw, sill, belt - 2, 14, 5), (x0 + L * 0.3, hw, sill, belt, 10, 4),
            (x0 + L * 0.7, hw, sill, belt, 10, 4), (x1 - 18, hw * 0.98, sill, belt - 6 if kind < 2 else belt, 14, 5), (x1, hw * 0.84, sill + 14, belt - 16 if kind < 2 else belt - 8, 14, 4)]
    loft(m, body, 'paint')
    # the cabin
    if kind == 0:   cab = [(x0 + 82, hw - 12, belt - 1, belt + 6, 6, 4), (x0 + 122, hw - 14, belt - 1, 141, 12, 12), (x0 + 250, hw - 14, belt - 1, 143, 12, 12), (x0 + 318, hw - 12, belt - 1, belt + 6, 6, 4)]
    elif kind == 1: cab = [(x0 + 14, hw - 10, belt - 1, belt + 40, 8, 8), (x0 + 50, hw - 13, belt - 1, 143, 12, 12), (x0 + 215, hw - 13, belt - 1, 146, 12, 12), (x0 + 290, hw - 12, belt - 1, belt + 6, 6, 4)]
    elif kind == 2: cab = [(x0 + 6, hw - 4, belt - 1, 190, 10, 5), (x0 + 250, hw - 4, belt - 1, 196, 10, 6), (x0 + 380, hw - 5, belt - 1, 192, 12, 8), (x0 + 440, hw - 7, belt - 1, belt + 10, 6, 4)]
    else:           cab = [(x0 + 208, hw - 6, belt - 1, 165, 8, 6), (x0 + 240, hw - 6, belt - 1, 172, 10, 8), (x0 + 345, hw - 6, belt - 1, 170, 12, 9), (x0 + 415, hw - 8, belt - 1, belt + 8, 6, 4)]
    loft(m, cab, 'paint', glass_from=belt + 8)
    if kind == 2:
        # a van: the load bay is solid, only the cab has glass, so repaint the bay's sides
        pass
    if kind == 3:
        # the pickup's bed walls and tailgate
        for s in (-1, 1): m.box((x0 + 6, s * hw - (6 if s > 0 else 0), belt - 4), (x0 + 206, s * hw + (0 if s > 0 else 6), belt + 36), slot=m.slot('paint'))
        m.box((x0 + 2, -hw + 4, belt - 4), (x0 + 8, hw - 4, belt + 36), slot=m.slot('paint'))
        m.box((x0 + 8, -hw + 6, belt - 6), (x0 + 206, hw - 6, belt - 2), slot=m.slot('dark'))
    # bumpers, grille, lamps, plates
    m.box((x1 - 6, -hw * 0.9, sill + 2), (x1 + 5, hw * 0.9, sill + 22), slot=m.slot('plastic'))
    m.box((x0 - 5, -hw * 0.9, sill + 2), (x0 + 6, hw * 0.9, sill + 22), slot=m.slot('plastic'))
    m.box((x1 + 0.5, -hw * 0.42, sill + 30), (x1 + 2.5, hw * 0.42, sill + 46), slot=m.slot('dark'))
    for s in (-1, 1):
        m.box((x1 - 1.0, s * hw * 0.62 - 13, sill + 34), (x1 + 2.6, s * hw * 0.62 + 13, sill + 50), slot=m.slot('lamp'))
        m.box((x0 - 2.6, s * hw * 0.64 - 12, belt - 34), (x0 + 1.0, s * hw * 0.64 + 12, belt - 20), slot=m.slot('tail'))
        m.box((x0 + L * 0.63, s * (hw + 1) - 4, belt + 2), (x0 + L * 0.63 + 12, s * (hw + 9) + 4, belt + 12), slot=m.slot('plastic'))
    m.box((x1 + 5, -26, sill + 6), (x1 + 6, 26, sill + 18), slot=m.slot('plate'))
    m.box((x0 - 6, -26, sill + 20), (x0 - 5, 26, sill + 32), slot=m.slot('plate'))
    # wheel arches (dark recesses) and wheels
    ax = (x0 + (L - wb) / 2 + 4, x0 + (L - wb) / 2 + 4 + wb)
    r = 31.0 if kind < 2 else 35.0
    for x in ax:
        for s in (-1, 1):
            m.box((x - r - 6, s * hw - (3 if s > 0 else -0.6), sill - 4) if s > 0 else (x - r - 6, s * hw - 0.6, sill - 4),
                  (x + r + 6, s * hw + 0.6, r * 2 + 8) if s > 0 else (x + r + 6, s * hw + 3, r * 2 + 8), slot=m.slot('dark'))
            wheel(m, x, s * (hw - 10), r)
    if crushed:
        rng = random.Random(seed)
        P = np.asarray(m.P)
        zc = sill + 30
        out = []
        for (x, y, z) in m.P:
            k = 0.5 + 0.12 * math.sin(x * 0.021 + seed) + 0.08 * math.sin(y * 0.05 + seed * 2.0)
            nz = z if z < zc else zc + (z - zc) * k
            nz -= 9.0 * (1.0 if z > 40 else z / 40.0)
            ny = y * (1.0 + 0.06 * (1 if z > zc else 0)) + (6.0 * math.sin(x * 0.03 + seed) if z > zc else 0.0)
            out.append((x + 3.0 * math.sin(z * 0.05 + y * 0.03), ny, max(nz, 2.0 if z > 5 else 0.0)))
        m.P = out
    lo, hi = m.bounds()
    m.boxes = [(0, 0, (hi[2]) / 2, L / 2, hw, hi[2] / 2)]
    return m


# ------------------------------------------------------------------ poles (real size, base at z = 0)
def pole(name, lamp=False, strut=False):
    """a reinforced-concrete line pole with hooks and insulators; lamp = a street lamp on an arm.
    The line runs along X: the hooks stand out to both sides (Y), the wires hang at (0, +34, 949), (0, -34, 949) and
    (0, +34, 907); the lamp's arm reaches out over the road on +Y."""
    m = Mesh(name, ['concrete', 'metal', 'lamp', 'dark'])
    Hh = 950.0
    # tapered rectangular shaft with chamfered look: two lofted sections
    b0, b1 = (11.0, 14.0), (7.5, 9.0)
    for i in range(1):
        P0 = [(-b0[0], -b0[1], 0), (b0[0], -b0[1], 0), (b0[0], b0[1], 0), (-b0[0], b0[1], 0)]
        P1 = [(-b1[0], -b1[1], Hh), (b1[0], -b1[1], Hh), (b1[0], b1[1], Hh), (-b1[0], b1[1], Hh)]
        for k in range(4):
            m.quad(P0[k], P0[(k + 1) % 4], P1[(k + 1) % 4], P1[k], slot=0, uv=((0, 0), (0.25, 0), (0.25, 9.5), (0, 9.5)))
        m.poly(P1, slot=0)
    # the cross-arm hooks and insulators near the top, the cable clamp
    for z, s in ((Hh - 28, 1), (Hh - 28, -1), (Hh - 70, 1)):
        m.tube([(0, 0, z), (0, s * 34, z), (0, s * 34, z + 14)], [1.4, 1.4, 1.4], sides=5, slot=m.slot('metal'))
        m.lathe([(2.2, 0), (4.6, 2), (4.6, 5), (3.0, 7), (4.2, 9), (4.2, 12), (0.01, 14)], sides=8, slot=m.slot('lamp'), centre=(0, s * 34, z + 13))
    m.box((-9, -11, Hh - 120), (9, 11, Hh - 110), slot=m.slot('metal'))
    if lamp:
        m.tube([(0, 0, Hh - 190), (0, 70, Hh - 150), (0, 160, Hh - 140)], [2.6, 2.4, 2.2], sides=6, slot=m.slot('metal'))
        m.box((-13, 150, Hh - 150), (13, 215, Hh - 136), slot=m.slot('dark'))
        m.quad((-10, 156, Hh - 150.5), (-10, 210, Hh - 150.5), (10, 210, Hh - 150.5), (10, 156, Hh - 150.5), slot='lamp')
    if strut:
        m.tube([(150, 0, 0), (12, 0, Hh * 0.62)], [9.0, 7.0], sides=4, slot=0)
    m.boxes = [(0, 0, Hh / 2, 12, 15, Hh / 2)]
    m.flags = F_NO_DF
    return m


# ------------------------------------------------------------------ yard props (real size)
def hay_bale():
    m = Mesh('HayBale', ['hay'])
    prof = [(0.01, -60), (58, -60), (62, -54), (62, 54), (58, 60), (0.01, 60)]
    m.lathe(prof, sides=18, slot=0, uwraps=4.0)
    m.transform(rot_x(90.0), (0, 0, 62))
    m.boxes = [(0, 0, 62, 62, 60, 62)]
    return m


def woodpile(seed=3):
    rng = random.Random(seed)
    m = Mesh('Woodpile', ['bark', 'endgrain'])
    y = -150.0
    rows = 6
    for row in range(rows):
        z = 9.0 + row * 15.5
        y = -150.0 + (8.0 if row % 2 else 0.0)
        while y < 150.0:
            r = rng.uniform(6.5, 9.5)
            L = rng.uniform(40.0, 48.0)
            base = len(m.P)
            m.lathe([(r, -L / 2), (r, L / 2)], sides=7, slot=0)
            m.lathe([(0.01, L / 2), (r, L / 2 - 0.01)], sides=7, slot=m.slot('endgrain'))
            m.lathe([(r, -L / 2 + 0.01), (0.01, -L / 2)], sides=7, slot=m.slot('endgrain'))
            m.transform(rot_y(90.0), (rng.uniform(-3, 3), y + r, z + rng.uniform(-1.2, 1.2)), 1.0, base)
            y += r * 2 + 0.6
    m.boxes = [(0, 0, 52, 24, 152, 52)]
    return m


def well():
    m = Mesh('Well', ['wood', 'roof', 'metal'])
    # a log frame, two posts, a little roof, the windlass
    for i in range(6):
        z = 8 + i * 15
        for (a, b) in (((-62, -55), (62, -55)), ((-62, 55), (62, 55))): m.tube([(a[0], a[1], z), (b[0], b[1], z)], [8, 8], sides=6, slot=0)
        for (a, b) in (((-55, -62), (-55, 62)), ((55, -62), (55, 62))): m.tube([(a[0], a[1], z + 7.5), (b[0], b[1], z + 7.5)], [8, 8], sides=6, slot=0)
    for s in (-1, 1): m.box((-6, s * 62 - 6, 0), (6, s * 62 + 6, 215), slot=0)
    for s in (-1, 1):
        m.quad((s * 85, -85, 190), (s * 85, 85, 190), (0, 85, 240), (0, -85, 240), slot='roof', two=True) if s > 0 else m.quad((s * 85, 85, 190), (s * 85, -85, 190), (0, -85, 240), (0, 85, 240), slot='roof', two=True)
    m.tube([(0, -62, 150), (0, 62, 150)], [7, 7], sides=8, slot=0)
    m.tube([(0, 62, 150), (0, 80, 150), (0, 80, 126), (0, 96, 126)], [1.5, 1.5, 1.5, 1.5], sides=5, slot=m.slot('metal'))
    m.boxes = [(0, 0, 50, 64, 64, 50)]
    return m


def bench():
    m = Mesh('Bench', ['wood', 'metal'])
    for y in (-18, -6, 6, 18): m.box((-80, y - 5, 43), (80, y + 5, 47), slot=0)
    for z in (62, 76): m.box((-80, 22, z - 5), (80, 25, z + 5), slot=0)
    for s in (-1, 1):
        m.box((s * 66 - 3, -22, 0), (s * 66 + 3, -16, 43), slot=m.slot('metal')); m.box((s * 66 - 3, 20, 0), (s * 66 + 3, 26, 84), slot=m.slot('metal'))
        m.box((s * 66 - 3, -22, 38), (s * 66 + 3, 26, 43), slot=m.slot('metal'))
    m.boxes = [(0, 0, 40, 82, 26, 40)]
    return m


def barrier():
    """a striped road barrier where a street leaves the play area: 320 long"""
    m = Mesh('RoadBarrier', ['paint', 'trim', 'metal'])
    n = 8
    for i in range(n):
        y0, y1 = -160 + 320 * i / n, -160 + 320 * (i + 1) / n
        m.box((-4, y0, 82), (4, y1, 102), slot=m.slot('paint' if i % 2 == 0 else 'trim'))
        m.box((-4, y0, 42), (4, y1, 58), slot=m.slot('trim' if i % 2 == 0 else 'paint'))
    for s in (-1, 1):
        m.box((-5, s * 140 - 5, 0), (5, s * 140 + 5, 104), slot=m.slot('metal'))
        m.box((-30, s * 140 - 6, 0), (30, s * 140 + 6, 6), slot=m.slot('metal'))
    m.boxes = [(0, 0, 52, 6, 160, 52)]
    return m


def leaf_particle(index=0, cell=(0, 0), size=12.0, cup_k=1.0, twist=14.0):
    """a flying leaf: a slightly cupped, twisted quad, its stem at -X; uv = one cell of the 4 x 2 single-leaf atlas"""
    m = Mesh('Leaf%d' % index, ['leaf'])
    n = 3
    rows = []
    u0, v0 = cell[0] / 4.0, cell[1] / 2.0
    hs = size / 2.0
    for i in range(n + 1):
        t = i / n
        x = -hs + size * t
        cup = 0.13 * size * cup_k * math.sin(math.pi * t)
        tw = math.radians(-twist + 2 * twist * t)
        row = []
        for s, v in ((-1, 0.0), (0, 0.5), (1, 1.0)):
            y = s * hs
            z = cup + (0.075 * size if s == 0 else 0.0) + y * math.sin(tw) * 0.5
            row.append(m.vert((x, y * math.cos(tw * 0.5), z), nrm((-(0.25 - 0.5 * t), -0.2 * s, 1.0)), (u0 + t * 0.25, v0 + v * 0.5)))
        rows.append(row)
    for i in range(n):
        for k in range(2):
            m.quad_idx(rows[i][k], rows[i + 1][k], rows[i + 1][k + 1], rows[i][k + 1], 0)
    m.flags = F_NO_COLLISION | F_NO_DF
    return m


def litter_card():
    """a patch of fallen leaves lying on the ground: a 1 m quad, slightly domed, uv 0..1"""
    m = Mesh('LitterCard', ['leaf'])
    n = 2
    ids = [[m.vert((-50 + 100 * i / n, -50 + 100 * j / n, 1.2 * math.sin(math.pi * i / n) * math.sin(math.pi * j / n)), (0, 0, 1), (i / n, j / n)) for j in range(n + 1)] for i in range(n + 1)]
    for i in range(n):
        for j in range(n): m.quad_idx(ids[i][j], ids[i + 1][j], ids[i + 1][j + 1], ids[i][j + 1], 0)
    m.flags = F_NO_COLLISION | F_NO_DF
    return m


def grass_tuft():
    """three crossed cards of grass, 100 wide x 60 high, bending outwards toward the top; uv v = 1 at the root"""
    m = Mesh('GrassTuft', ['grass'])
    for k in range(3):
        a = math.radians(k * 60.0 + 10.0)
        c, s = math.cos(a), math.sin(a)
        lean = 9.0
        for (z0, z1, v0, v1, l0, l1) in ((0, 30, 1.0, 0.5, 0.0, lean * 0.35), (30, 60, 0.5, 0.0, lean * 0.35, lean)):
            p = [(-50 * c - l0 * s, -50 * s + l0 * c, z0), (50 * c - l0 * s, 50 * s + l0 * c, z0), (50 * c - l1 * s, 50 * s + l1 * c, z1), (-50 * c - l1 * s, -50 * s + l1 * c, z1)]
            col0, col1 = (z0 / 60.0,) * 3 + (1,), (z1 / 60.0,) * 3 + (1,)
            m.quad(*p, slot=0, uv=((0, v0), (1, v0), (1, v1), (0, v1)), n=(0, 0, 1), cols=[col0, col0, col1, col1])
    m.flags = F_NO_COLLISION | F_NO_DF
    return m


def build():
    ms = [wall_plain(), wall_window_modern(), wall_window_modern('U_WallWindowC', 170.0, 150.0, 80.0), wall_window_old(), wall_door('U_WallDoorA'),
          wall_door('U_WallDoorB', 92.0, 198.0, True), wall_gate(), wall_broken(5, 'U_WallBroken'), wall_broken(11, 'U_WallBrokenB'), gable('U_Gable', True),
          gable('U_GablePlain', False), roof_sheet(), ridge_cap(), gutter(), chimney('U_Chimney', True), chimney('U_ChimneyB', False), porch_canopy(), steps(),
          gh_segment(), gh_end(), fence_picket(), fence_rail()]
    for k, nm in enumerate(('Saloon', 'Hatch', 'Van', 'Pickup')):
        ms.append(car('Car' + nm, k)); ms.append(car('Car' + nm + 'Crushed', k, True, 3 + k))
    ms += [pole('PoleLine'), pole('PoleLamp', lamp=True), pole('PoleStrut', strut=True), hay_bale(), woodpile(), well(), bench(), barrier(),
           leaf_particle(0, (0, 0), 11.0, 1.0, 14.0), leaf_particle(1, (1, 0), 13.0, 1.2, 10.0), leaf_particle(2, (2, 0), 19.0, 0.8, 18.0),
           leaf_particle(3, (0, 1), 16.0, 1.4, 22.0), litter_card(), grass_tuft()]
    for m in ms: m.name = 'SM_AL_' + m.name
    return ms


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); os.makedirs(PRE, exist_ok=True)
    ms = build()
    n = write_rdm(os.path.join(OUT, 'kit.rdm'), ms)
    print('kit: %d meshes, %d bytes' % (len(ms), n))
    for m in ms: print('  %-28s tris %5d slots %s' % (m.name, m.tris(), ','.join(m.slots)))
    if len(sys.argv) > 1 and sys.argv[1] == 'preview':
        want = sys.argv[2:] or ['U_WallWindowA', 'U_WallWindowB', 'U_WallDoorA', 'U_WallBroken', 'U_GreenhouseBay', 'CarSaloon', 'CarVan', 'CarPickup', 'CarHatch', 'CarSaloonCrushed', 'PoleLamp', 'Well']
        for m in ms:
            if any(m.name.endswith(w) for w in want):
                mm = m
                if '_U_' in m.name:
                    # show unit pieces at their nominal proportions
                    mm = Mesh(m.name, m.slots); mm.add(m)
                    nominal = {'Wall': (30, 300, 255), 'Gable': (25, 600, 250), 'Roof': (500, 1000, 16), 'GreenhouseBay': (540, 400, 290), 'GreenhouseEnd': (8, 540, 290), 'Fence': (8, 300, 120), 'Chimney': (60, 60, 236)}
                    for k, v in nominal.items():
                        if k in m.name: mm.transform(s=(v[0] / 100.0, v[1] / 100.0, v[2] / 100.0)); break
                preview(mm, os.path.join(PRE, m.name + '.png'), size=520, yaw=-52.0, pitch=18.0, palette=PAL)
        print('previews in', PRE)
