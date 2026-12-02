"""Sunshine City: Afterlight - what grows on the buildings (generated): ivy that climbs from a root, curtains that
hang from an edge, growth that fills a planter and spills over it, creepers across the ground, lianas, roots.

Every piece starts from somewhere a plant could start: the pivot is the root (a crack at the foot of a wall, the
earth of a trough, a roof's edge) and the stems are modelled from it. Leaf cards map cells of T_AL_LeafAtlas
(Tools/Alesino/make_foliage_tex.py) and carry the same vertex data as the Alesino trees, so M_SC_Foliage moves
them with the map's wind (MPC_Autumn):
  colour R  how freely the card swings (0 against a wall .. 1 at the end of a hanging strand)
  colour G  a phase per strand; colour B  0 at the card's root, 1 at its free edge; colour A  a random per card
  uv1       x = height in the plant 0..1, y = how exposed 0..1

Walls: the wall is the plane x = 0 and the plant grows on its +X side.

  python -I Tools/City/city_growth.py [preview]
"""
import math, random, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from citylib import *

CELLS = [(3, 0), (3, 0), (3, 1), (0, 3), (0, 3), (1, 3), (2, 2)]   # lime and shrub sprays, an apple spray


def card(m, at, d, face, w, l, rng, bend=0.0, phase=0.0, uv1=(0.5, 0.5), droop=0.3, rows=3):
    """a leaf spray rooted at `at`, growing along d, its face turned to `face`"""
    c0, r0 = rng.choice(CELLS)
    u0, u1 = c0 / 4.0 + 0.004, (c0 + 1) / 4.0 - 0.004
    v1, v0 = r0 / 4.0 + 0.004, (r0 + 1) / 4.0 - 0.004
    if rng.random() < 0.5: u0, u1 = u1, u0
    d = nrm(np.asarray(d, dtype=np.float64)); face = nrm(np.asarray(face, dtype=np.float64))
    side = nrm(np.cross(d, face))
    if np.linalg.norm(side) < 1e-6: side = nrm(np.cross(d, v3(0.3, 0.9, 0.2)))
    ar = rng.random()
    p = np.array(at, dtype=np.float64)
    ids = []
    for i in range(rows):
        t = i / (rows - 1.0)
        if i:
            d = nrm(d + v3(0, 0, -droop * 0.6))
            p = p + d * (l / (rows - 1.0))
        n = nrm(face * 0.75 + v3(0, 0, 0.35) + side * (0.25 if ar > 0.5 else -0.25))
        col = (bend * (0.35 + 0.65 * t), phase, t, ar)
        ids.append((m.vert(p - side * w / 2, n, (u0, v0 + (v1 - v0) * t), col, uv1), m.vert(p + side * w / 2, n, (u1, v0 + (v1 - v0) * t), col, uv1)))
    s = m.slot(IVY)
    for i in range(rows - 1): m.quad_idx(ids[i][0], ids[i][1], ids[i + 1][1], ids[i + 1][0], s)


def stem(m, pts, r0, r1, sides=4):
    m.tube([np.asarray(p, dtype=np.float64) for p in pts], [r0 + (r1 - r0) * i / (len(pts) - 1) for i in range(len(pts))], sides=sides, slot=m.slot(STEM), col0=(0, 0, 0, 0.5), vscale=0.01, cap=False)


def ivy_wall(m, lod, W=400.0, H=380.0, seed=1, n_cards=70, shoots=5):
    """ivy climbing a wall from a root at the pivot: shoots fan up and out, leaves shingle along them"""
    rng = random.Random(seed)
    n_cards = n_cards if lod == 0 else n_cards // 2 if lod == 1 else n_cards // 5
    tips = []
    for s in range(shoots):
        a = math.radians(90 + (s - (shoots - 1) / 2.0) * (150.0 / shoots) + rng.uniform(-12, 12))
        L = H * rng.uniform(0.7, 1.05) / max(math.sin(a), 0.45)
        pts = [(4.0, 0.0, 0.0)]
        y, z = 0.0, 0.0
        for k in range(1, 7):
            t = k / 6.0
            a2 = a + math.sin(t * 5 + s) * 0.35
            y += math.cos(a2) * L / 6; z += math.sin(a2) * L / 6
            y = max(-W / 2 + 10, min(W / 2 - 10, y)); z = min(z, H - 6)
            pts.append((4.0 + 3 * math.sin(t * 9 + s), y, z))
        tips.append(pts)
        if lod < 2: stem(m, pts, 3.2 if s == shoots // 2 else 2.2, 0.8)
    for k in range(n_cards):
        pts = rng.choice(tips)
        t = rng.random() ** 0.8
        f = t * (len(pts) - 1); i = min(int(f), len(pts) - 2); u = f - i
        p = np.array(pts[i]) + (np.array(pts[i + 1]) - np.array(pts[i])) * u
        spread = 30 + 70 * t
        p = p + v3(rng.uniform(4, 14), rng.uniform(-spread, spread), rng.uniform(-spread, spread) * 0.6)
        p[1] = max(-W / 2 + 15, min(W / 2 - 15, p[1])); p[2] = max(6.0, min(H - 4, p[2]))
        d = v3(rng.uniform(0.15, 0.5), rng.uniform(-0.7, 0.7), rng.uniform(-0.2, 0.8))
        size = rng.uniform(52, 92) * (1.25 if lod else 1.0) * (1.4 if lod >= 2 else 1.0)
        card(m, p, d, (1, 0, 0.2), size, size * rng.uniform(0.9, 1.3), rng, bend=0.08 + 0.2 * rng.random(), phase=rng.random(), uv1=(p[2] / H, 0.3 + 0.5 * rng.random()), droop=0.5)


def ivy_hang(m, lod, W=300.0, L=520.0, seed=2, strands=9):
    """a curtain hanging from an edge: the pivot is the middle of the edge (along Y), strands fall on the +X side"""
    rng = random.Random(seed)
    strands = strands if lod == 0 else max(3, strands // 2) if lod == 1 else 3
    for s in range(strands):
        y = -W / 2 + W * (s + rng.uniform(0.1, 0.9)) / strands
        ln = L * rng.uniform(0.35, 1.0)
        ph = rng.random()
        n = max(3, int(ln / (70 if lod == 0 else 120)))
        pts = []
        for k in range(n + 1):
            t = k / float(n)
            pts.append((6 + 14 * math.sin(t * 3 + s) + 10 * t, y + 12 * math.sin(t * 4 + s * 2), -ln * t))
        if lod == 0: stem(m, pts, 1.6, 0.6, 3)
        for k in range(n):
            t = (k + 0.5) / n
            size = rng.uniform(55, 95) * (1.3 if lod else 1.0)
            card(m, pts[k], (rng.uniform(0.1, 0.5), rng.uniform(-0.5, 0.5), -1.0), (1, 0, 0.1), size, size * 1.25, rng, bend=0.25 + 0.75 * t, phase=ph, uv1=(1 - t, 0.9), droop=0.2)
    # a fringe lying on top of the edge
    if lod < 2:
        for k in range(strands):
            y = -W / 2 + W * (k + 0.5) / strands
            card(m, (-rng.uniform(10, 50), y, 3), (1, rng.uniform(-0.4, 0.4), 0.25), (0, 0, 1), rng.uniform(60, 90), rng.uniform(60, 100), rng, bend=0.1, phase=rng.random(), uv1=(1.0, 0.8), droop=0.9)


def planter_growth(m, lod, W=320.0, seed=3, spill=220.0):
    """what a facade trough carries now: a tuft standing in the earth and growth spilling over the front.
    Pivot: the middle of the trough's back edge on the facade plane, at the earth (z = 0); the front rim is at x = 60."""
    rng = random.Random(seed)
    n = 9 if lod == 0 else 5 if lod == 1 else 3
    for k in range(n):
        y = -W / 2 + W * (k + rng.uniform(0.2, 0.8)) / n
        # standing shoots
        if rng.random() < 0.8:
            size = rng.uniform(55, 90)
            card(m, (rng.uniform(15, 45), y, 2), (rng.uniform(-0.2, 0.4), rng.uniform(-0.4, 0.4), 1.0), (1, 0, 0.3), size, size * rng.uniform(1.0, 1.5), rng, bend=0.5, phase=rng.random(), uv1=(0.9, 0.9), droop=0.25)
        # the spill
        if rng.random() < 0.75:
            ln = spill * rng.uniform(0.3, 1.0); ph = rng.random()
            steps = max(2, int(ln / 75))
            for s in range(steps):
                t = (s + 0.5) / steps
                size = rng.uniform(55, 88)
                card(m, (58 + 10 * t, y + rng.uniform(-14, 14), 4 - ln * s / steps), (0.4, rng.uniform(-0.4, 0.4), -1.0), (1, 0, 0.15), size, size * 1.2, rng, bend=0.3 + 0.7 * t, phase=ph, uv1=(1 - t, 0.9), droop=0.2)


def ground_creep(m, lod, R=260.0, seed=4):
    """a creeper spreading over paving from a crack at the pivot"""
    rng = random.Random(seed)
    runs = 7 if lod == 0 else 4 if lod == 1 else 3
    for r in range(runs):
        a = 2 * math.pi * r / runs + rng.uniform(-0.3, 0.3)
        ln = R * rng.uniform(0.5, 1.0)
        pts = []
        for k in range(6):
            t = k / 5.0
            a += rng.uniform(-0.3, 0.3)
            pts.append((math.cos(a) * ln * t, math.sin(a) * ln * t, 3.0))
        if lod == 0: stem(m, pts, 2.0, 0.6, 3)
        for k in range(5 if lod == 0 else 3):
            t = (k + 0.5) / (5 if lod == 0 else 3)
            p = np.array(pts[min(int(t * 5), 4)]) + v3(rng.uniform(-25, 25), rng.uniform(-25, 25), 2 + rng.uniform(0, 6))
            size = rng.uniform(60, 100) * (1.3 if lod else 1.0)
            card(m, p, (math.cos(a + rng.uniform(-1, 1)), math.sin(a + rng.uniform(-1, 1)), 0.12), (0, 0, 1), size, size, rng, bend=0.1, phase=rng.random(), uv1=(0.1, 0.6), droop=0.15)


def liana(m, lod, L=900.0, seed=5):
    """a liana hanging free from the pivot: a rope of stem with sprays along it"""
    rng = random.Random(seed)
    n = 10 if lod == 0 else 5
    pts = [(10 * math.sin(k * 0.9), 14 * math.sin(k * 0.6 + 1), -L * k / n) for k in range(n + 1)]
    stem(m, pts, 3.4, 1.2, 4 if lod == 0 else 3)
    ph = rng.random()
    for k in range(1, n + 1):
        if rng.random() < 0.75:
            t = k / n
            size = rng.uniform(60, 100) * (1.3 if lod else 1.0)
            a = rng.uniform(0, 2 * math.pi)
            card(m, pts[k], (math.cos(a) * 0.6, math.sin(a) * 0.6, -0.7), (math.cos(a), math.sin(a), 0.2), size, size * 1.2, rng, bend=0.3 + 0.7 * t, phase=ph, uv1=(1 - t, 1.0), droop=0.3)


def roots_wall(m, lod, H=420.0, seed=6):
    """roots come down a wall from a tree that seeded itself on the ledge above (the pivot): they fork and grip"""
    rng = random.Random(seed)
    def run(p, r, depth, ang):
        if r < 1.2 or p[2] < -H: return
        pts = [p]
        n = 4
        for k in range(n):
            ang += rng.uniform(-0.35, 0.35)
            q = (5 + r * 0.8, pts[-1][1] + math.sin(ang) * 45, pts[-1][2] - math.cos(ang) * rng.uniform(45, 80))
            pts.append(q)
        m.tube([np.asarray(q, dtype=np.float64) for q in pts], [r * (1 - 0.12 * k) for k in range(len(pts))], sides=5 if lod == 0 else 4, slot=m.slot(STEM), col0=(0, 0, 0, 0.5), vscale=0.01, cap=False)
        if depth < (4 if lod == 0 else 2):
            run(pts[-1], r * 0.7, depth + 1, ang - rng.uniform(0.2, 0.6))
            if rng.random() < 0.8: run(pts[-1], r * 0.6, depth + 1, ang + rng.uniform(0.2, 0.6))
    for k in range(3 if lod < 2 else 2): run((6.0, rng.uniform(-40, 40), 0.0), rng.uniform(5.0, 9.0), 0, rng.uniform(-0.4, 0.4))


def roof_scrub(m, lod, seed=7, R=220.0, H=190.0):
    """self-seeded scrub on a roof or in a gutter: a low dome of sprays on a few woody stems"""
    rng = random.Random(seed)
    n = 34 if lod == 0 else 16 if lod == 1 else 7
    for k in range(5 if lod < 2 else 0):
        a = rng.uniform(0, 2 * math.pi); r = R * rng.uniform(0.2, 0.7)
        stem(m, [(0, 0, 0), (math.cos(a) * r * 0.4, math.sin(a) * r * 0.4, H * 0.4), (math.cos(a) * r, math.sin(a) * r, H * rng.uniform(0.5, 0.9))], 3.5, 1.0, 4)
    for k in range(n):
        a = rng.uniform(0, 2 * math.pi); el = rng.uniform(0.15, 1.3)
        d = v3(math.cos(a) * math.cos(el), math.sin(a) * math.cos(el), math.sin(el))
        p = d * v3(R, R, H) * rng.uniform(0.35, 0.8)
        size = rng.uniform(70, 120) * (1.3 if lod else 1.0) * (1.5 if lod >= 2 else 1.0)
        card(m, p, d + v3(0, 0, 0.2), d, size, size * 1.1, rng, bend=0.5 + 0.4 * rng.random(), phase=rng.random(), uv1=(p[2] / H, 0.9), droop=0.4)


def build():
    L = []
    def add(name, fn, screens=(1.0, 0.25, 0.07)):
        L.append(with_lods('SM_SC_' + name, fn, screens, flags=F_NO_COLLISION | F_NO_DF))
    add('IvyWall', lambda m, l: ivy_wall(m, l, 400, 380, 1, 70, 5))
    add('IvyWallB', lambda m, l: ivy_wall(m, l, 420, 760, 21, 120, 4), (1.0, 0.35, 0.1))
    add('IvyWallWide', lambda m, l: ivy_wall(m, l, 820, 420, 31, 130, 9), (1.0, 0.35, 0.1))
    add('IvyHang', lambda m, l: ivy_hang(m, l, 300, 520, 2))
    add('IvyHangLong', lambda m, l: ivy_hang(m, l, 380, 1100, 12, 8), (1.0, 0.4, 0.12))
    add('PlanterGrowth', lambda m, l: planter_growth(m, l, 320, 3))
    add('PlanterGrowthB', lambda m, l: planter_growth(m, l, 320, 13, 340))
    add('GroundCreep', lambda m, l: ground_creep(m, l), (1.0, 0.2, 0.05))
    add('Liana', lambda m, l: liana(m, l), (1.0, 0.3))
    add('RootsWall', lambda m, l: roots_wall(m, l), (1.0, 0.25, 0.07))
    add('RoofScrub', lambda m, l: roof_scrub(m, l), (1.0, 0.25, 0.07))
    return L


if __name__ == '__main__':
    save('growth.rdm', build(), [('SM_SC_IvyWall', 20, 10), ('SM_SC_IvyHang', 20, 10), ('SM_SC_PlanterGrowth', 30, 15), ('SM_SC_RootsWall', 20, 10), ('SM_SC_RoofScrub', 30, 20)])
