"""Shared helpers of the Sunshine City: Afterlight generators (plain Python + numpy, on Tools/Alesino/meshlib.py).

Conventions of every city mesh:
  units      Unreal centimetres, Z up. Facade modules: the facade plane is x = 0, +X points out of the building,
             the bay runs along Y (centred), the floor line is z = 0.
  uv0        metres, laid flat on the face's dominant axis in the mesh's own frame, so texture runs on unbroken
             from one face to the next and from one module to its neighbour (M_SC_Surface divides by Tile).
  colour R   grime: soot, rain streaks, splash at the foot (0 clean .. 1 dirty)
  colour G   damp: where moss and algae take (ledges, sills, sheltered feet)
  colour B   baked shade (1 open .. 0.4 deep in a reveal or an interior)
  colour A   1 (cards of the foliage meshes use their own layout, see city_growth.py)
  slots      named after the material instance in /Game/City/Materials that the importer assigns (MI_SC_*).
"""
import math, os, random, sys
import numpy as np
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Alesino'))
from meshlib import *  # noqa: F401,F403

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'CityGenerated', 'meshes')
PRE = os.path.join(ROOT, 'Saved', 'CityGenerated', 'preview')

PANEL, CONC, PLINTH, BRONZE, RUST, TRIM, GLASS, DARK, FLOOR, SOIL, RUBBLE, ROOF, RUBBER, LAMP, IVY, STEM, TRAIN, SIGN = (
    'MI_SC_Panel', 'MI_SC_Concrete', 'MI_SC_Plinth', 'MI_SC_Bronze', 'MI_SC_Rust', 'MI_SC_Trim', 'MI_SC_Glass', 'MI_SC_Dark',
    'MI_SC_Floor', 'MI_SC_Soil', 'MI_SC_Rubble', 'MI_SC_Roof', 'MI_SC_Rubber', 'MI_SC_Lamp', 'MI_SC_Ivy', 'MI_SC_Stem',
    'MI_SC_Train', 'MI_SC_Sign')
PALETTE = {PANEL: (214, 208, 196), CONC: (150, 148, 142), PLINTH: (96, 96, 98), BRONZE: (70, 104, 92), RUST: (128, 74, 42),
           TRIM: (176, 180, 180), GLASS: (52, 74, 86), DARK: (30, 30, 34), FLOOR: (120, 112, 100), SOIL: (70, 56, 42),
           RUBBLE: (132, 126, 118), ROOF: (84, 86, 84), RUBBER: (28, 28, 30), LAMP: (255, 190, 90), IVY: (62, 96, 46),
           STEM: (78, 62, 46), TRAIN: (196, 200, 198), SIGN: (190, 150, 60)}
INNER = 'MI_SC_Inner'
PALETTE[INNER] = (150, 142, 128)
W0 = (0.0, 0.0, 1.0, 1.0)   # clean, dry, open


def shade(b, r=0.0, g=0.0): return (r, g, b, 1.0)


def puv(p, n):
    ax, ay, az = abs(n[0]), abs(n[1]), abs(n[2])
    if ax >= ay and ax >= az: return (p[1] * 0.01, -p[2] * 0.01)
    if ay >= az: return (p[0] * 0.01, -p[2] * 0.01)
    return (p[0] * 0.01, p[1] * 0.01)


def pg(m, pts, slot, col=W0, out=None, two=False):
    """a convex polygon; `out` = roughly where its front looks (the corner order is fixed up to match)"""
    p = [np.asarray(q, dtype=np.float64) for q in pts]
    n = np.zeros(3)
    for i in range(1, len(p) - 1): n += np.cross(p[i] - p[0], p[i + 1] - p[0])
    n = nrm(n)
    cols = list(col) if isinstance(col, list) else [col] * len(p)
    if out is not None and np.dot(n, np.asarray(out, dtype=np.float64)) < 0:
        p = p[::-1]; n = -n; cols = cols[::-1]
    s = m.slot(slot)
    ids = [m.vert(q, n, puv(q, n), cols[i]) for i, q in enumerate(p)]
    for i in range(1, len(ids) - 1): m.tri(ids[0], ids[i], ids[i + 1], s)
    if two:
        ids2 = [m.vert(q, -n, puv(q, n), cols[i]) for i, q in enumerate(p)]
        for i in range(1, len(ids2) - 1): m.tri(ids2[0], ids2[i + 1], ids2[i], s)
    return n


def pbox(m, lo, hi, slot, col=W0, faces='xXyYzZ', slots=None, cols=None):
    """axis-aligned box with planar metre UVs; slots / cols: dict face -> slot / colour"""
    x0, y0, z0 = lo; x1, y1, z1 = hi
    if x1 < x0: x0, x1 = x1, x0
    if y1 < y0: y0, y1 = y1, y0
    if z1 < z0: z0, z1 = z1, z0
    F = {'X': (((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)), (1, 0, 0)),
         'x': (((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)), (-1, 0, 0)),
         'Y': (((x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)), (0, 1, 0)),
         'y': (((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)), (0, -1, 0)),
         'Z': (((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)), (0, 0, 1)),
         'z': (((x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)), (0, 0, -1))}
    for f in faces:
        q, n = F[f]
        pg(m, q, (slots or {}).get(f, slot), (cols or {}).get(f, col), n)


def rbox(m, centre, size, slot, col=W0, R=None, faces='xXyYzZ', slots=None):
    """a box of `size` about `centre`, turned by R (its texture turns with it)"""
    t = Mesh('t', [])
    h = np.asarray(size, dtype=np.float64) / 2
    pbox(t, -h, h, slot, col, faces, slots)
    m.add(t, R=R, t=centre)


def prism(m, outline, x0, x1, slot, col=W0, caps=True, cap_slot=None, axis='x', smooth=False):
    """extrude a closed outline; axis 'x': outline in (y, z) counter-clockwise seen from +X; axis 'y': outline in
    (x, z) counter-clockwise seen from -Y; axis 'z': outline in (x, y) counter-clockwise seen from above"""
    def P(a, t):
        if axis == 'x': return (t, a[0], a[1])
        if axis == 'y': return (a[0], t, a[1])
        return (a[0], a[1], t)
    n = len(outline)
    c2 = (sum(p[0] for p in outline) / n, sum(p[1] for p in outline) / n)
    cc = (np.asarray(P(c2, x0)) + np.asarray(P(c2, x1))) / 2
    for i in range(n):
        a = outline[i]; b = outline[(i + 1) % n]
        q = [P(a, x1), P(b, x1), P(b, x0), P(a, x0)]
        mid = (np.asarray(q[0]) + np.asarray(q[2])) / 2
        pg(m, q, slot, col, mid - cc)
    if caps:
        s = slot if cap_slot is None else cap_slot
        for t, sg in ((x1, 1.0), (x0, -1.0)):
            ctr = np.asarray(P(c2, t))
            out = np.asarray(P((0, 0), sg)) - np.asarray(P((0, 0), 0))
            for i in range(n):
                pg(m, [ctr, P(outline[i], t), P(outline[(i + 1) % n], t)], s, col, out)

# ------------------------------------------------------------------ profiles, bevels, caps (the kit's edge treatment)

def signed_area(pts):
    return 0.5 * sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))


def earclip(pts):
    """triangles (index triples) of a simple polygon given in 2D, either winding"""
    n = len(pts)
    idx = list(range(n))
    if signed_area(pts) < 0: idx.reverse()
    def cross(o, a, b): return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    def inside(p, a, b, c):
        return cross(a, b, p) >= -1e-9 and cross(b, c, p) >= -1e-9 and cross(c, a, p) >= -1e-9
    tris = []
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        cut = False
        for k in range(len(idx)):
            ia, ib, ic = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = pts[ia], pts[ib], pts[ic]
            if cross(a, b, c) <= 1e-9: continue
            if any(inside(pts[j], a, b, c) for j in idx if j not in (ia, ib, ic) and pts[j] != a and pts[j] != b and pts[j] != c): continue
            tris.append((ia, ib, ic)); idx.pop(k); cut = True
            break
        if not cut: idx.pop(0)     # a degenerate corner: drop it and go on
    if len(idx) == 3: tris.append(tuple(idx))
    return tris


def offset_poly(pts, d):
    """the polygon moved inward by d (mitred, the mitre capped at 2.5 d); same number of points"""
    s = 1.0 if signed_area(pts) > 0 else -1.0
    n = len(pts)
    out = []
    for i in range(n):
        a, b, c = pts[i - 1], pts[i], pts[(i + 1) % n]
        e0 = np.array([b[0] - a[0], b[1] - a[1]]); e1 = np.array([c[0] - b[0], c[1] - b[1]])
        l0, l1 = np.linalg.norm(e0), np.linalg.norm(e1)
        if l0 < 1e-9 or l1 < 1e-9: out.append(b); continue
        n0 = np.array([-e0[1], e0[0]]) / l0 * s; n1 = np.array([-e1[1], e1[0]]) / l1 * s     # inward normals
        mv = n0 + n1
        k = np.dot(mv, mv)
        if k < 1e-6: out.append((b[0] + n0[0] * d, b[1] + n0[1] * d)); continue
        mv = mv * (2.0 / k)
        ln = np.linalg.norm(mv)
        if ln > 2.5: mv = mv / ln * 2.5
        out.append((b[0] + mv[0] * d, b[1] + mv[1] * d))
    return out


def _ax(axis):
    if axis == 'x': return (lambda a, t: (t, a[0], a[1])), (lambda u, v: (0.0, u, v)), (1.0, 0.0, 0.0)
    if axis == 'y': return (lambda a, t: (a[0], t, a[1])), (lambda u, v: (u, 0.0, v)), (0.0, 1.0, 0.0)
    return (lambda a, t: (a[0], a[1], t)), (lambda u, v: (u, v, 0.0)), (0.0, 0.0, 1.0)


def profile(m, outline, t0, t1, slot, col=W0, axis='x', bevel=0.0, caps='01', cap_slot=None, skip=()):
    """extrude any simple closed outline (either winding) from t0 to t1 along an axis: axis 'x' takes the outline
    in (y, z), 'y' in (x, z), 'z' in (x, y). bevel > 0 chamfers both end edges; caps are ear-clipped. skip = edge
    numbers to leave out (faces nobody sees)."""
    P, N, A = _ax(axis)
    if t1 < t0: t0, t1 = t1, t0
    n = len(outline)
    s = 1.0 if signed_area(outline) > 0 else -1.0
    b = min(bevel, (t1 - t0) * 0.45)
    inner = offset_poly(outline, b) if b > 0 else outline
    ta, tb = (t0 + b, t1 - b) if b > 0 else (t0, t1)
    for i in range(n):
        if i in skip: continue
        a, c = outline[i], outline[(i + 1) % n]
        du, dv = c[0] - a[0], c[1] - a[1]
        out = N(dv * s, -du * s)
        pg(m, [P(a, tb), P(c, tb), P(c, ta), P(a, ta)], slot, col, out)
        if b > 0:
            ia, ic = inner[i], inner[(i + 1) % n]
            if '1' in caps: pg(m, [P(a, tb), P(c, tb), P(ic, t1), P(ia, t1)], slot, col, (out[0] + A[0], out[1] + A[1], out[2] + A[2]))
            if '0' in caps: pg(m, [P(a, ta), P(c, ta), P(ic, t0), P(ia, t0)], slot, col, (out[0] - A[0], out[1] - A[1], out[2] - A[2]))
    cs = slot if cap_slot is None else cap_slot
    tris = earclip(inner) if caps else []
    for (t, sg, key) in ((t1, 1.0, '1'), (t0, -1.0, '0')):
        if key not in caps: continue
        for (ia, ib, ic) in tris:
            pg(m, [P(inner[ia], t), P(inner[ib], t), P(inner[ic], t)], cs, col, (A[0] * sg, A[1] * sg, A[2] * sg))


def sweep(m, pts, t0, t1, slot, col=W0, axis='y', inside=(0.0, 0.0), closed=False, cols=None):
    """quads along an open (or closed) profile from t0 to t1; each face looks away from the point `inside`.
    cols: one colour per profile point (shading across the profile)."""
    P, N, A = _ax(axis)
    k = len(pts) if closed else len(pts) - 1
    for i in range(k):
        a, c = pts[i], pts[(i + 1) % len(pts)]
        du, dv = c[0] - a[0], c[1] - a[1]
        mid = ((a[0] + c[0]) / 2 - inside[0], (a[1] + c[1]) / 2 - inside[1])
        nu, nv = dv, -du
        if nu * mid[0] + nv * mid[1] < 0: nu, nv = -nu, -nv
        ca, cc = (cols[i], cols[(i + 1) % len(pts)]) if cols else (col, col)
        pg(m, [P(a, t0), P(c, t0), P(c, t1), P(a, t1)], slot, [ca, cc, cc, ca], N(nu, nv))


def chamfer_rect(u0, v0, u1, v1, c, corners='abcd'):
    """a rectangle's outline with the named corners cut: a = (u0, v0), b = (u1, v0), c = (u1, v1), d = (u0, v1)"""
    out = []
    for key, (u, v, du, dv) in (('a', (u0, v0, 1, 1)), ('b', (u1, v0, -1, 1)), ('c', (u1, v1, -1, -1)), ('d', (u0, v1, 1, -1))):
        if key in corners:
            first = (u, v + dv * c) if key in 'ac' else (u + du * c, v)
            second = (u + du * c, v) if key in 'ac' else (u, v + dv * c)
            out += [first, second]
        else: out.append((u, v))
    return out


def bar8(m, a, b, w, h, slot, col=W0, up=(0, 0, 1), c=None, caps=''):
    """a bar from a to b with its four long edges chamfered (the big bronze members)"""
    a = np.asarray(a, dtype=np.float64); b = np.asarray(b, dtype=np.float64)
    d = b - a; L = np.linalg.norm(d)
    if L < 1e-6: return
    z = d / L
    u = np.asarray(up, dtype=np.float64)
    if abs(np.dot(z, u)) > 0.97: u = np.array([1.0, 0.0, 0.0])
    x = nrm(np.cross(u, z)); y = np.cross(z, x)
    R = np.stack([x, y, z], axis=1)
    c = min(w, h) * 0.22 if c is None else c
    t = Mesh('t', [])
    profile(t, chamfer_rect(-w / 2, -h / 2, w / 2, h / 2, c), -L / 2, L / 2, slot, col, axis='z', caps=caps)
    m.add(t, R=R, t=(a + b) / 2)


def bar(m, a, b, w, h, slot, col=W0, up=(0, 0, 1)):
    """a rectangular bar from a to b, w wide and h deep (h along `up` as nearly as it can)"""
    a = np.asarray(a, dtype=np.float64); b = np.asarray(b, dtype=np.float64)
    d = b - a; L = np.linalg.norm(d)
    if L < 1e-6: return
    z = d / L
    u = np.asarray(up, dtype=np.float64)
    if abs(np.dot(z, u)) > 0.97: u = np.array([1.0, 0.0, 0.0])
    x = nrm(np.cross(u, z)); y = np.cross(z, x)
    R = np.stack([x, y, z], axis=1)
    rbox(m, (a + b) / 2, (w, h, L), slot, col, R)


def rod(m, pts, r, slot, col=W0, sides=5, cap=False):
    m.tube([np.asarray(p, dtype=np.float64) for p in pts], [r] * len(pts), sides=sides, slot=m.slot(slot), col0=col, cap=cap)


def arch(half_w, spring, rise, n=10, y0=0.0):
    """points of a sun arch (a parabola-ish segment) from the left springing to the right, (y, z)"""
    out = []
    for i in range(n + 1):
        t = i / n * 2 - 1
        out.append((y0 + t * half_w, spring + rise * (1 - abs(t) ** 2.2)))
    return out


def rebar(m, p, d, length, rng, r=1.1, droop=0.5, slot=RUST):
    """a reinforcing bar sticking out of broken concrete at p along d, bent and drooping"""
    p = np.asarray(p, dtype=np.float64); d = nrm(np.asarray(d, dtype=np.float64))
    pts = [p - d * 6]
    side = nrm(np.cross(d, v3(rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-0.4, 0.4)) + 1e-3))
    for i in range(1, 5):
        t = i / 4
        pts.append(p + d * length * t + side * length * 0.18 * math.sin(t * 2.6) * rng.uniform(0.3, 1.0) + v3(0, 0, -1) * length * droop * t * t)
    rod(m, pts, r, slot, shade(0.9, 0.6, 0.0), 4)


def jag(a, b, n, depth, rng, out):
    """a ragged line from a to b: n inner points pushed sideways (along `out`) by up to depth"""
    a = np.asarray(a, dtype=np.float64); b = np.asarray(b, dtype=np.float64); o = np.asarray(out, dtype=np.float64)
    pts = [a]
    for i in range(1, n + 1):
        t = (i + rng.uniform(-0.3, 0.3)) / (n + 1)
        pts.append(a + (b - a) * t + o * depth * rng.uniform(-1.0, 1.0))
    pts.append(b)
    return pts


def shards(m, y0, z0, y1, z1, x, rng, amount=0.6, slot=GLASS):
    """broken glass left in a frame: teeth along the edges of the opening (two-sided)"""
    col = shade(0.9, 0.5, 0.1)
    def run(a, b, inward):
        a = np.asarray(a, dtype=np.float64); b = np.asarray(b, dtype=np.float64); L = np.linalg.norm(b - a); d = (b - a) / L
        t = 0.0
        while t < L - 6:
            w = rng.uniform(12, 46)
            if rng.random() < amount:
                hgt = rng.uniform(8, 70) * (1.6 if rng.random() < 0.15 else 1.0)
                tip = a + d * (t + w * rng.uniform(0.2, 0.8)) + np.asarray(inward) * hgt
                pg(m, [a + d * t, a + d * min(t + w, L), tip], slot, col, (1, 0, 0), two=True)
            t += w
    run((x, y0, z0), (x, y1, z0), (0, 0, 1)); run((x, y0, z1), (x, y1, z1), (0, 0, -1))
    run((x, y0, z0), (x, y0, z1), (0, 1, 0)); run((x, y1, z0), (x, y1, z1), (0, -1, 0))


def chunk(m, centre, size, rng, slot=RUBBLE, tilt=35.0, col=None, rebar_n=0):
    """a broken lump of concrete: a box knocked out of square, lying at some angle"""
    R = rot_z(rng.uniform(0, 360)) @ rot_x(rng.uniform(-tilt, tilt)) @ rot_y(rng.uniform(-tilt, tilt))
    t = Mesh('t', [])
    h = np.asarray(size, dtype=np.float64) / 2
    pbox(t, -h, h, slot, col or shade(rng.uniform(0.7, 1.0), rng.uniform(0.2, 0.6), rng.uniform(0.0, 0.5)))
    # knock the corners about
    for i in range(len(t.P)):
        p = np.asarray(t.P[i]); k = hash((round(p[0], 1), round(p[1], 1), round(p[2], 1))) & 0xffff
        r2 = random.Random(k + int(size[0]))
        t.P[i] = tuple(p + np.array([r2.uniform(-1, 1), r2.uniform(-1, 1), r2.uniform(-1, 1)]) * h * 0.22)
    for _ in range(rebar_n):
        f = rng.choice([-1, 1])
        rebar(t, (f * h[0], rng.uniform(-h[1], h[1]) * 0.8, rng.uniform(-h[2], h[2]) * 0.6), (f, 0, 0.2), rng.uniform(25, 70), rng)
    m.add(t, R=R, t=centre)


def rubble(m, cx, cy, rx, ry, h, n, rng, z0=0.0, big=1.0, slab=PANEL):
    """a heap of broken slab and panel on the ground: a low mound with lumps on and round it"""
    # the mound: a noisy cone
    rings = 4; seg = 10
    pts = {}
    for i in range(rings + 1):
        t = i / rings
        for k in range(seg):
            a = 2 * math.pi * k / seg
            rr = (1 - t) * (0.8 + 0.4 * rng.random())
            pts[(i, k)] = (cx + math.cos(a) * rx * rr, cy + math.sin(a) * ry * rr, z0 + h * (t ** 0.8) * (0.75 + 0.25 * rng.random()) - (4 if i == 0 else 0))
    top = (cx, cy, z0 + h)
    for i in range(rings):
        for k in range(seg):
            k2 = (k + 1) % seg
            a, b, c, d = pts[(i, k)], pts[(i, k2)], (pts[(i + 1, k2)] if i + 1 < rings else top), (pts[(i + 1, k)] if i + 1 < rings else top)
            col = shade(0.75 + 0.25 * i / rings, 0.45, 0.5 - 0.3 * i / rings)
            if i + 1 < rings: pg(m, [a, b, c], RUBBLE, col, (0, 0, 1)); pg(m, [a, c, d], RUBBLE, col, (0, 0, 1))
            else: pg(m, [a, b, top], RUBBLE, col, (0, 0, 1))
    for j in range(n):
        a = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.15, 1.15)
        s = rng.uniform(25, 90) * big
        thin = rng.random() < 0.6
        size = (s * rng.uniform(1.0, 2.2), s * rng.uniform(0.8, 1.6), (rng.uniform(14, 26) if thin else s * rng.uniform(0.5, 0.9)))
        zc = z0 + h * max(0.0, 1 - rr) * 0.8 + size[2] * 0.35
        chunk(m, (cx + math.cos(a) * rx * rr, cy + math.sin(a) * ry * rr, zc), size, rng, slab if (thin and rng.random() < 0.5) else RUBBLE,
              tilt=28 if thin else 40, rebar_n=1 if rng.random() < 0.3 else 0)


def weather(m, height, damp=0.5, grime=0.25, start=0, only=None):
    """vertex colours from the shape: splash and damp at the foot, moss on ledges, soot under overhangs"""
    skip = {m.slots.index(s) for s in (GLASS, IVY, STEM, LAMP) if s in m.slots}
    slot_of = {}
    for a, b, c, s in m.T:
        slot_of[a] = s; slot_of[b] = s; slot_of[c] = s
    for i in range(start, len(m.P)):
        s = slot_of.get(i, 0)
        if s in skip or (only is not None and m.slots[s] not in only): continue
        p = m.P[i]; n = m.N[i]; c = m.C[i]
        zf = max(0.0, 1.0 - p[2] / 130.0)
        zt = max(0.0, 1.0 - (height - p[2]) / 90.0) if height > 0 else 0.0
        up = max(n[2], 0.0); dn = max(-n[2], 0.0)
        r = grime * (0.6 + 0.8 * dn) + 0.45 * zf * zf + 0.3 * zt * (1 - up) + (1 - c[2]) * 0.35
        g = damp * (0.2 + 0.75 * up + 0.35 * zf) + (1 - c[2]) * 0.3 * damp
        m.C[i] = (min(1.0, max(c[0], r)), min(1.0, max(c[1], g)), c[2], c[3])


def boxes(m, *bx):
    """simple collision boxes (lo, hi) for the importer"""
    for lo, hi in bx:
        m.boxes.append(((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2, abs(hi[0] - lo[0]) / 2, abs(hi[1] - lo[1]) / 2, abs(hi[2] - lo[2]) / 2))


def with_lods(name, build, screens=(1.0, 0.28, 0.08), flags=0, collide=None):
    """build(mesh, lod) for each LOD; LOD 0 carries the name, the flags and the collision"""
    ms = []
    for lod, sc in enumerate(screens):
        m = Mesh(name, [])
        r = build(m, lod)
        if r is False and lod > 0: break
        m.screen = sc
        ms.append(m)
    base = ms[0]
    base.lods = [(m.screen, m) for m in ms[1:]]
    base.flags = flags
    if collide: boxes(base, *collide)
    return base


def save(file, meshes, previews=()):
    os.makedirs(OUT, exist_ok=True); os.makedirs(PRE, exist_ok=True)
    n = write_rdm(os.path.join(OUT, file), meshes)
    print('%s: %d meshes, %d bytes' % (file, len(meshes), n))
    for m in meshes:
        print('  %-28s lods %d  tris %s  slots %s' % (m.name, 1 + len(m.lods), '/'.join(str(x.tris()) for x in [m] + [l for _, l in m.lods]), ','.join(s.replace('MI_SC_', '') for s in m.slots)))
    if 'preview' in sys.argv:
        by = {m.name: m for m in meshes}
        for item in previews:
            name, yaw, pitch = (item + (35.0, 22.0))[:3] if isinstance(item, tuple) else (item, 35.0, 22.0)
            if name in by: preview(by[name], os.path.join(PRE, name + '.png'), size=760, yaw=yaw, pitch=pitch, palette=PALETTE)
