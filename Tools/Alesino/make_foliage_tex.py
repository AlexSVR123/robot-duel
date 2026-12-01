"""Alesino foliage textures (generated, numpy + PIL, no downloaded data):

  T_AL_LeafAtlas.png    2048, 4 x 4 cells of twig-and-leaf clusters. Channels are data, not colour:
                        R leaf shade (veins, edges, spots), G a tone id constant over each leaf (the material turns it
                        into that leaf's autumn colour and its place in the order the leaves fall), B wood (1 on twigs),
                        A coverage. The twig enters every cell at the middle of its bottom edge.
                        rows: birch x3 + lime | maple x3 + lime | oak x2 + apple x2 | bush x2 + bare twigs x2
  T_AL_LeafAtlasN.png   tangent-space normals of the same clusters (cupped leaves, veins)
  T_AL_LeafSingles.png  1024 x 512, 4 x 2 cells of single leaves for the flying leaves (same channels)
  T_AL_LeafLitter.png   1024, 2 x 2 cells of leaves lying on the ground (same channels, alpha)
  T_AL_GrassAtlas.png   1024 x 512, tufts of autumn grass blades: R shade, G dryness, A coverage (root at the bottom)
  T_AL_BirchBark.png / N   white bark with black lenticels and scars (colour, tiles)
  T_AL_GoldScale.png (N)   the diamond pattern of the domes' gilded sheets
  T_AL_Poly.png         twin-wall polycarbonate: R rib shade, G dirt (heavier at the bottom), tiles along u
  T_AL_Mesh.png         welded wire mesh fence: alpha

  python -I Tools/Alesino/make_foliage_tex.py [preview]
"""
import math, os, random, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Saved', 'AlesinoGenerated', 'textures')
SS = 2          # supersampling
CELL = 512


# ------------------------------------------------------------------ leaf outlines: base at (0, 0), tip at (0, 1)
def saw(x): return abs((x % 1.0) * 2.0 - 1.0)


def outline_from_width(wf, n=40, asym=0.0):
    pts = []
    for i in range(n + 1):
        t = i / n
        pts.append((wf(t, 1) * (1.0 + asym), t))
    for i in range(n, -1, -1):
        t = i / n
        pts.append((-wf(t, -1) * (1.0 - asym), t))
    return pts


def leaf_birch(rng):
    k = rng.uniform(0.36, 0.44)

    def w(t, s):
        f = (t / 0.3) ** 0.62 if t < 0.3 else ((1 - t) / 0.7) ** 1.12
        return k * f * (1.0 + 0.09 * saw(t * 13 + (0.3 if s > 0 else 0.0))) if 0 < t < 1 else 0.0
    return outline_from_width(w), 'pinnate', 6


def leaf_lime(rng):
    k = rng.uniform(0.44, 0.5)

    def w(t, s):
        if t <= 0 or t >= 1: return 0.0
        f = math.sin(math.pi * t ** 0.62) ** 0.62
        return k * f * (1.0 + 0.045 * saw(t * 20))
    pts = outline_from_width(w, asym=rng.uniform(-0.08, 0.08))
    # the heart-shaped base: lobes reaching back past the stalk
    out = []
    for (x, y) in pts:
        if y < 0.14: y -= 0.1 * (abs(x) / 0.3) * (1 - y / 0.14)
        out.append((x, y))
    return out, 'pinnate', 6


def leaf_maple(rng):
    lobes = [(0.0, 1.0, 11.0), (44.0, 0.84, 11.0), (-44.0, 0.84, 11.0), (90.0, 0.56, 12.0), (-90.0, 0.56, 12.0)]
    teeth = []
    for a, l, s in lobes[:3]:
        teeth += [(a + 13.0, l * 0.74, 4.5), (a - 13.0, l * 0.74, 4.5)]
    teeth += [(103.0, 0.44, 5.0), (-103.0, 0.44, 5.0)]
    pts = []
    for i in range(0, 361, 3):
        th = -180.0 + i
        r = 0.2 + 0.16 * math.cos(math.radians(th) * 0.5) ** 2
        for a, l, s in lobes + teeth:
            r = max(r, 0.3 + (l - 0.3) * math.exp(-((th - a) / s) ** 2))
        if abs(th) > 150: r = 0.16 + 0.06 * (180 - abs(th)) / 30.0
        pts.append((math.sin(math.radians(th)) * r, math.cos(math.radians(th)) * r))
    return pts, 'palmate', 5


def leaf_oak(rng):
    ph = rng.uniform(0, 1)

    def w(t, s):
        if t <= 0 or t >= 1: return 0.0
        env = math.sin(math.pi * t ** 1.35) ** 0.75
        lob = 0.5 + 0.5 * math.sin(2 * math.pi * (4.2 * t + ph + (0.5 if s > 0 else 0.0)))
        return (0.085 + 0.25 * env * (0.45 + 0.55 * lob ** 0.7))
    return outline_from_width(w, n=64), 'pinnate', 5


def leaf_apple(rng):
    k = rng.uniform(0.25, 0.3)

    def w(t, s):
        if t <= 0 or t >= 1: return 0.0
        return k * math.sin(math.pi * t ** 0.9) ** 0.72 * (1.0 + 0.03 * saw(t * 26))
    return outline_from_width(w), 'pinnate', 7


def leaf_bush(rng):
    k = rng.uniform(0.34, 0.4)

    def w(t, s):
        if t <= 0 or t >= 1: return 0.0
        return k * math.sin(math.pi * t ** 0.7) ** 0.7
    return outline_from_width(w), 'pinnate', 5


SHAPES = {'birch': leaf_birch, 'lime': leaf_lime, 'maple': leaf_maple, 'oak': leaf_oak, 'apple': leaf_apple, 'bush': leaf_bush}


class Canvas:
    """one cell being painted at SS x resolution: shade, tone id, wood mask, alpha, height"""
    def __init__(self, size):
        self.n = size * SS
        self.shade = np.zeros((self.n, self.n), np.float32)
        self.tone = np.zeros((self.n, self.n), np.float32)
        self.wood = np.zeros((self.n, self.n), np.float32)
        self.alpha = np.zeros((self.n, self.n), np.float32)
        self.height = np.zeros((self.n, self.n), np.float32)
        self.order = 0

    def stroke(self, pts, w0, w1, shade=0.5):
        """a twig: polyline (cell px) tapering from w0 to w1"""
        im = Image.new('L', (self.n, self.n), 0)
        d = ImageDraw.Draw(im)
        L = len(pts)
        for i in range(L - 1):
            t = i / max(1, L - 2)
            w = max(1.0, (w0 + (w1 - w0) * t) * SS)
            a, b = pts[i], pts[i + 1]
            d.line([(a[0] * SS, a[1] * SS), (b[0] * SS, b[1] * SS)], fill=255, width=int(round(w)))
            r = w / 2
            d.ellipse([b[0] * SS - r, b[1] * SS - r, b[0] * SS + r, b[1] * SS + r], fill=255)
        m = np.asarray(im, np.float32) / 255.0
        hit = m > 0.5
        self.shade[hit] = shade * (0.85 + 0.3 * np.random.RandomState(7).rand(int(hit.sum())))
        self.wood[hit] = 1.0; self.alpha[hit] = 1.0; self.tone[hit] = 0.5
        self.height[hit] = np.maximum(self.height[hit], 0.2)

    def leaf(self, rng, kind, base, ang, length, tone, curl=0.0):
        """a leaf with its base (stalk end) at `base`, pointing along ang (radians, image y down)"""
        pts, veining, nveins = SHAPES[kind](rng)
        ca, sa = math.cos(ang), math.sin(ang)
        squash = 1.0 - curl                      # a curled / edge-on leaf is narrower

        def tr(x, y):
            x *= squash
            return ((base[0] + (x * -sa + y * ca) * length) * SS, (base[1] + (x * ca + y * sa) * length) * SS)
        poly = [tr(x, y) for x, y in pts]
        xs = [p[0] for p in poly]; ys = [p[1] for p in poly]
        pad = 6 * SS
        x0, y0 = int(max(0, min(xs) - pad)), int(max(0, min(ys) - pad))
        x1, y1 = int(min(self.n, max(xs) + pad)), int(min(self.n, max(ys) + pad))
        if x1 - x0 < 3 or y1 - y0 < 3: return
        w, h = x1 - x0, y1 - y0
        loc = [(p[0] - x0, p[1] - y0) for p in poly]
        im = Image.new('L', (w, h), 0); ImageDraw.Draw(im).polygon(loc, fill=255)
        mask = np.asarray(im, np.float32) / 255.0
        hit = mask > 0.5
        if not hit.any(): return
        # the shadow this leaf drops on what lies under it
        sh = np.asarray(im.filter(ImageFilter.GaussianBlur(2.5 * SS)), np.float32) / 255.0
        sub = (slice(y0, y1), slice(x0, x1))
        under = self.alpha[sub] > 0.5
        self.shade[sub] = np.where(under, self.shade[sub] * (1.0 - 0.33 * np.roll(np.roll(sh, 2 * SS, 0), SS, 1)), self.shade[sub])
        # shade inside the leaf: lighter along the midrib side facing the light, darker at the margin, veins, spots
        edge = np.asarray(im.filter(ImageFilter.GaussianBlur(1.6 * SS)), np.float32) / 255.0
        base_l = rng.uniform(0.74, 0.98)
        gx = np.arange(w)[None, :] + x0; gy = np.arange(h)[:, None] + y0
        along = ((gx / SS - base[0]) * ca + (gy / SS - base[1]) * sa) / max(1e-3, length)
        across = ((gx / SS - base[0]) * -sa + (gy / SS - base[1]) * ca) / max(1e-3, length)
        l = base_l * (0.86 + 0.14 * np.clip(along, 0, 1)) * (0.78 + 0.22 * np.clip((edge - 0.5) * 2.4, 0, 1)) * (1.0 + 0.07 * np.sign(across) * (1 if rng.random() < 0.5 else -1))
        vim = Image.new('L', (w, h), 0); vd = ImageDraw.Draw(vim)
        b0 = tr(0, 0.0); tip = tr(0, 0.96)
        vd.line([(b0[0] - x0, b0[1] - y0), (tip[0] - x0, tip[1] - y0)], fill=255, width=max(1, int(1.6 * SS)))
        if veining == 'palmate':
            for a in (44.0, -44.0, 90.0, -90.0):
                e = tr(math.sin(math.radians(a)) * 0.8 * (0.6 if abs(a) > 60 else 0.86), math.cos(math.radians(a)) * 0.8 * (0.6 if abs(a) > 60 else 0.86) + 0.02)
                vd.line([(b0[0] - x0, b0[1] - y0), (e[0] - x0, e[1] - y0)], fill=230, width=max(1, int(1.3 * SS)))
        else:
            for i in range(1, nveins + 1):
                t = i / (nveins + 1.0)
                for s in (-1, 1):
                    a = tr(0, t * 0.92); e = tr(s * 0.36 * math.sin(math.pi * t ** 0.8) ** 0.7, t * 0.92 + 0.14)
                    vd.line([(a[0] - x0, a[1] - y0), (e[0] - x0, e[1] - y0)], fill=150, width=max(1, int(0.9 * SS)))
        veins = np.asarray(vim.filter(ImageFilter.GaussianBlur(0.5 * SS)), np.float32) / 255.0
        l = l * (1.0 - 0.16 * veins) + 0.05 * veins * (veins > 0.9)
        for _ in range(rng.randint(0, 3)):         # autumn spots
            sx, sy = rng.uniform(0.15, 0.85), rng.uniform(-0.25, 0.25)
            c = tr(sy, sx); rr = rng.uniform(1.2, 3.4) * SS
            dd = np.hypot(gx - c[0], gy - c[1])
            l = l * (1.0 - 0.38 * np.clip(1.0 - dd / rr, 0, 1))
        self.order += 1
        self.shade[sub] = np.where(hit, l, self.shade[sub])
        self.tone[sub] = np.where(hit, tone, self.tone[sub])
        self.wood[sub] = np.where(hit, 0.0, self.wood[sub])
        self.alpha[sub] = np.where(hit, 1.0, self.alpha[sub])
        hgt = 0.3 + 0.012 * self.order + 0.16 * np.clip(1.0 - np.abs(across) * 3.0, 0, 1) * (1.0 if rng.random() < 0.6 else -0.6) - 0.1 * veins
        self.height[sub] = np.where(hit, hgt, self.height[sub])

    def finish(self):
        """downsample; bleed the colour channels into the transparent surround so mips do not darken the edges"""
        def down(a): return np.asarray(Image.fromarray(np.clip(a * 255.0, 0, 255).astype(np.uint8)).resize((self.n // SS, self.n // SS), Image.LANCZOS), np.float32) / 255.0
        a = self.alpha
        chans = []
        for c in (self.shade, self.tone, self.wood):
            img = Image.fromarray(np.clip(c * 255.0, 0, 255).astype(np.uint8))
            cur = np.asarray(img, np.float32); filled = a > 0.5
            for _ in range(10):
                grown = np.asarray(Image.fromarray(np.where(filled, cur, 0).astype(np.uint8)).filter(ImageFilter.MaxFilter(5)), np.float32)
                gm = np.asarray(Image.fromarray((filled * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5)), np.float32) > 127
                cur = np.where(filled, cur, grown); filled = gm
            chans.append(down(cur / 255.0))
        return chans[0], chans[1], chans[2], down(a), down(self.height)


def cluster(kind, seed, size_px, n_leaves, style='spray', bare=False):
    """a twig with side shoots and leaves; the twig enters at the bottom middle of the cell"""
    rng = random.Random(seed)
    c = Canvas(CELL)
    root = (CELL / 2, CELL - 4)
    nodes = []          # (point, direction angle, tone seed)
    # main twig: up through the cell with a bend; side shoots alternating
    ang = -math.pi / 2 + rng.uniform(-0.18, 0.18)
    pts = [root]
    L = CELL * (0.84 if style != 'hang' else 0.3)
    steps = 12
    for i in range(steps):
        ang += rng.uniform(-0.11, 0.11)
        if style == 'hang': ang += 0.16 * (1 if i < 4 else 0)
        p = (pts[-1][0] + math.cos(ang) * L / steps, pts[-1][1] + math.sin(ang) * L / steps)
        pts.append((min(max(p[0], 40), CELL - 40), max(p[1], 24)))
    shoots = [pts]
    c.stroke(pts, 5.0, 1.6, 0.42)
    n_shoot = (11 if kind == 'birch' else 9) if style == 'spray' else 5
    for k in range(n_shoot):
        i = int(k * (steps - 2) / max(1, n_shoot - 1)) + 1
        side = 1 if k % 2 else -1
        a = math.atan2(pts[i][1] - pts[i - 1][1], pts[i][0] - pts[i - 1][0]) + side * rng.uniform(0.6, 1.05)
        sl = CELL * rng.uniform(0.3, 0.47) * (1.0 - 0.42 * i / steps)
        sp = [pts[i]]
        for j in range(7):
            a += rng.uniform(-0.12, 0.12) + (-0.07 * side if style != 'hang' else 0.0)
            q = (sp[-1][0] + math.cos(a) * sl / 7, sp[-1][1] + math.sin(a) * sl / 7)
            if not (14 < q[0] < CELL - 14 and 14 < q[1] < CELL - 8): break
            sp.append(q)
        if len(sp) < 3: continue
        c.stroke(sp, 2.6, 1.0, 0.4)
        shoots.append(sp)
        # a second-order shoot off most of them, so the spray is not a fishbone
        if rng.random() < 0.75 and len(sp) > 4:
            j0 = rng.randint(2, len(sp) - 2)
            a2 = math.atan2(sp[j0][1] - sp[j0 - 1][1], sp[j0][0] - sp[j0 - 1][0]) + rng.choice((-1, 1)) * rng.uniform(0.5, 0.9)
            s2 = [sp[j0]]
            for j in range(4):
                a2 += rng.uniform(-0.15, 0.15)
                q = (s2[-1][0] + math.cos(a2) * sl * 0.11, s2[-1][1] + math.sin(a2) * sl * 0.11)
                if not (14 < q[0] < CELL - 14 and 14 < q[1] < CELL - 8): break
                s2.append(q)
            if len(s2) > 2:
                c.stroke(s2, 1.8, 0.9, 0.4); shoots.append(s2)
    if style == 'hang':
        # birch: long thin shoots hanging down from the bough
        for k in range(8):
            i = rng.randint(2, steps)
            a = math.pi / 2 + rng.uniform(-0.2, 0.2)
            sl = CELL * rng.uniform(0.38, 0.66)
            sp = [pts[i]]
            for j in range(9):
                a += rng.uniform(-0.07, 0.07)
                sp.append((sp[-1][0] + math.cos(a) * sl / 9, sp[-1][1] + math.sin(a) * sl / 9))
            sp = [(min(max(x, 8), CELL - 8), min(y, CELL - 10)) for x, y in sp]
            c.stroke(sp, 1.8, 0.9, 0.36)
            shoots.append(sp)
    if bare:
        for sp in list(shoots):
            for j in range(2, len(sp), 2):
                a = math.atan2(sp[j][1] - sp[j - 1][1], sp[j][0] - sp[j - 1][0]) + rng.choice((-1, 1)) * rng.uniform(0.5, 1.0)
                l2 = rng.uniform(18, 42)
                c.stroke([sp[j], (sp[j][0] + math.cos(a) * l2 * 0.5, sp[j][1] + math.sin(a) * l2 * 0.5), (sp[j][0] + math.cos(a + 0.2) * l2, sp[j][1] + math.sin(a + 0.2) * l2)], 1.4, 0.8, 0.36)
        n_leaves = int(n_leaves)
    # leaves along every shoot, alternate, on short stalks, the last ones at the tips
    spots = []
    for si, sp in enumerate(shoots):
        tone0 = rng.random()
        for j in range(1, len(sp)):
            d = math.atan2(sp[j][1] - sp[j - 1][1], sp[j][0] - sp[j - 1][0])
            for s in (-1, 1):
                spots.append((sp[j], d + s * rng.uniform(0.45, 1.1), tone0, si))
        spots.append((sp[-1], math.atan2(sp[-1][1] - sp[-2][1], sp[-1][0] - sp[-2][0]), tone0, si))
    rng.shuffle(spots)
    spots = spots[:n_leaves]
    spots.sort(key=lambda s: -s[0][1])            # lower leaves first, so upper ones overlap them
    for (p, d, tone0, si) in spots:
        ln = size_px * rng.uniform(0.78, 1.15)
        st = ln * rng.uniform(0.12, 0.3)             # the stalk
        if style == 'hang' and rng.random() < 0.7: d = math.pi / 2 + rng.uniform(-0.7, 0.7)
        b = (p[0] + math.cos(d) * st, p[1] + math.sin(d) * st)
        if not (6 < b[0] < CELL - 6 and 6 < b[1] < CELL - 6): continue
        tip = (b[0] + math.cos(d) * ln, b[1] + math.sin(d) * ln)
        if not (4 < tip[0] < CELL - 4 and 4 < tip[1] < CELL - 4):
            # turn a leaf that would leave the cell back inwards instead of dropping it
            d = math.atan2(CELL / 2 - b[1], CELL / 2 - b[0]) + rng.uniform(-0.6, 0.6)
            tip = (b[0] + math.cos(d) * ln, b[1] + math.sin(d) * ln)
            if not (4 < tip[0] < CELL - 4 and 4 < tip[1] < CELL - 4): continue
        c.stroke([p, b], 1.1, 0.9, 0.5)
        tone = min(1.0, max(0.0, tone0 * 0.55 + rng.random() * 0.45))
        c.leaf(rng, kind, b, d + rng.uniform(-0.25, 0.25), ln, tone, curl=rng.choice((0.0, 0.0, 0.0, 0.25, 0.5)))
    return c.finish()


def normals(h, strength):
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * strength
    dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * strength
    n = np.stack([-dx, dy, np.ones_like(h)], -1)        # DirectX-style green (y down in the image)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return np.clip(n * 127.5 + 127.5, 0, 255).astype(np.uint8)


def pack(cells, cols, rows, cell=CELL):
    R = np.zeros((rows * cell, cols * cell, 4), np.float32); Hh = np.zeros((rows * cell, cols * cell), np.float32)
    for i, (shade, tone, wood, alpha, height) in enumerate(cells):
        y, x = (i // cols) * cell, (i % cols) * cell
        R[y:y + cell, x:x + cell, 0] = shade; R[y:y + cell, x:x + cell, 1] = tone; R[y:y + cell, x:x + cell, 2] = wood; R[y:y + cell, x:x + cell, 3] = alpha
        Hh[y:y + cell, x:x + cell] = height
    return R, Hh


def save_rgba(path, a): Image.fromarray(np.clip(a * 255.0 + 0.5, 0, 255).astype(np.uint8), 'RGBA').save(path)


def leaf_atlas():
    spec = [('birch', 36, 96, 'spray'), ('birch', 36, 84, 'spray'), ('birch', 36, 46, 'spray'), ('lime', 46, 64, 'spray'),
            ('maple', 78, 36, 'spray'), ('maple', 72, 40, 'spray'), ('maple', 76, 20, 'spray'), ('lime', 46, 36, 'spray'),
            ('oak', 60, 56, 'spray'), ('oak', 60, 32, 'spray'), ('apple', 50, 48, 'spray'), ('apple', 50, 26, 'spray'),
            ('bush', 50, 52, 'spray'), ('bush', 48, 30, 'spray'), ('birch', 30, 0, 'spray'), ('lime', 40, 0, 'spray')]
    cells = []
    for i, (kind, size, n, style) in enumerate(spec):
        cells.append(cluster(kind, 100 + i * 17, size, n, style, bare=(n == 0)))
        print('  cluster', i, kind, style, n)
    R, Hh = pack(cells, 4, 4)
    save_rgba(os.path.join(OUT, 'T_AL_LeafAtlas.png'), R)
    Image.fromarray(normals(Hh, 5.0), 'RGB').save(os.path.join(OUT, 'T_AL_LeafAtlasN.png'))
    return R


def singles():
    kinds = ['birch', 'lime', 'maple', 'maple', 'oak', 'apple', 'birch', 'oak']
    cells = []
    for i, k in enumerate(kinds):
        rng = random.Random(900 + i)
        c = Canvas(256)
        c.stroke([(20, 128), (52, 128)], 2.2, 1.6, 0.45)
        c.leaf(rng, k, (50, 128), 0.0 + rng.uniform(-0.05, 0.05), 190, rng.random(), curl=0.0 if i < 6 else 0.35)
        cells.append(c.finish())
    R, Hh = pack(cells, 4, 2, 256)
    save_rgba(os.path.join(OUT, 'T_AL_LeafSingles.png'), R)
    Image.fromarray(normals(Hh, 4.0), 'RGB').save(os.path.join(OUT, 'T_AL_LeafSinglesN.png'))


def litter():
    mixes = [('maple', 'lime', 'birch'), ('birch', 'lime', 'apple'), ('oak', 'maple', 'lime'), ('lime', 'birch', 'bush')]
    cells = []
    for i, mix in enumerate(mixes):
        rng = random.Random(500 + i)
        c = Canvas(CELL)
        n = 60 if i < 3 else 26
        for k in range(n):
            # denser toward the middle, ragged at the rim
            r = (rng.random() ** 0.7) * CELL * 0.43; a = rng.uniform(0, 6.283)
            p = (CELL / 2 + math.cos(a) * r, CELL / 2 + math.sin(a) * r)
            kind = rng.choice(mix)
            ln = {'maple': 74, 'lime': 50, 'birch': 40, 'oak': 60, 'apple': 48, 'bush': 46}[kind] * rng.uniform(0.8, 1.15)
            d = rng.uniform(0, 6.283)
            tip = (p[0] + math.cos(d) * ln, p[1] + math.sin(d) * ln)
            if not (8 < tip[0] < CELL - 8 and 8 < tip[1] < CELL - 8): continue
            c.leaf(rng, kind, p, d, ln, rng.random(), curl=rng.choice((0.0, 0.0, 0.2, 0.4)))
        cells.append(c.finish())
    R, Hh = pack(cells, 2, 2)
    save_rgba(os.path.join(OUT, 'T_AL_LeafLitter.png'), R)
    Image.fromarray(normals(Hh, 4.0), 'RGB').save(os.path.join(OUT, 'T_AL_LeafLitterN.png'))


def grass():
    """four tufts side by side: blades from the bottom edge, some dry and bent, seed heads on a few"""
    W, Hh = 1024, 512
    rng = random.Random(77)
    shade = Image.new('L', (W * SS, Hh * SS), 0); dry = Image.new('L', (W * SS, Hh * SS), 0); alpha = Image.new('L', (W * SS, Hh * SS), 0)
    ds, dd, da = ImageDraw.Draw(shade), ImageDraw.Draw(dry), ImageDraw.Draw(alpha)
    for cell in range(4):
        x0 = cell * 256
        n = (90, 70, 110, 55)[cell]
        for i in range(n):
            bx = x0 + 22 + rng.random() * 212
            hgt = Hh * (0.3 + 0.62 * rng.random() ** 1.3) * (1.0, 0.82, 1.0, 0.7)[cell]
            lean = rng.uniform(-0.55, 0.55) * hgt * 0.5
            wd = rng.uniform(2.2, 5.0)
            dryness = min(1.0, max(0.0, rng.gauss((0.35, 0.6, 0.45, 0.8)[cell], 0.28)))
            sh = rng.uniform(0.55, 1.0)
            pts = []
            for k in range(9):
                t = k / 8.0
                x = bx + lean * t * t + (rng.uniform(-3, 3) if k else 0)
                y = Hh - 2 - hgt * t
                pts.append((min(max(x, x0 + 4), x0 + 252), y))
            for k in range(8):
                t = k / 8.0
                w = max(1.0, wd * (1.0 - t) ** 0.8 * SS)
                a, b = pts[k], pts[k + 1]
                for d, v in ((ds, int(255 * sh * (0.55 + 0.45 * t))), (dd, int(255 * dryness)), (da, 255)):
                    d.line([(a[0] * SS, a[1] * SS), (b[0] * SS, b[1] * SS)], fill=v, width=int(round(w)))
            if rng.random() < 0.12 and hgt > Hh * 0.55:
                tip = pts[-1]
                for k in range(7):
                    y = tip[1] + k * 5; r = 3.5 - abs(k - 2) * 0.5
                    for d, v in ((ds, 200), (dd, 255), (da, 255)): d.ellipse([(tip[0] - r) * SS, (y - 3) * SS, (tip[0] + r) * SS, (y + 3) * SS], fill=v)
    out = np.zeros((Hh, W, 4), np.float32)
    al = np.asarray(alpha.resize((W, Hh), Image.LANCZOS), np.float32) / 255.0
    for ch, im in ((0, shade), (1, dry)):
        cur = im
        for _ in range(8): cur = Image.composite(cur, cur.filter(ImageFilter.MaxFilter(5)), alpha)
        out[..., ch] = np.asarray(cur.resize((W, Hh), Image.LANCZOS), np.float32) / 255.0
    out[..., 2] = 0.0; out[..., 3] = al
    save_rgba(os.path.join(OUT, 'T_AL_GrassAtlas.png'), out)


def noise2(n, period, seed):
    rs = np.random.RandomState(seed)
    g = rs.rand(period + 1, period + 1); g[-1, :] = g[0, :]; g[:, -1] = g[:, 0]
    x = np.linspace(0, period, n, endpoint=False); xi = x.astype(int); xf = x - xi; xf = xf * xf * (3 - 2 * xf)
    a = g[np.ix_(xi, xi)]; b = g[np.ix_(xi, xi + 1)]; c2 = g[np.ix_(xi + 1, xi)]; d = g[np.ix_(xi + 1, xi + 1)]
    return (a * (1 - xf[None, :]) + b * xf[None, :]) * (1 - xf[:, None]) + (c2 * (1 - xf[None, :]) + d * xf[None, :]) * xf[:, None]


def fbm(n, seed, octaves=5, base=4):
    out = np.zeros((n, n)); amp = 0.5; tot = 0
    for o in range(octaves):
        out += noise2(n, base << o, seed + o * 13) * amp; tot += amp; amp *= 0.5
    return out / tot


def birch_bark():
    n = 1024
    rng = random.Random(41)
    base = 0.9 - 0.1 * fbm(n, 3, 5, 2) - 0.05 * fbm(n, 9, 4, 16)
    col = np.stack([base, base * 0.985, base * 0.95], -1)
    hgt = fbm(n, 5, 4, 8) * 0.15
    im = Image.new('L', (n, n), 0); d = ImageDraw.Draw(im)
    for i in range(240):                                   # lenticels: short dark horizontal dashes
        x, y = rng.uniform(0, n), rng.uniform(0, n); l = rng.uniform(8, 60); w = rng.uniform(1.5, 4.5)
        for ox in (-n, 0, n): d.line([(x + ox, y), (x + l + ox, y + rng.uniform(-2, 2))], fill=rng.randint(150, 255), width=int(w))
    for i in range(16):                                    # black triangular scars under old branches
        x, y = rng.uniform(0, n), rng.uniform(0, n); s = rng.uniform(26, 70)
        for ox in (-n, 0, n):
            d.polygon([(x + ox - s, y + s * 0.7), (x + ox, y - s * 0.6), (x + ox + s, y + s * 0.7), (x + ox, y + s * 0.2)], fill=255)
            d.ellipse([x + ox - s * 0.35, y - s * 0.15, x + ox + s * 0.35, y + s * 0.5], fill=110)
    dark = np.asarray(im.filter(ImageFilter.GaussianBlur(1.2)), np.float32) / 255.0
    col = col * (1.0 - 0.9 * dark[..., None]) + np.array([0.06, 0.055, 0.05]) * dark[..., None]
    peel = (fbm(n, 21, 4, 3) > 0.6).astype(np.float32)   # peeling papery patches, slightly pinkish
    col = col * (1.0 - 0.1 * peel[..., None]) + np.array([0.03, 0.01, 0.0]) * peel[..., None]
    Image.fromarray(np.clip(col * 255, 0, 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, 'T_AL_BirchBark.png'))
    Image.fromarray(normals((hgt - dark * 0.25 + peel * 0.05).astype(np.float32), 3.0), 'RGB').save(os.path.join(OUT, 'T_AL_BirchBarkN.png'))


def gold_scale():
    """gilded dome sheets laid in diamonds: height for the normal map, R seam mask"""
    n = 512; k = 8
    y, x = np.mgrid[0:n, 0:n].astype(np.float32) / n
    u = (x + y) * k; v = (x - y) * k
    fu, fv = np.abs((u % 1.0) - 0.5), np.abs((v % 1.0) - 0.5)
    d = np.minimum(0.5 - fu, 0.5 - fv)                       # distance to the nearest seam
    h = np.clip(d * 6.0, 0, 1) ** 0.6 * 0.6 + 0.4 * (0.5 - np.maximum(fu, fv))
    seam = 1.0 - np.clip(d * 26.0, 0, 1)
    tone = 0.92 + 0.08 * fbm(n, 61, 3, 8)
    Image.fromarray(np.clip(np.stack([tone * (1 - 0.35 * seam), tone * (1 - 0.35 * seam), tone * (1 - 0.35 * seam)], -1) * 255, 0, 255).astype(np.uint8), 'RGB').save(os.path.join(OUT, 'T_AL_GoldScale.png'))
    Image.fromarray(normals(h.astype(np.float32), 6.0), 'RGB').save(os.path.join(OUT, 'T_AL_GoldScaleN.png'))


def poly_sheet():
    n = 512
    y, x = np.mgrid[0:n, 0:n].astype(np.float32) / n
    rib = 0.5 + 0.5 * np.cos(x * 2 * math.pi * 16)            # the cells of twin-wall sheet
    rib = np.clip(rib * 1.6 - 0.3, 0, 1)
    dirt = np.clip(fbm(n, 71, 5, 3) * 1.3 - 0.25 + (y ** 3) * 0.9, 0, 1)   # heavier toward the bottom (v = 1)
    streak = np.clip(noise2(n, 64, 73)[None, :, 0].repeat(n, 0) if False else np.tile(noise2(n, 48, 73)[0:1, :], (n, 1)), 0, 1)
    shade = 0.82 + 0.18 * rib - 0.08 * streak
    out = np.stack([shade, dirt, streak, np.ones_like(shade)], -1)
    save_rgba(os.path.join(OUT, 'T_AL_Poly.png'), out)
    Image.fromarray(normals((rib * 0.5).astype(np.float32), 3.0), 'RGB').save(os.path.join(OUT, 'T_AL_PolyN.png'))


def wire_mesh():
    n = 256
    im = Image.new('L', (n * SS, n * SS), 0); d = ImageDraw.Draw(im)
    for i in range(5):                                         # 5 cm x 20 cm cells: verticals every 51 px, three horizontals
        x = (i * 51 + 25) * SS
        d.line([(x, 0), (x, n * SS)], fill=255, width=4 * SS)
    for z in (20, 128, 236):
        d.line([(0, z * SS), (n * SS, z * SS)], fill=255, width=5 * SS)
    a = np.asarray(im.resize((n, n), Image.LANCZOS), np.float32) / 255.0
    out = np.stack([np.full_like(a, 0.8), np.full_like(a, 0.8), np.full_like(a, 0.8), a], -1)
    save_rgba(os.path.join(OUT, 'T_AL_Mesh.png'), out)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    R = leaf_atlas(); singles(); litter(); grass(); birch_bark(); gold_scale(); poly_sheet(); wire_mesh()
    print('textures in', OUT)
    if len(sys.argv) > 1 and sys.argv[1] == 'preview':
        # what the material makes of the atlas: tone id -> an autumn colour, on a dark ground
        def ramp(t):
            keys = [(0.0, (0.2, 0.32, 0.07)), (0.3, (0.5, 0.52, 0.09)), (0.5, (0.86, 0.66, 0.1)), (0.7, (0.88, 0.4, 0.07)), (0.88, (0.62, 0.17, 0.06)), (1.0, (0.33, 0.19, 0.09))]
            out = np.zeros(t.shape + (3,), np.float32)
            for (t0, c0), (t1, c1) in zip(keys[:-1], keys[1:]):
                k = np.clip((t - t0) / (t1 - t0), 0, 1)[..., None]
                sel = ((t >= t0) & (t <= t1))[..., None]
                out = np.where(sel, np.array(c0) * (1 - k) + np.array(c1) * k, out)
            return out
        for name, lo, hi in (('yellow', 0.3, 0.62), ('mixed', 0.15, 0.95)):
            col = ramp(lo + (hi - lo) * R[..., 1]) * R[..., 0:1] * 1.25
            col = np.where(R[..., 2:3] > 0.5, np.array([0.3, 0.23, 0.17]) * R[..., 0:1] * 1.6, col)
            a = R[..., 3:4]
            img = col * a + np.array([0.12, 0.14, 0.17]) * (1 - a)
            Image.fromarray(np.clip(img ** (1 / 2.2) * 255, 0, 255).astype(np.uint8), 'RGB').resize((1024, 1024), Image.LANCZOS).save(os.path.join(OUT, 'preview_atlas_%s.png' % name))
