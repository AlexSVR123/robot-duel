"""Sunshine City: Afterlight - the landmark and the skyline (generated).

SM_SC_HeliosTower   the garden tower that killed itself: 36 x 36 m, 44 floors, a hanging garden every eighth floor
                    and a bronze halo over its roof. The gardens' wet earth and the trees that outgrew them
                    overloaded the corner bays; the corner came away from the top down, deeper the higher you look.
                    What is left shows the building in section: the floor plates broken off between columns that
                    still stand, some plates hanging by their bars, the core's doors opening on air, the garden
                    floors spilling earth. The wounded corner is +X +Y; turn the tower so that it faces the map.
SM_SC_HeliosGreen   what grows on it: curtains of vine from the garden floors and the wound (foliage cards).
SM_SC_HeliosRubble  the fallen corner at its foot.
SM_SC_FarBlockA..E  background blocks in the same language (fins, slab bands, gardens), each with its own wound.

  python -I Tools/City/city_tower.py [preview]
"""
import math, random, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from citylib import *

BAY, FH = 400.0, 360.0


def build_block(m, lod, NX, NY, NF, present, seed, core=None, belt=8, col_step=3, detail=True, podium=0.0, fin=34.0):
    """a framed block NX x NY bays and NF floors. present(i, j, f) says which cells of the frame still stand."""
    rng = random.Random(seed)
    hx, hy = NX * BAY / 2, NY * BAY / 2
    def X(i): return -hx + i * BAY
    def Y(j): return -hy + j * BAY
    def Z(f): return podium + f * FH
    P = [[[bool(present(i, j, f)) for f in range(NF)] for j in range(NY)] for i in range(NX)]
    def has(i, j, f): return 0 <= i < NX and 0 <= j < NY and 0 <= f < NF and P[i][j][f]
    def near_void(i, j, f, r=1):
        for di in range(-r, r + 1):
            for dj in range(-r, r + 1):
                ii, jj = i + di, j + dj
                if 0 <= ii < NX and 0 <= jj < NY and not P[ii][jj][f]: return True
        return False
    panel, conc, deep = W0, shade(0.9, 0.5, 0.4), shade(0.35, 0.5, 0.3)

    # ---- the skin: per side, per bay column, runs of floors
    sides = (('X', lambda k: (NX - 1, k), NY), ('x', lambda k: (0, k), NY), ('Y', lambda k: (k, NY - 1), NX), ('y', lambda k: (k, 0), NX))
    for (sd, cell, n) in sides:
        def pt(a, depth, z):
            # a = position along the side (cm from its start), depth = how far out of the face
            if sd == 'X': return (hx + depth, -hy + a, z)
            if sd == 'x': return (-hx - depth, -hy + a, z)
            if sd == 'Y': return (-hx + a, hy + depth, z)
            return (-hx + a, -hy - depth, z)
        out = {'X': (1, 0, 0), 'x': (-1, 0, 0), 'Y': (0, 1, 0), 'y': (0, -1, 0)}[sd]
        def runs(test):
            r, f = [], 0
            while f < NF:
                if test(f):
                    g = f
                    while g < NF and test(g): g += 1
                    r.append((f, g)); f = g
                else: f += 1
            return r
        for k in range(n):
            i, j = cell(k)
            # glass (and the open garden floors): one tall quad per run, the gardens as a dark recess
            for (f0, f1) in runs(lambda f: P[i][j][f]):
                segs, f = [], f0
                while f < f1:
                    g = f
                    garden = belt and (f % belt == belt - 1)
                    while g < f1 and (bool(belt and (g % belt == belt - 1)) == bool(garden)): g += 1
                    segs.append((f, g, garden)); f = g
                for (a, b, garden) in segs:
                    y0, y1 = k * BAY + fin / 2, (k + 1) * BAY - fin / 2
                    if garden:
                        d = -160.0
                        pg(m, [pt(y0, d, Z(a)), pt(y1, d, Z(a)), pt(y1, d, Z(b)), pt(y0, d, Z(b))], DARK, deep, out)
                        pg(m, [pt(y0, 0, Z(a) + 4), pt(y1, 0, Z(a) + 4), pt(y1, d, Z(a) + 4), pt(y0, d, Z(a) + 4)], SOIL, shade(0.8, 0.4, 0.9), (0, 0, 1))
                        if lod == 0 and detail:
                            pg(m, [pt(y0, 2, Z(a)), pt(y1, 2, Z(a)), pt(y1, 2, Z(a) + 95), pt(y0, 2, Z(a) + 95)], CONC, conc, out)
                    else:
                        # (seen from inside the wound too: the far side of a gutted floor is its glass)
                        open_in = any(near_void(i, j, ff, 2) for ff in range(a, b))
                        # some panes are out (a dark hole): few on a whole face, many round the wound. The rest are
                        # streaked from the garden floor above them, where its drains have overflowed for decades.
                        def pane_out(ff):
                            hsh = ((i * 73856093) ^ (j * 19349663) ^ (ff * 83492791) ^ (seed * 2654435761)) & 0xffff
                            return (hsh / 65535.0) < (0.3 if near_void(i, j, ff, 3) else 0.04)
                        under_garden = bool(belt) and b < NF and (b % belt) == belt - 1
                        ff = a
                        while ff < b:
                            g2, st = ff, pane_out(ff)
                            while g2 < b and pane_out(g2) == st: g2 += 1
                            if st:
                                pg(m, [pt(y0, -8, Z(ff)), pt(y1, -8, Z(ff)), pt(y1, -8, Z(g2)), pt(y0, -8, Z(g2))], DARK, deep, out)
                            else:
                                def tone(fz):
                                    s = (1.0 - (b - fz) / 3.0) if under_garden else 0.0
                                    s = max(0.0, min(1.0, s))
                                    return shade(0.9, 0.35 + 0.5 * s, 0.1 + 0.7 * s)
                                pg(m, [pt(y0, 0, Z(ff)), pt(y1, 0, Z(ff)), pt(y1, 0, Z(g2)), pt(y0, 0, Z(g2))], GLASS, [tone(ff), tone(ff), tone(g2), tone(g2)], out, two=open_in)
                            ff = g2
            # the fin on this bay's left grid line (and on the last bay's right one)
            for edge in ((k,) if k < n - 1 else (k, k + 1)):
                def alive(f, e=edge):
                    a = cell(e - 1) if e > 0 else None; b = cell(e) if e < n else None
                    return (a is not None and P[a[0]][a[1]][f]) or (b is not None and P[b[0]][b[1]][f])
                for (r0, r1) in runs(alive):
                    # cut the fin at the garden floors: under each one it is stained for two storeys
                    cuts = [r0] + [g for g in range(r0 + 1, r1) if belt and ((g % belt) == belt - 1 or (g % belt) == (belt - 3) % belt)] + [r1] if lod < 2 else [r0, r1]
                    for ci in range(len(cuts) - 1):
                        f0, f1 = cuts[ci], cuts[ci + 1]
                        stained = bool(belt) and f1 < NF and (f1 % belt) == belt - 1
                        cb, ct = panel, (shade(1.0, 0.6, 0.65) if stained else panel)
                        a0, a1 = edge * BAY - fin / 2, edge * BAY + fin / 2
                        p = [pt(a0, 0, Z(f0)), pt(a1, 0, Z(f0)), pt(a1, 0, Z(f1)), pt(a0, 0, Z(f1))]
                        q = [pt(a0, 42, Z(f0)), pt(a1, 42, Z(f0)), pt(a1, 42, Z(f1)), pt(a0, 42, Z(f1))]
                        pg(m, q, PANEL, [cb, cb, ct, ct], out)
                        if lod < 2:
                            side_a = tuple(np.array(pt(a0, 0, 0)) - np.array(pt(a1, 0, 0)))
                            pg(m, [p[0], q[0], q[3], p[3]], PANEL, [cb, cb, ct, ct], side_a)
                            pg(m, [p[1], q[1], q[2], p[2]], PANEL, [cb, cb, ct, ct], tuple(-np.array(side_a)))
                            if f1 == r1: pg(m, [p[3], p[2], q[2], q[3]], PANEL, panel, (0, 0, 1))
        # slab bands: per floor, runs of bays that stand
        if lod < 2:
            for f in range(NF):
                k = 0
                while k < n:
                    i, j = cell(k)
                    if P[i][j][f]:
                        g = k
                        while g < n and P[cell(g)[0]][cell(g)[1]][f]: g += 1
                        a0, a1 = k * BAY, g * BAY
                        z0, z1 = Z(f) - 16, Z(f) + 22
                        gard = bool(belt) and (f % belt) == belt - 1
                        pg(m, [pt(a0, 14, z0), pt(a1, 14, z0), pt(a1, 14, z1), pt(a0, 14, z1)], CONC, shade(0.9, 0.75, 0.9) if gard else conc, out)
                        pg(m, [pt(a0, 0, z1), pt(a1, 0, z1), pt(a1, 14, z1), pt(a0, 14, z1)], CONC, conc, (0, 0, 1))
                        if lod == 0: pg(m, [pt(a0, 0, z0), pt(a1, 0, z0), pt(a1, 14, z0), pt(a0, 14, z0)], CONC, shade(0.6, 0.6), (0, 0, -1))
                        k = g
                    else: k += 1

    # ---- the frame where it shows: floor plates, columns, partitions, hanging plates
    for f in range(NF):
        z = Z(f)
        for j in range(NY):
            i = 0
            while i < NX:
                if P[i][j][f] and near_void(i, j, f, 2):
                    g = i
                    while g < NX and P[g][j][f] and near_void(g, j, f, 2): g += 1
                    pbox(m, (X(i), Y(j), z - 30), (X(g), Y(j + 1), z), CONC, conc, 'xXyYz' if lod < 2 else 'xXyY', cols={'z': deep})
                    pg(m, [(X(i), Y(j), z), (X(g), Y(j), z), (X(g), Y(j + 1), z), (X(i), Y(j + 1), z)], FLOOR, shade(0.8, 0.5, 0.5), (0, 0, 1))
                    i = g
                else: i += 1
        # the liner: where the gutted rim of a floor meets the part of it nobody can see into, a dark wall closes the view
        for i in range(NX):
            for j in range(NY):
                if not (P[i][j][f] and near_void(i, j, f, 2)): continue
                for (di, dj) in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                    ii, jj = i + di, j + dj
                    if not (0 <= ii < NX and 0 <= jj < NY) or not P[ii][jj][f] or near_void(ii, jj, f, 2): continue
                    if di: xw = X(i) if di < 0 else X(i + 1); q = [(xw, Y(j), z), (xw, Y(j + 1), z), (xw, Y(j + 1), z + FH), (xw, Y(j), z + FH)]
                    else: yw = Y(j) if dj < 0 else Y(j + 1); q = [(X(i), yw, z), (X(i + 1), yw, z), (X(i + 1), yw, z + FH), (X(i), yw, z + FH)]
                    pg(m, q, INNER, deep, (-di, -dj, 0))
        if lod < 2:
            for i in range(NX):
                for j in range(NY):
                    if P[i][j][f]: continue
                    # a cell that has gone: was there a standing neighbour to hang a plate from, or a wall to leave?
                    for (di, dj) in ((-1, 0), (0, -1), (1, 0), (0, 1)):
                        if has(i + di, j + dj, f) and rng.random() < (0.09 if lod == 0 else 0.05):
                            t = Mesh('t', [])
                            w = BAY * rng.uniform(0.5, 0.95); ln = BAY * rng.uniform(0.5, 1.0)
                            pbox(t, (0, -w / 2, -28), (ln, w / 2, 0), CONC, shade(0.8, 0.55, 0.3))
                            ang = math.degrees(math.atan2(-dj, -di))
                            ex, ey = (X(i) if di < 0 else X(i + 1) if di > 0 else (X(i) + X(i + 1)) / 2), (Y(j) if dj < 0 else Y(j + 1) if dj > 0 else (Y(j) + Y(j + 1)) / 2)
                            m.add(t, R=rot_z(ang) @ rot_y(rng.uniform(18, 62)), t=(ex, ey, z))
                            break
    # columns on the structural grid: bare where a neighbouring cell has gone, and standing on a floor or two into the void
    nodes_i = list(range(0, NX + 1, col_step)); nodes_j = list(range(0, NY + 1, col_step))
    if nodes_i[-1] != NX: nodes_i.append(NX)
    if nodes_j[-1] != NY: nodes_j.append(NY)
    for a in nodes_i:
        for b in nodes_j:
            up = 0
            for f in range(NF):
                around = [has(a - 1, b - 1, f), has(a, b - 1, f), has(a - 1, b, f), has(a, b, f)]
                inside = [(0 <= a + da < NX and 0 <= b + db < NY) for (da, db) in ((-1, -1), (0, -1), (-1, 0), (0, 0))]
                n_in = sum(inside); n_on = sum(around)
                if n_on == n_in: up = 0; continue                 # fully enclosed: hidden
                stand = n_on > 0
                if not stand and up < 2 and f > 0 and rng.random() < 0.55:
                    below = [has(a - 1, b - 1, f - 1), has(a, b - 1, f - 1), has(a - 1, b, f - 1), has(a, b, f - 1)]
                    stand = any(below) or up > 0
                    if stand: up += 1
                if not stand: continue
                x, y = X(a) if a < NX else hx, Y(b) if b < NY else hy
                x = min(max(x, -hx + 30), hx - 30); y = min(max(y, -hy + 30), hy - 30)
                h = FH if n_on > 0 else FH * rng.uniform(0.35, 1.0)
                pbox(m, (x - 28, y - 28, Z(f)), (x + 28, y + 28, Z(f) + h), CONC, conc, 'xXyY' + ('Z' if n_on == 0 else ''))
    # partitions seen in the wound
    if lod == 0 and detail:
        for f in range(NF):
            for i in range(NX):
                for j in range(NY):
                    if not P[i][j][f] or not near_void(i, j, f, 1): continue
                    if rng.random() < 0.3:
                        pg(m, [(X(i), Y(j) + 6, Z(f)), (X(i + 1), Y(j) + 6, Z(f)), (X(i + 1), Y(j) + 6, Z(f) + FH - 30), (X(i), Y(j) + 6, Z(f) + FH - 30)], INNER, shade(0.5, 0.45, 0.3), (0, 1, 0), two=True)
                    elif rng.random() < 0.3:
                        pg(m, [(X(i) + 6, Y(j), Z(f)), (X(i) + 6, Y(j + 1), Z(f)), (X(i) + 6, Y(j + 1), Z(f) + FH - 30), (X(i) + 6, Y(j), Z(f) + FH - 30)], INNER, shade(0.5, 0.45, 0.3), (1, 0, 0), two=True)
    # the roof: plates over whatever stands on the top floor
    zt = Z(NF)
    for j in range(NY):
        i = 0
        while i < NX:
            if P[i][j][NF - 1]:
                g = i
                while g < NX and P[g][j][NF - 1]: g += 1
                pbox(m, (X(i), Y(j), zt - 30), (X(g), Y(j + 1), zt + 4), ROOF, shade(0.9, 0.5, 0.7), 'ZxXyY')
                i = g
            else: i += 1
    # the core: a concrete tube through the whole height, doors on the faces the wound has opened
    if core:
        (ci0, ci1, cj0, cj1) = core
        cz = zt + 380
        pbox(m, (X(ci0), Y(cj0), podium), (X(ci1), Y(cj1), cz), CONC, shade(0.8, 0.5, 0.35), 'xXyYZ')
        if lod < 2:
            for f in range(NF):
                if not has(ci1, cj0, f) or not has(ci1, cj1 - 1, f):
                    yc = (Y(cj0) + Y(cj1)) / 2
                    pg(m, [(X(ci1) + 2, yc - 110, Z(f)), (X(ci1) + 2, yc + 110, Z(f)), (X(ci1) + 2, yc + 110, Z(f) + 230), (X(ci1) + 2, yc - 110, Z(f) + 230)], DARK, deep, (1, 0, 0))
                if not has(ci0, cj1, f) or not has(ci1 - 1, cj1, f):
                    xc = (X(ci0) + X(ci1)) / 2
                    pg(m, [(xc - 110, Y(cj1) + 2, Z(f)), (xc + 110, Y(cj1) + 2, Z(f)), (xc + 110, Y(cj1) + 2, Z(f) + 230), (xc - 110, Y(cj1) + 2, Z(f) + 230)], DARK, deep, (0, 1, 0))
    return P


def helios_present(i, j, f, NX=9, NY=9, NF=44, F0=9):
    if f < F0: return True
    t = (f - F0) / float(NF - F0)
    depth = 0.9 + 6.6 * t ** 0.85
    dc = (NX - 1 - i) + (NY - 1 - j)
    # ragged: each column of cells gives way a floor or two sooner or later than its neighbours
    h = ((i * 7919 + j * 104729) % 97) / 97.0
    return dc + 0.5 > depth + (h - 0.5) * 1.3 + 0.35 * math.sin(f * 0.9 + i * 1.7 - j * 1.3)


def helios(m, lod):
    NX = NY = 9; NF = 44
    pod = 1320.0
    # the podium: three tall storeys of sun arches under the tower, wider than it
    hp = 2300.0
    pbox(m, (-hp, -hp, 0), (hp, hp, pod - 40), PANEL, W0, 'xXyY')
    pbox(m, (-hp - 30, -hp - 30, pod - 40), (hp + 30, hp + 30, pod), CONC, shade(0.9, 0.5, 0.6))
    n = 8 if lod == 0 else 4
    for sd in range(4):
        R = rot_z(sd * 90)
        t = Mesh('t', [])
        for k in range(5):
            yc = -hp + 460.0 + k * 920.0
            A = arch(330.0, 620.0, 300.0, n, yc)
            pg(t, [(hp + 3, yc - 330, 60), (hp + 3, yc + 330, 60), (hp + 3, yc + 330, 620), (hp + 3, yc - 330, 620)], GLASS, shade(0.8, 0.6, 0.3), (1, 0, 0))
            for q in range(n): pg(t, [(hp + 3, yc, 620), (hp + 3, A[q][0], A[q][1]), (hp + 3, A[q + 1][0], A[q + 1][1])], GLASS, shade(0.85, 0.5, 0.1), (1, 0, 0))
            if lod < 2:
                pbox(t, (hp, yc - 460, 0), (hp + 46, yc - 420, pod - 40), PANEL, W0, 'XyY')
                for q in range(n): bar(t, (hp + 10, A[q][0], A[q][1]), (hp + 10, A[q + 1][0], A[q + 1][1]), 26, 20, BRONZE, shade(0.9, 0.5, 0.5), up=(1, 0, 0))
        m.add(t, R=R)
    build_block(m, lod, NX, NY, NF, helios_present, 4401, core=(3, 6, 3, 6), belt=8, podium=pod)
    # the halo: a bronze ring over the roof on struts from the core; the part over the fallen corner has gone
    zt = pod + NF * FH
    ring_r, ring_z = 1750.0, zt + 760.0
    seg = 40 if lod == 0 else 20 if lod == 1 else 12
    c = shade(0.9, 0.45, 0.5)
    pts = []
    for k in range(seg + 1):
        a = math.radians(95.0 + 255.0 * k / seg)
        tilt = 150.0 * math.cos(a - math.radians(45))
        pts.append((math.cos(a) * ring_r, math.sin(a) * ring_r, ring_z - tilt))
    for k in range(seg): bar(m, pts[k], pts[k + 1], 70, 110, BRONZE, c)
    # the broken ends droop
    for (p, q, d) in ((pts[0], pts[1], 1), (pts[-1], pts[-2], 1)):
        e = np.array(p) + (np.array(p) - np.array(q)) * 1.6 + np.array([0, 0, -420.0])
        bar(m, p, tuple(e), 70, 110, BRONZE, c)
    for k in range(0, seg + 1, max(1, seg // 6)):
        p = pts[k]
        a = math.atan2(p[1], p[0])
        bar(m, (math.cos(a) * 560, math.sin(a) * 560, zt + 380), p, 26, 34, BRONZE, c)


def block_green(m, lod, NX, NY, NF, present, belt, podium, seed, big=1.0, rate=1.0):
    """what grows on a block: curtains of vine hung from its garden floors and along the edges of its wounds, scrub
    standing in the gardens. The cards are big (the block is seen from a hundred metres and more)."""
    rng = random.Random(seed)
    hx, hy = NX * BAY / 2, NY * BAY / 2
    cells = [(0, 3), (1, 3), (3, 0), (3, 1)]
    def has(i, j, f): return 0 <= i < NX and 0 <= j < NY and 0 <= f < NF and bool(present(i, j, f))
    def card(p, down, width, length, out, bend):
        c0, r0 = rng.choice(cells)
        u0, u1 = c0 / 4.0 + 0.004, (c0 + 1) / 4.0 - 0.004
        v1, v0 = r0 / 4.0 + 0.004, (r0 + 1) / 4.0 - 0.004
        side = nrm(np.cross(down, out))
        ph, ar = rng.random(), rng.random()
        rows = []
        for i in range(3):
            t = i / 2.0
            q = np.array(p) + np.array(down) * length * t + np.array(out) * (20 + 60 * math.sin(t * 2.0))
            n = nrm(np.array(out) * 0.8 + v3(0, 0, 0.3))
            col = (bend * t, ph, t, ar)
            a = m.vert(q - side * width / 2, n, (u0, v0 + (v1 - v0) * t), col, (1 - t, 0.8))
            b = m.vert(q + side * width / 2, n, (u1, v0 + (v1 - v0) * t), col, (1 - t, 0.8))
            rows.append((a, b))
        for i in range(2): m.quad_idx(rows[i][0], rows[i][1], rows[i + 1][1], rows[i + 1][0], m.slot(IVY))
    n_per = 5 if lod == 0 else 3 if lod == 1 else 1
    for f in range(NF):
        z = podium + f * FH
        garden = bool(belt) and f % belt == belt - 1
        for (sd, n, out) in (('X', NY, (1, 0, 0)), ('x', NY, (-1, 0, 0)), ('Y', NX, (0, 1, 0)), ('y', NX, (0, -1, 0))):
            for k in range(n):
                i, j = {'X': (NX - 1, k), 'x': (0, k), 'Y': (k, NY - 1), 'y': (k, 0)}[sd]
                if not has(i, j, f): continue
                if not garden and rng.random() > 0.03 * rate: continue
                a = (k + rng.random()) * BAY
                p = {'X': (hx, -hy + a, z + 30), 'x': (-hx, -hy + a, z + 30), 'Y': (-hx + a, hy, z + 30), 'y': (-hx + a, -hy, z + 30)}[sd]
                for _ in range(n_per if garden else 1):
                    if rng.random() < 0.75 * rate: card(p, (0, 0, -1), rng.uniform(260, 420) * big, rng.uniform(350, 1100) * big, out, 0.7)
                if garden and rng.random() < 0.5: card((p[0], p[1], p[2] + 40), (0, 0, 1), rng.uniform(300, 460) * big, rng.uniform(260, 520) * big, out, 0.4)
        # the wound's edge: growth along the broken plates
        for i in range(NX):
            for j in range(NY):
                if not has(i, j, f): continue
                ox, oy = (i + 1 < NX and not has(i + 1, j, f)), (j + 1 < NY and not has(i, j + 1, f))
                mx, my = (i - 1 >= 0 and not has(i - 1, j, f)), (j - 1 >= 0 and not has(i, j - 1, f))
                if not (ox or oy or mx or my) or rng.random() > (0.5 if garden else 0.16) * rate: continue
                if ox: p, o = (-hx + (i + 1) * BAY, -hy + (j + rng.random()) * BAY, z + 10), (1, 0, 0)
                elif oy: p, o = (-hx + (i + rng.random()) * BAY, -hy + (j + 1) * BAY, z + 10), (0, 1, 0)
                elif mx: p, o = (-hx + i * BAY, -hy + (j + rng.random()) * BAY, z + 10), (-1, 0, 0)
                else: p, o = (-hx + (i + rng.random()) * BAY, -hy + j * BAY, z + 10), (0, -1, 0)
                for _ in range(n_per if garden else 2): card(p, (0, 0, -1), rng.uniform(240, 420) * big, rng.uniform(300, 900) * big, o, 0.8)
                if garden or rng.random() < 0.3: card(p, (0, 0, 1), rng.uniform(300, 500) * big, rng.uniform(250, 560) * big, o, 0.4)
    # scrub on the roof
    for _ in range(int(NX * NY * 0.25 * rate) + 1):
        i, j = rng.randrange(NX), rng.randrange(NY)
        if has(i, j, NF - 1):
            a = rng.uniform(0, 2 * math.pi)
            card((-hx + (i + 0.5) * BAY, -hy + (j + 0.5) * BAY, podium + NF * FH + 10), (0, 0, 1), rng.uniform(300, 520) * big, rng.uniform(260, 520) * big, (math.cos(a), math.sin(a), 0), 0.5)


def helios_green(m, lod):
    block_green(m, lod, 9, 9, 44, helios_present, 8, 1320.0, 909)


def helios_rubble(m, lod):
    rng = random.Random(4402)
    rubble(m, 0, 0, 1900, 1500, 620, 46 if lod == 0 else 16, rng, big=4.2)
    if lod < 2:
        for k in range(9 if lod == 0 else 4):
            t = Mesh('t', [])
            pbox(t, (-BAY * rng.uniform(0.8, 1.6), -BAY * rng.uniform(0.6, 1.2), -15), (BAY * rng.uniform(0.8, 1.6), BAY * rng.uniform(0.6, 1.2), 15), CONC, shade(0.85, 0.5, 0.45))
            a = rng.uniform(0, 2 * math.pi); r = rng.uniform(400, 1700)
            m.add(t, R=rot_z(rng.uniform(0, 360)) @ rot_y(rng.uniform(-40, 40)) @ rot_x(rng.uniform(-30, 30)), t=(math.cos(a) * r, math.sin(a) * r * 0.8, 180 + 380 * max(0, 1 - r / 1900)))


def far_block(kind):
    """background blocks: (NX, NY, NF, wound, belt)"""
    spec = {'A': (7, 4, 22, 'corner', 8, 31), 'B': (5, 5, 34, 'top', 8, 32), 'C': (9, 3, 16, 'bite', 0, 33), 'D': (6, 6, 28, 'slice', 7, 34), 'E': (4, 4, 40, 'crown', 8, 35)}[kind]
    NX, NY, NF, wound, belt, seed = spec
    def present(i, j, f):
        h = ((i * 7919 + j * 104729 + seed) % 97) / 97.0
        if wound == 'corner':
            t = max(0.0, (f - NF * 0.45) / (NF * 0.55))
            return (NX - 1 - i) + j + 0.5 > 4.5 * t ** 0.9 + (h - 0.5) * 1.2
        if wound == 'top': return f < NF - 5 - int(h * 4) or (i in (1, 2, 3) and j in (1, 2, 3))
        if wound == 'bite':
            d = math.hypot(i - 6.5, (f - NF * 0.6) * 0.5)
            return d > 2.6 + (h - 0.5) * 1.2 or j > 1
        if wound == 'slice': return i + (f - NF * 0.5) * 0.3 < NX - 0.2 + h or f < NF * 0.5
        if wound == 'crown': return f < NF - 3 - int(((i * 3 + j * 5) % 7))
        return True
    def run(m, lod):
        core = (1, NX - 1, 1, NY - 1) if (NX >= 4 and NY >= 4) else None
        build_block(m, lod, NX, NY, NF, present, seed, core=core, belt=belt, detail=False, col_step=2 if NX < 6 else 3)
        weather(m, NF * FH, 0.55, 0.3)
        block_green(m, lod, NX, NY, NF, present, belt, 0.0, seed + 500, big=1.15, rate=0.8)
    return run, NF * FH


def build():
    L = []
    def add(name, fn, h, screens, flags=F_NO_COLLISION, w=True, collide=None):
        def run(m, lod):
            r = fn(m, lod)
            if r is not False and w: weather(m, h, 0.55, 0.3)
            return r
        L.append(with_lods('SM_SC_' + name, run, screens, flags=flags, collide=collide))
    add('HeliosTower', helios, 17500, (1.0, 0.5, 0.2), collide=[((-1800, -1800, 0), (1800, 1800, 17200))], flags=0)
    add('HeliosGreen', helios_green, 17500, (1.0, 0.5, 0.2), flags=F_NO_COLLISION | F_NO_DF, w=False)
    add('HeliosRubble', helios_rubble, 700, (1.0, 0.4, 0.15), collide=[((-1500, -1200, 0), (1500, 1200, 350))], flags=0)
    for k in 'ABCDE':
        fn, h = far_block(k)
        L.append(with_lods('SM_SC_FarBlock' + k, fn, (1.0, 0.55, 0.22), flags=F_NO_COLLISION))
    return L


if __name__ == '__main__':
    save('tower.rdm', build(), [('SM_SC_HeliosTower', 45, 12), ('SM_SC_HeliosTower_top', 45, 50), ('SM_SC_FarBlockA', 40, 14), ('SM_SC_FarBlockB', 40, 14), ('SM_SC_FarBlockC', 40, 14),
                                 ('SM_SC_FarBlockD', 40, 14), ('SM_SC_FarBlockE', 40, 14), ('SM_SC_HeliosRubble', 40, 25)])
