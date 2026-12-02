"""Sunshine City: Afterlight - the freight lifts, the garden bridge, the galleries, the escape ramps and the palm
house (generated). Sizes follow the largest RobotDuel chassis with its weapons: a Titan on strider legs is 4.7 m
wide, 3.3 m long and 6.6 m tall, so a lift platform is 7 x 8 m, a gate is 6.2 m wide and 8.5 m high, the bridge
and the ramps are 6.4 m wide and nothing a robot walks under is lower than 9.5 m.

  SM_SC_LiftShaft      the cage: 840 x 940, the ground gate on +X, the terrace door on +Y at z = 1200, the machine
                       room over it. Pivot: the middle of the shaft at ground level.
  SM_SC_LiftPlatform   the car: a 700 x 800 deck in a sling. Pivot: the middle of the standing surface.
  SM_SC_LiftCables     the hoisting ropes, 100 long from the pivot up: scale Z to the run above the car.
  SM_SC_LiftGate       a landing gate (a folding lattice, half drawn back). Pivot: the threshold's middle, +X out.
  SM_SC_LiftPower      the emergency generator skid with its amber lamp.
  SM_SC_Skybridge      the garden bridge over the boulevard, 2800 long (along X), damaged at mid span.
  SM_SC_Gallery        an enclosed walkway between two buildings, 1800 long (along Y).
  SM_SC_EscapeRamp     a fallen floor plate lying as a ramp from 1200 up down to the ground over 1714 (along +X).
  SM_SC_PalmHouse      the garden pavilion: two stilted sun-arch ribs 1600 apart feet, 1400 between the ribs.

  python -I Tools/City/city_struct.py [preview]
"""
import math, random, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from citylib import *
from city_kit import arch_face, arch_reveal, sunburst, arch_glass

TERRACE = 1200.0


def lift_shaft(m, lod):
    rng = random.Random(61)
    X, Y = 420.0, 470.0
    top, deck = 2450.0, 2150.0
    cc = shade(0.9, 0.45, 0.4)
    # corner columns
    for sx in (-1, 1):
        for sy in (-1, 1):
            x0, x1 = sorted((sx * X, sx * (X - 60))); y0, y1 = sorted((sy * Y, sy * (Y - 60)))
            pbox(m, (x0, y0, 0), (x1, y1, deck), CONC, cc, 'xXyY')
    # ring beams: (face, levels); the gate is on +X up to 850, the terrace door on +Y from 1200 to 2050
    levels = {'X': (850.0, 1200.0, 1600.0, 2050.0), 'x': (400.0, 850.0, 1200.0, 1600.0, 2050.0), 'Y': (400.0, 850.0, 1160.0, 2050.0), 'y': (400.0, 850.0, 1200.0, 1600.0, 2050.0)}
    for f, zs in levels.items():
        for z in zs:
            if f in 'Xx':
                x0, x1 = sorted(((1 if f == 'X' else -1) * X, (1 if f == 'X' else -1) * (X - 40)))
                pbox(m, (x0, -Y + 60, z), (x1, Y - 60, z + 40), CONC, cc, 'xXZz')
            else:
                y0, y1 = sorted(((1 if f == 'Y' else -1) * Y, (1 if f == 'Y' else -1) * (Y - 40)))
                pbox(m, (-X + 60, y0, z), (X - 60, y1, z + 40), CONC, cc, 'yYZz')
    # screens: perforated sheet on the closed sides (the back, the far side, below the terrace door, over the gate)
    sc = shade(0.85, 0.6, 0.35)
    def screen(f, z0, z1, keep=1.0):
        if rng.random() > keep: return
        if f in 'Xx':
            x = (1 if f == 'X' else -1) * (X - 20)
            pg(m, [(x, -Y + 60, z0), (x, Y - 60, z0), (x, Y - 60, z1), (x, -Y + 60, z1)], TRIM, sc, (1 if f == 'X' else -1, 0, 0), two=True)
        else:
            y = (1 if f == 'Y' else -1) * (Y - 20)
            pg(m, [(-X + 60, y, z0), (X - 60, y, z0), (X - 60, y, z1), (-X + 60, y, z1)], TRIM, sc, (0, 1 if f == 'Y' else -1, 0), two=True)
    for (z0, z1, keep) in ((40.0, 400.0, 1.0), (440.0, 850.0, 1.0), (890.0, 1200.0, 0.8), (1240.0, 1600.0, 0.7), (1640.0, 2050.0, 0.6)):
        screen('x', z0, z1, keep); screen('y', z0, z1, keep)
    for (z0, z1) in ((40.0, 400.0), (440.0, 850.0), (890.0, 1160.0)): screen('Y', z0, z1)
    for (z0, z1) in ((890.0, 1200.0), (1240.0, 1600.0), (1640.0, 2050.0)): screen('X', z0, z1, 0.75)
    screen('Y', 2090.0, deck)
    if lod < 2:
        # diagonal bracing on the two closed sides
        bc = shade(0.9, 0.5, 0.4)
        tiers = (40.0, 400.0, 850.0, 1200.0, 1600.0, 2050.0)
        for i in range(len(tiers) - 1):
            za, zb = tiers[i] + 40, tiers[i + 1]
            a, b = ((-X + 60, za), (X - 60, zb)) if i % 2 == 0 else ((X - 60, za), (-X + 60, zb))
            bar(m, (a[0], -Y + 12, a[1]), (b[0], -Y + 12, b[1]), 10, 10, BRONZE, bc)
            a, b = ((-Y + 60, za), (Y - 60, zb)) if i % 2 == 0 else ((Y - 60, za), (-Y + 60, zb))
            bar(m, (-X + 12, a[0], a[1]), (-X + 12, b[0], b[1]), 10, 10, BRONZE, bc)
        # guide rails for the car (on the two Y sides) and for the counterweight (on the back)
        gc = shade(0.8, 0.5, 0.2)
        for sy in (-1, 1):
            for x in (-180.0, 180.0): pbox(m, (x - 5, sy * (Y - 40) - 7, 20), (x + 5, sy * (Y - 40) + 7, deck), TRIM, gc, 'xXyY')
        for y in (-95.0, 95.0): pbox(m, (-X + 40, y - 5, 20), (-X + 54, y + 5, deck), TRIM, gc, 'xXyY')
        # the counterweight: a stack of iron slabs in a frame, up near the top while the car is down
        pbox(m, (-X + 44, -90, 1450), (-X + 78, 90, 1740), RUST, shade(0.7, 0.8, 0.3))
        if lod == 0:
            for i in range(9): pbox(m, (-X + 42, -92, 1464 + i * 30), (-X + 80, 92, 1468 + i * 30), DARK, shade(0.4), 'XyY')
            for y in (-60.0, 60.0): rod(m, [(-X + 60, y, 1740), (-X + 60, y, 2230)], 1.5, RUBBER, shade(0.5, 0.6), 4)
    # the machine deck and room: slab with the rope hole, the winch housing, the sheave, the roof that shelters it all
    pbox(m, (-X, -Y, deck), (X, Y, deck + 30), CONC, cc)
    pbox(m, (-X - 60, -Y - 60, top), (X + 60, Y + 60, top + 26), CONC, cc)
    for sx in (-1, 1):
        for sy in (-1, 1):
            x0, x1 = sorted((sx * X, sx * (X - 40))); y0, y1 = sorted((sy * Y, sy * (Y - 40)))
            pbox(m, (x0, y0, deck + 30), (x1, y1, top), CONC, cc, 'xXyY')
    hc = shade(0.85, 0.55, 0.35)
    pbox(m, (-X + 50, -200, deck + 30), (-60, 200, deck + 230), TRIM, hc, 'xXyYZ')
    if lod < 2:
        t = Mesh('t', [])
        t.lathe([(0.0, -9.0), (62.0, -9.0), (70.0, -4.0), (64.0, 0.0), (70.0, 4.0), (62.0, 9.0), (0.0, 9.0)], sides=16 if lod == 0 else 10, slot=t.slot(RUST), col=shade(0.8, 0.7, 0.2))
        m.add(t, R=rot_x(90), t=(40, 0, deck + 120))
        pbox(m, (30, -34, deck + 30), (50, -22, deck + 125), RUST, hc, 'xXyY'); pbox(m, (30, 22, deck + 30), (50, 34, deck + 125), RUST, hc, 'xXyY')
        if lod == 0:
            for i in range(6): pbox(m, (-X + 48, -180, deck + 60 + i * 26), (-X + 52, 180, deck + 72 + i * 26), DARK, shade(0.4), 'x')
            pbox(m, (-X - 4, 300, deck + 200), (-X + 6, 330, deck + 232), LAMP, W0)       # the overrun lamp, still lit


def lift_platform(m, lod):
    """pivot = the middle of the standing surface. Closed (railed) on -X and -Y; open to the gate (+X) and the terrace door (+Y)."""
    X, Y = 350.0, 400.0
    dc = shade(0.9, 0.55, 0.3)
    pbox(m, (-X, -Y, -18), (X, Y, 0), TRIM, dc)
    # hazard edges on the two open sides
    pbox(m, (X - 26, -Y, 0), (X, Y, 1.2), SIGN, shade(0.9, 0.5, 0.2), 'ZX'); pbox(m, (-X, Y - 26, 0), (X - 26, Y, 1.2), SIGN, shade(0.9, 0.5, 0.2), 'ZY')
    rc = shade(0.85, 0.6, 0.3)
    # under-frame
    for y in (-Y + 30, 0.0, Y - 30): pbox(m, (-X, y - 10, -48), (X, y + 10, -18), RUST, rc, 'xXyYz')
    for x in (-X + 20, X - 20): pbox(m, (x - 10, -Y, -48), (x + 10, Y, -18), RUST, rc, 'xXyYz')
    # the sling: four posts and a crosshead the ropes take hold of
    for sx in (-1, 1):
        for sy in (-1, 1): pbox(m, (sx * (X - 8) - 8, sy * (Y - 8) - 8, 0), (sx * (X - 8) + 8, sy * (Y - 8) + 8, 900), RUST, rc, 'xXyY')
    for sy in (-1, 1): pbox(m, (-X, sy * (Y - 8) - 9, 880), (X, sy * (Y - 8) + 9, 910), RUST, rc)
    pbox(m, (-14, -Y, 880), (14, Y, 915), RUST, rc)
    if lod < 2:
        # rails with mesh on the closed sides, guide shoes on the Y sides
        for z in (55.0, 110.0): pbox(m, (-X, -Y, z), (-X + 6, Y, z + 6), TRIM, dc, 'xXZz'); pbox(m, (-X, -Y, z), (X, -Y + 6, z + 6), TRIM, dc, 'yYZz')
        pg(m, [(-X + 3, -Y, 6), (-X + 3, Y, 6), (-X + 3, Y, 110), (-X + 3, -Y, 110)], TRIM, shade(0.8, 0.7, 0.3), (1, 0, 0), two=True)
        pg(m, [(-X, -Y + 3, 6), (X, -Y + 3, 6), (X, -Y + 3, 110), (-X, -Y + 3, 110)], TRIM, shade(0.8, 0.7, 0.3), (0, 1, 0), two=True)
        for sy in (-1, 1):
            for x in (-180.0, 180.0):
                for z in (-30.0, 880.0): pbox(m, (x - 12, sy * Y, z), (x + 12, sy * (Y + 26), z + 30), RUST, rc)


def lift_cables(m, lod):
    for (x, y) in ((-8, -30), (8, -30), (-8, 30), (8, 30)) if lod == 0 else ((0, -30), (0, 30)):
        rod(m, [(x, y, 0), (x, y, 100)], 1.6 if lod == 0 else 2.4, RUBBER, shade(0.6, 0.6, 0.1), 4)


def lift_gate(m, lod):
    """a landing gate: portal 660 wide x 880 high, a folding lattice drawn half way back (to -Y)"""
    W, H = 310.0, 850.0
    c = shade(0.9, 0.45, 0.45)
    pbox(m, (-12, -W - 22, 0), (12, -W, H + 24), BRONZE, c, 'xXyYZ'); pbox(m, (-12, W, 0), (12, W + 22, H + 24), BRONZE, c, 'xXyYZ')
    pbox(m, (-14, -W - 22, H), (14, W + 22, H + 30), BRONZE, c)
    # hazard chevrons on the head, a threshold plate
    pbox(m, (14, -W, H + 2), (15.5, W, H + 28), SIGN, shade(0.9, 0.5, 0.2), 'X')
    pbox(m, (-40, -W, 0), (40, W, 1.5), TRIM, shade(0.8, 0.6, 0.4), 'ZxX')
    if lod >= 2:
        pg(m, [(0, -W, 0), (0, -30, 0), (0, -30, H), (0, -W, H)], BRONZE, c, (1, 0, 0), two=True); return
    # the lattice: uprights that have bunched toward -Y, with scissor bars between them
    n = 9 if lod == 0 else 5
    ys = [-W + (W - 20) * (i / (n - 1)) ** 1.5 for i in range(n)]
    for y in ys: pbox(m, (-3, y - 2.5, 4), (3, y + 2.5, H - 2), BRONZE, c, 'xXyY')
    if lod == 0:
        for i in range(n - 1):
            for k in range(7):
                za, zb = 30 + k * 118.0, 30 + (k + 1) * 118.0
                bar(m, (4, ys[i], za), (4, ys[i + 1], zb), 3, 1.5, BRONZE, c, up=(1, 0, 0))
                bar(m, (-4, ys[i], zb), (-4, ys[i + 1], za), 3, 1.5, BRONZE, c, up=(1, 0, 0))


def lift_power(m, lod):
    """the emergency set: a generator in a louvred housing on a skid, a fuel drum, the conduit, an amber lamp on a pole"""
    c = shade(0.9, 0.6, 0.4)
    pbox(m, (-70, -150, 0), (70, 150, 14), RUST, c)
    pbox(m, (-62, -140, 14), (62, 60, 165), TRIM, c, 'xXyYZ')
    m.lathe([(0.0, 14.0), (36.0, 14.0), (38.0, 60.0), (36.0, 108.0), (0.0, 108.0)], sides=12 if lod == 0 else 8, slot=m.slot(RUST), col=shade(0.8, 0.8, 0.4), centre=(0, 108, 0))
    rod(m, [(30, -100, 165), (30, -100, 250), (38, -100, 262)], 6.0, RUST, c, 6)
    rod(m, [(-40, 40, 165), (-40, 40, 330)], 3.0, RUST, c, 5)
    m.lathe([(0.0, 330.0), (9.0, 330.0), (10.0, 345.0), (6.0, 356.0), (0.0, 358.0)], sides=8, slot=m.slot(LAMP), col=W0, centre=(-40, 40, 0))
    if lod == 0:
        for i in range(7): pbox(m, (62, -125, 40 + i * 16), (65, 45, 48 + i * 16), DARK, shade(0.4), 'X')
        rod(m, [(-60, -40, 40), (-90, -40, 10), (-140, -30, 4), (-200, 0, 3)], 3.2, RUBBER, shade(0.7, 0.5, 0.4), 5)


def skybridge(m, lod, seed=71):
    """the garden bridge: a sagging deck between two sun-arch trusses, planted tubs along its edges; on +Y the arch
    has snapped and a strip of the deck has gone with it"""
    rng = random.Random(seed)
    L, HW, N = 1400.0, 325.0, 10
    rise = 430.0
    def sag(x): return -38.0 * (1 - (x / L) ** 2)
    xs = [-L + 2 * L * i / N for i in range(N + 1)]
    dc, raw = shade(0.9, 0.5, 0.55), shade(0.85, 0.55, 0.3)
    gone = {5: 130.0, 6: 160.0, 7: 95.0}            # deck segments that lost their +Y edge, and how much
    edge_jag = {}
    for i in range(N):
        xa, xb = xs[i], xs[i + 1]; za, zb = sag(xa), sag(xb)
        yr_a = HW - gone.get(i, 0.0) - (rng.uniform(0, 30) if i in gone else 0); yr_b = HW - gone.get(i, 0.0) - (rng.uniform(0, 30) if i in gone else 0)
        if i - 1 in gone and i in gone: yr_a = edge_jag[i - 1]
        edge_jag[i] = yr_b
        pg(m, [(xa, -HW, za), (xb, -HW, zb), (xb, yr_b, zb), (xa, yr_a, za)], FLOOR, dc, (0, 0, 1))
        pg(m, [(xa, -HW, za - 35), (xb, -HW, zb - 35), (xb, yr_b, zb - 35), (xa, yr_a, za - 35)], CONC, shade(0.6, 0.6, 0.3), (0, 0, -1))
        pg(m, [(xa, -HW, za - 35), (xb, -HW, zb - 35), (xb, -HW, zb), (xa, -HW, za)], CONC, dc, (0, -1, 0))
        pg(m, [(xa, yr_a, za - 35), (xb, yr_b, zb - 35), (xb, yr_b, zb), (xa, yr_a, za)], CONC, raw if i in gone else dc, (0, 1, 0))
        if i in gone:
            if i - 1 not in gone: pg(m, [(xa, yr_a, za - 35), (xa, HW, za - 35), (xa, HW, za), (xa, yr_a, za)], CONC, raw, (1, 0, 0))
            if i + 1 not in gone: pg(m, [(xb, yr_b, zb - 35), (xb, HW, zb - 35), (xb, HW, zb), (xb, yr_b, zb)], CONC, raw, (-1, 0, 0))
            if lod == 0:
                for _ in range(4): rebar(m, (rng.uniform(xa, xb), yr_a, za - rng.uniform(8, 28)), (0, 1, 0), rng.uniform(30, 110), rng, droop=0.8)
        # planted tubs along the edges (legs' cover on the bridge); none where the edge has gone
        for sg in (-1, 1):
            if sg > 0 and i in gone: continue
            if i in (0, N - 1): continue
            y0, y1 = sorted((sg * HW, sg * (HW - 62)))
            for (px, pz, qx, qz) in ((xa + 8, za, xb - 8, zb),):
                pg(m, [(px, y0, pz), (qx, y0, qz), (qx, y0, qz + 78), (px, y0, pz + 78)], CONC, dc, (0, -1, 0))
                pg(m, [(px, y1, pz), (qx, y1, qz), (qx, y1, qz + 78), (px, y1, pz + 78)], CONC, dc, (0, 1, 0))
                pg(m, [(px, y0, pz + 78), (qx, y0, qz + 78), (qx, y1, qz + 78), (px, y1, pz + 78)], SOIL, shade(1.0, 0.3, 0.9), (0, 0, 1))
                pg(m, [(px, y0, pz), (px, y1, pz), (px, y1, pz + 78), (px, y0, pz + 78)], CONC, dc, (-1, 0, 0))
                pg(m, [(qx, y0, qz), (qx, y1, qz), (qx, y1, qz + 78), (qx, y0, qz + 78)], CONC, dc, (1, 0, 0))
    # girders under the deck
    for y in (-230.0, 150.0):
        for i in range(N):
            xa, xb = xs[i], xs[i + 1]; za, zb = sag(xa) - 35, sag(xb) - 35
            for (ya, out) in ((y - 20, (0, -1, 0)), (y + 20, (0, 1, 0))): pg(m, [(xa, ya, za - 85), (xb, ya, zb - 85), (xb, ya, zb), (xa, ya, za)], CONC, shade(0.6, 0.6, 0.3), out)
            pg(m, [(xa, y - 20, za - 85), (xb, y - 20, zb - 85), (xb, y + 20, zb - 85), (xa, y + 20, za - 85)], CONC, shade(0.5, 0.6, 0.3), (0, 0, -1))
    # the trusses: a sun arch on each edge and its hangers
    bc = shade(0.9, 0.45, 0.5)
    na = 14 if lod == 0 else 8 if lod == 1 else 5
    for sg in (-1, 1):
        y = sg * (HW + 16)
        A = [(-L + 2 * L * i / na, rise * (1 - abs(i / na * 2 - 1) ** 2.2)) for i in range(na + 1)]
        for i in range(na):
            t0, t1 = i / na, (i + 1) / na
            if sg > 0 and 0.47 < t1 and t0 < 0.74:
                if t0 <= 0.47:
                    # the snapped end hangs down
                    bar(m, (A[i][0], y, A[i][1]), (A[i][0] + 150, y + 40, A[i][1] - 170), 28, 40, BRONZE, bc, up=(0, 1, 0))
                continue
            bar8(m, (A[i][0], y, A[i][1]), (A[i + 1][0], y, A[i + 1][1]), 28, 40, BRONZE, bc, up=(0, 1, 0))
        if lod < 2:
            for i in range(1, N):
                x = xs[i]; t = (x + L) / (2 * L)
                az = rise * (1 - abs(t * 2 - 1) ** 2.2)
                if sg > 0 and 0.47 < t < 0.74:
                    if lod == 0: rod(m, [(x, y - 20, sag(x) - 10), (x + rng.uniform(-40, 40), y + 30, sag(x) - rng.uniform(120, 260))], 2.4, BRONZE, bc, 4)
                    continue
                rod(m, [(x, y, sag(x) - 10), (x, y, az)], 2.4, BRONZE, bc, 4)
    # landings: the end cross-beams the bridge sits on
    for sx in (-1, 1): pbox(m, (sx * L - (30 if sx > 0 else 0), -HW - 40, -125), (sx * L + (0 if sx > 0 else 30), HW + 40, 0), CONC, dc)


def bridge_boxes():
    L, HW, N = 1400.0, 325.0, 10
    out = []
    gone = {5: 130.0, 6: 190.0, 7: 125.0}
    for i in range(N):
        xa, xb = -L + 2 * L * i / N, -L + 2 * L * (i + 1) / N
        z = -38.0 * (1 - (((xa + xb) / 2) / L) ** 2)
        out.append(((xa, -HW, z - 35), (xb, HW - gone.get(i, 0.0), z)))
        if 0 < i < N - 1:
            out.append(((xa, -HW, z), (xb, -HW + 62, z + 78)))
            if i not in gone: out.append(((xa, HW - 62, z), (xb, HW, z + 78)))
    return out


def gallery(m, lod, seed=83):
    """an enclosed walkway: a concrete tube with four sun-arch windows a side, 1800 x 420 x 340"""
    rng = random.Random(seed)
    L, HW, H = 900.0, 210.0, 340.0
    cc = shade(0.9, 0.45, 0.45)
    pbox(m, (-HW - 12, -L, -30), (HW + 12, L, 0), CONC, cc, 'xXzyY')
    pbox(m, (-HW - 20, -L, H), (HW + 20, L, H + 26), CONC, cc)
    pg(m, [(-HW, -L, 0.5), (HW, -L, 0.5), (HW, L, 0.5), (-HW, L, 0.5)], FLOOR, shade(0.5, 0.5, 0.3), (0, 0, 1))
    for k in range(4):
        yc = -L + 225.0 + k * 450.0
        for sg in (-1, 1):
            t = Mesh('t', [])
            broken = (k == 1 and sg > 0) or (k == 3 and sg < 0)
            if lod >= 2:
                pg(t, [(0, -225, 0), (0, 225, 0), (0, 225, H), (0, -225, H)], PANEL, W0, (1, 0, 0))
                pg(t, [(1.5, -170, 95), (1.5, 170, 95), (1.5, 170, 250), (1.5, -170, 250)], GLASS, shade(0.7, 0.5), (1, 0, 0))
            else:
                n = 8 if lod == 0 else 4
                A = arch_face(t, H, 170.0, 95.0, 200.0, 75.0, n, hw=225.0)
                arch_reveal(t, A, 170.0, 95.0, 18.0)
                if lod == 0: sunburst(t, A, 170.0, 95.0, -10.0, 3, t=5.0, d=6.0, skip=('r2',) if broken else ())
                if not broken: arch_glass(t, A, 170.0, 95.0, -15.0, 0.5)
                elif lod == 0: shards(t, -166, 99, 166, 196, -13.0, rng, 0.5)
                # the inside of the wall, so the far side reads through the glass
                pg(t, [(-18, -225, 0), (-18, 225, 0), (-18, 225, 95), (-18, -225, 95)], INNER, shade(0.4, 0.4, 0.2), (-1, 0, 0))
                pbox(t, (0, -225, 0), (10, -210, H), PANEL, W0, 'XY'); pbox(t, (0, 210, 0), (10, 225, H), PANEL, W0, 'Xy')
            m.add(t, R=rot_z(0 if sg > 0 else 180), t=(sg * HW, yc if sg > 0 else yc, 0))
    if lod < 2:
        # haunched beams under it
        for y in (-L + 60.0, -300.0, 300.0, L - 60.0): prism(m, [(-HW - 12, -30), (HW + 12, -30), (HW - 40, -80), (-HW + 40, -80)], y - 15, y + 15, CONC, cc, axis='y')


def escape_ramp(m, lod, seed=97):
    """a floor plate that has dropped at one end and lies as a ramp: three broken slabs on the wreck of the frame
    that carried them. +X is downhill; the top edge (x = 0) is at 1200, the foot at x = 1714."""
    rng = random.Random(seed)
    HW, run, rise = 320.0, 1714.0, TERRACE
    def zr(x): return rise * (1 - x / run)
    top, raw, under = shade(0.9, 0.5, 0.45), shade(0.85, 0.55, 0.3), shade(0.5, 0.6, 0.3)
    plates = ((0.0, 600.0, 0.0, 0.0), (612.0, 1180.0, -10.0, 3.0), (1192.0, 1760.0, -4.0, -4.0))
    for (xa, xb, dz, dyaw) in plates:
        ya = [-HW + rng.uniform(0, 25), HW - rng.uniform(0, 25)]; yb = [-HW + rng.uniform(0, 25), HW - rng.uniform(0, 25)]
        za, zb = zr(xa) + dz, max(zr(xb) + dz, 6.0)
        t = 34.0
        pg(m, [(xa, ya[0], za), (xb, yb[0], zb), (xb, yb[1], zb), (xa, ya[1], za)], FLOOR, top, (0, 0, 1))
        pg(m, [(xa, ya[0], za - t), (xb, yb[0], zb - t), (xb, yb[1], zb - t), (xa, ya[1], za - t)], CONC, under, (0, 0, -1))
        pg(m, [(xa, ya[0], za - t), (xb, yb[0], zb - t), (xb, yb[0], zb), (xa, ya[0], za)], CONC, raw, (0, -1, 0))
        pg(m, [(xa, ya[1], za - t), (xb, yb[1], zb - t), (xb, yb[1], zb), (xa, ya[1], za)], CONC, raw, (0, 1, 0))
        pg(m, [(xa, ya[0], za - t), (xa, ya[1], za - t), (xa, ya[1], za), (xa, ya[0], za)], CONC, raw, (-1, 0, 0))
        pg(m, [(xb, yb[0], zb - t), (xb, yb[1], zb - t), (xb, yb[1], zb), (xb, yb[0], zb)], CONC, raw, (1, 0, 0))
        if lod == 0:
            for _ in range(5):
                sy = rng.choice([0, 1]); x = rng.uniform(xa, xb)
                rebar(m, (x, (ya[sy] + yb[sy]) / 2, zr(x) + dz - 15), (0, -1 if sy == 0 else 1, 0), rng.uniform(25, 80), rng)
            for _ in range(3): rebar(m, (xb, rng.uniform(yb[0], yb[1]), zb - 15), (1, 0, -0.2), rng.uniform(20, 60), rng)
    # what holds it up: two frames of the old structure still standing under the upper plates, a wedge of wreckage below
    for (x, lean) in ((150.0, 0.0), (700.0, 4.0)):
        h = zr(x) - 60
        for y in (-HW + 50.0, HW - 50.0):
            t = Mesh('t', []); pbox(t, (-26, -26, 0), (26, 26, h), CONC, shade(0.85, 0.5, 0.35), 'xXyY')
            m.add(t, R=rot_y(lean), t=(x, y, 0))
        t = Mesh('t', []); pbox(t, (-24, -HW + 24, -44), (24, HW - 24, 0), CONC, shade(0.8, 0.5, 0.3))
        m.add(t, R=rot_y(lean + math.degrees(math.atan2(rise, run))), t=(x + lean * 4, 0, h + 30))
    wedge = [(820.0, 0.0), (1740.0, 0.0), (1740.0, 4.0), (820.0, zr(820) - 60)]
    for (y, out) in ((-HW + 30, (0, -1, 0)), (HW - 30, (0, 1, 0))): pg(m, [(p[0], y, p[1]) for p in wedge], RUBBLE, shade(0.7, 0.5, 0.5), out)
    pg(m, [(820, -HW + 30, 0), (820, HW - 30, 0), (820, HW - 30, zr(820) - 60), (820, -HW + 30, zr(820) - 60)], RUBBLE, shade(0.6, 0.5, 0.4), (-1, 0, 0))
    # the stair core's wall still stands along the -Y side at the top
    pts = jag((0, -HW - 30, rise + 260), (520, -HW - 30, rise * 0.72), 5, 40, rng, (0, 0, 1))
    for i in range(len(pts) - 1):
        a, b = pts[i], pts[i + 1]
        for (y, out, sl) in ((-HW - 30, (0, 1, 0), INNER), (-HW - 62, (0, -1, 0), PANEL)):
            pg(m, [(a[0], y, 0), (b[0], y, 0), (b[0], y, b[2]), (a[0], y, a[2])], sl, shade(0.8, 0.45, 0.4), out)
        pg(m, [(a[0], -HW - 62, a[2]), (b[0], -HW - 62, b[2]), (b[0], -HW - 30, b[2]), (a[0], -HW - 30, a[2])], CONC, raw, (0, 0, 1))
    if lod < 2:
        rubble(m, 1500, -HW - 60, 260, 150, 60, 10 if lod == 0 else 4, rng)
        rubble(m, 1100, HW + 80, 240, 160, 70, 9 if lod == 0 else 4, rng)
        rubble(m, 1830, 0, 150, 300, 30, 8 if lod == 0 else 3, rng, big=0.7)


def palm_house(m, lod, seed=103):
    """the garden pavilion: two stilted sun-arch ribs (feet at x = +-800, the ribs at y = +-700), purlins between
    them carrying what is left of the glass, a sunburst in each gable"""
    rng = random.Random(seed)
    SX, SY, leg, rise = 800.0, 700.0, 650.0, 350.0
    c = shade(0.9, 0.45, 0.55)
    n = 14 if lod == 0 else 8 if lod == 1 else 4
    A = [(-SX + 2 * SX * i / n, leg + rise * (1 - abs(i / n * 2 - 1) ** 2.2)) for i in range(n + 1)]
    for y in (-SY, SY):
        for sx in (-1, 1):
            pbox(m, (sx * SX - 18, y - 24, 0), (sx * SX + 18, y + 24, leg), BRONZE, c, 'xXyY')
            m.lathe([(34.0, 0.0), (34.0, 40.0), (24.0, 60.0)], sides=8, slot=m.slot(CONC), col=shade(1.0, 0.5, 0.8), centre=(sx * SX, y, 0))
        for i in range(n): bar8(m, (A[i][0], y, A[i][1]), (A[i + 1][0], y, A[i + 1][1]), 30, 44, BRONZE, c, up=(0, 1, 0))
        if lod < 2:
            # the gable's sunburst: a tie on the springing line and rays up to the rib
            bar(m, (-SX, y, leg), (SX, y, leg), 16, 20, BRONZE, c, up=(0, 1, 0))
            rays = 9 if lod == 0 else 5
            for k in range(1, rays + 1):
                f = k / (rays + 1) * n; i = min(int(f), n - 1); u = f - i
                e = (A[i][0] + (A[i + 1][0] - A[i][0]) * u, A[i][1] + (A[i + 1][1] - A[i][1]) * u)
                if rng.random() < 0.85: bar(m, (0, y, leg), (e[0], y, e[1]), 8, 10, BRONZE, c, up=(0, 1, 0))
    # eaves beams and purlins
    for sx in (-1, 1): bar(m, (sx * SX, -SY, leg), (sx * SX, SY, leg), 20, 28, BRONZE, c)
    step = 1 if lod == 0 else 2
    for i in range(1, n, step):
        if rng.random() < 0.9: bar(m, (A[i][0], -SY, A[i][1]), (A[i][0], SY, A[i][1]), 10, 14, BRONZE, c)
    if lod < 2:
        # lighter ribs between the main ones, and the panes that have survived
        ribs = (-350.0, 0.0, 350.0)
        for y in ribs:
            for i in range(n):
                if rng.random() < 0.9: bar(m, (A[i][0], y, A[i][1]), (A[i + 1][0], y, A[i + 1][1]), 12, 18, BRONZE, c, up=(0, 1, 0))
        ys = (-SY,) + ribs + (SY,)
        for r in range(len(ys) - 1):
            for i in range(n):
                if rng.random() < (0.22 if lod == 0 else 0.15):
                    pg(m, [(A[i][0], ys[r] + 8, A[i][1]), (A[i + 1][0], ys[r] + 8, A[i + 1][1]), (A[i + 1][0], ys[r + 1] - 8, A[i + 1][1]), (A[i][0], ys[r + 1] - 8, A[i][1])],
                       GLASS, shade(0.9, 0.6, 0.5), (0, 0, 1), two=True)


def build():
    L = []
    def add(name, fn, h, screens=(1.0, 0.3, 0.08), collide=None, flags=0, damp=0.55, grime=0.3):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False: weather(m, h, damp, grime)
            return r
        L.append(with_lods('SM_SC_' + name, run, screens, flags=flags if (collide or flags) else F_NO_COLLISION, collide=collide))
    X, Y = 420.0, 470.0
    shaft_boxes = [((sx * X - (60 if sx > 0 else 0), sy * Y - (60 if sy > 0 else 0), 0), (sx * X + (0 if sx > 0 else 60), sy * Y + (0 if sy > 0 else 60), 2150)) for sx in (-1, 1) for sy in (-1, 1)]
    shaft_boxes += [((-X, -Y, 0), (-X + 24, Y, 2150)), ((-X, -Y, 0), (X, -Y + 24, 2150)), ((-X, Y - 24, 0), (X, Y, 1200)), ((X - 24, -Y, 850), (X, Y, 2150)), ((-X, -Y, 2150), (X, Y, 2476))]
    add('LiftShaft', lift_shaft, 2476, (1.0, 0.45, 0.12), collide=shaft_boxes, flags=F_TWO_SIDED_DF)
    add('LiftPlatform', lift_platform, 915, (1.0, 0.3, 0.08), collide=[((-350, -400, -18), (350, 400, 0)), ((-350, -400, 0), (-344, 400, 116)), ((-350, -400, 0), (350, -394, 116))])
    add('LiftCables', lift_cables, 100, (1.0, 0.2), flags=F_NO_COLLISION | F_NO_DF)
    add('LiftGate', lift_gate, 880, (1.0, 0.3, 0.08), flags=F_NO_COLLISION | F_TWO_SIDED_DF)
    add('LiftPower', lift_power, 360, (1.0, 0.2, 0.05), collide=[((-70, -150, 0), (70, 150, 165))])
    add('Skybridge', skybridge, 430, (1.0, 0.5, 0.15), collide=bridge_boxes())
    add('Gallery', gallery, 366, (1.0, 0.4, 0.12), collide=[((-222, -900, -30), (222, 900, 366))])
    add('EscapeRamp', escape_ramp, 1460, (1.0, 0.4, 0.12), flags=F_COLLIDE_COMPLEX)
    add('PalmHouse', palm_house, 1000, (1.0, 0.45, 0.12), flags=F_NO_COLLISION | F_TWO_SIDED_DF, damp=0.7)
    return L


if __name__ == '__main__':
    save('struct.rdm', build(), [('SM_SC_LiftShaft', 35, 14), ('SM_SC_LiftPlatform', 35, 22), ('SM_SC_LiftGate', 20, 10), ('SM_SC_LiftPower', 35, 20), ('SM_SC_Skybridge', 60, 18),
                                  ('SM_SC_Gallery', 30, 15), ('SM_SC_EscapeRamp', 60, 16), ('SM_SC_PalmHouse', 35, 16)])
