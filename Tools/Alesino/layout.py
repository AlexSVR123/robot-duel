"""Alesino layout: the single source of truth for the Village map's plan.

Everything is digitised in pixels of the user's reference picture (reference-alesino-satellite.png, 1029 x 832,
north up) and turned into map metres here. The picture's scale and orientation are not assumed: they are fitted
to OpenStreetMap geometry of the same place (junctions, the Raduzhnaya loop, building centroids), see CONTROL.

Map frame (the game's): origin at the middle of Ulitsa Tsentral'naya between its two junctions, +x along the
street toward the NORTH-WEST (the junction with the west road), +z toward the south-west (the red base), 1 unit =
1 m, true scale.

Handedness: the game puts a map point (x, z) at Unreal (X = z, Y = x), and Unreal's ground plane seen from above
turns clockwise from +X to +Y. So +x must lie 90 degrees clockwise of +z on the real, north-up map, or the whole
village comes out as its mirror image (the church on the wrong side of the street). South-west turned 90 degrees
clockwise is north-west: that is why +x points up the street to the north-west, not down it. (The first Village
map took +x to the south-east and was a mirror image of its picture.)

  python -I Tools/Alesino/layout.py                      writes Source/RobotDuel/Private/RobotVillageLayout.inl
                                                        and Saved/AlesinoGenerated/layout.json
  python -I Tools/Alesino/layout.py overlay <satellite.png> [osm.json]
                                                        also draws Saved/AlesinoReview/plan/*.png
"""
import json, math, os, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
GEN = os.path.join(ROOT, 'Saved', 'AlesinoGenerated')

# ------------------------------------------------------------------ registration
# picture pixel (u right, v down)  <->  OSM local metres (east, north) about the church node 53.950815, 28.240473
CONTROL = [
    ('junction Tsentralnaya / west road', (283, 181), (-101.0, 69.0)),
    ('junction Tsentralnaya / Ozyornaya', (736, 563), (39.0, -47.0)),
    ('Raduzhnaya loop centre', (661, 187), (12.5, 68.0)),
    ('red-roofed house', (447, 402), (-51.4, 1.9)),
    ('big brown-roofed house', (297, 410), (-97.2, 0.1)),
    ('house in the fenced plot', (492, 606), (-33.5, -59.9)),
    ('teal cottage west of the loop', (464, 208), (-44.9, 62.5)),
    ('dark red cottage by the loop', (567, 180), (-13.3, 68.7)),
    ('teal cottage east of the loop', (765, 170), (46.1, 73.6)),
    ('dark red cottage north-east', (727, 100), (36.6, 94.6)),
    ('blue-grey house north-west', (262, 292), (-103.4, 37.6)),
]


def fit_similarity(pairs):
    """least squares e = s (c u + n v) + te, n = s (n' ...): solve [a b; -b a] with north = -v"""
    n = len(pairs)
    mu = [sum(p[0][0] for p in pairs) / n, sum(p[0][1] for p in pairs) / n]
    mw = [sum(p[1][0] for p in pairs) / n, sum(p[1][1] for p in pairs) / n]
    sxx = sa = sb = 0.0
    for (u, v), (e, nn) in pairs:
        x, y = u - mu[0], -(v - mu[1])           # picture with y up
        ee, ny = e - mw[0], nn - mw[1]
        sxx += x * x + y * y
        sa += x * ee + y * ny
        sb += x * ny - y * ee
    a, b = sa / sxx, sb / sxx                     # e = a x - b y, n = b x + a y
    return a, b, mu, mw


_A, _B, _MU, _MW = fit_similarity([(c[1], c[2]) for c in CONTROL])
SCALE = math.hypot(_A, _B)                        # metres per pixel
NORTH_DEG = math.degrees(math.atan2(_B, _A))      # rotation of the picture against north-up (deg)


def px_to_osm(u, v):
    x, y = u - _MU[0], -(v - _MU[1])
    return (_A * x - _B * y + _MW[0], _B * x + _A * y + _MW[1])


def osm_to_px(e, n):
    ee, nn = e - _MW[0], n - _MW[1]
    d = _A * _A + _B * _B
    x, y = (_A * ee + _B * nn) / d, (-_B * ee + _A * nn) / d
    return (x + _MU[0], -y + _MU[1])


# the game frame, in picture pixels
J1, J2 = (283.0, 181.0), (736.0, 563.0)
ORIGIN = ((J1[0] + J2[0]) / 2, (J1[1] + J2[1]) / 2)
ROAD_DEG = math.degrees(math.atan2(J2[1] - J1[1], J2[0] - J1[0]))     # picture angle of the main street (v down)
_C, _S = math.cos(math.radians(ROAD_DEG)), math.sin(math.radians(ROAD_DEG))


def M(u, v):
    """picture pixel -> map metres (x along the street, north-west +; z across, south-west +)"""
    du, dv = (u - ORIGIN[0]) * SCALE, (v - ORIGIN[1]) * SCALE
    return (-(du * _C + dv * _S), -du * _S + dv * _C)


def P(x, z):
    """map metres -> picture pixel"""
    du, dv = (-x * _C - z * _S) / SCALE, (-x * _S + z * _C) / SCALE
    return (du + ORIGIN[0], dv + ORIGIN[1])


def D(img_deg):
    """a direction drawn in the picture (deg from +u toward +v) -> map angle (deg from +x toward +z)"""
    return 180.0 - (img_deg - ROAD_DEG)


RADIUS, SPAWN = 105.0, 82.0
# on the verges by the two junctions: the west road's on the red side, Ozyornaya's on the blue side
# The shop pads (8 m across the radius) by the two ends of the street. The game stands a shop's kiosk 6.5 m from the
# pad's centre on its outer side: at +-80 that put one kiosk on the gravel road to the north-east and the other on
# the edge of Ozyornaya (rd.AlesinoDrive walks every chassis along every road), so the pads sit 5.5 m further in.
SHOPS = [(-74.5, 10.0), (74.5, -10.0)]

# ------------------------------------------------------------------ the picture, digitised (pixels)
# roads: kind 0 asphalt, 1 dirt lane, 2 concrete footpath, 3 gravel
ROADS = [
    ('ozyornaya_sw', 0, 6.6, [(736, 563), (700, 601), (650, 656), (600, 712), (550, 768), (495, 832), (430, 905)]),
    ('ozyornaya_e', 0, 6.6, [(736, 563), (765, 537), (800, 508), (845, 482), (895, 462), (942, 448), (1029, 433), (1150, 415)]),
    ('north', 0, 6.0, [(283, 181), (268, 140), (250, 85), (232, 30), (222, 0), (200, -70)]),
    ('west', 0, 6.4, [(283, 181), (240, 214), (190, 243), (130, 273), (62, 308), (0, 338), (-80, 375)]),
    ('north_east', 3, 5.2, [(283, 181), (330, 157), (400, 122), (470, 87), (540, 51), (604, 18), (700, -28), (800, -75)]),
    ('raduzhnaya', 0, 6.0, [(585, -60), (592, 0), (606, 45), (622, 100), (641, 146)]),
    ('footpath_long', 2, 2.4, [(468, 311), (520, 299), (600, 284), (680, 270), (760, 250), (850, 229), (888, 221)]),
    ('footpath_street', 2, 2.0, [(385, 258), (425, 285), (468, 311)]),
    ('footpath_loop', 2, 2.0, [(641, 236), (628, 262), (620, 281)]),
    ('footpath_loop_e', 2, 2.0, [(700, 222), (722, 243), (745, 255)]),
    ('cottage_drive', 2, 2.6, [(392, 262), (418, 238), (445, 222)]),
    ('loop_drive_e', 2, 3.0, [(712, 187), (745, 178)]),
    ('footpath_meadow', 2, 2.2, [(703, 524), (740, 500), (790, 478), (850, 458), (900, 447)]),
    ('east_dirt', 1, 5.0, [(838, -40), (850, 60), (870, 130), (890, 200), (905, 262), (920, 330), (934, 400), (942, 448)]),
    ('east_road', 0, 6.0, [(890, 205), (950, 190), (1029, 172), (1120, 150)]),
    ('south_east', 0, 5.5, [(942, 448), (962, 500), (986, 560), (1004, 640), (1012, 692), (1020, 760)]),
    ('se_lane', 1, 4.0, [(1012, 692), (975, 700), (900, 728), (840, 748)]),
    ('lane_sw', 1, 5.0, [(62, 308), (110, 371), (160, 433), (215, 474), (270, 508), (320, 548), (338, 578)]),
    # The service lane from the red base to the street passes the two long tunnels. As first traced, (362, 556),
    # (395, 517) and (432, 478), it ran under the nearer tunnel's wall for 26 m (rd.AlesinoDrive: every chassis
    # flattened it on the way); it is drawn 2.7, 4.2 and 0.6 m further from them here, about the picture's own blur,
    # so the widest chassis (4.7 m) walks it without touching them.
    ('lane_se', 1, 4.2, [(338, 578), (369, 562), (405, 526), (434, 479), (470, 438), (503, 402)]),
    ('sadovaya', 1, 6.2, [(-60, 545), (0, 600), (60, 652), (130, 722), (200, 782), (250, 832), (320, 905)]),
    ('west_lane', 1, 4.5, [(62, 308), (48, 270), (32, 210), (18, 150), (5, 90), (-10, 20)]),
    ('big_house_path', 2, 1.6, [(352, 300), (300, 340), (272, 348), (228, 425), (282, 470)]),
    ('church_path', 2, 2.2, [(588, 432), (600, 418)]),
]
LOOP = {'c': (661, 187), 'r': 15.6, 'island': 7.3}

# houses: family 0 cottage (agro-town, sided), 1 brick, 2 wooden (old), 3 shed, 4 garage, 5 big brick (hip roof)
# roof colour index: 0 teal, 1 dark red, 2 brown, 3 dark brown, 4 blue-grey, 5 grey slate, 6 green, 7 orange, 8 white-grey, 9 dark grey
# wall index: 0 cream siding, 1 red brick, 2 yellow brick, 3 logs / planks, 4 white plaster, 5 grey plaster, 6 profiled sheet, 7 green planks, 8 blue planks
# flags: 1 = stands in the reference at this spot (0 = moved or added, see NOTES)
HOUSES = [
    # name, (u, v), L, W, picture deg of the long axis, wall height, family, roof, wall
    ('red_house', (447, 402), 14.3, 13.7, 40.0, 3.0, 1, 1, 2),
    ('dark_house', (490, 470), 14.0, 12.0, 40.0, 3.1, 1, 3, 5),
    ('big_house', (297, 410), 24.0, 18.0, -44.0, 3.4, 5, 2, 2),
    ('packing_shed', (342, 525), 12.0, 10.0, 40.0, 3.2, 3, 4, 6),
    ('bluegrey_house', (262, 292), 14.3, 12.2, 39.0, 2.9, 2, 4, 8),
    ('plot_house', (492, 606), 13.5, 11.8, -42.0, 3.0, 0, 9, 5),
    ('teal_cottage_w', (464, 208), 13.0, 11.3, -14.0, 2.9, 0, 0, 0),
    ('red_cottage', (567, 180), 12.7, 10.8, -14.0, 2.9, 0, 1, 0),
    ('garage_w', (451, 125), 9.0, 8.0, -14.0, 2.7, 4, 8, 4),
    ('garage_e', (516, 101), 9.0, 8.0, -14.0, 2.7, 4, 8, 4),
    ('teal_cottage_e', (765, 170), 13.8, 10.7, -15.0, 2.9, 0, 0, 0),
    ('red_cottage_ne', (727, 100), 13.3, 11.6, -20.0, 2.9, 0, 1, 0),
    ('yard_shed', (445, 545), 9.0, 7.0, 40.0, 2.6, 3, 8, 3),
    ('old_house_w', (160, 410), 9.5, 7.5, 50.0, 2.6, 2, 5, 3),
    ('old_house_sw', (240, 590), 12.0, 9.0, 45.0, 2.7, 2, 9, 7),
    ('old_house_s', (175, 525), 13.0, 11.0, 40.0, 2.8, 2, 3, 3),
    # beyond the boundary: the same village carries on (backdrop, built without interiors)
    ('nw_house_a', (150, 90), 14.0, 11.0, 73.0, 2.8, 2, 9, 3),
    ('nw_annex', (180, 75), 9.0, 8.0, 73.0, 2.5, 3, 8, 4),
    ('nw_house_b', (60, 112), 10.0, 8.0, 70.0, 2.6, 2, 5, 7),
    ('nw_house_c', (128, 185), 12.0, 10.0, 70.0, 2.7, 2, 9, 3),
    ('nw_house_d', (55, 217), 12.0, 10.0, 70.0, 2.7, 2, 5, 8),
    ('nw_shed', (80, 180), 8.0, 6.0, 70.0, 2.4, 3, 8, 3),
    ('teal_cottage_n', (368, 35), 14.0, 12.0, -14.0, 2.9, 0, 0, 0),
    ('white_annex_n', (392, 88), 12.0, 5.0, 70.0, 2.5, 4, 8, 4),
    ('teal_cottage_nn', (700, 25), 14.0, 13.0, -18.0, 2.9, 0, 0, 0),
    ('ne_house_a', (820, 75), 10.0, 7.0, 75.0, 2.7, 0, 8, 4),
    ('ne_house_b', (842, 150), 11.0, 8.0, 75.0, 2.7, 0, 8, 0),
    ('ne_house_c', (905, 35), 11.0, 8.0, 80.0, 2.7, 0, 9, 4),
    ('ne_house_d', (925, 142), 10.0, 8.0, 80.0, 2.7, 0, 8, 0),
    ('e_house_a', (960, 248), 12.0, 9.0, 75.0, 2.8, 0, 8, 4),
    ('e_house_b', (962, 330), 12.0, 9.0, 5.0, 2.8, 0, 8, 0),
    ('orange_cottage', (920, 545), 14.0, 13.0, 40.0, 2.9, 0, 7, 0),
    ('green_cottage_a', (847, 588), 14.0, 12.0, 48.0, 2.9, 0, 6, 0),
    ('green_cottage_b', (782, 645), 14.0, 12.0, 48.0, 2.9, 0, 6, 0),
    ('green_cottage_c', (722, 702), 14.0, 12.0, 48.0, 2.9, 0, 6, 0),
    ('w_house_a', (70, 425), 14.0, 10.0, 45.0, 2.7, 2, 9, 3),
    ('w_house_b', (107, 487), 10.0, 8.0, 45.0, 2.6, 2, 4, 8),
    ('w_house_c', (35, 520), 12.0, 12.0, 45.0, 2.8, 2, 3, 7),
    ('sw_house_a', (112, 612), 14.0, 12.0, 45.0, 2.8, 2, 4, 3),
    ('sw_house_b', (185, 665), 14.0, 12.0, 45.0, 2.8, 2, 4, 8),
    ('sw_house_c', (358, 730), 15.0, 12.0, 45.0, 2.9, 1, 3, 1),
    ('sw_house_d', (35, 722), 13.0, 11.0, 45.0, 2.8, 2, 9, 3),
    ('sw_house_e', (100, 775), 13.0, 11.0, 45.0, 2.8, 2, 4, 7),
]
# the church of the Nativity of Christ: its centre in the picture, the picture angle of its axis (entrance -> altar)
CHURCH = {'c': (603, 398), 'deg': -44.0}

# greenhouse tunnels: centre, length, width, picture deg
TUBES = [
    ((364, 457), 17.0, 5.4, 40.0), ((350, 478), 18.5, 5.4, 40.0), ((336, 495), 15.5, 5.0, 40.0),
    ((397, 480), 29.0, 3.8, 123.5), ((409, 488), 29.0, 3.8, 123.5),
    ((455, 542), 11.0, 3.4, 1.0),
]
# beds and patches: kind 0 dug garden rows, 1 bare sand / soil, 2 paved pad (concrete), 3 gravel yard
BEDS = [
    ((558, 215), 33.0, 11.5, 68.0, 0), ((592, 234), 19.0, 8.5, 68.0, 0), ((195, 330), 19.0, 15.0, 133.0, 0),
    ((425, 626), 12.0, 9.0, 40.0, 1), ((606, 520), 6.5, 6.0, 0.0, 1), ((672, 492), 9.0, 6.0, 30.0, 1),
    ((338, 292), 10.5, 9.0, 40.0, 2), ((428, 356), 6.0, 4.0, -50.0, 2), ((600, 432), 7.0, 5.0, 46.0, 1),
    ((270, 478), 9.0, 6.0, 40.0, 3),
]
# the unidentified dark object beside the church in the picture, read as a rain-filled pit: centre, length, width, deg
PIT = {'c': (655, 458), 'l': 20.0, 'w': 8.5, 'deg': 72.0}

# fences: kind 0 wooden pickets / boards, 1 profiled steel sheet (dark brown), 2 welded mesh, 3 pole fence (pasture)
FENCES = [
    # the fenced plot south of the street (the black outline in the picture)
    (1, [(472, 548), (648, 550), (676, 588), (562, 742), (398, 612), (472, 548)]),
    # the greenhouse compound
    (1, [(347, 272), (300, 322), (250, 375), (196, 432), (175, 455)]),
    (1, [(175, 455), (232, 497), (290, 540), (312, 558)]),
    (1, [(388, 528), (420, 492), (455, 455), (478, 430)]),
    (1, [(437, 345), (398, 400), (360, 452)]),
    (1, [(352, 276), (383, 300), (430, 338)]),
    (2, [(458, 362), (500, 396)]),
    (2, [(520, 420), (562, 455), (600, 487)]),
    # the blue-grey house's yard
    (0, [(130, 286), (190, 256), (240, 229), (276, 206)]),
    (0, [(292, 202), (345, 268)]),
    (0, [(122, 300), (150, 372), (172, 446)]),
    # the orchard corner beyond the junction
    (0, [(125, 262), (200, 226), (262, 193)]),
    (0, [(262, 168), (246, 120), (230, 62)]),
    # old yards in the south-west
    (0, [(205, 478), (150, 520), (128, 560)]),
    (0, [(262, 560), (215, 610), (232, 640)]),
]

# trees seen in the picture: (u, v), species (0 birch, 1 maple, 2 linden, 3 oak, 4 apple, 5 bush, 6 spruce), size
TREES = [
    # the orchard corner at the north-west junction
    ((183, 160), 4, .9), ((200, 170), 4, 1.), ((218, 160), 4, .95), ((235, 172), 4, 1.05), ((190, 185), 4, 1.), ((207, 195), 4, .9),
    ((225, 188), 4, 1.), ((240, 200), 4, .95), ((180, 205), 4, .9), ((197, 212), 4, 1.), ((170, 180), 4, .9), ((215, 208), 4, 1.05),
    ((232, 148), 1, 1.1), ((246, 165), 5, 1.), ((242, 222), 2, 1.15), ((258, 243), 2, 1.),
    ((60, 45), 3, 1.3), ((88, 55), 0, 1.2), ((45, 75), 2, 1.2), ((88, 82), 0, 1.1), ((120, 80), 1, 1.1), ((240, 45), 0, 1.2),
    ((175, 20), 2, 1.2), ((100, 135), 3, 1.2), ((185, 122), 1, 1.0), ((128, 150), 0, 1.1),
    # round the blue-grey house
    ((195, 292), 3, 1.25), ((178, 283), 0, 1.1), ((176, 302), 1, 1.), ((140, 335), 4, 1.), ((228, 340), 0, 1.1),
    ((246, 346), 1, 1.), ((255, 330), 5, 1.1), ((155, 395), 2, 1.1), ((60, 350), 0, 1.2), ((55, 425), 3, 1.2), ((20, 450), 1, 1.1),
    # the compound's young orchard
    ((236, 446), 4, .7), ((252, 458), 4, .72), ((268, 446), 4, .68), ((284, 458), 4, .7), ((244, 474), 4, .7), ((262, 486), 4, .72),
    ((278, 474), 4, .66), ((296, 486), 4, .7), ((254, 502), 4, .7), ((272, 514), 4, .68),
    # the red house's yard, the cottages
    ((405, 380), 5, .9), ((395, 410), 5, .8), ((420, 432), 4, .8), ((395, 215), 5, .9), ((740, 130), 5, 1.), ((760, 135), 4, .8),
    ((775, 110), 5, .9), ((790, 95), 0, .9), ((805, 120), 4, .8),
    # the south-west yards and Ozyornaya
    ((125, 700), 3, 1.3), ((140, 690), 1, 1.1), ((115, 755), 0, 1.1), ((150, 745), 2, 1.1), ((255, 772), 0, 1.1), ((230, 655), 1, 1.),
    ((543, 775), 3, 1.35), ((300, 610), 0, 1.1), ((205, 560), 4, .9), ((160, 480), 1, 1.), ((95, 540), 0, 1.1),
    # the dark dense shrub on the meadow
    ((732, 465), 5, 1.4),
]
# planting added for the game (map metres): an avenue along the long footpath, birches by the church, limes along
# the streets. An artistic set, not a survey of the real trees.
PLANTED = [
    # (x, z), species, size
]

# cars: (u, v), picture deg of the heading, kind (0 sedan, 1 hatchback, 2 van, 3 pickup), colour index
CARS = [
    ((570, 418), 40.0, 0, 0), ((597, 455), 220.0, 1, 2), ((515, 365), 8.0, 2, 1), ((426, 355), -50.0, 0, 0),
    ((709, 208), 108.0, 1, 2), ((242, 152), 80.0, 0, 2), ((178, 155), 5.0, 1, 0),
]
# power line runs: polyline (pixels), spacing m, every Nth pole carries a lamp
POLES = [
    ('main', [(300, 186), (500, 354), (722, 541)], 34.0, 2),
    ('ozyornaya_e', [(760, 528), (800, 497), (845, 471), (900, 449), (990, 434), (1100, 414)], 36.0, 2),
    ('raduzhnaya', [(580, -40), (598, 45), (614, 100), (628, 142)], 34.0, 2),
    ('north', [(294, 172), (276, 120), (258, 60), (240, 0), (220, -70)], 36.0, 3),
    ('west', [(270, 204), (190, 254), (100, 300), (0, 348)], 36.0, 3),
    ('ozyornaya_sw', [(722, 590), (640, 680), (560, 770), (470, 870)], 36.0, 3),
]
NOTES = [
    'Scale: the picture is north-up at about 0.31 m per pixel (fitted to OSM geometry), the map is built 1 : 1.',
    'Bases: blue falls on the Raduzhnaya turning loop, red at the end of the lane behind the greenhouse compound.',
    'Red base: two small sheds and a hotbed at the lane end in the picture are not built (the spawn yard needs the room).',
    'Shops: moved 10 m off the street axis onto the verges by the two junctions, one on each team\'s side.',
    'Church: set 3 m further from the street than the OSM centroid so its steps end on the verge, not on the asphalt.',
    'The dark object south-east of the church in the picture is not identified; it is built as a small fire pond by the road.',
    'Handedness: +x runs up the street to the north-west so that the game world is not a mirror image of the picture.',
    'Fences round the compound and the yards follow the lot edges; their exact lines cannot be read from the picture.',
    'Trees: the picture\'s canopies are kept; the footpath avenue, the church birches and street limes are added.',
]


def planted():
    out = []
    # the avenue along the long footpath (limes and maples, every 11 m, on its north side)
    pts = [M(*p) for p in dict((r[0], r[3]) for r in ROADS)['footpath_long']]
    d = 0.0
    k = 0
    for i in range(len(pts) - 1):
        a, b = pts[i], pts[i + 1]
        L = math.dist(a, b)
        while d < L:
            t = d / L
            x, z = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
            nx, nz = -(b[1] - a[1]) / L, (b[0] - a[0]) / L
            side = -1.0 if nz > 0 else 1.0
            out.append(((x + nx * side * 2.6, z + nz * side * 2.6), 2 if k % 3 else 1, 0.95 + 0.12 * ((k * 7) % 5) / 4))
            d += 11.0
            k += 1
        d -= L
    # birches behind and beside the church (off its approach from the street)
    cx, cz = M(*CHURCH['c'])
    # (the offsets below were written with +x to the south-east; x is negated to put them in the map's frame)
    for dx, dz, sp, sc in ((-11.5, -8.0, 0, 1.15), (-13.0, -15.5, 0, 1.0), (-9.5, -22.5, 0, 1.2), (10.5, -21.0, 0, 1.1), (13.0, -13.0, 0, 1.0), (2.0, -25.0, 1, 1.05)):
        out.append(((cx - dx, cz + dz - 3.0), sp, sc))
    # limes along the street's south-west side, in front of the compound and the red house
    for x in (-74.0, -62.0, -50.0, -38.0, -26.0, 34.0, 46.0, 58.0):
        out.append(((-x, 6.4), 2, 1.0))
    # maples at the loop and the blue base's edges, a rowan pair at the cottages
    for x, z, sp, sc in ((-19.0, -70.0, 1, 1.05), (17.5, -66.0, 1, 1.0), (-13.0, -94.0, 0, 1.0), (27.0, -80.0, 5, 1.0), (-30.0, -84.0, 5, 1.0),
                         (-52.0, -18.0, 0, 1.1), (-58.0, -40.0, 1, 1.0), (-33.0, -44.0, 5, 0.9), (-8.0, -47.0, 5, 0.9), (62.0, -34.0, 0, 1.1),
                         (70.0, -22.0, 0, 1.0), (56.0, -52.0, 1, 1.1), (40.0, -60.0, 5, 1.0), (86.0, -40.0, 2, 1.1), (-70.0, -52.0, 3, 1.2),
                         # the red side: by the base, the lanes and the plot
                         (-26.0, 88.0, 0, 1.1), (27.0, 92.0, 1, 1.0), (-36.0, 76.0, 5, 1.0), (30.0, 72.0, 4, 0.9), (48.0, 44.0, 0, 1.1),
                         (60.0, 60.0, 1, 1.0), (38.0, 16.0, 4, 0.85), (66.0, 30.0, 0, 1.0), (-66.0, 22.0, 1, 1.0), (-84.0, 30.0, 0, 1.1)):
        out.append(((-x, z), sp, sc))
    return out


# ------------------------------------------------------------------ output
def fmt(v): return ('%.2f' % v).rstrip('0').rstrip('.') + ('.f' if '.' not in ('%.2f' % v).rstrip('0').rstrip('.') else 'f')


def pt(p): return '{ %s, %s }' % (fmt(p[0]), fmt(p[1]))


def build():
    L = {'scale': SCALE, 'north_deg': NORTH_DEG, 'road_deg': ROAD_DEG, 'origin_px': ORIGIN, 'radius': RADIUS, 'spawn': SPAWN, 'shops': SHOPS}
    L['roads'] = [{'name': n, 'kind': k, 'w': w, 'p': [M(*q) for q in pts]} for n, k, w, pts in ROADS]
    L['loop'] = {'c': M(*LOOP['c']), 'r': LOOP['r'], 'island': LOOP['island']}
    L['houses'] = []
    for n, c, l, w, deg, h, fam, roof, wall in HOUSES:
        x, z = M(*c)
        L['houses'].append({'name': n, 'x': x, 'z': z, 'l': l, 'w': w, 'deg': D(deg), 'h': h, 'family': fam, 'roof': roof, 'wall': wall,
                            'inside': math.hypot(x, z) < RADIUS + 8.0})
    cx, cz = M(*CHURCH['c'])
    L['church'] = {'x': cx, 'z': cz - 3.0, 'deg': D(CHURCH['deg'])}
    L['tubes'] = [{'x': M(*c)[0], 'z': M(*c)[1], 'l': l, 'w': w, 'deg': D(deg)} for c, l, w, deg in TUBES]
    L['beds'] = [{'x': M(*c)[0], 'z': M(*c)[1], 'l': l, 'w': w, 'deg': D(deg), 'kind': k} for c, l, w, deg, k in BEDS]
    L['pit'] = {'x': M(*PIT['c'])[0], 'z': M(*PIT['c'])[1], 'l': PIT['l'], 'w': PIT['w'], 'deg': D(PIT['deg'])}
    L['fences'] = [{'kind': k, 'p': [M(*q) for q in pts]} for k, pts in FENCES]
    L['trees'] = [{'x': M(*c)[0], 'z': M(*c)[1], 'species': sp, 'size': sc} for c, sp, sc in TREES]
    L['trees'] += [{'x': c[0], 'z': c[1], 'species': sp, 'size': sc} for c, sp, sc in planted()]
    L['cars'] = [{'x': M(*c)[0], 'z': M(*c)[1], 'deg': D(deg), 'kind': k, 'color': col} for c, deg, k, col in CARS]
    L['poles'] = [{'name': n, 'p': [M(*q) for q in pts], 'spacing': sp, 'lamps': lm} for n, pts, sp, lm in POLES]
    L['notes'] = NOTES
    return L


def write_inl(L, path):
    o = ['// GENERATED by Tools/Alesino/layout.py from the reference picture and its OSM fit. Do not edit: edit the script.',
         '// Map metres: x along Ulitsa Tsentralnaya (north-west +: Unreal Y), z across it (south-west, the red base, +: Unreal X).',
         '// With +x to the north-west the village is laid out true, not mirrored (see the script).',
         '// picture scale %.4f m/px, picture north offset %.2f deg, street at %.2f deg in the picture, origin pixel (%.1f, %.1f)'
         % (SCALE, NORTH_DEG, ROAD_DEG, ORIGIN[0], ORIGIN[1]),
         'constexpr float GAlPxScale = %sf, GAlRoadDeg = %sf, GAlOriginU = %sf, GAlOriginV = %sf;'
         % ('%.5f' % SCALE, '%.3f' % ROAD_DEG, '%.1f' % ORIGIN[0], '%.1f' % ORIGIN[1]),
         'const FAlRoad GAlRoads[] = {']
    for r in L['roads']:
        o.append('\t{ TEXT("%s"), %d, %s, { %s } },' % (r['name'], r['kind'], fmt(r['w']), ', '.join(pt(p) for p in r['p'])))
    o.append('};')
    lp = L['loop']
    o.append('constexpr float GAlLoopX = %s, GAlLoopZ = %s, GAlLoopR = %s, GAlLoopIsland = %s;' % (fmt(lp['c'][0]), fmt(lp['c'][1]), fmt(lp['r']), fmt(lp['island'])))
    o.append('constexpr float GAlShopX[2] = { %s, %s }, GAlShopZ[2] = { %s, %s };' % (fmt(SHOPS[0][0]), fmt(SHOPS[1][0]), fmt(SHOPS[0][1]), fmt(SHOPS[1][1])))
    o.append('const FAlHouse GAlHouses[] = {')
    for h in L['houses']:
        o.append('\t{ TEXT("%s"), %s, %s, %s, %s, %s, %s, %d, %d, %d, %s },' % (h['name'], fmt(h['x']), fmt(h['z']), fmt(h['l']), fmt(h['w']), fmt(h['deg']), fmt(h['h']),
                                                                                  h['family'], h['roof'], h['wall'], 'true' if h['inside'] else 'false'))
    o.append('};')
    c = L['church']
    o.append('constexpr float GAlChurchX = %s, GAlChurchZ = %s, GAlChurchDeg = %s;' % (fmt(c['x']), fmt(c['z']), fmt(c['deg'])))
    o.append('const FAlRect GAlTubes[] = {')
    for t in L['tubes']: o.append('\t{ %s, %s, %s, %s, %s, 0 },' % (fmt(t['x']), fmt(t['z']), fmt(t['l']), fmt(t['w']), fmt(t['deg'])))
    o.append('};')
    o.append('const FAlRect GAlBeds[] = {')
    for t in L['beds']: o.append('\t{ %s, %s, %s, %s, %s, %d },' % (fmt(t['x']), fmt(t['z']), fmt(t['l']), fmt(t['w']), fmt(t['deg']), t['kind']))
    o.append('};')
    p = L['pit']
    o.append('const FAlRect GAlPit = { %s, %s, %s, %s, %s, 0 };' % (fmt(p['x']), fmt(p['z']), fmt(p['l']), fmt(p['w']), fmt(p['deg'])))
    o.append('const FAlFence GAlFences[] = {')
    for f in L['fences']: o.append('\t{ %d, { %s } },' % (f['kind'], ', '.join(pt(q) for q in f['p'])))
    o.append('};')
    o.append('const FAlTree GAlTrees[] = {')
    row = []
    for t in L['trees']:
        row.append('{ %s, %s, %d, %s }' % (fmt(t['x']), fmt(t['z']), t['species'], fmt(t['size'])))
        if len(row) == 4: o.append('\t' + ', '.join(row) + ','); row = []
    if row: o.append('\t' + ', '.join(row) + ',')
    o.append('};')
    o.append('const FAlCar GAlCars[] = {')
    for t in L['cars']: o.append('\t{ %s, %s, %s, %d, %d },' % (fmt(t['x']), fmt(t['z']), fmt(t['deg']), t['kind'], t['color']))
    o.append('};')
    o.append('const FAlPoleLine GAlPoles[] = {')
    for t in L['poles']: o.append('\t{ TEXT("%s"), %s, %d, { %s } },' % (t['name'], fmt(t['spacing']), t['lamps'], ', '.join(pt(q) for q in t['p'])))
    o.append('};')
    with open(path, 'w', encoding='utf-8', newline='\n') as f: f.write('\n'.join(o) + '\n')


def overlay(L, sat, osm, out_dir):
    from PIL import Image, ImageDraw
    os.makedirs(out_dir, exist_ok=True)
    K = 2
    base = Image.open(sat).convert('RGB')
    im = base.resize((base.width * K, base.height * K), Image.LANCZOS)
    dr = ImageDraw.Draw(im, 'RGBA')

    def px(x, z): u, v = P(x, z); return (u * K, v * K)

    def rect(x, z, l, w, deg, **kw):
        a = math.radians(deg); ca, sa = math.cos(a), math.sin(a)
        pts = [px(x + ca * sx * l / 2 - sa * sz * w / 2, z + sa * sx * l / 2 + ca * sz * w / 2) for sx, sz in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        dr.polygon(pts, **kw)
    # OSM geometry under everything (thin white)
    if osm and os.path.exists(osm):
        LAT0, LON0 = 53.950815, 28.240473
        mx = 111320.0 * math.cos(math.radians(LAT0)); my = 111290.0
        for e in json.load(open(osm, encoding='utf-8'))['elements']:
            if e['type'] != 'way' or 'geometry' not in e: continue
            t = e.get('tags', {})
            pts = [osm_to_px((g['lon'] - LON0) * mx, (g['lat'] - LAT0) * my) for g in e['geometry']]
            pts = [(u * K, v * K) for u, v in pts]
            if 'highway' in t: dr.line(pts, fill=(255, 255, 255, 200), width=2)
            elif 'building' in t: dr.line(pts, fill=(255, 255, 255, 230), width=2)
    for r in L['roads']:
        col = {0: (60, 60, 60, 150), 1: (150, 110, 60, 150), 2: (230, 230, 220, 170), 3: (170, 160, 140, 150)}[r['kind']]
        dr.line([px(*p) for p in r['p']], fill=col, width=max(2, int(r['w'] / SCALE * K)), joint='curve')
    dr.line([px(-90.9, 0), px(90.9, 0)], fill=(60, 60, 60, 150), width=int(6.8 / SCALE * K))
    lc = px(*L['loop']['c'])
    for rr, col in ((L['loop']['r'], (60, 60, 60, 150)), (L['loop']['island'], (60, 140, 60, 170))):
        q = rr / SCALE * K
        dr.ellipse([lc[0] - q, lc[1] - q, lc[0] + q, lc[1] + q], fill=col)
    for b in L['beds']: rect(b['x'], b['z'], b['l'], b['w'], b['deg'], fill=[(120, 80, 50, 120), (220, 190, 120, 130), (220, 220, 220, 150), (160, 150, 140, 130)][b['kind']])
    p = L['pit']; rect(p['x'], p['z'], p['l'], p['w'], p['deg'], fill=(20, 40, 90, 150))
    for t in L['tubes']: rect(t['x'], t['z'], t['l'], t['w'], t['deg'], fill=(235, 245, 255, 150), outline=(255, 255, 255, 255))
    for h in L['houses']: rect(h['x'], h['z'], h['l'], h['w'], h['deg'], fill=(255, 150, 40, 110) if h['inside'] else (255, 220, 120, 70), outline=(255, 120, 0, 255))
    c = L['church']; rect(c['x'], c['z'], 17.2, 9.2, c['deg'], outline=(255, 0, 200, 255), fill=(255, 0, 200, 90))
    # the church's entrance end (toward the street) and the wind
    ca, sa = math.cos(math.radians(c['deg'])), math.sin(math.radians(c['deg']))
    dr.line([px(c['x'], c['z']), px(c['x'] - ca * 14.0, c['z'] - sa * 14.0)], fill=(255, 0, 200, 255), width=3)
    w0 = px(-78.0, 78.0); w1 = px(-78.0 - 0.5 * 22.0, 78.0 - 0.866 * 22.0)
    dr.line([w0, w1], fill=(120, 220, 255, 255), width=4)
    dr.ellipse([w1[0] - 6, w1[1] - 6, w1[0] + 6, w1[1] + 6], fill=(120, 220, 255, 255))
    for f in L['fences']:
        dr.line([px(*q) for q in f['p']], fill=[(200, 140, 60, 255), (70, 40, 20, 255), (160, 200, 220, 255), (200, 180, 120, 255)][f['kind']], width=3)
    for t in L['trees']:
        q = px(t['x'], t['z']); r = 2.5 * t['size'] / SCALE * K
        dr.ellipse([q[0] - r, q[1] - r, q[0] + r, q[1] + r], outline=[(230, 230, 120), (240, 150, 40), (220, 200, 60), (190, 120, 50), (200, 230, 120), (160, 200, 110), (60, 150, 90)][t['species']] + (255,), width=2)
    for t in L['cars']: rect(t['x'], t['z'], 4.3, 1.8, t['deg'], fill=(255, 0, 0, 200))
    for pl in L['poles']:
        for q in pl['p']:
            a = px(*q); dr.ellipse([a[0] - 3, a[1] - 3, a[0] + 3, a[1] + 3], fill=(0, 255, 255, 255))
        dr.line([px(*q) for q in pl['p']], fill=(0, 255, 255, 120), width=1)
    # the game's frame: boundary, bases, shops, the paying strip, the fallback capture points
    o = px(0, 0); rr = RADIUS / SCALE * K
    dr.ellipse([o[0] - rr, o[1] - rr, o[0] + rr, o[1] + rr], outline=(255, 255, 0, 255), width=4)
    for z, col in ((-SPAWN, (70, 140, 255, 255)), (SPAWN, (255, 80, 60, 255))):
        q = px(0, z); r = 16 / SCALE * K
        dr.ellipse([q[0] - r, q[1] - r, q[0] + r, q[1] + r], outline=col, width=4)
    for s in SHOPS:
        q = px(*s); r = 6 / SCALE * K
        dr.ellipse([q[0] - r, q[1] - r, q[0] + r, q[1] + r], outline=(0, 255, 255, 255), width=4)
    rect(0, 0, 124, 9, 0, outline=(255, 200, 60, 255))
    for x, z in ((-50.4, 0), (0, 0), (50.4, 0), (0, -38.5), (0, 38.5)):
        q = px(x, z); r = 12 / SCALE * K
        dr.ellipse([q[0] - r, q[1] - r, q[0] + r, q[1] + r], outline=(255, 255, 255, 255), width=2)
    dr.line([px(-RADIUS, 0), px(RADIUS, 0)], fill=(255, 255, 0, 90), width=1)
    dr.line([px(0, -RADIUS), px(0, RADIUS)], fill=(255, 255, 0, 90), width=1)
    dr.text((12, 10), 'Alesino plan over the reference picture. 1 px = %.3f m, picture is north-up within %.1f deg (OSM fit, white lines).' % (SCALE, abs(NORTH_DEG)), fill=(255, 255, 255, 255))
    dr.text((12, 26), 'yellow: boundary R = 105 m; blue / red: bases; cyan: shops; white rings: capture points; orange: houses; magenta: church', fill=(255, 255, 255, 255))
    im.save(os.path.join(out_dir, 'alesino-plan-overlay.png'))
    return os.path.join(out_dir, 'alesino-plan-overlay.png')


if __name__ == '__main__':
    L = build()
    os.makedirs(GEN, exist_ok=True)
    json.dump(L, open(os.path.join(GEN, 'layout.json'), 'w', encoding='utf-8'), indent=1)
    write_inl(L, os.path.join(ROOT, 'Source', 'RobotDuel', 'Private', 'RobotVillageLayout.inl'))
    print('scale %.4f m/px  north offset %.2f deg  street %.2f deg  origin px (%.1f, %.1f)' % (SCALE, NORTH_DEG, ROAD_DEG, ORIGIN[0], ORIGIN[1]))
    worst = 0.0
    for name, uv, en in CONTROL:
        e, n = px_to_osm(*uv)
        r = math.hypot(e - en[0], n - en[1]); worst = max(worst, r)
        print('  control %-36s residual %.1f m' % (name, r))
    print('worst residual %.1f m' % worst)
    for h in L['houses'][:16]: print('  %-18s x %7.1f z %7.1f  r %.0f m  deg %.0f  %s' % (h['name'], h['x'], h['z'], math.hypot(h['x'], h['z']), h['deg'], 'inside' if h['inside'] else 'backdrop'))
    print('  church x %.1f z %.1f deg %.1f; loop %s; pit %s' % (L['church']['x'], L['church']['z'], L['church']['deg'], L['loop'], L['pit']))
    print('  houses %d (inside %d), trees %d, tubes %d, fences %d' % (len(L['houses']), sum(1 for h in L['houses'] if h['inside']), len(L['trees']), len(L['tubes']), len(L['fences'])))
    if len(sys.argv) > 2 and sys.argv[1] == 'overlay':
        print(overlay(L, sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None, os.path.join(ROOT, 'Saved', 'AlesinoReview', 'plan')))
