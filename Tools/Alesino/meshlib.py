"""Small mesh toolkit for the Alesino generators (plain Python + numpy).

A Mesh holds vertices (position cm, normal, uv0, uv1, colour 0..1 rgba) and triangles grouped by material slot.
Unreal conventions: X forward, Y right, Z up, centimetres, left-handed; front faces are clockwise seen from outside,
so quads are given counter-clockwise *as seen from the front* in a right-handed sense and flipped on write
(Mesh.tri / quad take corners counter-clockwise seen from the side the normal points to).

write_rdm() packs several meshes (with LODs and simple collision boxes) into one file for rd.AlesinoImport:

  'RDM2' u32 mesh_count
  per mesh: str name, u32 flags, u8 lod_count, u8 slot_count, [str slot]*, u8 box_count, [6f centre+half extent]*
            per lod: f32 screen_size, u32 vert_count, u32 tri_count,
                     verts [3f pos 3f normal 2f uv0 2f uv1 4B colour], tris [3 u32, u8 slot]
  str = u16 length + utf-8

preview() rasterises a mesh to a PNG (orthographic, flat lit) so shapes can be checked without Unreal.
"""
import math, struct
import numpy as np

F_COLLIDE_BOX = 1      # one box from the bounds (when no boxes are listed)
F_COLLIDE_COMPLEX = 2  # use the render triangles as collision
F_NO_COLLISION = 4
F_TWO_SIDED_DF = 8     # thin geometry: two-sided distance field
F_NO_DF = 16           # leaf cards and wires: keep out of the distance field


def v3(x, y, z): return np.array([x, y, z], dtype=np.float64)


def nrm(v):
    v = np.asarray(v, dtype=np.float64)
    l = np.linalg.norm(v)
    return v / l if l > 1e-12 else v


def rot_z(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], dtype=np.float64)


def rot_x(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], dtype=np.float64)


def rot_y(deg):
    a = math.radians(deg); c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], dtype=np.float64)


def frame(axis, up=(0, 0, 1)):
    """orthonormal frame whose third column is `axis`"""
    z = nrm(axis)
    u = np.asarray(up, dtype=np.float64)
    if abs(np.dot(z, u)) > 0.97: u = np.array([1.0, 0.0, 0.0])
    x = nrm(np.cross(u, z)); y = np.cross(z, x)
    return np.stack([x, y, z], axis=1)


class Mesh:
    def __init__(self, name, slots=('main',)):
        self.name = name
        self.slots = list(slots)
        self.P, self.N, self.UV, self.UV1, self.C = [], [], [], [], []
        self.T = []            # (a, b, c, slot)
        self.boxes = []        # (cx, cy, cz, hx, hy, hz)
        self.flags = 0
        self.lods = []         # [(screen_size, Mesh)] further LODs
        self.screen = 1.0

    def slot(self, name):
        if name not in self.slots: self.slots.append(name)
        return self.slots.index(name)

    def vert(self, p, n, uv=(0, 0), col=(1, 1, 1, 1), uv1=(0, 0)):
        self.P.append((float(p[0]), float(p[1]), float(p[2])))
        self.N.append((float(n[0]), float(n[1]), float(n[2])))
        self.UV.append((float(uv[0]), float(uv[1]))); self.UV1.append((float(uv1[0]), float(uv1[1])))
        self.C.append(tuple(float(c) for c in col))
        return len(self.P) - 1

    def tri(self, a, b, c, slot=0):
        self.T.append((a, b, c, slot if isinstance(slot, int) else self.slot(slot)))

    def quad_idx(self, a, b, c, d, slot=0):
        self.tri(a, b, c, slot); self.tri(a, c, d, slot)

    def quad(self, p0, p1, p2, p3, slot=0, uv=((0, 0), (1, 0), (1, 1), (0, 1)), col=(1, 1, 1, 1), n=None, cols=None, two=False):
        """corners counter-clockwise seen from the front (the side the normal points to)"""
        p = [np.asarray(q, dtype=np.float64) for q in (p0, p1, p2, p3)]
        if n is None: n = nrm(np.cross(p[1] - p[0], p[3] - p[0]))
        ns = n if isinstance(n, (list, tuple)) and len(n) == 4 and hasattr(n[0], '__len__') else [n] * 4
        ids = [self.vert(p[i], ns[i], uv[i], cols[i] if cols else col) for i in range(4)]
        self.quad_idx(ids[0], ids[1], ids[2], ids[3], slot)
        if two:
            ids2 = [self.vert(p[i], -np.asarray(ns[i]), uv[i], cols[i] if cols else col) for i in range(4)]
            self.quad_idx(ids2[0], ids2[3], ids2[2], ids2[1], slot)
        return ids

    def poly(self, pts, slot=0, col=(1, 1, 1, 1), uvs=None, n=None):
        """a convex polygon, counter-clockwise seen from the front"""
        p = [np.asarray(q, dtype=np.float64) for q in pts]
        if n is None: n = nrm(np.cross(p[1] - p[0], p[-1] - p[0]))
        ids = [self.vert(q, n, uvs[i] if uvs else (0, 0), col) for i, q in enumerate(p)]
        for i in range(1, len(ids) - 1): self.tri(ids[0], ids[i], ids[i + 1], slot)

    def box(self, lo, hi, slot=0, col=(1, 1, 1, 1), faces='xXyYzZ', slots=None, uvscale=None):
        """axis-aligned box; faces: x = -X side, X = +X side ...; slots: dict face -> slot"""
        x0, y0, z0 = lo; x1, y1, z1 = hi
        F = {
            'X': ((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)),
            'x': ((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)),
            'Y': ((x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)),
            'y': ((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)),
            'Z': ((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)),
            'z': ((x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)),
        }
        for f in faces:
            q = F[f]
            s = (slots or {}).get(f, slot)
            if uvscale:
                a = np.asarray(q[0]); du = np.linalg.norm(np.asarray(q[1]) - a) * uvscale; dv = np.linalg.norm(np.asarray(q[3]) - a) * uvscale
                uv = ((0, 0), (du, 0), (du, dv), (0, dv))
            else: uv = ((0, 0), (1, 0), (1, 1), (0, 1))
            self.quad(*q, slot=s, col=col, uv=uv)

    def tube(self, pts, radii, sides=8, slot=0, col0=(1, 1, 1, 1), col1=None, vscale=0.01, uscale=1.0, cap=True, cols=None):
        """a tube through pts with a radius per point; uv v runs along it in metres * vscale * 100"""
        rings = []
        dist = 0.0
        prev_x = None
        for i, p in enumerate(pts):
            p = np.asarray(p, dtype=np.float64)
            a = np.asarray(pts[max(i - 1, 0)], dtype=np.float64); b = np.asarray(pts[min(i + 1, len(pts) - 1)], dtype=np.float64)
            tz = nrm(b - a)
            if prev_x is None:
                fr = frame(tz); sx = fr[:, 0]
            else:
                sx = nrm(prev_x - tz * np.dot(prev_x, tz))
            sy = np.cross(tz, sx); prev_x = sx
            if i: dist += np.linalg.norm(p - np.asarray(pts[i - 1], dtype=np.float64))
            t = i / max(1, len(pts) - 1)
            col = cols[i] if cols else (col0 if col1 is None else tuple(col0[k] + (col1[k] - col0[k]) * t for k in range(4)))
            ring = []
            for k in range(sides + 1):
                an = 2 * math.pi * k / sides
                d = sx * math.cos(an) + sy * math.sin(an)
                ring.append(self.vert(p + d * radii[i], d, (k / sides * uscale, dist * vscale), col))
            rings.append(ring)
        for i in range(len(rings) - 1):
            for k in range(sides):
                self.quad_idx(rings[i][k], rings[i][k + 1], rings[i + 1][k + 1], rings[i + 1][k], slot)
        if cap and radii[-1] > 0.6:
            p = np.asarray(pts[-1], dtype=np.float64); tz = nrm(p - np.asarray(pts[-2], dtype=np.float64))
            c = self.vert(p, tz, (0.5, 0.5), cols[-1] if cols else (col1 or col0))
            for k in range(sides): self.tri(rings[-1][k], rings[-1][k + 1], c, slot)
        return rings

    def lathe(self, profile, sides=16, slot=0, col=(1, 1, 1, 1), centre=(0, 0, 0), vscale=0.01, uwraps=1.0, arc=360.0, a0=0.0, flip=False):
        """revolve (radius, z) pairs about Z; smooth normals from the profile"""
        cx, cy, cz = centre
        rings = []
        dist = 0.0
        for i, (r, z) in enumerate(profile):
            r0, z0 = profile[max(i - 1, 0)]; r1, z1 = profile[min(i + 1, len(profile) - 1)]
            dr, dz = r1 - r0, z1 - z0
            l = math.hypot(dr, dz) or 1.0
            nr, nz = dz / l, -dr / l
            if i: dist += math.hypot(r - profile[i - 1][0], z - profile[i - 1][1])
            ring = []
            for k in range(sides + 1):
                an = math.radians(a0 + arc * k / sides)
                c, s = math.cos(an), math.sin(an)
                n = (c * nr, s * nr, nz)
                if flip: n = (-n[0], -n[1], -n[2])
                ring.append(self.vert((cx + c * r, cy + s * r, cz + z), n, (k / sides * uwraps, dist * vscale), col))
            rings.append(ring)
        for i in range(len(rings) - 1):
            for k in range(sides):
                if flip: self.quad_idx(rings[i][k], rings[i + 1][k], rings[i + 1][k + 1], rings[i][k + 1], slot)
                else: self.quad_idx(rings[i][k], rings[i][k + 1], rings[i + 1][k + 1], rings[i + 1][k], slot)
        return rings

    def extrude(self, outline, x0, x1, slot=0, col=(1, 1, 1, 1), caps=True, cap_slot=None, uvscale=0.01):
        """extrude a closed 2D outline given in (y, z), counter-clockwise seen from +X, along X from x0 to x1.
        Sides get flat normals; caps are fan-triangulated (the outline must be star-shaped about its centroid)."""
        n = len(outline)
        cy = sum(p[0] for p in outline) / n; cz = sum(p[1] for p in outline) / n
        for i in range(n):
            a = outline[i]; b = outline[(i + 1) % n]
            l = math.hypot(b[0] - a[0], b[1] - a[1])
            self.quad((x1, a[0], a[1]), (x1, b[0], b[1]), (x0, b[0], b[1]), (x0, a[0], a[1]), slot=slot, col=col,
                      uv=((0, 0), (l * uvscale, 0), (l * uvscale, abs(x1 - x0) * uvscale), (0, abs(x1 - x0) * uvscale)))
        if caps:
            s = slot if cap_slot is None else cap_slot
            for x, nx in ((x1, 1.0), (x0, -1.0)):
                c = self.vert((x, cy, cz), (nx, 0, 0), (cy * uvscale, cz * uvscale), col)
                ids = [self.vert((x, p[0], p[1]), (nx, 0, 0), (p[0] * uvscale, p[1] * uvscale), col) for p in outline]
                for i in range(n):
                    if nx > 0: self.tri(c, ids[i], ids[(i + 1) % n], s)
                    else: self.tri(c, ids[(i + 1) % n], ids[i], s)

    # ---- whole-mesh operations
    def transform(self, R=None, t=(0, 0, 0), s=1.0, start=0):
        R = np.eye(3) if R is None else R
        sc = np.asarray(s if hasattr(s, '__len__') else (s, s, s), dtype=np.float64)
        for i in range(start, len(self.P)):
            p = R @ (np.asarray(self.P[i]) * sc) + np.asarray(t, dtype=np.float64)
            n = R @ (np.asarray(self.N[i]) / np.where(sc == 0, 1, sc))
            self.P[i] = tuple(p); self.N[i] = tuple(nrm(n))
        return self

    def add(self, other, R=None, t=(0, 0, 0), s=1.0, slot_map=None):
        base = len(self.P)
        m = {i: self.slot((slot_map or {}).get(n, n)) for i, n in enumerate(other.slots)}
        self.P += other.P; self.N += other.N; self.UV += other.UV; self.UV1 += other.UV1; self.C += other.C
        self.T += [(a + base, b + base, c + base, m[sl]) for a, b, c, sl in other.T]
        if R is not None or tuple(t) != (0, 0, 0) or s != 1.0: self.transform(R, t, s, base)
        return self

    def bounds(self):
        a = np.asarray(self.P)
        return a.min(axis=0), a.max(axis=0)

    def fit_unit(self):
        """scale the mesh so its bounds fill the 100 uu cube centred on the origin (the engine cube's box)"""
        lo, hi = self.bounds()
        c = (lo + hi) / 2; e = np.maximum(hi - lo, 1e-6)
        self.transform(t=-c)
        self.transform(s=100.0 / e)
        return self

    def tris(self): return len(self.T)


def _str(s):
    b = s.encode('utf-8')
    return struct.pack('<H', len(b)) + b


def write_rdm(path, meshes):
    out = bytearray(b'RDM2' + struct.pack('<I', len(meshes)))
    for m in meshes:
        lods = [(m.screen, m)] + m.lods
        slots = list(m.slots)
        for _, l in lods[1:]:
            for s in l.slots:
                if s not in slots: slots.append(s)
        out += _str(m.name) + struct.pack('<IBB', m.flags, len(lods), len(slots))
        for s in slots: out += _str(s)
        out += struct.pack('<B', len(m.boxes))
        for b in m.boxes: out += struct.pack('<6f', *b)
        for screen, l in lods:
            out += struct.pack('<fII', screen, len(l.P), len(l.T))
            P = np.asarray(l.P, dtype='<f4'); N = np.asarray(l.N, dtype='<f4'); U = np.asarray(l.UV, dtype='<f4'); U1 = np.asarray(l.UV1, dtype='<f4')
            C = np.clip(np.asarray(l.C, dtype=np.float64) * 255.0 + 0.5, 0, 255).astype(np.uint8)
            rec = np.zeros(len(l.P), dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('u', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4)])
            rec['p'] = P; rec['n'] = N; rec['u'] = U; rec['u1'] = U1; rec['c'] = C
            out += rec.tobytes()
            tr = np.zeros(len(l.T), dtype=[('i', '<u4', 3), ('s', 'u1')])
            tr['i'] = [(a, b, c) for a, b, c, _ in l.T]
            tr['s'] = [slots.index(l.slots[s]) for _, _, _, s in l.T]
            out += tr.tobytes()
    with open(path, 'wb') as f: f.write(out)
    return len(out)


# ------------------------------------------------------------------ offline preview

def preview(meshes, path, size=900, yaw=35.0, pitch=22.0, palette=None, bg=(46, 52, 60), scale=None, cull=False):
    """orthographic flat-lit render of one or several meshes; colour per slot name from `palette`"""
    from PIL import Image
    if isinstance(meshes, Mesh): meshes = [meshes]
    palette = palette or {}
    default = [(200, 190, 170), (150, 90, 70), (90, 120, 160), (230, 230, 225), (70, 110, 60), (220, 180, 60), (120, 120, 125), (60, 60, 66)]
    R = rot_x(-(90.0 - pitch)) @ rot_z(-yaw - 90.0)        # world -> view: x right, y up (after flip), z toward the eye
    allP = np.concatenate([np.asarray(m.P) for m in meshes]) @ R.T
    lo, hi = allP.min(axis=0), allP.max(axis=0)
    ext = max(hi[0] - lo[0], hi[1] - lo[1]) * 1.06
    k = (size / ext) if scale is None else scale
    cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
    img = np.zeros((size, size, 3), dtype=np.float32); img[:] = bg
    zb = np.full((size, size), -1e18, dtype=np.float64)
    light = nrm(np.array([-0.45, 0.35, 0.82])) @ R.T
    for m in meshes:
        P = np.asarray(m.P) @ R.T
        N = np.asarray(m.N) @ R.T
        X = (P[:, 0] - cx) * k + size / 2; Y = size / 2 - (P[:, 1] - cy) * k; Z = P[:, 2]
        for a, b, c, s in m.T:
            x0, y0, x1, y1, x2, y2 = X[a], Y[a], X[b], Y[b], X[c], Y[c]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-6: continue
            if cull and area > 0: continue
            n = nrm(N[a] + N[b] + N[c])
            if n[2] < 0: n = -n
            sh = 0.34 + 0.66 * max(0.0, float(np.dot(n, light)))
            name = m.slots[s]
            col = np.array(palette.get(name, default[s % len(default)]), dtype=np.float32) * sh
            xa, xb = int(max(0, math.floor(min(x0, x1, x2)))), int(min(size - 1, math.ceil(max(x0, x1, x2))))
            ya, yb = int(max(0, math.floor(min(y0, y1, y2)))), int(min(size - 1, math.ceil(max(y0, y1, y2))))
            if xa > xb or ya > yb: continue
            xs = np.arange(xa, xb + 1) + 0.5; ys = np.arange(ya, yb + 1) + 0.5
            gx, gy = np.meshgrid(xs, ys)
            w0 = ((x1 - gx) * (y2 - gy) - (x2 - gx) * (y1 - gy)) / area
            w1 = ((x2 - gx) * (y0 - gy) - (x0 - gx) * (y2 - gy)) / area
            w2 = 1.0 - w0 - w1
            inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            if not inside.any(): continue
            z = w0 * Z[a] + w1 * Z[b] + w2 * Z[c]
            sub = zb[ya:yb + 1, xa:xb + 1]
            hit = inside & (z > sub)
            sub[hit] = z[hit]
            img[ya:yb + 1, xa:xb + 1][hit] = col
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(path)
