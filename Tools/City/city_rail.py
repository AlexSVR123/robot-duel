"""Sunshine City: Afterlight - the Sun Line: the elevated guideway, its piers and power, the station gate and the
train (generated).

The line is a maglev guideway: a concrete box girder with two guide beams on cantilevered wings, a walkway and a
cable trough on each edge, bronze power rails inside the beams, a drain down every pier. A pier is a column that
opens into a fork (the sun arch upside down) to take the girder's two bearings. Where the line crosses the
boulevard it runs through a Sun Gate: two great sun arches, one each side of the track, from which the station's
roof and platforms hang on rods that fan like rays. The west gate stands; at the east gate one pier has gone down
into wet ground, the span over the road has dropped, an arch has snapped, and the leading car of a train hangs
off the broken end of the track.

Pivots: guideway pieces at the middle of the deck top, running along Y; a pier at the ground under the girder's
middle (its top is 1000 up, the girder is 200 deep: the deck is 1200 above the ground, level with the terraces).

  python -I Tools/City/city_rail.py [preview]
"""
import math, random, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from citylib import *

DECK = 1200.0
GW = 330.0   # half width of the guideway


def girder_section():
    """(x, z) outline of the box girder with its wings, z = 0 at the deck top"""
    return [(-GW, 0), (GW, 0), (GW, -26), (215, -52), (125, -200), (-125, -200), (-215, -52), (-GW, -26)]


def guideway(m, lod, y0=-1000.0, y1=1000.0, broken_end=None, seed=5):
    """a length of guideway from y0 to y1; broken_end = +1 / -1: that end is torn off raggedly"""
    rng = random.Random(seed)
    cc, uc = shade(0.95, 0.45, 0.5), shade(0.55, 0.6, 0.35)
    sec = girder_section()
    n = len(sec)
    ya, yb = y0, y1
    for i in range(n):
        a, b = sec[i], sec[(i + 1) % n]
        up = i == 0
        col = cc if (up or abs(a[0]) >= GW - 1) else uc
        nx, nz = (b[1] - a[1]), -(b[0] - a[0])
        pg(m, [(a[0], ya, a[1]), (b[0], ya, b[1]), (b[0], yb, b[1]), (a[0], yb, a[1])], FLOOR if up else CONC, col, (nx, 0, nz) if not up else (0, 0, 1))
    for (y, sg) in ((ya, -1), (yb, 1)):
        if broken_end == sg:
            # the torn end: the section stepped back in ragged bites, tendons and bars hanging out
            raw = shade(0.8, 0.55, 0.3)
            ctr = (0.0, y, -90.0)
            for i in range(n):
                a, b = sec[i], sec[(i + 1) % n]
                pg(m, [ctr, (a[0], y, a[1]), (b[0], y, b[1])], CONC, raw, (0, sg, 0))
            if lod == 0:
                for _ in range(14): rebar(m, (rng.uniform(-200, 200), y, rng.uniform(-180, -10)), (rng.uniform(-0.2, 0.2), sg, 0), rng.uniform(40, 160), rng, r=1.6, droop=rng.uniform(0.3, 1.2))
                for x in (-60.0, 60.0): rod(m, [(x, y - sg * 10, -150), (x + rng.uniform(-30, 30), y + sg * 90, -260), (x + rng.uniform(-60, 60), y + sg * 130, -520)], 4.5, RUBBER, shade(0.6, 0.6, 0.2), 5)
        else:
            pg(m, [(p[0], y, p[1]) for p in sec], CONC, uc, (0, sg, 0))
    # the two guide beams: an inverted T on each wing, the bronze reaction rail on its inner face
    bc = shade(0.9, 0.5, 0.4)
    for sx in (-1, 1):
        x = sx * 200.0
        pbox(m, (x - 36, ya, 0), (x + 36, yb, 16), CONC, cc, 'xXZ')
        pbox(m, (x - 16, ya, 16), (x + 16, yb, 62), CONC, cc, 'xXZ')
        if lod < 2:
            xr = x - sx * 16
            pbox(m, (min(xr, xr - sx * 5), ya, 30), (max(xr, xr - sx * 5), yb, 50), BRONZE, bc, 'xXZz')
    if lod < 2:
        # walkway upstand, cable trough and handrail on each edge
        for sx in (-1, 1):
            x0, x1 = sorted((sx * GW, sx * (GW - 14)))
            pbox(m, (x0, ya, 0), (x1, yb, 34), CONC, cc, 'xXZ')
            x0, x1 = sorted((sx * (GW - 70), sx * (GW - 46)))
            pbox(m, (x0, ya, 0), (x1, yb, 14), TRIM, shade(0.8, 0.6, 0.4), 'xXZ')
            if lod == 0:
                yy = ya + 60
                while yy < yb - 20:
                    if rng.random() < 0.85: pbox(m, (sx * (GW - 7) - 2.5, yy - 2.5, 34), (sx * (GW - 7) + 2.5, yy + 2.5, 134), BRONZE, bc, 'xXyY')
                    yy += 250
                pbox(m, (sx * (GW - 7) - 3, ya, 128), (sx * (GW - 7) + 3, yb, 134), BRONZE, bc, 'xXZz')
                pbox(m, (sx * (GW - 7) - 2, ya, 80), (sx * (GW - 7) + 2, yb, 84), BRONZE, bc, 'xXZz')
        # the drain pipe slung under one wing
        rod(m, [(250, ya, -70), (250, yb, -70)], 7.0, BRONZE, bc, 6)


def pier(m, lod, H=1000.0):
    """a forked pier: outline in (x, z) across the track, 170 thick along it"""
    cc = shade(0.95, 0.45, 0.5)
    n = 8 if lod == 0 else 4
    fork = H * 0.52
    right = [(120.0, 0.0), (104.0, fork * 0.5), (112.0, fork)]
    for i in range(1, n + 1):
        t = i / n
        right.append((112.0 + 138.0 * t ** 1.6, fork + (H - fork) * t))
    arm_in = 150.0
    inner = []
    for i in range(n + 1):
        t = i / n * 2 - 1               # -1 .. 1 across the notch
        inner.append((arm_in * t, H - 250.0 * (1 - abs(t) ** 2.4)))
    outline = right + [(arm_in, H)] + [p for p in reversed(inner)][1:-1] + [(-arm_in, H)] + [(-x, z) for (x, z) in reversed(right)]
    # one bevelled extrusion: 170 thick along the track, every arris chamfered 9 cm (10 m of pier is seen close)
    th = 85.0
    profile(m, outline, -th, th, CONC, cc, axis='y', bevel=9.0 if lod < 2 else 0.0)
    if lod == 0:
        # the day joints of the pour, and a recessed panel on each face of the stem (the line's only ornament)
        for z in (fork * 0.5, fork):
            w = 104.0 if z < fork else 112.0
            for sg in (-1, 1): pbox(m, (-w + 10, sg * th - (1.5 if sg > 0 else 0), z - 2), (w - 10, sg * th + (0 if sg > 0 else 1.5), z + 2), CONC, shade(0.5, 0.7, 0.3), 'yY')
        for sg in (-1, 1):
            y = sg * (th + 0.6)
            pg(m, [(-60, y, 70), (60, y, 70), (56, y, fork * 0.5 - 30), (-56, y, fork * 0.5 - 30)], CONC, shade(0.8, 0.6, 0.5), (0, sg, 0))    # bearings, a plinth, the drain coming down one face
    for sx in (-1, 1): pbox(m, (sx * 200 - 45, -60, H), (sx * 200 + 45, 60, H + 18), RUST, shade(0.7, 0.8, 0.3), 'xXyYZ')
    pbox(m, (-150, -115, 0), (150, 115, 40), CONC, shade(0.95, 0.6, 0.9), 'xXyYZ')
    if lod < 2:
        rod(m, [(250, 0, H - 70), (236, 0, H - 120), (118, th + 8, fork), (112, th + 8, 60), (130, th + 30, 8)], 7.0, BRONZE, shade(0.9, 0.6, 0.6), 6)


def power_gantry(m, lod):
    """the feeder gantry: a small sun arch over the track on two masts, insulators, a lamp long dead"""
    c = shade(0.9, 0.5, 0.45)
    n = 8 if lod == 0 else 4
    for sx in (-1, 1): pbox(m, (sx * 300 - 9, -9, 0), (sx * 300 + 9, 9, 380), BRONZE, c, 'xXyY')
    A = [(-300 + 600 * i / n, 380 + 170 * (1 - abs(i / n * 2 - 1) ** 2.2)) for i in range(n + 1)]
    for i in range(n): bar(m, (A[i][0], 0, A[i][1]), (A[i + 1][0], 0, A[i + 1][1]), 14, 18, BRONZE, c, up=(0, 1, 0))
    if lod < 2:
        for x in (-200.0, 200.0):
            zt = 380 + 170 * (1 - abs(x / 300) ** 2.2)
            m.lathe([(3.0, 0.0), (9.0, -8.0), (4.0, -16.0), (9.0, -24.0), (4.0, -32.0), (9.0, -40.0), (3.0, -48.0)], sides=7, slot=m.slot(TRIM), col=shade(0.9, 0.4, 0.3), centre=(x, 0, zt - 8))


def feeder(m, lod, broken=False, L=2000.0):
    """the feeder cables between two gantries (20 m apart along Y), sagging; broken = one has parted and hangs"""
    n = 8 if lod == 0 else 4
    for x in (-200.0, 200.0):
        zt = 380 + 170 * (1 - abs(x / 300) ** 2.2) - 60
        if broken and x > 0:
            rod(m, [(x, -L / 2, zt), (x + 20, -L / 2 + 150, zt - 180), (x + 60, -L / 2 + 220, zt - 420), (x + 40, -L / 2 + 260, zt - 500)], 2.2, RUBBER, shade(0.6, 0.5), 4)
            continue
        rod(m, [(x, -L / 2 + L * i / n, zt - 55 * (1 - (i / n * 2 - 1) ** 2)) for i in range(n + 1)], 2.2, RUBBER, shade(0.6, 0.5), 4)


# ------------------------------------------------------------------ the train

def car_ring(w, h, floor, n=16):
    """the car body's cross-section: a rounded box, (x, z) from the floor round the roof and back"""
    pts = []
    for i in range(n):
        a = 2 * math.pi * i / n - math.pi / 2
        c, s = math.cos(a), math.sin(a)
        e = 0.42
        x = w * (abs(c) ** e) * (1 if c >= 0 else -1)
        z = floor + h * 0.5 + h * 0.5 * (abs(s) ** e) * (1 if s >= 0 else -1)
        pts.append((x, z))
    return pts


def train_car(m, lod, nose=False, seed=7):
    """a Sun Line car, 1800 long (along Y), 300 wide, standing 30 over the guide beams. nose = the leading car"""
    rng = random.Random(seed)
    L, w, h, fl = 900.0, 150.0, 290.0, 96.0
    n = 16 if lod == 0 else 10 if lod == 1 else 8
    st = [-L, -L + 40, -L + 120, L - 120, L - 40, L] if not nose else [-L, -L + 40, -L + 120, L - 560, L - 380, L - 220, L - 90, L - 20, L]
    def scale(y):
        if nose and y > L - 560:
            t = (y - (L - 560)) / 560.0
            return (1 - 0.72 * t ** 2.2, 1 - 0.62 * t ** 1.8)
        e = min(y + L, L - y)
        return (1.0, 1.0) if e > 40 else (0.94, 0.95)
    rings = []
    for y in st:
        sx, sz = scale(y)
        rings.append([(p[0] * sx, fl + (p[1] - fl) * sz, y) for p in car_ring(w, h, fl, n)])
    body, band = shade(0.95, 0.45, 0.3), shade(0.9, 0.4, 0.2)
    # the shell is one smooth skin: normals come from the section's own curve (and lean forward on the nose's taper)
    def ring_normals(ring, lean):
        cz = sum(p[1] for p in ring) / len(ring)
        out = []
        for i in range(len(ring)):
            a, b = ring[i - 1], ring[(i + 1) % len(ring)]
            nx, nz = b[1] - a[1], -(b[0] - a[0])
            if nx * ring[i][0] + nz * (ring[i][1] - cz) < 0: nx, nz = -nx, -nz
            out.append(nrm(v3(nx, 0, nz)) + v3(0, lean, 0))
        return [nrm(o) for o in out]
    norms = []
    for r, y in enumerate(st):
        lean = 0.0
        if nose and y > L - 560: lean = 0.25 + 0.9 * ((y - (L - 560)) / 560.0) ** 1.5
        elif min(y + L, L - y) < 60: lean = 0.5 * (1 if y > 0 else -1)
        norms.append(ring_normals(rings[r], lean))
    arc = [0.0]
    for i in range(n): arc.append(arc[-1] + math.hypot(rings[0][(i + 1) % n][0] - rings[0][i][0], rings[0][(i + 1) % n][1] - rings[0][i][1]) * 0.01)
    for r in range(len(rings) - 1):
        A, B = rings[r], rings[r + 1]
        for i in range(n):
            j = (i + 1) % n
            zc = (A[i][1] + A[j][1]) / 2
            cx = (A[i][0] + A[j][0]) / 2
            side = abs(cx) > w * 0.8
            win = side and fl + h * 0.5 < zc < fl + h * 0.86 and st[r] >= -L + 100 and st[r + 1] <= L - 100
            if nose and st[r] >= L - 560 and zc > fl + h * 0.42 and zc < fl + h * 0.8: win = True     # the windscreen wraps the nose
            slot = m.slot(GLASS if win else (SIGN if (side and fl + h * 0.36 < zc < fl + h * 0.5) else TRAIN))
            col = band if win else body
            ids = [m.vert((A[i][0], A[i][2], A[i][1]), norms[r][i], (A[i][2] * 0.01, arc[i]), col),
                   m.vert((A[j][0], A[j][2], A[j][1]), norms[r][j], (A[j][2] * 0.01, arc[i + 1]), col),
                   m.vert((B[j][0], B[j][2], B[j][1]), norms[r + 1][j], (B[j][2] * 0.01, arc[i + 1]), col),
                   m.vert((B[i][0], B[i][2], B[i][1]), norms[r + 1][i], (B[i][2] * 0.01, arc[i]), col)]
            # (wind the quad so that it faces out of the car)
            fn = np.cross(np.asarray(m.P[ids[1]]) - np.asarray(m.P[ids[0]]), np.asarray(m.P[ids[3]]) - np.asarray(m.P[ids[0]]))
            if np.dot(fn, v3(cx, 0, zc - (fl + h / 2))) < 0: ids = ids[::-1]
            m.quad_idx(ids[0], ids[1], ids[2], ids[3], slot)
    for (ring, sg) in ((rings[0], -1),) + (((rings[-1], 1),) if True else ()):
        ctr = (0.0, ring[0][2], fl + h * 0.5 * (0.4 if (nose and sg > 0) else 1.0))
        for i in range(n):
            j = (i + 1) % n
            pg(m, [ctr, (ring[i][0], ring[i][2], ring[i][1]), (ring[j][0], ring[j][2], ring[j][1])], RUBBER if not (nose and sg > 0) else TRAIN, shade(0.7, 0.5), (0, sg, 0))
    # the skirts that wrap the guide beams, and the bogie boxes inside them
    sk = shade(0.8, 0.6, 0.35)
    for sx in (-1, 1):
        for (ya, yb) in ((-L + 110, -L + 520), (L - 520 - (300 if nose else 0), L - 110 - (300 if nose else 0))):
            x0, x1 = sorted((sx * 150.0, sx * 236.0))
            pbox(m, (x0, ya, 40), (x1, yb, 120), TRAIN, sk, 'xXyYz')
            pbox(m, (sx * 200 - 30, ya + 20, 66), (sx * 200 + 30, yb - 20, 100), RUST, shade(0.6, 0.8, 0.2), 'yYz')
    if lod < 2:
        # window posts, door outlines, roof boxes; some panes are out (a dark hole instead of glass)
        yy = -L + 150
        while yy < L - 150 - (460 if nose else 0):
            for sx in (-1, 1):
                x = sx * (w + 1.0)
                pbox(m, (x - 2, yy - 7, fl + h * 0.5), (x + 2, yy + 7, fl + h * 0.86), TRAIN, body, 'xXyY')
                if rng.random() < 0.3:
                    pg(m, [(x + sx * 0.8, yy + 12, fl + h * 0.52), (x + sx * 0.8, yy + 128, fl + h * 0.52), (x + sx * 0.8, yy + 128, fl + h * 0.84), (x + sx * 0.8, yy + 12, fl + h * 0.84)], DARK, shade(0.3), (sx, 0, 0))
            yy += 140
        for yd in (-L + 330, L - 330 - (300 if nose else 0)):
            for sx in (-1, 1):
                x = sx * (w + 1.2)
                pbox(m, (x - 1.5, yd - 62, fl + 18), (x + 1.5, yd + 62, fl + h * 0.88), SIGN if False else TRAIN, shade(0.85, 0.6, 0.3), 'xX')
        for (ya, yb) in ((-500.0, -260.0), (120.0, 420.0)):
            if nose and yb > 300: continue
            pbox(m, (-70, ya, fl + h - 6), (70, yb, fl + h + 26), TRAIN, shade(0.9, 0.6, 0.6), 'xXyYZ')


# ------------------------------------------------------------------ the Sun Gate (the station)

GATE_L, GATE_X, GATE_RISE = 2800.0, 520.0, 2500.0
ARCH_W, ARCH_D = 110.0, 170.0     # the great arches' box section


def gate_arch_pts(n):
    return [(-GATE_L + 2 * GATE_L * i / n, GATE_RISE * (1 - abs(i / n * 2 - 1) ** 2.2)) for i in range(n + 1)]


def sun_gate(m, lod, broken=False, seed=11):
    """two great arches, one each side of the track (x = +-520), springing 300 below the deck from their abutments
    and rising 1500 over it; the roof's edge beams hang from them on rods that fan like rays; platforms each side.
    broken: the +X arch has snapped past its crown and its far half is gone; the roof and rays on that side with it."""
    rng = random.Random(seed)
    c = shade(0.92, 0.45, 0.5)
    n = 20 if lod == 0 else 12 if lod == 1 else 8
    A = gate_arch_pts(n)
    roof_z = 430.0
    for sx in (-1, 1):
        x = sx * GATE_X
        cut = broken and sx > 0
        for i in range(n):
            t0, t1 = i / n, (i + 1) / n
            if cut and t1 > 0.58:
                if t0 <= 0.58:
                    # the snapped end: bent over and hanging
                    bar(m, (x, A[i][0], A[i][1]), (x + 120, A[i][0] + 230, A[i][1] - 210), ARCH_W, ARCH_D, BRONZE, c, up=(1, 0, 0))
                    bar(m, (x + 120, A[i][0] + 230, A[i][1] - 210), (x + 200, A[i][0] + 300, A[i][1] - 520), ARCH_W, ARCH_D, BRONZE, c, up=(1, 0, 0))
                continue
            bar8(m, (x, A[i][0], A[i][1]), (x, A[i + 1][0], A[i + 1][1]), ARCH_W, ARCH_D, BRONZE, c, up=(1, 0, 0))
        # the abutment legs below the deck: the arch runs on down to its springer
        for sg in (-1, 1):
            if cut and sg > 0: continue
            bar8(m, (x, sg * GATE_L, 0), (x, sg * (GATE_L + 110), -300), ARCH_W, ARCH_D, BRONZE, c, up=(1, 0, 0))
            pbox(m, (x - 90, sg * (GATE_L + 110) - 90, -420), (x + 90, sg * (GATE_L + 110) + 90, -280), CONC, shade(0.95, 0.5, 0.6))
        # the roof edge beam and the rays
        y_end = GATE_L * 0.74
        ya, yb = (-y_end, y_end) if not cut else (-y_end, 180.0)
        bar(m, (x, ya, roof_z), (x, yb, roof_z), 30, 44, BRONZE, c)
        rays = 15 if lod == 0 else 9 if lod == 1 else 5
        for k in range(rays):
            yr = -y_end + 2 * y_end * k / (rays - 1)
            # each ray runs from the beam out to the arch along a line from the gate's focus (under the crown)
            f = (0.0, -700.0)
            d = (yr - f[0], roof_z - f[1])
            best = None
            for i in range(n):
                (y0, z0), (y1, z1) = A[i], A[i + 1]
                den = d[0] * (z1 - z0) - d[1] * (y1 - y0)
                if abs(den) < 1e-6: continue
                s = ((y0 - f[0]) * (z1 - z0) - (z0 - f[1]) * (y1 - y0)) / den
                u = ((y0 - f[0]) * d[1] - (z0 - f[1]) * d[0]) / den
                if s > 1.0 and 0 <= u <= 1: best = (f[0] + d[0] * s, f[1] + d[1] * s)
            if best is None: continue
            if cut and (yr > 180 or best[0] > A[int(n * 0.58)][0]):
                if lod == 0 and yr <= 180: rod(m, [(x, yr, roof_z), (x + rng.uniform(-60, 60), yr + rng.uniform(-30, 30), roof_z + rng.uniform(150, 400))], 3.4, BRONZE, c, 4)
                continue
            rod(m, [(x, yr, roof_z), (x, best[0], best[1])], 5.5, BRONZE, c, 4 if lod > 0 else 5)
    # cross struts between the arches over the crown (they make the pair one frame)
    for i in range(n // 4, 3 * n // 4 + 1, 1 if lod == 0 else 2):
        if broken and i / n > 0.58: continue
        bar(m, (-GATE_X, A[i][0], A[i][1]), (GATE_X, A[i][0], A[i][1]), 26, 34, BRONZE, c)
    # the roof: purlins across, glazing bars along, what glass is left
    y_end = GATE_L * 0.74
    np_ = 17 if lod == 0 else 9 if lod == 1 else 5
    ylim = 180.0 if broken else y_end
    for k in range(np_):
        y = -y_end + 2 * y_end * k / (np_ - 1)
        x1 = GATE_X if (not broken or y <= ylim) else 60.0
        bar(m, (-GATE_X, y, roof_z + 10), (0, y, roof_z + 70), 14, 20, BRONZE, c, up=(0, 1, 0))
        if x1 > 100: bar(m, (0, y, roof_z + 70), (x1, y, roof_z + 10), 14, 20, BRONZE, c, up=(0, 1, 0))
    bar(m, (0, -y_end, roof_z + 74), (0, ylim if broken else y_end, roof_z + 74), 20, 26, BRONZE, c)
    if lod < 2:
        step = 2 * y_end / (np_ - 1)
        for k in range(np_ - 1):
            y = -y_end + step * k
            for sx in (-1, 1):
                if broken and sx > 0 and y > ylim - step: continue
                if rng.random() < (0.32 if not broken else 0.18):
                    pg(m, [(sx * GATE_X * 0.96, y + 12, roof_z + 14), (sx * 14.0, y + 12, roof_z + 72), (sx * 14.0, y + step - 12, roof_z + 72), (sx * GATE_X * 0.96, y + step - 12, roof_z + 14)],
                       GLASS, shade(0.9, 0.6, 0.5), (0, 0, 1), two=True)
    # the platforms: a slab each side of the track from the guideway's edge out to the arch, a wall with openings at the back
    pc, uc = shade(0.95, 0.5, 0.55), shade(0.55, 0.6, 0.35)
    for sx in (-1, 1):
        ya, yb = -y_end, (y_end if not (broken and sx > 0) else 120.0)
        x0, x1 = sorted((sx * (GW + 4), sx * (GATE_X + 40)))
        pbox(m, (x0, ya, 30), (x1, yb, 74), CONC, pc, 'xXyYz', cols={'z': uc})
        pg(m, [(x0, ya, 74), (x1, ya, 74), (x1, yb, 74), (x0, yb, 74)], FLOOR, pc, (0, 0, 1))
        e0, e1 = sorted((sx * (GW + 4), sx * (GW + 40)))
        pbox(m, (e0, ya, 74), (e1, yb, 75.5), SIGN, shade(0.9, 0.55, 0.4), 'Z')
        # brackets from the girder's wing
        if lod < 2:
            yy = ya + 150
            while yy < yb:
                prism(m, [(sx * GW, 30), (sx * (GATE_X + 30), 30), (sx * GW, -130)] if sx > 0 else [(sx * (GATE_X + 30), 30), (sx * GW, 30), (sx * GW, -130)], yy - 14, yy + 14, CONC, uc, axis='y')
                yy += 560
        # the back wall: a low panel wall with bronze posts carrying a rail (the screens have gone)
        w0, w1 = sorted((sx * (GATE_X + 14), sx * (GATE_X + 40)))
        pbox(m, (w0, ya, 74), (w1, yb, 190), PANEL, W0, 'xXyYZ')
        if lod == 0:
            yy = ya + 100
            while yy < yb - 50:
                pbox(m, (sx * (GATE_X + 27) - 5, yy - 5, 190), (sx * (GATE_X + 27) + 5, yy + 5, roof_z - 20), BRONZE, c, 'xXyY')
                yy += 430


def gate_boxes(broken=False):
    y_end = GATE_L * 0.74
    out = []
    for sx in (-1, 1):
        yb = y_end if not (broken and sx > 0) else 120.0
        x0, x1 = sorted((sx * (GW + 4), sx * (GATE_X + 40)))
        out.append(((x0, -y_end, 30), (x1, yb, 74)))
    return out


def arch_fallen(m, lod, seed=19):
    """the piece of the arch that came down: three lengths of the box section lying broken, rods trailing from them"""
    rng = random.Random(seed)
    c = shade(0.85, 0.55, 0.6)
    pts = [(-900, -60, 30), (-380, 40, 95), (120, -30, 60), (700, 90, 35)]
    for i in range(3):
        a, b = np.array(pts[i], dtype=float), np.array(pts[i + 1], dtype=float)
        bar(m, a + (b - a) * 0.04, b - (b - a) * 0.05, 60, 90, BRONZE, c, up=(0, 0.3, 1))
    if lod < 2:
        for _ in range(7 if lod == 0 else 3):
            x = rng.uniform(-800, 600)
            rod(m, [(x, 0, 60), (x + rng.uniform(-150, 150), rng.uniform(-300, 300), 12), (x + rng.uniform(-250, 250), rng.uniform(-500, 500), 4)], 3.4, BRONZE, c, 4)
        rubble(m, -300, 20, 300, 180, 40, 8 if lod == 0 else 3, rng)


def station_stair(m, lod):
    """how people reached the platforms: a stair and lift tower beside the line, a covered footbridge from its head
    to the platform's back. Pivot: the tower's middle at the ground; the bridge leaves along +X at deck level + 74."""
    X, Y, H = 250.0, 300.0, DECK + 74.0 + 330.0
    deck = DECK + 74.0
    profile(m, chamfer_rect(-X, -Y, X, Y, 14.0), 0.0, H, PANEL, W0, axis='z', caps='')
    profile(m, chamfer_rect(-X - 26, -Y - 26, X + 26, Y + 26, 14.0), H, H + 30.0, CONC, shade(0.95, 0.5, 0.6), axis='z', bevel=5.0)
    pbox(m, (-X - 4, -Y - 4, 0), (X + 4, Y + 4, 46), PLINTH, W0, 'xXyYZ')
    gc = [shade(0.9, 0.8, 0.5), shade(0.9, 0.8, 0.5), shade(0.9, 0.45, 0.1), shade(0.9, 0.45, 0.1)]
    for sg in (-1, 1):
        # the stair's tall window on each side: a recessed strip of glass in bronze, some of it gone
        y = sg * (Y + 0.5)
        pg(m, [(-70, y, 330), (70, y, 330), (70, y, H - 120), (-70, y, H - 120)], GLASS, gc, (0, sg, 0))
        if lod < 2:
            for x in (-74.0, 70.0): pbox(m, (x, sg * Y - (0 if sg > 0 else 5), 326), (x + 4, sg * Y + (5 if sg > 0 else 0), H - 116), BRONZE, shade(0.85, 0.4, 0.4), 'xXyY')
            z = 330.0
            while z < H - 130:
                pbox(m, (-70, sg * Y - (0 if sg > 0 else 4), z), (70, sg * Y + (4 if sg > 0 else 0), z + 4), BRONZE, shade(0.85, 0.4, 0.4), 'yYZz')
                z += 130.0
    # the way in, under the bridge: a sun arch with the city's mark, dark inside
    n = 8 if lod == 0 else 4
    A = arch(110.0, 250.0, 80.0, n)
    pg(m, [(X + 1.5, -110, 46), (X + 1.5, 110, 46), (X + 1.5, 110, 250), (X + 1.5, -110, 250)], DARK, shade(0.35), (1, 0, 0))
    for i in range(n): pg(m, [(X + 1.5, 0, 250), (X + 1.5, A[i][0], A[i][1]), (X + 1.5, A[i + 1][0], A[i + 1][1])], DARK, shade(0.35), (1, 0, 0))
    if lod < 2:
        for i in range(n): bar(m, (X + 5, A[i][0], A[i][1]), (X + 5, A[i + 1][0], A[i + 1][1]), 16, 10, PANEL, W0, up=(1, 0, 0))
        for sg in (-1, 1): pbox(m, (X, sg * 110 - (0 if sg > 0 else 16), 46), (X + 10, sg * 110 + (16 if sg > 0 else 0), 250), PANEL, W0, 'XyY')
    # the footbridge: a slab on two haunches, parapets, a light roof on small sun arches
    Lb = 640.0
    pbox(m, (X, -150, deck - 30), (X + Lb, 150, deck), CONC, shade(0.9, 0.5, 0.5), 'yYzX')
    pg(m, [(X, -150, deck), (X + Lb, -150, deck), (X + Lb, 150, deck), (X, 150, deck)], FLOOR, shade(0.9, 0.5, 0.5), (0, 0, 1))
    for sg in (-1, 1):
        y0, y1 = sorted((sg * 150.0, sg * 138.0))
        pbox(m, (X, y0, deck), (X + Lb, y1, deck + 105), PANEL, W0, 'yYZ')
        profile(m, [(X, deck - 30), (X + 190, deck - 30), (X, deck - 220)], y0, y1, CONC, shade(0.8, 0.5, 0.4), axis='y')
    if lod < 2:
        c = shade(0.9, 0.45, 0.5)
        k = 5 if lod == 0 else 3
        for j in range(k):
            x = X + 40 + (Lb - 80) * j / (k - 1)
            B = [(-144 + 288 * i / 6, deck + 250 + 70 * (1 - abs(i / 3.0 - 1) ** 2.2)) for i in range(7)]
            for sg in (-1, 1): pbox(m, (x - 4, sg * 144 - 4, deck + 105), (x + 4, sg * 144 + 4, deck + 250), BRONZE, c, 'xXyY')
            for i in range(6): bar(m, (x, B[i][0], B[i][1]), (x, B[i + 1][0], B[i + 1][1]), 7, 9, BRONZE, c, up=(1, 0, 0))
        for i in (0, 3, 6):
            yb = -144 + 288 * i / 6; zb = deck + 250 + 70 * (1 - abs(i / 3.0 - 1) ** 2.2)
            bar(m, (X + 40, yb, zb), (X + Lb - 40, yb, zb), 5, 7, BRONZE, c)
    # the doorway onto the bridge
    pg(m, [(X + 1.5, -100, deck), (X + 1.5, 100, deck), (X + 1.5, 100, deck + 240), (X + 1.5, -100, deck + 240)], DARK, shade(0.35), (1, 0, 0))


def substation(m, lod):
    """a feeder cabinet at a pier's foot: a louvred steel kiosk, a cable riser up the pier"""
    c = shade(0.9, 0.6, 0.45)
    pbox(m, (-110, -70, 0), (110, 70, 14), CONC, shade(0.95, 0.5, 0.8))
    pbox(m, (-100, -60, 14), (100, 60, 210), TRIM, c, 'xXyYZ')
    pbox(m, (-108, -68, 210), (108, 68, 220), TRIM, c)
    if lod == 0:
        for i in range(6): pbox(m, (-80, 60, 40 + i * 24), (80, 62.5, 54 + i * 24), DARK, shade(0.4), 'Y')
        pg(m, [(-30, -61, 60), (30, -61, 60), (30, -61, 150), (-30, -61, 150)], SIGN, shade(0.8, 0.6, 0.3), (0, -1, 0))


def build():
    L = []
    def add(name, fn, h, screens=(1.0, 0.35, 0.1), collide=None, flags=0, damp=0.55, grime=0.3, lift=0.0):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False:
                # weather against the piece's own foot (pieces whose pivot is the deck hang below z = 0)
                if lift: m.transform(t=(0, 0, lift))
                weather(m, h, damp, grime)
                if lift: m.transform(t=(0, 0, -lift))
            return r
        L.append(with_lods('SM_SC_' + name, run, screens, flags=flags if (collide or flags) else F_NO_COLLISION, collide=collide))
    add('Guideway', lambda m, l: guideway(m, l), 340, (1.0, 0.4, 0.12), collide=[((-GW, -1000, -200), (GW, 1000, 0))], lift=200)
    add('GuidewayStub', lambda m, l: guideway(m, l, -1000.0, 300.0, broken_end=1, seed=23), 340, (1.0, 0.4, 0.12), collide=[((-GW, -1000, -200), (GW, 300, 0))], lift=200)
    add('GuidewayFallen', lambda m, l: guideway(m, l, -700.0, 600.0, broken_end=-1, seed=29), 340, (1.0, 0.4, 0.12), collide=[((-GW, -700, -200), (GW, 600, 0))], lift=200)
    add('Pier', pier, 1020, (1.0, 0.4, 0.12), collide=[((-120, -85, 0), (120, 85, 520)), ((-250, -85, 520), (250, 85, 1000))])
    add('PowerGantry', power_gantry, 560, (1.0, 0.25, 0.07), flags=F_NO_COLLISION | F_TWO_SIDED_DF)
    add('Feeder', lambda m, l: feeder(m, l), 500, (1.0, 0.2), flags=F_NO_COLLISION | F_NO_DF)
    add('FeederBroken', lambda m, l: feeder(m, l, True), 500, (1.0, 0.2), flags=F_NO_COLLISION | F_NO_DF)
    add('TrainCar', lambda m, l: train_car(m, l), 420, (1.0, 0.4, 0.12), collide=[((-150, -900, 40), (150, 900, 390))], grime=0.45)
    add('TrainNose', lambda m, l: train_car(m, l, True), 420, (1.0, 0.4, 0.12), collide=[((-150, -900, 40), (150, 700, 390))], grime=0.45)
    add('SunGate', lambda m, l: sun_gate(m, l), 2950, (1.0, 0.6, 0.2), collide=gate_boxes(), flags=F_TWO_SIDED_DF, lift=420)
    add('SunGateBroken', lambda m, l: sun_gate(m, l, True), 2950, (1.0, 0.6, 0.2), collide=gate_boxes(True), flags=F_TWO_SIDED_DF, lift=420)
    add('ArchFallen', arch_fallen, 140, (1.0, 0.3, 0.1), collide=[((-900, -80, 0), (700, 110, 110))])
    add('Substation', substation, 220, (1.0, 0.15, 0.05), collide=[((-100, -60, 0), (100, 60, 210))])
    add('StationStair', station_stair, 1680, (1.0, 0.45, 0.14), collide=[((-250, -300, 0), (250, 300, 1640)), ((250, -150, 1244), (890, 150, 1274))])
    return L


if __name__ == '__main__':
    save('rail.rdm', build(), [('SM_SC_Guideway', 40, 20), ('SM_SC_GuidewayStub', 130, 20), ('SM_SC_Pier', 20, 12), ('SM_SC_TrainCar', 60, 16), ('SM_SC_TrainNose', 60, 16),
                                ('SM_SC_SunGate', 70, 14), ('SM_SC_SunGateBroken', 70, 14), ('SM_SC_PowerGantry', 20, 10), ('SM_SC_ArchFallen', 40, 30), ('SM_SC_StationStair', 40, 14)])
