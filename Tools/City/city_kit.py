"""Sunshine City: Afterlight - the modular architecture kit (generated).

The city's language: pale mineral panels hung on a concrete frame, a structural fin on every grid line (it covers
the column behind it), a slab band at every floor, bronze window frames gone green, planter troughs under the
windows, and the "sun arch" - a stilted parabola with a sunburst of glazing bars - over every shop front, entrance
and atrium. Damage is modelled, not painted: where a bay has failed you see the finish, the concrete, the
reinforcement and the room behind, and what is left standing is what would be left: the columns and the slab edges.

Facade modules (pivot on the floor line in the middle of the bay, +X out of the building, 400 wide along Y):
  upper floors, 360 high:  SM_SC_BayWindow, BayWindowBlind, BayWindowBroken, BayPlanter, BayBalcony, BayBlank, BayBreach,
                           BayCollapsed
  ground floor, 480 high:  SM_SC_BayShop, BayShopOpen, BayEntrance, BayService, BayGroundCollapsed
  atrium front, 1200 wide x 720 high (three bays, two floors):  SM_SC_Atrium, SM_SC_AtriumBroken
  SM_SC_Corner (360 high, scale Z for the ground floor), SM_SC_Parapet, SM_SC_ParapetBroken
  rainwater goods beside a fin:  SM_SC_Downpipe (a storey), SM_SC_Hopper, SM_SC_DownpipeFoot
Edge treatment: fins are chamfered, slab bands, sills, hoods, copings and cornices are profiled with drips, troughs
and balconies are bevelled (citylib.profile / sweep / chamfer_rect); the far LODs fall back to plain boxes.
Roof and street pieces: see the bottom of the file.

  python -I Tools/City/city_kit.py [preview]
"""
import math, random, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from citylib import *

BW, FH, GH, WT = 400.0, 360.0, 480.0, 40.0
HB = BW / 2
FIN = 15.0  # half a fin: the neighbour brings the other half


# ------------------------------------------------------------------ shared parts

def fin_half(m, h, x1, y_edge, y_in, c=4.0, z0=0.0, top=False):
    """half a fin (the neighbouring bay brings the other half): its free front edge is chamfered"""
    s = 1.0 if y_in > y_edge else -1.0
    pg(m, [(x1, y_edge, z0), (x1, y_in - s * c, z0), (x1, y_in - s * c, h), (x1, y_edge, h)], PANEL, W0, (1, 0, 0))
    pg(m, [(x1, y_in - s * c, z0), (x1 - c, y_in, z0), (x1 - c, y_in, h), (x1, y_in - s * c, h)], PANEL, W0, (1, s, 0))
    pg(m, [(x1 - c, y_in, z0), (0, y_in, z0), (0, y_in, h), (x1 - c, y_in, h)], PANEL, shade(0.85), (0, s, 0))
    if top: pg(m, [(0, y_edge, h), (x1, y_edge, h), (x1, y_in - s * c, h), (x1 - c, y_in, h), (0, y_in, h)], PANEL, W0, (0, 0, 1))


def edge_fins(m, h, lod, x1=24.0, hw=HB):
    if lod >= 2: return
    if lod == 0:
        fin_half(m, h, x1, -hw, -hw + FIN); fin_half(m, h, x1, hw, hw - FIN)
    else:
        pbox(m, (0, -hw, 0), (x1, -hw + FIN, h), PANEL, W0, 'XY')
        pbox(m, (0, hw - FIN, 0), (x1, hw, h), PANEL, W0, 'Xy')


BAND = [(0, 0), (8, 0), (9.5, 2.5), (9.5, 19), (4, 24), (0, 24)]   # the slab's edge: a drip below, a weathered top


def slab_band(m, lod, hw=HB):
    if lod >= 2: return
    if lod == 0: profile(m, BAND, -hw + FIN, hw - FIN, CONC, W0, axis='y', caps='', skip=(5,))
    else: pbox(m, (0, -hw + FIN, 0), (9, hw - FIN, 24), CONC, W0, 'XZz')


def sill(m, y0, y1, z, out=13.0):
    """a stone sill under an opening: sloped to throw the water off, a drip under its nose"""
    profile(m, [(0, z - 7), (out - 2, z - 7), (out, z - 5), (out, z - 2), (0, z + 1)], y0 - 8, y1 + 8, CONC, W0, axis='y', skip=(4,))


def blind(m, y0, y1, z0, z1, x, rng):
    """a roller blind half down and hanging crooked (what is left of somebody's afternoon)"""
    drop = (z1 - z0) * rng.uniform(0.3, 0.75)
    skew = rng.uniform(-22, 22)
    c0, c1 = shade(0.75, 0.5, 0.2), shade(0.6, 0.7, 0.3)
    pg(m, [(x, y0 + 5, z1 - 5), (x, y1 - 5, z1 - 5), (x, y1 - 5, z1 - drop + skew), (x, y0 + 5, z1 - drop - skew)], INNER, [c0, c0, c1, c1], (1, 0, 0))
    bar(m, (x + 1, y0 + 4, z1 - drop - skew), (x + 1, y1 - 4, z1 - drop + skew), 2.5, 2.5, TRIM, shade(0.8, 0.5, 0.2))


def face(m, h, opens, slot=PANEL, yl=-HB, yr=HB, zb=0.0, x=0.0, col=W0):
    """the wall face at x round rectangular openings (y0, y1, z0, z1) that do not overlap in y"""
    y = yl
    for (y0, y1, z0, z1) in sorted(opens):
        if y0 > y: pg(m, [(x, y, zb), (x, y0, zb), (x, y0, h), (x, y, h)], slot, col, (1, 0, 0))
        if z0 > zb: pg(m, [(x, y0, zb), (x, y1, zb), (x, y1, z0), (x, y0, z0)], slot, col, (1, 0, 0))
        if z1 < h: pg(m, [(x, y0, z1), (x, y1, z1), (x, y1, h), (x, y0, h)], slot, col, (1, 0, 0))
        y = y1
    if yr > y: pg(m, [(x, y, zb), (x, yr, zb), (x, yr, h), (x, y, h)], slot, col, (1, 0, 0))


def reveal(m, y0, y1, z0, z1, depth, slot=PANEL, x=0.0, sill=None, faces='lrtb'):
    a, b = W0, shade(0.55)
    xb = x - depth
    if 'l' in faces: pg(m, [(x, y0, z0), (xb, y0, z0), (xb, y0, z1), (x, y0, z1)], slot, [a, b, b, a], (0, 1, 0))
    if 'r' in faces: pg(m, [(x, y1, z0), (xb, y1, z0), (xb, y1, z1), (x, y1, z1)], slot, [a, b, b, a], (0, -1, 0))
    if 't' in faces: pg(m, [(x, y0, z1), (xb, y0, z1), (xb, y1, z1), (x, y1, z1)], slot, [a, b, b, a], (0, 0, -1))
    if 'b' in faces: pg(m, [(x, y0, z0), (xb, y0, z0), (xb, y1, z0), (x, y1, z0)], sill or slot, [a, b, b, a], (0, 0, 1))


def frame(m, y0, y1, z0, z1, x, t=6.0, d=7.0, mullions=(), transoms=(), slot=BRONZE, skip=()):
    c = shade(0.8, 0.3, 0.3)
    parts = {'l': ((x - d, y0, z0), (x, y0 + t, z1)), 'r': ((x - d, y1 - t, z0), (x, y1, z1)),
             'b': ((x - d, y0, z0), (x, y1, z0 + t)), 't': ((x - d, y0, z1 - t), (x, y1, z1))}
    for k, (lo, hi) in parts.items():
        if k not in skip: pbox(m, lo, hi, slot, c, 'XyYzZ')
    for i, y in enumerate(mullions):
        if ('m%d' % i) not in skip: pbox(m, (x - d, y - t / 2, z0), (x, y + t / 2, z1), slot, c, 'XyY')
    for i, z in enumerate(transoms):
        if ('t%d' % i) not in skip: pbox(m, (x - d, y0, z - t / 2), (x, y1, z + t / 2), slot, c, 'XzZ')


def glass(m, y0, y1, z0, z1, x, dirt=0.4):
    pg(m, [(x, y0, z0), (x, y1, z0), (x, y1, z1), (x, y0, z1)], GLASS, [shade(0.9, dirt + 0.3, 0.3), shade(0.9, dirt + 0.3, 0.3), shade(0.9, dirt, 0.0), shade(0.9, dirt, 0.0)], (1, 0, 0))


def room(m, y0, y1, z0, z1, x0, x1, lod, door=True, floor=FLOOR, side=True, ceil=True):
    """what is seen through an opening: x0 = the front (behind the facade), x1 = the back wall (more negative)"""
    f, bk = shade(0.7, 0.3, 0.2), shade(0.28, 0.5, 0.3)
    pg(m, [(x0, y0, z0), (x0, y1, z0), (x1, y1, z0), (x1, y0, z0)], floor, [f, f, bk, bk], (0, 0, 1))
    if ceil: pg(m, [(x0, y0, z1), (x0, y1, z1), (x1, y1, z1), (x1, y0, z1)], CONC, [f, f, bk, bk], (0, 0, -1))
    if side:
        pg(m, [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], INNER, [f, bk, bk, f], (0, 1, 0))
        pg(m, [(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], INNER, [f, bk, bk, f], (0, -1, 0))
    pg(m, [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)], INNER, bk, (1, 0, 0))
    if door and lod == 0:
        yc = (y0 + y1) / 2 + (y1 - y0) * 0.18
        pg(m, [(x1 + 1, yc - 45, z0), (x1 + 1, yc + 45, z0), (x1 + 1, yc + 45, z0 + 205), (x1 + 1, yc - 45, z0 + 205)], DARK, bk, (1, 0, 0))


def soffit(m, lod, hw=HB, depth=400.0):
    """the underside of this storey's slab: only seen where the bay below has gone"""
    if lod == 0: pg(m, [(-WT, -hw, 0), (-WT, hw, 0), (-depth, hw, 0), (-depth, -hw, 0)], CONC, shade(0.45, 0.5, 0.2), (0, 0, -1))


def flat_bay(m, h, win, hw=HB, slot=PANEL):
    """the far LOD: one face and dark panes"""
    face(m, h, [], slot, -hw, hw)
    for (y0, y1, z0, z1) in win: pg(m, [(1.5, y0, z0), (1.5, y1, z0), (1.5, y1, z1), (1.5, y0, z1)], GLASS, shade(0.7, 0.5), (1, 0, 0))


def arch_face(m, h, hw_open, z0, spring, rise, n, slot=PANEL, hw=HB, zb=0.0, x=0.0):
    """the wall face round a sun-arch opening centred on y = 0; returns the arch points"""
    A = arch(hw_open, spring, rise, n)
    pg(m, [(x, -hw, zb), (x, -hw_open, zb), (x, -hw_open, h), (x, -hw, h)], slot, W0, (1, 0, 0))
    pg(m, [(x, hw_open, zb), (x, hw, zb), (x, hw, h), (x, hw_open, h)], slot, W0, (1, 0, 0))
    if z0 > zb: pg(m, [(x, -hw_open, zb), (x, hw_open, zb), (x, hw_open, z0), (x, -hw_open, z0)], slot, W0, (1, 0, 0))
    for i in range(n):
        (ya, za), (yb, zb2) = A[i], A[i + 1]
        pg(m, [(x, ya, za), (x, yb, zb2), (x, yb, h), (x, ya, h)], slot, W0, (1, 0, 0))
    return A


def arch_reveal(m, A, hw_open, z0, depth, slot=PANEL, x=0.0, sill=None):
    a, b = W0, shade(0.5)
    xb = x - depth
    spring = A[0][1]
    pg(m, [(x, -hw_open, z0), (xb, -hw_open, z0), (xb, -hw_open, spring), (x, -hw_open, spring)], slot, [a, b, b, a], (0, 1, 0))
    pg(m, [(x, hw_open, z0), (xb, hw_open, z0), (xb, hw_open, spring), (x, hw_open, spring)], slot, [a, b, b, a], (0, -1, 0))
    pg(m, [(x, -hw_open, z0), (xb, -hw_open, z0), (xb, hw_open, z0), (x, hw_open, z0)], sill or slot, [a, b, b, a], (0, 0, 1))
    for i in range(len(A) - 1):
        (ya, za), (yb, zb) = A[i], A[i + 1]
        pg(m, [(x, ya, za), (xb, ya, za), (xb, yb, zb), (x, yb, zb)], slot, [a, b, b, a], (0, -(ya + yb), -1))


def sunburst(m, A, hw_open, z0, x, rays, t=6.0, d=7.0, verticals=(), rail=None, ring=0.0, skip=(), slot=BRONZE, bend=None):
    """the glazing bars of a sun arch: a transom on the springing line, rays from its middle to the arch, uprights below"""
    c = shade(0.8, 0.3, 0.35)
    spring = A[0][1]
    if 'tr' not in skip: pbox(m, (x - d, -hw_open, spring - t / 2), (x, hw_open, spring + t / 2), slot, c, 'XzZ')
    n = len(A) - 1
    for k in range(1, rays + 1):
        if ('r%d' % k) in skip: continue
        f = k / (rays + 1) * n
        i = min(int(f), n - 1); u = f - i
        e = (A[i][0] + (A[i + 1][0] - A[i][0]) * u, A[i][1] + (A[i + 1][1] - A[i][1]) * u)
        p1 = np.array([x - d / 2, e[0], e[1]])
        if bend and k in bend: p1 = np.array([x - d / 2 + bend[k][0], e[0] * bend[k][1], spring + (e[1] - spring) * bend[k][1]])
        bar(m, (x - d / 2, 0, spring), p1, t, d, slot, c, up=(1, 0, 0))
    if ring > 0:
        pts = [(x - d / 2, a[0] * ring, spring + (a[1] - spring) * ring) for a in A]
        for i in range(len(pts) - 1):
            if ('g%d' % i) not in skip: bar(m, pts[i], pts[i + 1], t * 0.8, d, slot, c, up=(1, 0, 0))
    for i, y in enumerate(verticals):
        if ('v%d' % i) not in skip: pbox(m, (x - d, y - t / 2, z0), (x, y + t / 2, spring), slot, c, 'XyY')
    if rail is not None: pbox(m, (x - d, -hw_open, rail - t / 2), (x, hw_open, rail + t / 2), slot, c, 'XzZ')


def arch_glass(m, A, hw_open, z0, x, dirt=0.45):
    spring = A[0][1]
    lo, hi = shade(0.9, dirt + 0.3, 0.3), shade(0.9, dirt, 0.05)
    pg(m, [(x, -hw_open, z0), (x, hw_open, z0), (x, hw_open, spring), (x, -hw_open, spring)], GLASS, [lo, lo, hi, hi], (1, 0, 0))
    for i in range(len(A) - 1):
        pg(m, [(x, 0, spring), (x, A[i][0], A[i][1]), (x, A[i + 1][0], A[i + 1][1])], GLASS, hi, (1, 0, 0))


def ray_rect(c, a, yl, yr, zb, zt):
    dy, dz = math.cos(a), math.sin(a)
    ty = ((yr - c[0]) / dy) if dy > 1e-9 else ((yl - c[0]) / dy) if dy < -1e-9 else 1e9
    tz = ((zt - c[1]) / dz) if dz > 1e-9 else ((zb - c[1]) / dz) if dz < -1e-9 else 1e9
    t = min(ty, tz)
    return (c[0] + dy * t, c[1] + dz * t), t


def breach(m, c, r0, rng, lod, yl, yr, zb, zt, depth=WT, n=14, x=0.0):
    """a ragged hole through a panel: the finish has come away round it and shows the concrete, which shows the bars"""
    two_pi = 2 * math.pi
    angs = sorted(set([round(math.atan2(z - c[1], y - c[0]) % two_pi, 5) for y in (yl, yr) for z in (zb, zt)] + [round(two_pi * k / n, 5) for k in range(n)]))
    rim, peel, hole = [], [], []
    for a in angs:
        (by, bz), t = ray_rect(c, a, yl, yr, zb, zt)
        rh = min(r0 * (0.7 + 0.6 * rng.random()), t - 14)
        rp = min(rh * (1.2 + 0.55 * rng.random()) + 6, t - 3)
        rim.append((by, bz)); hole.append((c[0] + math.cos(a) * rh, c[1] + math.sin(a) * rh)); peel.append((c[0] + math.cos(a) * rp, c[1] + math.sin(a) * rp))
    N = len(angs)
    raw = shade(0.85, 0.55, 0.25)
    for k in range(N):
        k2 = (k + 1) % N
        inw = (0, c[0] - (hole[k][0] + hole[k2][0]) / 2, c[1] - (hole[k][1] + hole[k2][1]) / 2)
        pg(m, [(x, *rim[k]), (x, *rim[k2]), (x, *peel[k2]), (x, *peel[k])], PANEL, W0, (1, 0, 0))
        if lod == 0: pg(m, [(x, *peel[k]), (x, *peel[k2]), (x - 4, *peel[k2]), (x - 4, *peel[k])], PANEL, shade(0.8), inw)
        pg(m, [(x - 4, *peel[k]), (x - 4, *peel[k2]), (x - 4, *hole[k2]), (x - 4, *hole[k])], CONC, raw, (1, 0, 0))
        pg(m, [(x - 4, *hole[k]), (x - 4, *hole[k2]), (x - depth, *hole[k2]), (x - depth, *hole[k])], CONC, [raw, raw, shade(0.45, 0.6), shade(0.45, 0.6)], inw)
    if lod == 0:
        rm = sum(math.hypot(h[0] - c[0], h[1] - c[1]) for h in hole) / N
        for k in range(-2, 3):
            dz = k * rm * 0.36 + rng.uniform(-6, 6)
            w = math.sqrt(max(0.0, rm * rm - dz * dz))
            if w > 12 and rng.random() < 0.85:
                cut = rng.random() < 0.35
                rod(m, [(x - 18, c[0] - w, c[1] + dz), (x - 18 + rng.uniform(-6, 10), c[0] + rng.uniform(-10, 10), c[1] + dz + rng.uniform(-8, 4)), (x - 18 + (30 if cut else 0), c[0] + (w * 0.3 if cut else w), c[1] + dz - (20 if cut else 0))], 1.1, RUST, shade(0.8, 0.7), 4)
            dy = k * rm * 0.36 + rng.uniform(-6, 6)
            hgt = math.sqrt(max(0.0, rm * rm - dy * dy))
            if hgt > 12 and rng.random() < 0.8:
                rod(m, [(x - 21, c[0] + dy, c[1] - hgt), (x - 21 + rng.uniform(-4, 12), c[0] + dy + rng.uniform(-8, 8), c[1]), (x - 21, c[0] + dy, c[1] + hgt)], 1.1, RUST, shade(0.8, 0.7), 4)
    return hole


def broken_slab(m, rng, lod, hw=HB, back=-400.0, z=0.0, th=24.0, reach=(-110.0, 10.0), col_w=45.0):
    """a floor slab whose front has broken off between the two columns: ragged edge, bars hanging out of it"""
    y0, y1 = -hw + col_w, hw - col_w
    n = 6
    edge = [(rng.uniform(*reach), y0 + (y1 - y0) * i / n) for i in range(n + 1)]
    edge[0] = (-8.0, y0); edge[-1] = (-8.0, y1)
    top, raw, deep = shade(0.75, 0.4, 0.45), shade(0.8, 0.55, 0.2), shade(0.3, 0.5, 0.3)
    for i in range(n):
        (xa, ya), (xb, yb) = edge[i], edge[i + 1]
        pg(m, [(xa, ya, z + th), (xb, yb, z + th), (back, yb, z + th), (back, ya, z + th)], FLOOR, [top, top, deep, deep], (0, 0, 1))
        pg(m, [(xa, ya, z), (xb, yb, z), (back, yb, z), (back, ya, z)], CONC, [raw, raw, deep, deep], (0, 0, -1))
        pg(m, [(xa, ya, z), (xb, yb, z), (xb, yb, z + th), (xa, ya, z + th)], CONC, raw, (1, 0, 0))
        if lod == 0 and rng.random() < 0.7:
            rebar(m, ((xa + xb) / 2, (ya + yb) / 2, z + th * rng.uniform(0.25, 0.75)), (1, rng.uniform(-0.3, 0.3), rng.uniform(-0.1, 0.3)), rng.uniform(25, 85), rng, droop=rng.uniform(0.2, 0.9))
    # the strips of slab that still sit on the columns
    for sg in (-1, 1):
        ya, yb = (sg * hw, sg * (hw - col_w))
        pg(m, [(0, ya, z + th), (0, yb, z + th), (back, yb, z + th), (back, ya, z + th)], FLOOR, [top, top, deep, deep], (0, 0, 1))
        pg(m, [(0, ya, z), (0, yb, z), (back, yb, z), (back, ya, z)], CONC, [raw, raw, deep, deep], (0, 0, -1))
    return edge


def columns(m, h, lod, hw=HB, col_w=45.0, z0=0.0, cover=0.0, rng=None):
    """the frame's columns on the two grid lines, bared; cover = how much of the fin still hangs on them (0..1)"""
    c0, c1 = shade(0.85, 0.5, 0.3), shade(0.5, 0.55, 0.25)
    for sg in (-1, 1):
        ya, yb = sorted((sg * hw, sg * (hw - col_w)))
        pbox(m, (-col_w - 4, ya, z0), (-4, yb, h), CONC, c0, 'X' + ('Y' if sg < 0 else 'y') + 'x', cols={'x': c1})
        if cover > 0 and lod < 2:
            ht = z0 + (h - z0) * cover * (rng.uniform(0.6, 1.0) if rng else 1.0)
            yf0, yf1 = sorted((sg * hw, sg * (hw - FIN)))
            pbox(m, (-4, yf0, z0), (24, yf1, ht), PANEL, W0, 'X' + ('Y' if sg < 0 else 'y') + 'Z')
        elif lod == 0 and rng:
            for _ in range(2):
                rebar(m, (-6, sg * (hw - col_w * rng.uniform(0.2, 0.8)), rng.uniform(z0 + 40, h - 40)), (1, 0, rng.uniform(-0.3, 0.3)), rng.uniform(15, 40), rng, droop=0.3)


# ------------------------------------------------------------------ upper-floor bays

def bay_window(m, lod, broken=False, seed=3, shade_down=False):
    rng = random.Random(seed)
    y0, y1, z0, z1 = -95.0, 95.0, 95.0, 305.0
    if lod >= 2: flat_bay(m, FH, [(y0, y1, z0, z1)]); return
    edge_fins(m, FH, lod); slab_band(m, lod)
    face(m, FH, [(y0, y1, z0, z1)], zb=24.0, yl=-HB + FIN, yr=HB - FIN)
    reveal(m, y0, y1, z0, z1, 34.0, sill=CONC)
    if lod == 0:
        sill(m, y0, y1, z0)
        profile(m, [(0, z1), (6, z1), (8, z1 + 2), (8, z1 + 7), (0, z1 + 9)], y0 - 8, y1 + 8, PANEL, W0, axis='y', skip=(4,))   # the drip hood
        soffit(m, lod)
    if not broken:
        if lod == 0:
            frame(m, y0, y1, z0, z1, -28.0, mullions=(0.0,), transoms=(z0 + 150.0,))
            # the opening lights: a second, lighter frame inside each lower pane
            for (ya, yb) in ((y0 + 6, -3.0), (3.0, y1 - 6)): frame(m, ya + 2, yb - 2, z0 + 8, z0 + 145, -30.0, t=3.0, d=3.0)
            if shade_down: blind(m, y0, y1, z0, z1, -31.6, rng)
        glass(m, y0, y1, z0, z1, -33.0)
    else:
        if lod == 0:
            frame(m, y0, y1, z0, z1, -28.0, mullions=(0.0,), transoms=(z0 + 150.0,), skip=('t0',) if rng.random() < 0.5 else ('m0',))
            shards(m, y0 + 6, z0 + 6, y1 - 6, z1 - 6, -31.0, rng, 0.55)
        room(m, -HB + FIN, HB - FIN, 24.0, FH, -34.0, -400.0, lod)


def bay_planter(m, lod, broken=False):
    y0, y1, z0, z1 = -95.0, 95.0, 122.0, 305.0
    if lod >= 2:
        flat_bay(m, FH, [(y0, y1, z0, z1)])
        pbox(m, (0, -168, 26), (62, 168, 104), CONC, W0, 'XZzyY'); return
    edge_fins(m, FH, lod); slab_band(m, lod)
    face(m, FH, [(y0, y1, z0, z1)], zb=24.0, yl=-HB + FIN, yr=HB - FIN)
    reveal(m, y0, y1, z0, z1, 34.0, sill=CONC)
    # the trough: a concrete tub hung under the window on two corbels, its front canted, a rolled rim, earth mounded in it
    if lod == 0:
        profile(m, [(0, 26), (46, 26), (62, 44), (62, 94), (66, 96), (66, 102), (56, 102), (56, 97), (0, 97)], -168.0, 168.0, CONC, W0, axis='y', bevel=2.0, skip=(8,))
        # the earth: mounded, slumped toward one end
        ys = [-160.0, -80.0, 0.0, 80.0, 160.0]; hs = [99.0, 105.0, 108.0, 104.0, 100.0]
        for i in range(4):
            a, b = shade(1.0, 0.3, 0.9), shade(0.85, 0.35, 1.0)
            pg(m, [(4, ys[i], hs[i] - 3), (30, ys[i], hs[i] + 3), (30, ys[i + 1], hs[i + 1] + 3), (4, ys[i + 1], hs[i + 1] - 3)], SOIL, a, (0, 0, 1))
            pg(m, [(30, ys[i], hs[i] + 3), (56, ys[i], hs[i] - 4), (56, ys[i + 1], hs[i + 1] - 4), (30, ys[i + 1], hs[i + 1] + 3)], SOIL, b, (0, 0, 1))
        for y in (-110.0, 110.0): profile(m, [(0, -30), (40, 26), (0, 26)], y - 6, y + 6, CONC, W0, axis='y', skip=(2,))
        frame(m, y0, y1, z0, z1, -28.0, mullions=(0.0,))
        rod(m, [(50, 120, 30), (56, 120, 14), (58, 120, -30)], 2.2, BRONZE, shade(0.8, 0.5, 0.6), 5)   # the trough's drain spout
        soffit(m, lod)
    else:
        prism(m, [(0, 26), (48, 26), (64, 46), (64, 102), (0, 102)], -168.0, 168.0, CONC, W0, axis='y')
        pbox(m, (6, -160, 96), (57, 160, 107), SOIL, shade(1.0, 0.3, 0.9), 'ZXyY')
    if broken:
        if lod == 0: shards(m, y0 + 6, z0 + 6, y1 - 6, z1 - 6, -31.0, random.Random(11), 0.5)
        room(m, -HB + FIN, HB - FIN, 24.0, FH, -34.0, -400.0, lod)
    else: glass(m, y0, y1, z0, z1, -33.0)


def bay_balcony(m, lod):
    y0, y1, z0, z1 = -160.0, 160.0, 24.0, 318.0
    if lod >= 2:
        flat_bay(m, FH, [(-90, 90, 30, 250)])
        pbox(m, (0, -175, 0), (95, 175, 115), PANEL, W0, 'XZzyY'); return
    edge_fins(m, FH, lod); slab_band(m, lod)
    face(m, FH, [(y0, y1, z0, z1)], zb=24.0, yl=-HB + FIN, yr=HB - FIN)
    # the loggia: a recess a metre and a half deep with a glazed door at the back
    a, b = W0, shade(0.5, 0.2, 0.2)
    xb = -150.0
    pg(m, [(0, y0, z0), (xb, y0, z0), (xb, y0, z1), (0, y0, z1)], PANEL, [a, b, b, a], (0, 1, 0))
    pg(m, [(0, y1, z0), (xb, y1, z0), (xb, y1, z1), (0, y1, z1)], PANEL, [a, b, b, a], (0, -1, 0))
    pg(m, [(0, y0, z1), (xb, y0, z1), (xb, y1, z1), (0, y1, z1)], PANEL, [a, b, b, a], (0, 0, -1))
    pg(m, [(0, y0, z0), (xb, y0, z0), (xb, y1, z0), (0, y1, z0)], FLOOR, [a, b, b, a], (0, 0, 1))
    face(m, z1, [(-90, 90, z0, 250)], INNER, y0, y1, zb=z0, x=xb, col=b)
    glass(m, -90, 90, z0, 250, xb - 4, 0.5)
    if lod == 0: frame(m, -90, 90, z0, 250, xb, mullions=(0.0,))
    # the balcony: slab (a drip under its nose), a solid front of the same panel with a shadow gap over the slab,
    # cheeks, a bronze rail, a spout that has stained the panel under it
    if lod == 0:
        profile(m, [(0, 0), (92, 0), (95, 3), (95, 20), (91, 24), (0, 24)], -175.0, 175.0, CONC, W0, axis='y', bevel=1.5, skip=(5,))
        profile(m, [(87, 27), (95, 27), (95, 106), (93, 108), (89, 108), (87, 106)], -175.0, 175.0, PANEL, W0, axis='y', bevel=1.5)
        pbox(m, (88.5, -173, 24), (93.5, 173, 27), CONC, shade(0.5), 'Xx')
    else:
        pbox(m, (0, -175, 0), (95, 175, 24), CONC, W0, 'XZzyY')
        pbox(m, (86, -175, 24), (95, 175, 108), PANEL, W0, 'XxyYZ')
    for sg in (-1, 1): pbox(m, (0, sg * 175 - (8 if sg > 0 else 0), 24), (86, sg * 175 + (0 if sg > 0 else 8), 108), PANEL, W0, 'yYZ')
    if lod == 0:
        pbox(m, (84, -177, 108), (97, 177, 114), BRONZE, shade(0.9, 0.3, 0.4), 'XxyYZz')
        rod(m, [(90, 150, 14), (104, 150, 10), (108, 150, 2)], 2.0, BRONZE, shade(0.8, 0.6, 0.7), 5)
        pg(m, [(95.3, 138, 0), (95.3, 162, 0), (95.3, 158, 20), (95.3, 142, 20)], CONC, shade(0.8, 1.0, 0.9), (1, 0, 0))
        soffit(m, lod)


def bay_blank(m, lod):
    if lod >= 2: flat_bay(m, FH, [(-22, 22, 110, 300)]); return
    edge_fins(m, FH, lod); slab_band(m, lod)
    face(m, FH, [(-22, 22, 110, 300)], zb=24.0, yl=-HB + FIN, yr=HB - FIN)
    reveal(m, -22, 22, 110, 300, 30.0)
    glass(m, -22, 22, 110, 300, -30.0, 0.6)
    if lod == 0:
        # two shallow pilaster strips, a sill under the slot (no soffit: this bay also stands as a free wall)
        for y in (-110.0, 110.0): profile(m, chamfer_rect(0, y - 14, 5, y + 14, 2.0, 'bc'), 24.0, FH, PANEL, W0, axis='z', caps='', skip=(5,))
        sill(m, -22, 22, 110, out=9.0)


def bay_breach(m, lod, seed=21, h=FH, ground=False):
    rng = random.Random(seed)
    if lod >= 2: return False
    edge_fins(m, h, lod)
    if not ground: slab_band(m, lod)
    zb = 0.0 if ground else 24.0
    c = (rng.uniform(-40, 40), h * rng.uniform(0.45, 0.6))
    hole = breach(m, c, 105.0 if not ground else 135.0, rng, lod, -HB + FIN, HB - FIN, zb, h)
    room(m, -HB + FIN, HB - FIN, zb, h, -WT, -400.0, lod)
    if lod == 0:
        soffit(m, lod)
        for _ in range(3): chunk(m, (rng.uniform(-120, -50), rng.uniform(-120, 120), zb + 12), (rng.uniform(25, 60), rng.uniform(20, 45), rng.uniform(10, 22)), rng)
        # flakes of the finish that have let go at one edge and hang off the wall; cracks running out from the hole
        N = len(hole)
        for k in (rng.randrange(N), rng.randrange(N)):
            a, b = hole[k], hole[(k + 1) % N]
            out = nrm(v3(0, (a[0] + b[0]) / 2 - c[0], (a[1] + b[1]) / 2 - c[1]))
            pa, pb = v3(0, a[0], a[1]) + out * 26, v3(0, b[0], b[1]) + out * 30
            tip = (pa + pb) / 2 - out * rng.uniform(20, 40) + v3(rng.uniform(10, 22), 0, -rng.uniform(5, 25))
            pg(m, [pa, pb, tip], PANEL, shade(0.85, 0.5, 0.2), (1, 0, 0), two=True)
        for _ in range(4):
            k = rng.randrange(N)
            a = hole[k]
            d = nrm(v3(0, a[0] - c[0], a[1] - c[1]))
            p0 = v3(0.6, a[0], a[1]) + d * 30
            pts = [p0]
            for s in range(3):
                d = nrm(d + v3(0, rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5)))
                pts.append(pts[-1] + d * rng.uniform(18, 34))
            if all(abs(p[1]) < HB - FIN - 4 and zb + 4 < p[2] < h - 4 for p in pts):
                for s in range(3): bar(m, pts[s], pts[s + 1], 1.6 - 0.4 * s, 0.8, DARK, shade(0.3), up=(1, 0, 0))


def bay_collapsed(m, lod, seed=5, h=FH, ground=False):
    """the whole bay has gone: two columns, the broken slab between them, the room open to the weather"""
    rng = random.Random(seed)
    if lod >= 2: return False
    z0 = 0.0
    edge = broken_slab(m, rng, lod, z=z0, reach=(-150.0, -10.0)) if not ground else None
    columns(m, h, lod, cover=rng.choice([0.0, 0.0, 0.45]), rng=rng)
    fz = 24.0 if not ground else 0.0
    if ground: pg(m, [(-8, -HB, 0.5), (-8, HB, 0.5), (-520, HB, 0.5), (-520, -HB, 0.5)], FLOOR, [shade(0.7, 0.5, 0.6)] * 2 + [shade(0.3, 0.5, 0.4)] * 2, (0, 0, 1))
    back = -400.0 if not ground else -520.0
    f, bk = shade(0.75, 0.45, 0.4), shade(0.3, 0.5, 0.3)
    # the party walls between this room and its neighbours end in a broken edge
    for sg in (-1, 1):
        y = sg * (HB - 2)
        xs = [rng.uniform(-90, -40) for _ in range(4)]
        zs = [fz + (h - fz) * i / 3 for i in range(4)]
        for i in range(3):
            pg(m, [(xs[i], y, zs[i]), (xs[i + 1], y, zs[i + 1]), (back, y, zs[i + 1]), (back, y, zs[i])], INNER, [f, f, bk, bk], (0, -sg, 0))
    pg(m, [(back, -HB, fz), (back, HB, fz), (back, HB, h), (back, -HB, h)], INNER, bk, (1, 0, 0))
    if lod == 0:
        pg(m, [(back + 1, 30, fz), (back + 1, 125, fz), (back + 1, 125, fz + 205), (back + 1, 30, fz + 205)], DARK, bk, (1, 0, 0))
        # a piece of the panel still hangs by its bars from the slab above; lumps lie on the floor
        hang = Mesh('t', [])
        pbox(hang, (-6, -70, -150), (6, 70, 0), PANEL, shade(0.9, 0.4, 0.2))
        m.add(hang, R=rot_y(rng.uniform(18, 38)) @ rot_z(rng.uniform(-12, 12)), t=(rng.uniform(-30, 5), rng.uniform(-70, 70), h - 12))
        for k in range(3): rebar(m, (-10, rng.uniform(-120, 120), h - 4), (0.5, 0, -1), rng.uniform(40, 110), rng, droop=0.1)
        for _ in range(4): chunk(m, (rng.uniform(back + 60, -60), rng.uniform(-140, 140), fz + 10), (rng.uniform(30, 80), rng.uniform(25, 60), rng.uniform(12, 24)), rng, rebar_n=1 if rng.random() < 0.3 else 0)
        # what the room still holds: service pipes under the ceiling (one has parted and hangs), a lamp on its flex,
        # a radiator off its brackets, a bed frame or a table shoved to the back
        pc = shade(0.6, 0.7, 0.3)
        rod(m, [(-150, -HB + 6, h - 34), (-150, HB - 6, h - 34)], 2.6, RUST, pc, 5)
        yb = rng.uniform(-60, 60)
        rod(m, [(-210, -HB + 6, h - 30), (-210, yb, h - 32), (-200, yb + 40, h - 80), (-190, yb + 55, h - 150)], 2.2, RUST, pc, 5)
        ly = rng.uniform(-90, 90)
        rod(m, [(-230, ly, h - 26), (-228, ly + 4, h - 90)], 0.8, RUBBER, shade(0.4), 4)
        m.lathe([(0.0, 0.0), (17.0, -3.0), (19.0, -9.0), (0.0, -10.0)], sides=8, slot=m.slot(TRIM), col=shade(0.6, 0.6, 0.2), centre=(-228, ly + 4, h - 90))
        t = Mesh('t', [])
        pbox(t, (-5, -55, 0), (5, 55, 58), TRIM, shade(0.6, 0.7, 0.3))
        for i in range(9): pbox(t, (5, -52 + i * 12.5, 4), (7, -46 + i * 12.5, 54), TRIM, shade(0.5, 0.8, 0.3), 'XyY')
        m.add(t, R=rot_z(rng.uniform(-25, 25)) @ rot_y(rng.uniform(-70, -20)), t=(rng.uniform(-120, -70), rng.uniform(-110, 110), fz + 8))
        fx, fy = back + rng.uniform(70, 110), rng.uniform(-90, 60)
        t = Mesh('t', [])
        pbox(t, (-48, -100, 28), (48, 100, 36), RUST, shade(0.55, 0.7, 0.3))
        for (lx, ly2) in ((-44, -96), (44, -96), (-44, 96), (44, 96)): pbox(t, (lx - 3, ly2 - 3, 0), (lx + 3, ly2 + 3, 28 if lx > 0 or ly2 > 0 else 6), RUST, shade(0.5, 0.7, 0.3), 'xXyY')
        pbox(t, (-48, 96, 36), (48, 100, 80), RUST, shade(0.55, 0.7, 0.3))
        m.add(t, R=rot_z(rng.uniform(-18, 18)) @ rot_x(rng.uniform(-6, 0)), t=(fx, fy, fz))


# ------------------------------------------------------------------ ground-floor bays

def plinth(m, lod, spans, top=45.0):
    for (y0, y1) in spans:
        if lod == 0: profile(m, [(0, 0), (7, 0), (7, top - 4), (4, top), (0, top)], y0, y1, PLINTH, W0, axis='y', skip=(4,))
        else: pbox(m, (0, y0, 0), (6, y1, top), PLINTH, W0, 'XZyY')


def arch_dress(m, A, hwo, proud=6.0):
    """the stone dressing of a sun arch: an impost block at each springing and a keystone at the crown"""
    spring = A[0][1]
    apex = max(a[1] for a in A)
    for sg in (-1, 1):
        y0, y1 = sorted((sg * hwo, sg * (hwo + 30)))
        profile(m, [(0, spring - 9), (proud, spring - 9), (proud + 2, spring - 6), (proud + 2, spring + 6), (proud, spring + 9), (0, spring + 9)], y0, y1, PANEL, W0, axis='y', bevel=1.5, skip=(5,))
    pg(m, [(proud, -13, apex - 8), (proud, 13, apex - 8), (proud, 19, apex + 30), (proud, -19, apex + 30)], PANEL, W0, (1, 0, 0))
    pg(m, [(0, -13, apex - 8), (proud, -13, apex - 8), (proud, -19, apex + 30), (0, -19, apex + 30)], PANEL, shade(0.85), (0, -1, 0))
    pg(m, [(0, 13, apex - 8), (proud, 13, apex - 8), (proud, 19, apex + 30), (0, 19, apex + 30)], PANEL, shade(0.85), (0, 1, 0))
    pg(m, [(0, -19, apex + 30), (proud, -19, apex + 30), (proud, 19, apex + 30), (0, 19, apex + 30)], PANEL, W0, (0, 0, 1))
    pg(m, [(0, -13, apex - 8), (proud, -13, apex - 8), (proud, 13, apex - 8), (0, 13, apex - 8)], PANEL, shade(0.7), (0, 0, -1))


def sun_emblem(m, yc, zc, r, x=3.0, rays=7):
    """the city's mark: a half sun, its rays standing off the wall in bronze"""
    c = shade(0.9, 0.4, 0.5)
    n = 8
    pts = [(yc + math.cos(math.pi * i / n) * r, zc + math.sin(math.pi * i / n) * r) for i in range(n + 1)]
    for i in range(n): pg(m, [(x, yc, zc), (x, *pts[i]), (x, *pts[i + 1])], BRONZE, c, (1, 0, 0))
    for i in range(n): pg(m, [(x, *pts[i]), (x, *pts[i + 1]), (0, *pts[i + 1]), (0, *pts[i])], BRONZE, c, (0, pts[i][0] - yc, pts[i][1] - zc))
    for k in range(rays):
        a = math.pi * (k + 0.5) / rays
        d = (math.cos(a), math.sin(a))
        bar(m, (x * 0.5, yc + d[0] * r * 1.25, zc + d[1] * r * 1.25), (x * 0.5, yc + d[0] * r * (1.9 if k % 2 == 0 else 1.6), zc + d[1] * r * (1.9 if k % 2 == 0 else 1.6)), 4.0, x, BRONZE, c, up=(1, 0, 0))
    pbox(m, (0, yc - r * 2.0, zc - 5), (x, yc + r * 2.0, zc - 1), BRONZE, c, 'XZz')


def bay_shop(m, lod, state=0, seed=7):
    """state 0 glazed, 1 open (the glass and half the bars gone, the canopy hanging)"""
    rng = random.Random(seed)
    hwo, z0, spring, rise = 150.0, 45.0 if state == 0 else 8.0, 300.0, 95.0
    if lod >= 2:
        flat_bay(m, GH, [(-hwo, hwo, z0, spring + rise * 0.6)]); return
    n = 10 if lod == 0 else 5
    edge_fins(m, GH, lod)
    A = arch_face(m, GH, hwo, z0, spring, rise, n, yl=None) if False else arch_face(m, GH, hwo, z0, spring, rise, n, hw=HB - FIN)
    arch_reveal(m, A, hwo, z0, 55.0, sill=PLINTH)
    plinth(m, lod, [(-HB + FIN, -hwo), (hwo, HB - FIN)] if state else [(-HB + FIN, HB - FIN)])
    if lod == 0: arch_dress(m, A, hwo)
    if state == 0:
        if lod == 0: sunburst(m, A, hwo, z0, -50.0, 5, verticals=(-50.0, 50.0))
        arch_glass(m, A, hwo, z0, -56.0)
    else:
        if lod == 0:
            sunburst(m, A, hwo, z0, -50.0, 5, verticals=(-50.0, 50.0), skip=('r2', 'r4', 'v1'), bend={3: (35.0, 0.8)})
            shards(m, -hwo + 4, spring + 4, hwo - 4, spring + rise * 0.55, -53.0, rng, 0.5)
            shards(m, -hwo + 4, z0 + 4, -54.0, spring - 4, -53.0, rng, 0.35)
        room(m, -HB + FIN, HB - FIN, 0.5, GH - 20, -56.0, -520.0, lod, floor=FLOOR)
        if lod == 0:
            rbox(m, (-260, 40, 50), (70, 220, 100), INNER, shade(0.5, 0.5, 0.3), rot_z(12))          # what is left of a counter
            for _ in range(4): chunk(m, (rng.uniform(-200, -70), rng.uniform(-150, 150), 10), (rng.uniform(30, 70), rng.uniform(25, 50), rng.uniform(10, 20)), rng)
    if lod == 0:
        # a thin bronze canopy on the springing line, tied back by two rods
        cz = spring + 8
        if state == 0:
            pbox(m, (0, -165, cz), (85, 165, cz + 5), BRONZE, shade(0.9, 0.35, 0.5))
            for y in (-150.0, 150.0): rod(m, [(82, y, cz + 4), (2, y, cz + 70)], 1.6, BRONZE, shade(0.9, 0.3, 0.3), 4)
        else:
            t = Mesh('t', [])
            pbox(t, (0, -165, 0), (85, 165, 5), BRONZE, shade(0.9, 0.5, 0.5))
            m.add(t, R=rot_y(32) @ rot_x(4), t=(0, 0, cz))
            rod(m, [(2, -150, cz + 70), (30, -150, cz + 30), (62, -146, cz - 28)], 1.6, BRONZE, shade(0.9, 0.3, 0.3), 4)


def bay_entrance(m, lod):
    hwo, z0, spring, rise = 110.0, 30.0, 285.0, 75.0
    if lod >= 2: flat_bay(m, GH, [(-hwo, hwo, z0, spring + rise * 0.6)]); return
    n = 10 if lod == 0 else 5
    edge_fins(m, GH, lod)
    A = arch_face(m, GH, hwo, z0, spring, rise, n, hw=HB - FIN)
    arch_reveal(m, A, hwo, z0, 70.0, sill=PLINTH)
    plinth(m, lod, [(-HB + FIN, -hwo), (hwo, HB - FIN)])
    # two bronze leaves, one standing ajar; a dark hall behind
    pg(m, [(-69, -hwo, z0), (-69, hwo, z0), (-69, hwo, spring), (-69, -hwo, spring)], DARK, shade(0.4), (1, 0, 0))
    for i in range(len(A) - 1): pg(m, [(-69, 0, spring), (-69, A[i][0], A[i][1]), (-69, A[i + 1][0], A[i + 1][1])], GLASS, shade(0.8, 0.6, 0.2), (1, 0, 0))
    c = shade(0.85, 0.4, 0.45)
    pbox(m, (-66, -hwo, z0), (-60, 0, spring), BRONZE, c, 'XyYZ')
    t = Mesh('t', [])
    pbox(t, (-3, 0, 0), (3, hwo, spring - z0), BRONZE, c)
    m.add(t, R=rot_z(-52), t=(-63, 0 + hwo * 0.0, z0)); m.transform(t=(0, 0, 0), start=len(m.P))
    if lod == 0:
        sunburst(m, A, hwo, z0, -60.0, 3)
        arch_dress(m, A, hwo)
        # the steps (nosed), the canopy (a slab with a drip, on two brackets), the city's mark over it
        profile(m, [(0, 0), (58, 0), (60, 2), (60, 13), (58, 15), (0, 15)], -hwo - 20, hwo + 20, PLINTH, W0, axis='y', bevel=1.5, skip=(5,))
        profile(m, [(0, 15), (28, 15), (30, 17), (30, 28), (28, 30), (0, 30)], -hwo - 5, hwo + 5, PLINTH, W0, axis='y', bevel=1.5, skip=(5,))
        cz = spring + rise + 14
        profile(m, [(0, cz), (116, cz), (120, cz + 3), (120, cz + 11), (112, cz + 15), (0, cz + 15)], -hwo - 30, hwo + 30, CONC, W0, axis='y', bevel=2.0, skip=(5,))
        for y in (-hwo - 18, hwo + 18): profile(m, [(0, cz - 64), (100, cz), (0, cz)], y - 7, y + 7, CONC, W0, axis='y', skip=(2,))
        sun_emblem(m, 0.0, cz + 30, 26.0)


def bay_service(m, lod):
    if lod >= 2: flat_bay(m, GH, [(-100, 100, 0, 250)]); return
    edge_fins(m, GH, lod)
    face(m, GH, [(-100, 100, 0, 250)], yl=-HB + FIN, yr=HB - FIN)
    reveal(m, -100, 100, 0, 250, 30.0, faces='lrt')
    plinth(m, lod, [(-HB + FIN, -100), (100, HB - FIN)])
    # a ribbed steel shutter, rusted, and a louvre grille over it
    for i in range(10 if lod == 0 else 1):
        za, zb = (i * 25.0, i * 25.0 + 25.0) if lod == 0 else (0.0, 250.0)
        pg(m, [(-30, -100, za), (-30, 100, za), (-26 if lod == 0 else -30, 100, zb), (-26 if lod == 0 else -30, -100, zb)], TRIM, shade(0.8, 0.6 + 0.03 * i, 0.2), (1, 0, 0))
    face(m, 400, [], BRONZE, -80, 80, zb=300, x=2.0, col=shade(0.7, 0.5, 0.4))
    if lod == 0:
        for i in range(6): pbox(m, (2, -80, 306 + i * 15), (8, 80, 310 + i * 15), BRONZE, shade(0.8, 0.4, 0.4), 'XZz')


# ------------------------------------------------------------------ the atrium front: the sunburst window wall

def atrium(m, lod, broken=False, seed=31):
    rng = random.Random(seed)
    hw, h = 600.0, 720.0
    hwo, z0, spring, rise = 520.0, 30.0, 390.0, 270.0
    if lod >= 2:
        flat_bay(m, h, [(-hwo, hwo, z0, spring), (-hwo * 0.7, hwo * 0.7, spring, spring + rise * 0.7)], hw=hw); return
    n = 16 if lod == 0 else 8
    edge_fins(m, h, lod, x1=30.0, hw=hw)
    A = arch_face(m, h, hwo, z0, spring, rise, n, hw=hw - FIN)
    arch_reveal(m, A, hwo, z0, 60.0, sill=PLINTH)
    pbox(m, (0, -hw + FIN, 0), (7, hw - FIN, z0), PLINTH, W0, 'XZ')
    if lod == 0:
        # an archivolt: the panel steps out round the arch
        for i in range(n):
            (ya, za), (yb, zb) = A[i], A[i + 1]
            oa = (ya * 1.07, spring + (za - spring) * 1.09 + 8); ob = (yb * 1.07, spring + (zb - spring) * 1.09 + 8)
            pg(m, [(8, ya, za), (8, yb, zb), (8, *ob), (8, *oa)], PANEL, W0, (1, 0, 0))
            pg(m, [(8, *oa), (8, *ob), (0, *ob), (0, *oa)], PANEL, W0, (0, ya + yb, 1))
            pg(m, [(8, ya, za), (8, yb, zb), (0, yb, zb), (0, ya, za)], PANEL, shade(0.7), (0, -(ya + yb), -1))
    if lod == 0:
        # impost blocks under the springing, a keystone carrying the city's mark
        for sg in (-1, 1):
            y0, y1 = sorted((sg * hwo, sg * (hwo + 44)))
            profile(m, [(0, spring - 14), (10, spring - 14), (13, spring - 10), (13, spring + 10), (10, spring + 14), (0, spring + 14)], y0, y1, PANEL, W0, axis='y', bevel=2.0, skip=(5,))
        apex = spring + rise
        pg(m, [(14, -22, apex - 4), (14, 22, apex - 4), (14, 30, apex + 46), (14, -30, apex + 46)], PANEL, W0, (1, 0, 0))
        pg(m, [(0, -22, apex - 4), (14, -22, apex - 4), (14, -30, apex + 46), (0, -30, apex + 46)], PANEL, shade(0.85), (0, -1, 0))
        pg(m, [(0, 22, apex - 4), (14, 22, apex - 4), (14, 30, apex + 46), (0, 30, apex + 46)], PANEL, shade(0.85), (0, 1, 0))
        pg(m, [(0, -30, apex + 46), (14, -30, apex + 46), (14, 30, apex + 46), (0, 30, apex + 46)], PANEL, W0, (0, 0, 1))
        sun_emblem(m, 0.0, apex + 6, 15.0, x=17.0, rays=5)
    uprights = tuple(-416.0 + 104.0 * i for i in range(9))
    if not broken:
        if lod == 0: sunburst(m, A, hwo, z0, -52.0, 11, t=8.0, d=10.0, verticals=uprights, rail=210.0, ring=0.52)
        else: sunburst(m, A, hwo, z0, -52.0, 5, t=9.0, d=10.0, verticals=uprights[1::2])
        arch_glass(m, A, hwo, z0, -60.0, 0.5)
    else:
        if lod == 0:
            sunburst(m, A, hwo, z0, -52.0, 11, t=8.0, d=10.0, verticals=uprights, rail=210.0, ring=0.52,
                     skip=('r3', 'r4', 'r8', 'v2', 'v3', 'v6', 'g5', 'g6', 'g7', 'g11'), bend={5: (70.0, 0.7), 9: (-40.0, 0.85), 2: (55.0, 0.9)})
            for (ya, yb) in ((-520, -312), (-104, 0), (208, 312), (416, 520)): shards(m, ya + 5, 214, yb - 5, spring - 6, -56.0, rng, 0.45)
            shards(m, -516, z0 + 4, -420, 206, -56.0, rng, 0.5); shards(m, 316, z0 + 4, 516, 206, -56.0, rng, 0.4)
        else: sunburst(m, A, hwo, z0, -52.0, 5, t=9.0, d=10.0, verticals=uprights[1::3])
        # the hall behind: two storeys open, a gallery across the back, earth and litter on the floor
        f, bk = shade(0.75, 0.4, 0.6), shade(0.3, 0.5, 0.4)
        back = -620.0
        pg(m, [(-60, -hw, 1), (-60, hw, 1), (back, hw, 1), (back, -hw, 1)], SOIL, [f, f, bk, bk], (0, 0, 1))
        pg(m, [(back, -hw, 0), (back, hw, 0), (back, hw, h), (back, -hw, h)], INNER, bk, (1, 0, 0))
        for sg in (-1, 1): pg(m, [(-60, sg * hw, 0), (back, sg * hw, 0), (back, sg * hw, h), (-60, sg * hw, h)], INNER, [f, bk, bk, f], (0, -sg, 0))
        pg(m, [(-60, -hw, h - 2), (-60, hw, h - 2), (back, hw, h - 2), (back, -hw, h - 2)], CONC, [f, f, bk, bk], (0, 0, -1))
        pbox(m, (back, -hw, 336), (back + 170, hw, 360), CONC, shade(0.5, 0.5, 0.3), 'XZz')
        if lod == 0:
            pbox(m, (back + 160, -hw, 360), (back + 168, hw, 450), BRONZE, shade(0.6, 0.4, 0.4), 'XxZ')
            for y in (-300.0, 300.0): pbox(m, (back + 120, y - 22, 0), (back + 165, y + 22, 336), CONC, shade(0.5, 0.5, 0.3), 'XyY')
            for _ in range(6): chunk(m, (rng.uniform(back + 80, -100), rng.uniform(-500, 500), 12), (rng.uniform(40, 110), rng.uniform(30, 70), rng.uniform(12, 26)), rng)


# ------------------------------------------------------------------ corners, parapets

def corner(m, lod):
    sides = 10 if lod == 0 else 6 if lod == 1 else 4
    m.lathe([(27.0, 0.0), (27.0, FH)], sides=sides, slot=m.slot(PANEL), col=W0, arc=270.0, a0=-90.0, vscale=0.01, uwraps=1.3)
    if lod == 0:
        m.lathe([(30.0, 0.0), (30.0, 24.0), (27.0, 26.0)], sides=sides, slot=m.slot(CONC), col=W0, arc=270.0, a0=-90.0)


def parapet(m, lod, broken=False, seed=9):
    rng = random.Random(seed)
    H = 105.0
    # the cornice under the parapet (it oversails the top of the floor below) and the coping (weathered both ways,
    # a drip each side)
    CORNICE = [(0, -18), (8, -18), (13, -12), (13, -3), (10, 0), (0, 0)]
    COPING = [(-38, H), (-36, H - 2), (-32, H - 2), (-32, H), (2, H), (2, H - 2), (7, H - 2), (9, H), (9, H + 6), (-14, H + 12), (-38, H + 6)]
    if not broken:
        pbox(m, (-30, -HB, 0), (0, HB, H), PANEL, W0, 'Xx' if lod < 2 else 'X')
        if lod == 0:
            profile(m, CORNICE, -HB, HB, PANEL, W0, axis='y', caps='', skip=(5,))
            profile(m, COPING, -HB, HB, CONC, W0, axis='y', caps='')
        elif lod == 1:
            pbox(m, (-37, -HB, H), (9, HB, H + 11), CONC, W0, 'XxZz')
            pbox(m, (0, -HB, -18), (12, HB, 0), PANEL, W0, 'XZz')
        return
    if lod >= 2: return False
    if lod == 0: profile(m, CORNICE, -HB, HB, PANEL, W0, axis='y', caps='', skip=(5,))
    else: pbox(m, (0, -HB, -18), (12, HB, 0), PANEL, W0, 'XZz')
    # a bite out of the parapet: ragged ends, a low remnant, bars
    ya, yb = rng.uniform(-110, -60), rng.uniform(60, 120)
    low = rng.uniform(15, 40)
    raw = shade(0.85, 0.55, 0.3)
    for (y0, y1, sg) in ((-HB, ya, 1), (yb, HB, -1)):
        pbox(m, (-30, y0, 0), (0, y1, H), PANEL, W0, 'Xx')
        ca, cb = (y0, y1 - 14) if sg > 0 else (y0 + 14, y1)
        if lod == 0: profile(m, COPING, ca, cb, CONC, W0, axis='y', caps='1' if sg > 0 else '0')
        else: pbox(m, (-37, ca, H), (9, cb, H + 11), CONC, W0, 'XxZz' + ('Y' if sg > 0 else 'y'))
        ye = y1 if sg > 0 else y0
        pg(m, [(-30, ye, 0), (0, ye, 0), (0, ye + 9 * sg, H * 0.5), (0, ye, H), (-30, ye, H), (-30, ye + 6 * sg, H * 0.4)], CONC, raw, (0, sg, 0))
        if lod == 0:
            for _ in range(2): rebar(m, (-15, ye, rng.uniform(20, H - 15)), (0, sg, 0), rng.uniform(20, 50), rng, droop=0.4)
    pbox(m, (-30, ya, 0), (0, yb, low), PANEL, W0, 'Xx', cols={'X': shade(0.9, 0.4, 0.3)})
    pts = jag((-15, ya, low), (-15, yb, low), 5, 9, rng, (0, 0, 1))
    for i in range(len(pts) - 1):
        a, b = pts[i], pts[i + 1]
        pg(m, [(-30, a[1], low), (0, a[1], low), (0, b[1], low), (-30, b[1], low)], CONC, raw, (0, 0, 1))


# ------------------------------------------------------------------ roofs and terraces

def stair_head(m, lod):
    """the stair and lift overrun on a roof: a panel box with a door, a slab roof with an upstand, a louvre"""
    w, d, h = 520.0, 400.0, 310.0
    pbox(m, (-d / 2, -w / 2, 0), (d / 2, w / 2, h), PANEL, W0, 'xXyY')
    pbox(m, (-d / 2 - 16, -w / 2 - 16, h), (d / 2 + 16, w / 2 + 16, h + 22), CONC, W0)
    if lod < 2:
        pg(m, [(d / 2 + 1, -60, 0), (d / 2 + 1, 60, 0), (d / 2 + 1, 60, 220), (d / 2 + 1, -60, 220)], DARK, shade(0.4), (1, 0, 0))
        pbox(m, (d / 2, -70, 0), (d / 2 + 6, -60, 226), BRONZE, shade(0.8, 0.4, 0.4), 'XyY'); pbox(m, (d / 2, 60, 0), (d / 2 + 6, 70, 226), BRONZE, shade(0.8, 0.4, 0.4), 'XyY')
        pbox(m, (d / 2, -70, 220), (d / 2 + 6, 70, 230), BRONZE, shade(0.8, 0.4, 0.4), 'XZz')
        for i in range(7 if lod == 0 else 1): pbox(m, (-60, w / 2, 190 + i * 14), (60, w / 2 + 5, 196 + i * 14 if lod == 0 else 290), BRONZE, shade(0.7, 0.5, 0.4), 'YZz')


def water_tank(m, lod):
    s = 14 if lod == 0 else 8
    c = shade(0.9, 0.5, 0.4)
    m.lathe([(0.0, 120.0), (150.0, 120.0), (150.0, 400.0), (0.0, 440.0)], sides=s, slot=m.slot(TRIM), col=c, vscale=0.01, uwraps=3.0)
    if lod < 2:
        for a in range(4):
            an = math.radians(45 + a * 90)
            x, y = math.cos(an) * 120, math.sin(an) * 120
            pbox(m, (x - 8, y - 8, 0), (x + 8, y + 8, 125), RUST, shade(0.8, 0.7, 0.3), 'xXyY')
        if lod == 0:
            for z in (190.0, 330.0): m.lathe([(152.0, z - 5), (154.0, z), (152.0, z + 5)], sides=s, slot=m.slot(RUST), col=shade(0.8, 0.8, 0.2))
            rod(m, [(150, 0, 380), (175, 0, 380), (175, 0, 10)], 5.0, RUST, shade(0.8, 0.7, 0.4), 6)


def roof_planter(m, lod):
    """a terrace planter: a long concrete tub a robot can shelter its legs behind, earth to the brim"""
    L, W, H = 500.0, 170.0, 135.0
    prism(m, [(-W / 2 + 14, 0), (W / 2 - 14, 0), (W / 2, 20), (W / 2, H), (-W / 2, H), (-W / 2, 20)], -L / 2, L / 2, CONC, W0, axis='y')
    pbox(m, (-W / 2 + 12, -L / 2 + 12, H - 6), (W / 2 - 12, L / 2 - 12, H + 8), SOIL, shade(1.0, 0.3, 0.9), 'ZxXyY')


def pergola(m, lod):
    """four concrete posts and a grid of bronze beams, 800 x 400, 330 high"""
    c = shade(0.9, 0.4, 0.45)
    for x in (-180.0, 180.0):
        for y in (-380.0, 380.0): pbox(m, (x - 16, y - 16, 0), (x + 16, y + 16, 300), CONC, W0, 'xXyY')
    for x in (-180.0, 180.0): pbox(m, (x - 8, -420, 300), (x + 8, 420, 322), BRONZE, c)
    n = 9 if lod == 0 else 5 if lod == 1 else 3
    for i in range(n):
        y = -400.0 + 800.0 * i / (n - 1)
        pbox(m, (-230, y - 4, 322), (230, y + 4, 338), BRONZE, c, 'xXyYZz' if lod == 0 else 'yYZ')


def skylight(m, lod, seed=13):
    """the vault over an atrium: bronze ribs on a kerb, most of the glass gone. 1200 x 600, rising 230"""
    rng = random.Random(seed)
    L, hw, rise = 1200.0, 300.0, 230.0
    for sg in (-1, 1):
        pbox(m, (sg * hw - 12, -L / 2 - 12, 0), (sg * hw + 12, L / 2 + 12, 30), CONC, W0, 'xXyYZ')
        pbox(m, (-hw + 12, sg * L / 2 - 12, 0), (hw - 12, sg * L / 2 + 12, 30), CONC, W0, 'yYZ')
    n = 8 if lod == 0 else 4
    A = [(-hw + 2 * hw * i / n, 30 + rise * (1 - abs(i / n * 2 - 1) ** 2.2)) for i in range(n + 1)]
    ribs = 9 if lod == 0 else 5 if lod == 1 else 3
    c = shade(0.85, 0.4, 0.5)
    for r in range(ribs):
        y = -L / 2 + L * r / (ribs - 1)
        for i in range(n): bar(m, (A[i][0], y, A[i][1]), (A[i + 1][0], y, A[i + 1][1]), 7, 11, BRONZE, c, up=(0, 1, 0))
    if lod < 2:
        for i in (0, n // 2, n): bar(m, (A[i][0], -L / 2, A[i][1]), (A[i][0], L / 2, A[i][1]), 6, 8, BRONZE, c)
        # the panes that are left
        for r in range(ribs - 1):
            ya, yb = -L / 2 + L * r / (ribs - 1) + 5, -L / 2 + L * (r + 1) / (ribs - 1) - 5
            for i in range(n):
                if rng.random() < 0.3:
                    pg(m, [(A[i][0], ya, A[i][1]), (A[i + 1][0], ya, A[i + 1][1]), (A[i + 1][0], yb, A[i + 1][1]), (A[i][0], yb, A[i][1])], GLASS, shade(0.9, 0.6, 0.4), (0, 0, 1), two=True)


def vent_unit(m, lod):
    pbox(m, (-90, -130, 12), (90, 130, 120), TRIM, shade(0.9, 0.55, 0.3), 'xXyYZ')
    if lod < 2:
        for sg in (-1, 1): pbox(m, (-80, sg * 110 - 8, 0), (80, sg * 110 + 8, 12), RUST, shade(0.7, 0.8, 0.3), 'xXyY')
        m.lathe([(42.0, 120.0), (46.0, 128.0), (0.0, 128.0)], sides=10, slot=m.slot(RUST), col=shade(0.5, 0.8, 0.2), centre=(0, -50, 0))
        m.lathe([(42.0, 120.0), (46.0, 128.0), (0.0, 128.0)], sides=10, slot=m.slot(RUST), col=shade(0.5, 0.8, 0.2), centre=(0, 60, 0))


# ------------------------------------------------------------------ street pieces

def curb(m, lod, drop=False):
    """a granite kerb stone, 200 long (along Y), its face to +X (the carriageway); the top is the pavement level"""
    top = 15.0
    if not drop:
        prism(m, [(-15, -12), (12, -12), (12, top - 3), (9, top), (-15, top)], -100.0, 100.0, CONC, W0, axis='y', caps=lod == 0)
    else:
        # a dropped kerb: the top falls from pavement level at -Y to 3 cm at +Y
        for (ya, yb, ta, tb) in ((-100.0, 100.0, top, 3.0),):
            pg(m, [(12, ya, -12), (12, yb, -12), (12, yb, tb), (12, ya, ta)], CONC, W0, (1, 0, 0))
            pg(m, [(-15, ya, ta), (12, ya, ta), (12, yb, tb), (-15, yb, tb)], CONC, W0, (0, 0, 1))


def drain_inlet(m, lod):
    """a gully: a cast frame and grate set in the gutter (the kerb is at -X), a slot under the kerb, half choked"""
    c = shade(0.6, 0.8, 0.6)
    pbox(m, (-4, -40, -1), (44, 40, 2.5), RUST, c, 'XxyYZ')
    pg(m, [(1, -35, 2.8), (39, -35, 2.8), (39, 35, 2.8), (1, 35, 2.8)], DARK, shade(0.3), (0, 0, 1))
    if lod == 0:
        for i in range(7): pbox(m, (1, -32 + i * 10.6 - 2.2, 2.4), (39, -32 + i * 10.6 + 2.2, 4.0), RUST, c, 'XxyYZ')
        pg(m, [(-3.5, -36, 3), (-3.5, 36, 3), (-3.5, 36, 13), (-3.5, -36, 13)], DARK, shade(0.3), (1, 0, 0))
        # silt and leaves banked against it
        pg(m, [(4, -40, 3.2), (44, -40, 3.0), (30, -4, 4.6), (2, 6, 4.4)], SOIL, shade(0.9, 0.5, 1.0), (0, 0, 1))


def manhole(m, lod):
    m.lathe([(40.0, 0.0), (40.0, 2.0), (34.0, 2.6), (0.0, 2.6)], sides=14 if lod == 0 else 8, slot=m.slot(RUST), col=shade(0.6, 0.8, 0.5))


def lamp_post(m, lod):
    """the boulevard lamp: a bronze mast that bows over the road like a stalk, a dead disc at its tip. 820 high"""
    s = 7 if lod == 0 else 5 if lod == 1 else 4
    n = 12 if lod == 0 else 6 if lod == 1 else 3
    pts, rad = [], []
    for i in range(n + 1):
        t = i / n
        lean = max(0.0, t - 0.45) / 0.55
        pts.append((0 + 210.0 * lean ** 2.0, 0.0, 800.0 * t - 60.0 * lean ** 2.4)); rad.append(11.0 - 6.5 * t)
    m.tube(pts, rad, sides=s, slot=m.slot(BRONZE), col0=shade(0.9, 0.5, 0.5), col1=shade(0.9, 0.3, 0.2))
    m.lathe([(17.0, 0.0), (17.0, 55.0), (11.0, 70.0)], sides=s + 1, slot=m.slot(BRONZE), col=shade(0.9, 0.6, 0.7))
    e = pts[-1]
    m.lathe([(0.0, 6.0), (34.0, 4.0), (36.0, -2.0), (0.0, -3.0)], sides=10 if lod == 0 else 6, slot=m.slot(BRONZE), col=shade(0.9, 0.4, 0.4), centre=(e[0] + 20, 0, e[2] - 6))
    if lod < 2: m.lathe([(0.0, -3.2), (27.0, -3.2)], sides=8, slot=m.slot(GLASS), col=shade(0.7, 0.7, 0.3), centre=(e[0] + 20, 0, e[2] - 6), flip=True)


def bench(m, lod):
    """a street bench: two concrete ends and bronze slats, 240 long"""
    for sg in (-1, 1):
        y0, y1 = sorted((sg * 120.0, sg * 104.0))
        prism(m, [(-28, 0), (28, 0), (30, 44), (-22, 44), (-34, 84), (-40, 84)], y0, y1, CONC, W0, axis='y')
    if lod < 2:
        for i in range(4): pbox(m, (-20 + i * 12.5, -104, 44), (-10 + i * 12.5, 104, 48), BRONZE, shade(0.9, 0.4, 0.5), 'XxZz')
        for i in range(2): pbox(m, (-35 + i * 4, -104, 58 + i * 14), (-31 + i * 4, 104, 68 + i * 14), BRONZE, shade(0.9, 0.4, 0.5), 'XxZz')


def bollard(m, lod):
    m.lathe([(13.0, 0.0), (11.0, 70.0), (13.0, 80.0), (9.0, 92.0), (0.0, 95.0)], sides=8 if lod == 0 else 5, slot=m.slot(CONC), col=W0)


def tree_pit(m, lod, seed=17):
    """where a street tree has outgrown its square: the cast grate burst, the slabs round it lifted by the roots"""
    rng = random.Random(seed)
    R = 150.0
    # the grate: four quadrant plates, two of them tipped up, one gone
    for q in range(4):
        if q == 2: continue
        t = Mesh('t', [])
        pbox(t, (22, 22, 0), (R * 0.72, R * 0.72, 4), RUST, shade(0.7, 0.8, 0.6), 'XxyYZ')
        if lod == 0:
            for i in range(5): pbox(t, (30 + i * 15.0, 26, 4), (36 + i * 15.0, R * 0.7, 5.2), RUST, shade(0.5, 0.8, 0.6), 'Z')
        m.add(t, R=rot_z(q * 90) @ rot_y(-rng.uniform(4, 14) if q in (0, 3) else 0) @ rot_x(rng.uniform(-6, 6)), t=(0, 0, 1 + (rng.uniform(4, 10) if q in (0, 3) else 0)))
    # paving slabs round the pit, heaved
    for k in range(10 if lod < 2 else 6):
        a = 2 * math.pi * k / 10 + rng.uniform(-0.1, 0.1)
        d = R * rng.uniform(0.95, 1.5)
        lift = rng.uniform(0, 14) * (1.0 if k % 3 else 0.2)
        t = Mesh('t', [])
        pbox(t, (-30, -45, -5), (30, 45, 5), CONC, shade(0.95, 0.4, 0.6), 'XxyYZ')
        m.add(t, R=rot_z(math.degrees(a) + rng.uniform(-8, 8)) @ rot_y(rng.uniform(-11, 3)), t=(math.cos(a) * d, math.sin(a) * d, 3 + lift))
    # roots: over the edge of the pit and away under the slabs
    if lod < 2:
        for k in range(6 if lod == 0 else 3):
            a = rng.uniform(0, 2 * math.pi)
            pts, rad = [], []
            for i in range(6):
                t = i / 5
                a += rng.uniform(-0.35, 0.35)
                r = 18 + t * R * rng.uniform(1.3, 2.1)
                pts.append((math.cos(a) * r, math.sin(a) * r, 16 - 14 * t + 7 * math.sin(t * 5 + k) * (1 - t))); rad.append(9.0 * (1 - t) + 2.0)
            m.tube(pts, rad, sides=5, slot=m.slot(STEM), col0=(0, 0, 0, 0.5), vscale=0.01)
    pg(m, [(-R * 0.75, -R * 0.75, 0.6), (R * 0.75, -R * 0.75, 0.6), (R * 0.75, R * 0.75, 0.6), (-R * 0.75, R * 0.75, 0.6)], SOIL, shade(0.8, 0.4, 0.9), (0, 0, 1))


def transit_stop(m, lod):
    """the tram-bus shelter: three sun-arch ribs, a glazed back wall (most of it), a bench rail. 540 x 220, 300 high"""
    c = shade(0.9, 0.45, 0.5)
    n = 8 if lod == 0 else 4
    for y in (-255.0, 0.0, 255.0):
        A = [(-110 + 220 * i / n, 0 + 290 * (1 - (1 - i / n) ** 2.6) if i < n else 290) for i in range(n + 1)]
        A = [(-100.0, 0.0), (-100.0, 150.0)] + [(-100 + 210 * (i / n), 150 + 140 * (1 - (1 - i / n) ** 2.2)) for i in range(1, n + 1)]
        for i in range(len(A) - 1): bar(m, (A[i][0], y, A[i][1]), (A[i + 1][0], y, A[i + 1][1]), 8, 12, BRONZE, c, up=(0, 1, 0))
    pbox(m, (-104, -262, 284), (118, 262, 290), BRONZE, c)
    if lod < 2:
        glass(m, -250, -6, 20, 240, -99, 0.6); glass(m, 6, 130, 20, 240, -99, 0.6)
        shards(m, 136, 22, 250, 238, -99, random.Random(5), 0.6)
        pbox(m, (-90, -240, 42), (-55, 240, 48), BRONZE, c)


def court_fence(m, lod):
    """a ball-court fence panel, 600 long x 120 high: posts, two rails, pickets (some missing, some bent)"""
    rng = random.Random(23)
    c = shade(0.9, 0.6, 0.4)
    for y in (-295.0, 0.0, 295.0): pbox(m, (-4, y - 4, 0), (4, y + 4, 122), RUST, c, 'xXyYZ')
    for z in (18.0, 108.0): pbox(m, (-2, -295, z), (2, 295, z + 5), RUST, c, 'xXZz')
    if lod < 2:
        step = 14.0 if lod == 0 else 28.0
        y = -288.0
        while y < 290:
            if rng.random() > 0.14:
                lean = rng.uniform(-14, 14) if rng.random() < 0.12 else 0
                bar(m, (0, y, 20), (lean, y, 108 - abs(lean) * 0.2), 1.6, 1.6, RUST, c)
            y += step
    else: pg(m, [(0, -295, 20), (0, 295, 20), (0, 295, 108), (0, -295, 108)], RUST, c, (1, 0, 0), two=True)


def bin_unit(m, lod):
    """a street refuse container, 200 x 130 x 140, its lid thrown back"""
    c = shade(0.9, 0.6, 0.45)
    prism(m, [(-55, 0), (55, 0), (65, 125), (-65, 125)], -100.0, 100.0, TRIM, c, axis='y')
    t = Mesh('t', [])
    pbox(t, (-130, -102, 0), (0, 102, 6), TRIM, c)
    m.add(t, R=rot_y(-62), t=(-65, 0, 125))
    if lod < 2:
        for y in (-80.0, 80.0): m.lathe([(0.0, -9.0), (12.0, -9.0), (12.0, 9.0), (0.0, 9.0)], sides=8, slot=m.slot(RUBBER), col=shade(0.6, 0.5), centre=(0, y, 0)) if False else None


def play_frame(m, lod):
    """what is left of a swing: an A-frame of steel tube, 540 long, 260 high, one seat hanging by one chain"""
    c = shade(0.9, 0.65, 0.3)
    s = 6 if lod == 0 else 4
    for y in (-250.0, 250.0):
        for x in (-80.0, 80.0): rod(m, [(x, y, 0), (0, y * 0.98, 260)], 6.5, TRIM, c, s)
    rod(m, [(0, -250, 260), (0, 250, 260)], 6.5, TRIM, c, s)
    if lod < 2:
        rod(m, [(0, -90, 258), (6, -92, 150), (22, -96, 62)], 1.2, RUST, c, 4)
        t = Mesh('t', []); pbox(t, (-9, -24, -2), (9, 24, 2), RUBBER, shade(0.7, 0.5))
        m.add(t, R=rot_x(40) @ rot_y(20), t=(22, -80, 52))
        rod(m, [(0, 110, 258), (0, 110, 200)], 1.2, RUST, c, 4)


def play_tower(m, lod):
    """the slide's tower, 160 x 160 x 220, panelled, with its chute"""
    c = shade(0.9, 0.55, 0.4)
    for x in (-72.0, 72.0):
        for y in (-72.0, 72.0): pbox(m, (x - 6, y - 6, 0), (x + 6, y + 6, 235), TRIM, c, 'xXyYZ')
    pbox(m, (-78, -78, 120), (78, 78, 128), TRIM, c)
    pbox(m, (-78, -78, 128), (-72, 78, 200), SIGN, shade(0.8, 0.6, 0.3), 'xX'); pbox(m, (-78, 72, 128), (78, 78, 200), SIGN, shade(0.8, 0.6, 0.3), 'yY')
    pbox(m, (-82, -82, 228), (82, 82, 236), SIGN, shade(0.8, 0.6, 0.3))
    t = Mesh('t', [])
    pbox(t, (0, -42, 0), (420, 42, 5), TRIM, c)
    for y in (-42.0, 38.0): pbox(t, (0, y, 5), (420, y + 4, 28), TRIM, c, 'yYZ')
    m.add(t, R=rot_y(28), t=(78, 0, 126))


def fountain_bowl(m, lod):
    """dressing for the courtyard fountain: a sunburst bowl on the stem (the stem and basin are the map's breakables)"""
    s = 20 if lod == 0 else 12
    m.lathe([(0.0, 0.0), (60.0, 0.0), (150.0, 26.0), (165.0, 44.0), (158.0, 46.0), (140.0, 32.0), (0.0, 24.0)], sides=s, slot=m.slot(CONC), col=shade(1.0, 0.5, 0.8))
    if lod < 2:
        for k in range(12):
            a = 2 * math.pi * k / 12
            bar(m, (math.cos(a) * 30, math.sin(a) * 30, 26), (math.cos(a) * 150, math.sin(a) * 150, 40), 5, 6, BRONZE, shade(0.9, 0.3, 0.6))


def basin_rim(m, lod):
    """a coping ring for the fountain basin, r = 350, moss-green, one stretch broken out"""
    s = 28 if lod == 0 else 14
    m.lathe([(318.0, 70.0), (318.0, 86.0), (362.0, 86.0), (366.0, 78.0), (366.0, 0.0)], sides=s, slot=m.slot(CONC), col=shade(1.0, 0.5, 0.9), arc=318.0, a0=20.0, uwraps=8.0)


def rubble_pile(m, lod, seed, rx, ry, h, n, big=1.0):
    rng = random.Random(seed)
    rubble(m, 0, 0, rx, ry, h, n if lod == 0 else max(3, n // 3), rng, big=big)


def slab_chunk(m, lod, seed=3):
    """one fallen floor plate: a broken slab lying canted, bars out of its edges. about 500 x 380"""
    rng = random.Random(seed)
    n = 7
    out = [(math.cos(2 * math.pi * k / n) * rng.uniform(190, 270), math.sin(2 * math.pi * k / n) * rng.uniform(140, 200)) for k in range(n)]
    prism(m, out, 0.0, 26.0, CONC, shade(0.9, 0.5, 0.4), axis='z', cap_slot=FLOOR)
    if lod == 0:
        for k in range(n):
            a, b = out[k], out[(k + 1) % n]
            for _ in range(2):
                t = rng.random()
                p = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, rng.uniform(6, 20))
                rebar(m, p, (p[0], p[1], 0), rng.uniform(20, 70), rng, droop=0.5)


def fallen_panel(m, lod):
    """a facade panel that came off whole: lying face up, cracked across"""
    pbox(m, (-170, -150, 0), (-8, 150, 9), PANEL, shade(0.95, 0.5, 0.5))
    t = Mesh('t', []); pbox(t, (0, -150, 0), (150, 150, 9), PANEL, shade(0.95, 0.5, 0.5))
    m.add(t, R=rot_y(-7) @ rot_z(3), t=(4, 4, 0))


def downpipe(m, lod, kind=0):
    """rainwater goods, set against the wall beside a fin (pivot on the facade plane, the pipe 9 out).
    kind 0: a storey of pipe (360) with two clamps; 1: the hopper head under the parapet's scupper, with the
    scupper's lead; 2: the shoe at the foot, parted from its pipe, and the stone the water has worn"""
    c = shade(0.85, 0.55, 0.65)
    s = 8 if lod == 0 else 5
    if kind == 0:
        rod(m, [(9, 0, 0), (9, 0, 360)], 5.5, BRONZE, c, s)
        if lod == 0:
            for z in (70.0, 250.0):
                pbox(m, (0, -9, z), (15, 9, z + 4), BRONZE, c, 'XyYZz')
                m.lathe([(6.4, z - 2.0), (6.4, z + 6.0)], sides=s, slot=m.slot(BRONZE), col=c, centre=(9, 0, 0))
    elif kind == 1:
        m.lathe([(5.5, -40.0), (5.5, -8.0), (15.0, 14.0), (15.0, 26.0), (13.0, 26.0)], sides=4, slot=m.slot(BRONZE), col=c, centre=(11, 0, 0), a0=45.0)
        pbox(m, (-32, -7, 30), (12, 7, 40), BRONZE, c, 'XyYZz')
        if lod == 0: pg(m, [(1.0, -16, -40), (1.0, 16, -40), (1.0, 11, 20), (1.0, -11, 20)], CONC, shade(0.8, 1.0, 1.0), (1, 0, 0))
    else:
        rod(m, [(9, 0, 62), (9, 0, 34)], 5.5, BRONZE, c, s)
        rod(m, [(9, 6, 26), (14, 8, 12), (30, 12, 6)], 5.5, BRONZE, c, s)
        pbox(m, (4, -26, 0), (52, 30, 5), CONC, shade(0.9, 0.8, 1.0), 'XxyYZ')
        if lod == 0: pg(m, [(1.0, -14, 0), (1.0, 14, 0), (1.0, 9, 70), (1.0, -9, 70)], CONC, shade(0.8, 1.0, 1.0), (1, 0, 0))


def facade_modules():
    L = []
    def add(name, fn, screens=(1.0, 0.22, 0.06)): L.append(with_lods('SM_SC_' + name, fn, screens, flags=F_NO_COLLISION))
    def w(fn, h):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False: weather(m, h)
            return r
        return run
    add('BayWindow', w(lambda m, l: bay_window(m, l), FH))
    add('BayWindowBlind', w(lambda m, l: bay_window(m, l, False, 19, True), FH))
    add('BayWindowBroken', w(lambda m, l: bay_window(m, l, True), FH))
    add('Downpipe', w(lambda m, l: downpipe(m, l, 0), FH), (1.0, 0.12))
    add('Hopper', w(lambda m, l: downpipe(m, l, 1), 40), (1.0, 0.1))
    add('DownpipeFoot', w(lambda m, l: downpipe(m, l, 2), 70), (1.0, 0.1))
    add('BayPlanter', w(lambda m, l: bay_planter(m, l), FH))
    add('BayPlanterBroken', w(lambda m, l: bay_planter(m, l, True), FH))
    add('BayBalcony', w(bay_balcony, FH))
    add('BayBlank', w(bay_blank, FH))
    add('BayBreach', w(lambda m, l: bay_breach(m, l, 21), FH))
    add('BayBreachB', w(lambda m, l: bay_breach(m, l, 58), FH))
    add('BayCollapsed', w(lambda m, l: bay_collapsed(m, l, 5), FH))
    add('BayCollapsedB', w(lambda m, l: bay_collapsed(m, l, 44), FH))
    add('BayShop', w(lambda m, l: bay_shop(m, l, 0), GH))
    add('BayShopOpen', w(lambda m, l: bay_shop(m, l, 1), GH))
    add('BayEntrance', w(bay_entrance, GH))
    add('BayService', w(bay_service, GH))
    add('BayGroundBreach', w(lambda m, l: bay_breach(m, l, 77, GH, True), GH))
    add('BayGroundCollapsed', w(lambda m, l: bay_collapsed(m, l, 91, GH, True), GH))
    add('Atrium', w(lambda m, l: atrium(m, l, False), 720), (1.0, 0.3, 0.08))
    add('AtriumBroken', w(lambda m, l: atrium(m, l, True), 720), (1.0, 0.3, 0.08))
    add('Corner', w(corner, FH))
    add('Parapet', w(lambda m, l: parapet(m, l), 116))
    add('ParapetBroken', w(lambda m, l: parapet(m, l, True), 116))
    return L


def roof_modules():
    L = []
    def add(name, fn, h, screens=(1.0, 0.2, 0.05), collide=None, damp=0.6):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False: weather(m, h, damp)
            return r
        L.append(with_lods('SM_SC_' + name, run, screens, flags=0 if collide else F_NO_COLLISION, collide=collide))
    add('StairHead', stair_head, 330, collide=[((-200, -260, 0), (200, 260, 330))])
    add('WaterTank', water_tank, 440, collide=[((-150, -150, 0), (150, 150, 440))])
    add('RoofPlanter', roof_planter, 140, collide=[((-85, -250, 0), (85, 250, 135))], damp=0.8)
    add('Pergola', pergola, 340, collide=[((x - 16, y - 16, 0), (x + 16, y + 16, 300)) for x in (-180, 180) for y in (-380, 380)])
    add('Skylight', skylight, 260, damp=0.7)
    add('VentUnit', vent_unit, 130, collide=[((-90, -130, 0), (90, 130, 120))])
    return L


def street_modules():
    L = []
    def add(name, fn, h, screens=(1.0, 0.16, 0.04), collide=None, damp=0.7, grime=0.3):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False: weather(m, h, damp, grime)
            return r
        L.append(with_lods('SM_SC_' + name, run, screens, flags=0 if collide else F_NO_COLLISION, collide=collide))
    add('Curb', lambda m, l: curb(m, l), 15, (1.0, 0.1))
    add('CurbDrop', lambda m, l: curb(m, l, True), 15, (1.0, 0.1))
    add('DrainInlet', drain_inlet, 10, (1.0, 0.08))
    add('Manhole', manhole, 4, (1.0, 0.08))
    add('LampPost', lamp_post, 820, (1.0, 0.25, 0.07))
    add('Bench', bench, 90, (1.0, 0.12, 0.04))
    add('Bollard', bollard, 95, (1.0, 0.08))
    add('TreePit', tree_pit, 30, (1.0, 0.2, 0.06), damp=0.9)
    add('TransitStop', transit_stop, 300, (1.0, 0.2, 0.06))
    add('CourtFence', court_fence, 122, (1.0, 0.2, 0.05))
    add('Bin', bin_unit, 140, (1.0, 0.12, 0.04))
    add('PlayFrame', play_frame, 260, (1.0, 0.15, 0.05))
    add('PlayTower', play_tower, 236, (1.0, 0.15, 0.05))
    add('FountainBowl', fountain_bowl, 46, (1.0, 0.15), damp=1.0)
    add('BasinRim', basin_rim, 86, (1.0, 0.15), damp=1.0)
    add('RubbleA', lambda m, l: rubble_pile(m, l, 101, 260, 200, 70, 16), 80, (1.0, 0.2, 0.05), damp=0.6)
    add('RubbleB', lambda m, l: rubble_pile(m, l, 202, 420, 300, 130, 24, 1.4), 140, (1.0, 0.2, 0.05), damp=0.6)
    add('RubbleLow', lambda m, l: rubble_pile(m, l, 303, 300, 260, 18, 12, 0.7), 30, (1.0, 0.2, 0.05), damp=0.6)
    add('SlabChunk', slab_chunk, 30, (1.0, 0.12), damp=0.6)
    add('FallenPanel', fallen_panel, 12, (1.0, 0.1), damp=0.7)
    return L


if __name__ == '__main__':
    F = facade_modules()
    save('kit_facade.rdm', F, [('SM_SC_BayWindow', 35, 18), ('SM_SC_BayWindowBroken', 35, 18), ('SM_SC_BayPlanter', 40, 20), ('SM_SC_BayBalcony', 40, 22), ('SM_SC_BayBreach', 30, 15),
                               ('SM_SC_BayCollapsed', 35, 20), ('SM_SC_BayShop', 30, 12), ('SM_SC_BayShopOpen', 30, 12), ('SM_SC_BayEntrance', 35, 15), ('SM_SC_Atrium', 25, 12),
                               ('SM_SC_AtriumBroken', 25, 12), ('SM_SC_ParapetBroken', 35, 25), ('SM_SC_BayGroundCollapsed', 35, 20)])
    save('kit_roof.rdm', roof_modules(), ['SM_SC_Skylight', 'SM_SC_Pergola', 'SM_SC_WaterTank'])
    save('kit_street.rdm', street_modules(), ['SM_SC_TreePit', 'SM_SC_LampPost', 'SM_SC_TransitStop', 'SM_SC_RubbleB', 'SM_SC_PlayTower', 'SM_SC_SlabChunk'])
