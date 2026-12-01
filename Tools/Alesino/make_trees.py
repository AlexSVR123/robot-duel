"""Alesino's deciduous trees (generated): birch, maple, lime, oak, apple and a shrub, each in two shapes.

Every tree is two meshes:
  SM_AL_Tree_<name>_trunk   the trunk: bark, never moves, one collision box (robots and shells meet it)
  SM_AL_Tree_<name>_crown   limbs, branches, twigs (slot 'bark') and the leaf cards (slot 'leaves'), three LODs
Leaf cards map one cell of T_AL_LeafAtlas (make_foliage_tex.py): the twig base sits at the card's root edge.
Vertex data the foliage material reads:
  colour R  how far out along the tree the vertex is (0 at the trunk, 1 at the twig tips): bend with the wind
  colour G  a phase per limb, so limbs do not swing together
  colour B  0 at a card's root, 1 at its free edge: leaf flutter
  colour A  a random value per card
  uv1       x = height in the crown 0..1, y = distance from the trunk axis 0..1 (the top and the outside turn first)
Normals of the cards lean outward from the crown ("puffy"), so the crown shades as a volume.

  python -I Tools/Alesino/make_trees.py [preview]
"""
import math, os, random, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from meshlib import *

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'meshes')
PRE = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'preview')
TEX = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'textures')

# atlas cells (col, row) per species: dense, dense, sparse; and the two bare-twig cells
CELLS = {'birch': [(0, 0), (1, 0), (2, 0)], 'lime': [(3, 0), (3, 0), (3, 1)], 'maple': [(0, 1), (1, 1), (2, 1)], 'oak': [(0, 2), (0, 2), (1, 2)],
         'apple': [(2, 2), (2, 2), (3, 2)], 'bush': [(0, 3), (0, 3), (1, 3)]}
BARE = {'birch': (2, 3), 'lime': (3, 3), 'maple': (3, 3), 'oak': (3, 3), 'apple': (2, 3), 'bush': (2, 3)}

SPECIES = {
    # H cm, trunk radius, clear = height of the lowest limbs / H, top = where the trunk ends / H, R = crown radius,
    # limbs, elev0/elev1 = limb angle above horizontal low / high in the crown (deg), curve = upturn (+) or droop (-),
    # subs = side branches per limb, card = card size cm, per = cards per twig node, hang = share of cards that hang
    'birch': dict(H=1450, r=17, clear=0.32, top=0.9, R=300, limbs=16, elev0=28, elev1=62, curve=0.25, subs=4, card=112, per=2, hang=0.75, prof=(0.75, 0.9), lean=0.03, bend=0.02),
    'maple': dict(H=1150, r=26, clear=0.24, top=0.62, R=470, limbs=11, elev0=22, elev1=64, curve=0.35, subs=5, card=146, per=2, hang=0.1, prof=(0.62, 0.55), lean=0.02, bend=0.015),
    'lime': dict(H=1300, r=27, clear=0.22, top=0.74, R=410, limbs=13, elev0=24, elev1=66, curve=0.4, subs=5, card=124, per=2, hang=0.15, prof=(0.7, 0.7), lean=0.015, bend=0.012),
    'oak': dict(H=1350, r=40, clear=0.2, top=0.52, R=610, limbs=10, elev0=12, elev1=58, curve=0.15, subs=6, card=136, per=2, hang=0.08, prof=(0.55, 0.42), lean=0.02, bend=0.02),
    'apple': dict(H=470, r=14, clear=0.24, top=0.46, R=280, limbs=7, elev0=10, elev1=46, curve=0.08, subs=4, card=96, per=2, hang=0.12, prof=(0.55, 0.45), lean=0.06, bend=0.05),
    'bush': dict(H=250, r=0, clear=0.0, top=0.0, R=150, limbs=8, elev0=42, elev1=74, curve=0.2, subs=3, card=88, per=2, hang=0.1, prof=(0.6, 0.6), lean=0.0, bend=0.0),
}


def trunk_axis(H, bend, lean, rng):
    a1, a2, la = rng.uniform(0, 6.28), rng.uniform(0, 6.28), rng.uniform(0, 6.28)

    def at(t):
        x = math.cos(la) * lean * H * t * t + bend * H * (math.sin(t * 2.6 + a1) - math.sin(a1)) * 0.5
        y = math.sin(la) * lean * H * t * t + bend * H * (math.sin(t * 3.4 + a2) - math.sin(a2)) * 0.5
        return v3(x, y, H * t)
    return at


def crown_width(sp, tz):
    """relative crown radius at crown height tz (0 at its base, 1 at its top)"""
    p, q = sp['prof']
    tz = min(max(tz, 0.0), 1.0)
    return max(0.12, math.sin(math.pi * tz ** p) ** q)


def card(m, at, d, n_side, w, l, cell, col_rgb, a_rand, uv1, crown_c, droop, flip=False):
    """a leaf card rooted at `at`, growing along d, w wide and l long, bent a little and drooping toward its tip"""
    c0, r0 = cell
    u0, u1 = c0 / 4.0 + 0.004, (c0 + 1) / 4.0 - 0.004
    v1, v0 = r0 / 4.0 + 0.004, (r0 + 1) / 4.0 - 0.004       # v0 = the cell's bottom edge (root), v1 = its top
    if flip: u0, u1 = u1, u0
    side = nrm(np.cross(d, n_side))
    rows = []
    p = np.array(at, dtype=np.float64)
    dd = np.array(d, dtype=np.float64)
    face = nrm(np.cross(side, dd))
    for i in range(3):
        t = i / 2.0
        if i:
            dd = nrm(dd + v3(0, 0, -droop * 0.55) + face * 0.12 * (1 if a_rand > 0.5 else -1))
            p = p + dd * (l / 2.0)
        wd = w * (0.9 if i == 0 else 1.0)
        out = nrm(p - crown_c)
        fn = nrm(np.cross(side, dd))
        if np.dot(fn, out) < 0: fn = -fn
        nn = nrm(out * 0.6 + fn * 0.4 + v3(0, 0, 0.15))
        col = (col_rgb[0], col_rgb[1], t, a_rand)
        a = m.vert(p - side * wd / 2, nn, (u0, v0 + (v1 - v0) * t), col, uv1)
        b = m.vert(p + side * wd / 2, nn, (u1, v0 + (v1 - v0) * t), col, uv1)
        rows.append((a, b))
    for i in range(2):
        m.quad_idx(rows[i][0], rows[i][1], rows[i + 1][1], rows[i + 1][0], 'leaves')


def limb_path(start, az, elev, length, curve, rng, n=6, wobble=0.12):
    d = v3(math.cos(az) * math.cos(elev), math.sin(az) * math.cos(elev), math.sin(elev))
    pts = [np.array(start, dtype=np.float64)]
    for i in range(n):
        t = (i + 1) / n
        d = nrm(d + v3(0, 0, curve * 0.5 / n * 2.0) + v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.6, 0.6)) * wobble)
        pts.append(pts[-1] + d * (length / n))
    return pts


def make_tree(name, kind, seed, scale=1.0, tweak=None):
    sp = dict(SPECIES[kind]); sp.update(tweak or {})
    rng = random.Random(seed)
    H = sp['H'] * scale
    R = sp['R'] * scale
    trunk = Mesh('SM_AL_Tree_%s_trunk' % name, ['bark'])
    crown = Mesh('SM_AL_Tree_%s_crown' % name, ['bark', 'leaves'])
    nodes = []           # (pos, dir, phase, weight, order) twig ends that carry cards
    tubes = []           # (pts, radii, phase, w0, w1, level)
    at = trunk_axis(H, sp['bend'], sp['lean'], rng)
    base_r = sp['r'] * scale
    crown_lo, crown_hi = sp['clear'] * H, H
    crown_c = v3(0, 0, (crown_lo + crown_hi) * 0.5 + (H * 0.05))

    def r_at(t): return base_r * (1.0 - 0.72 * t / max(sp['top'], 1e-3)) * (1.0 + 0.6 * math.exp(-t * 16.0))

    if kind != 'bush':
        segs = 10
        pts = [at(sp['top'] * i / segs) for i in range(segs + 1)]
        rad = [max(2.0, r_at(sp['top'] * i / segs)) for i in range(segs + 1)]
        trunk.tube(pts, rad, sides=10, slot=0, col0=(0, 0, 0, 1), vscale=0.01, uscale=max(1.0, round(base_r * 6.28 / 90.0)))
        # a few root flares
        for k in range(5):
            a = k * 1.2566 + rng.uniform(-0.3, 0.3)
            trunk.tube([v3(math.cos(a) * base_r * 2.1, math.sin(a) * base_r * 2.1, -6.0), v3(math.cos(a) * base_r * 0.9, math.sin(a) * base_r * 0.9, base_r * 1.6), v3(math.cos(a) * base_r * 0.4, math.sin(a) * base_r * 0.4, base_r * 4.0)],
                       [base_r * 0.34, base_r * 0.3, base_r * 0.1], sides=5, slot=0, col0=(0, 0, 0, 1), cap=False)
        trunk.boxes = [(0, 0, sp['top'] * H * 0.5, base_r * 0.85, base_r * 0.85, sp['top'] * H * 0.5)]
    # ---- limbs
    n_limbs = sp['limbs']
    golden = 2.39996
    az0 = rng.uniform(0, 6.28)
    limb_list = []
    for i in range(n_limbs + 1):
        leader = (i == n_limbs) and kind != 'bush'
        if kind == 'bush':
            t = 0.0; start = v3(rng.uniform(-12, 12), rng.uniform(-12, 12), 0.0)
            tz = rng.random()
            elev = math.radians(sp['elev0'] + (sp['elev1'] - sp['elev0']) * rng.random())
            length = H * rng.uniform(0.75, 1.1) / max(0.35, math.sin(elev))
            az = az0 + i * golden + rng.uniform(-0.3, 0.3)
            r0 = 3.2 * scale
        elif leader:
            t = sp['top']; start = at(t); elev = math.radians(rng.uniform(72, 86)); az = rng.uniform(0, 6.28)
            length = (1.0 - sp['top']) * H * rng.uniform(0.9, 1.05); r0 = max(2.5, r_at(t) * 0.95); tz = 1.0
        else:
            f = (i + rng.uniform(0.0, 0.7)) / n_limbs
            t = sp['clear'] + (sp['top'] - sp['clear']) * (f ** 0.85)
            start = at(t)
            tz = (t * H - crown_lo) / max(1.0, crown_hi - crown_lo)
            elev = math.radians(sp['elev0'] + (sp['elev1'] - sp['elev0']) * f + rng.uniform(-8, 8))
            az = az0 + i * golden + rng.uniform(-0.35, 0.35)
            # reach out to the crown's outline at the height the limb ends
            reach = R * crown_width(sp, min(1.0, tz + 0.25 * math.sin(elev))) * rng.uniform(0.82, 1.12)
            length = reach / max(0.3, math.cos(elev))
            length = min(length, (crown_hi - t * H) / max(0.2, math.sin(elev)) * 1.05)
            r0 = max(2.5, r_at(t) * rng.uniform(0.42, 0.6))
        phase = rng.random()
        pts = limb_path(start, az, elev, length, sp['curve'] if not leader else 0.0, rng, n=6)
        rad = [max(1.3, r0 * (1.0 - 0.86 * k / 6.0)) for k in range(7)]
        tubes.append((pts, rad, phase, 0.0, 0.55, 0))
        limb_list.append((pts, rad, phase, length, leader))
    # ---- side branches and twigs
    for (pts, rad, phase, length, leader) in limb_list:
        n_sub = sp['subs'] + (1 if length > R * 0.9 else 0)
        for k in range(n_sub):
            s = 0.28 + 0.68 * (k + rng.uniform(0.1, 0.9)) / n_sub
            j = min(len(pts) - 2, int(s * (len(pts) - 1)))
            p0 = pts[j] + (pts[j + 1] - pts[j]) * (s * (len(pts) - 1) - j)
            ld = nrm(pts[j + 1] - pts[j])
            perp = nrm(np.cross(ld, v3(0, 0, 1)) * (1 if k % 2 else -1) + v3(0, 0, rng.uniform(-0.25, 0.5)))
            d = nrm(ld * rng.uniform(0.45, 0.8) + perp * rng.uniform(0.6, 1.0))
            sl = length * rng.uniform(0.3, 0.52) * (1.0 - 0.45 * s)
            if sl < 35 * scale: continue
            sp_pts = [p0]
            for q in range(4):
                d = nrm(d + v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.4, 0.6) + sp['curve'] * 0.3) * 0.16)
                sp_pts.append(sp_pts[-1] + d * (sl / 4))
            r1 = max(1.0, rad[j] * 0.45)
            tubes.append((sp_pts, [max(0.8, r1 * (1.0 - 0.8 * q / 4.0)) for q in range(5)], phase, 0.25 + 0.3 * s, 0.85, 1))
            # twigs off the side branch: they carry the leaves
            for q in range(2, 5):
                w = 0.6 + 0.4 * q / 4.0
                if q != 3 or rng.random() < 0.5: nodes.append((sp_pts[q], nrm(sp_pts[q] - sp_pts[q - 1]), phase, w, 1))
                if q in (2, 4):
                    td = nrm(nrm(sp_pts[q] - sp_pts[q - 1]) * 0.5 + nrm(v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.2, 0.9))) * 0.9)
                    tl = sl * rng.uniform(0.25, 0.45)
                    tp = [sp_pts[q], sp_pts[q] + td * tl * 0.5, sp_pts[q] + nrm(td + v3(0, 0, -0.25 if sp['hang'] > 0.5 else 0.1)) * tl]
                    tubes.append((tp, [max(0.6, r1 * 0.35), 0.6, 0.45], phase, w, 1.0, 2))
                    nodes.append((tp[2], nrm(tp[2] - tp[1]), phase, 1.0, 2))
        # the limb's own outer half and tip
        for q in (3, 4, 5, 6):
            nodes.append((pts[q], nrm(pts[q] - pts[q - 1]), phase, 0.45 + 0.09 * q, 0))
    # ---- geometry: LOD0 everything, LOD1 without twig tubes, LOD2 limbs only
    def build_wood(m, max_level, sides):
        for (pts, rad, phase, w0, w1, level) in tubes:
            if level > max_level: continue
            sd = sides[level]
            cols = [(w0 + (w1 - w0) * k / (len(pts) - 1), phase, 0.0, 1.0) for k in range(len(pts))]
            m.tube(pts, rad, sides=sd, slot=0, cols=cols, vscale=0.01, uscale=1.0, cap=False)

    cards = []
    cells = CELLS[kind]
    for (p, d, phase, w, order) in nodes:
        rel = p - v3(0, 0, crown_lo)
        hz = min(1.0, max(0.0, rel[2] / max(1.0, crown_hi - crown_lo)))
        rd = min(1.0, math.hypot(p[0], p[1]) / max(1.0, R))
        per = sp['per'] if order else max(1, sp['per'] - 1)
        for k in range(per):
            hang = rng.random() < sp['hang']
            out = nrm(v3(p[0], p[1], (p[2] - crown_c[2]) * 0.6))
            rnd = nrm(v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.5, 0.9)))
            if hang: cd = nrm(v3(d[0] * 0.25 + rnd[0] * 0.3, d[1] * 0.25 + rnd[1] * 0.3, -1.0))
            else: cd = nrm(d * 0.55 + out * 0.6 + rnd * 0.75)
            ns = nrm(v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1)))
            if abs(np.dot(ns, cd)) > 0.9: ns = v3(0, 0, 1)
            pick = rng.random()
            cell = cells[0] if pick < 0.42 else cells[1] if pick < 0.8 else cells[2] if pick < 0.95 else BARE[kind]
            size = sp['card'] * scale * rng.uniform(0.8, 1.25)
            cards.append((rng.random(), p, cd, ns, size * rng.uniform(0.85, 1.05), size, cell, (w, phase), rng.random(), (hz, rd), 0.55 if hang else 0.28, rng.random() < 0.5))
    cards.sort(key=lambda c: c[0])

    def build_cards(m, share, grow):
        n = max(8, int(len(cards) * share))
        for (_, p, cd, ns, w, l, cell, col, ar, uv1, droop, flip) in cards[:n]:
            card(m, p, cd, ns, w * grow, l * grow, cell, col, ar, uv1, crown_c, droop, flip)

    build_wood(crown, 2, (6, 4, 3)); build_cards(crown, 1.0, 1.0)
    l1 = Mesh(crown.name, ['bark', 'leaves']); build_wood(l1, 1, (5, 3, 3)); build_cards(l1, 0.55, 1.28)
    l2 = Mesh(crown.name, ['bark', 'leaves']); build_wood(l2, 0, (4, 3, 3)); build_cards(l2, 0.24, 1.85)
    crown.screen = 1.0
    crown.lods = [(0.3, l1), (0.11, l2)]
    crown.flags = F_NO_COLLISION | F_TWO_SIDED_DF
    if kind == 'bush':
        trunk = None
    else:
        t1 = Mesh(trunk.name, ['bark'])
        segs = 5
        pts = [at(sp['top'] * i / segs) for i in range(segs + 1)]
        t1.tube(pts, [max(2.0, r_at(sp['top'] * i / segs)) for i in range(segs + 1)], sides=6, slot=0, col0=(0, 0, 0, 1), vscale=0.01, uscale=max(1.0, round(base_r * 6.28 / 90.0)))
        trunk.lods = [(0.18, t1)]
    info = dict(name=name, kind=kind, height=H, crown_r=R, crown_z=float(crown_c[2]), trunk_r=base_r, trunk_top=sp['top'] * H, cards=len(cards))
    return trunk, crown, info


TREES = [
    ('BirchA', 'birch', 11, 1.0, None), ('BirchB', 'birch', 23, 0.86, dict(limbs=14, lean=0.06, R=270)),
    ('MapleA', 'maple', 31, 1.0, None), ('MapleB', 'maple', 47, 0.84, dict(limbs=9, R=430)),
    ('LimeA', 'lime', 53, 1.0, None), ('LimeB', 'lime', 61, 0.8, dict(limbs=11, R=360, top=0.7)),
    ('OakA', 'oak', 71, 1.0, None),
    ('AppleA', 'apple', 83, 1.0, None), ('AppleB', 'apple', 97, 0.9, dict(limbs=6, lean=0.1)),
    ('BushA', 'bush', 101, 1.0, None), ('BushB', 'bush', 113, 0.8, dict(limbs=7, R=120)),
]


def preview_tree(meshes, path, atlas, size=760, yaw=30.0, pitch=8.0, stage=(0.3, 0.75), bark=(0.36, 0.3, 0.25)):
    """a textured look at a tree: cards sampled from the atlas with alpha test, the tone id turned into colour"""
    from PIL import Image
    keys = [(0.0, (0.2, 0.32, 0.07)), (0.3, (0.5, 0.52, 0.09)), (0.5, (0.86, 0.66, 0.1)), (0.7, (0.88, 0.4, 0.07)), (0.88, (0.62, 0.17, 0.06)), (1.0, (0.33, 0.19, 0.09))]

    def ramp(t):
        out = np.zeros(t.shape + (3,), np.float32)
        for (t0, c0), (t1, c1) in zip(keys[:-1], keys[1:]):
            k = np.clip((t - t0) / (t1 - t0), 0, 1)[..., None]
            out = np.where(((t >= t0) & (t <= t1))[..., None], np.array(c0) * (1 - k) + np.array(c1) * k, out)
        return out
    Rm = rot_x(-(90.0 - pitch)) @ rot_z(-yaw - 90.0)
    allP = np.concatenate([np.asarray(m.P) for m in meshes]) @ Rm.T
    lo, hi = allP.min(axis=0), allP.max(axis=0)
    k = size / (max(hi[0] - lo[0], hi[1] - lo[1]) * 1.05)
    cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
    img = np.zeros((size, size, 3), np.float32)
    yy = np.linspace(0, 1, size)[:, None]
    img[:] = np.array([0.55, 0.66, 0.8]) * (1 - yy[..., None] * 0.35)
    zb = np.full((size, size), -1e18)
    light = nrm(np.array([-0.5, 0.3, 0.8])) @ Rm.T
    ah, aw = atlas.shape[:2]
    for m in meshes:
        P = np.asarray(m.P) @ Rm.T; N = np.asarray(m.N) @ Rm.T; UV = np.asarray(m.UV)
        X = (P[:, 0] - cx) * k + size / 2; Y = size / 2 - (P[:, 1] - cy) * k; Z = P[:, 2]
        for a, b, c, s in m.T:
            x0, y0, x1, y1, x2, y2 = X[a], Y[a], X[b], Y[b], X[c], Y[c]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-6: continue
            xa, xb = int(max(0, math.floor(min(x0, x1, x2)))), int(min(size - 1, math.ceil(max(x0, x1, x2))))
            ya, yb = int(max(0, math.floor(min(y0, y1, y2)))), int(min(size - 1, math.ceil(max(y0, y1, y2))))
            if xa > xb or ya > yb: continue
            gx, gy = np.meshgrid(np.arange(xa, xb + 1) + 0.5, np.arange(ya, yb + 1) + 0.5)
            w0 = ((x1 - gx) * (y2 - gy) - (x2 - gx) * (y1 - gy)) / area
            w1 = ((x2 - gx) * (y0 - gy) - (x0 - gx) * (y2 - gy)) / area
            w2 = 1.0 - w0 - w1
            inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            if not inside.any(): continue
            z = w0 * Z[a] + w1 * Z[b] + w2 * Z[c]
            n = nrm(N[a] + N[b] + N[c])
            sh = 0.42 + 0.58 * max(0.0, float(np.dot(n, light)))
            sub = zb[ya:yb + 1, xa:xb + 1]
            if m.slots[s] == 'leaves':
                u = w0 * UV[a][0] + w1 * UV[b][0] + w2 * UV[c][0]; v = w0 * UV[a][1] + w1 * UV[b][1] + w2 * UV[c][1]
                tx = atlas[np.clip((v * ah).astype(int), 0, ah - 1), np.clip((u * aw).astype(int), 0, aw - 1)]
                hit = inside & (z > sub) & (tx[..., 3] > 0.4)
                if not hit.any(): continue
                tone = stage[0] + (stage[1] - stage[0]) * tx[..., 1]
                col = ramp(tone) * tx[..., 0:1] * 1.2
                col = np.where(tx[..., 2:3] > 0.5, np.array(bark) * 1.1, col) * sh
            else:
                hit = inside & (z > sub)
                if not hit.any(): continue
                col = np.broadcast_to(np.array(bark, np.float32) * sh, z.shape + (3,))
            sub[hit] = z[hit]
            img[ya:yb + 1, xa:xb + 1][hit] = col[hit]
    Image.fromarray(np.clip(img ** (1 / 2.2) * 255, 0, 255).astype(np.uint8)).save(path)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True); os.makedirs(PRE, exist_ok=True)
    ms, infos = [], []
    for (name, kind, seed, scale, tweak) in TREES:
        t, c, info = make_tree(name, kind, seed, scale, tweak)
        if t: ms.append(t)
        ms.append(c); infos.append(info)
        print('%-8s height %4.1f m crown r %3.1f m cards %4d  tris lod0 %5d lod1 %5d lod2 %5d trunk %s' % (name, info['height'] / 100, info['crown_r'] / 100, info['cards'], c.tris(), c.lods[0][1].tris(), c.lods[1][1].tris(), t.tris() if t else '-'))
    n = write_rdm(os.path.join(OUT, 'trees.rdm'), ms)
    import json
    json.dump(infos, open(os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'trees.json'), 'w'), indent=1)
    print('trees: %d meshes, %d bytes' % (len(ms), n))
    if len(sys.argv) > 1 and sys.argv[1] == 'preview':
        from PIL import Image
        atlas = np.asarray(Image.open(os.path.join(TEX, 'T_AL_LeafAtlas.png')).convert('RGBA'), np.float32) / 255.0
        want = sys.argv[2:] or ['BirchA', 'MapleA', 'LimeA', 'OakA', 'AppleA', 'BushA']
        by = {}
        for m in ms: by.setdefault(m.name.replace('_trunk', '').replace('_crown', ''), []).append(m)
        for nm in want:
            preview_tree(by['SM_AL_Tree_' + nm], os.path.join(PRE, 'tree_%s.png' % nm), atlas)
            print('preview', nm)
