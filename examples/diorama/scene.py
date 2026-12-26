"""Where the tap gets its water: a cut-open island on a table, from the rain to the houses.

    python3 examples/diorama/scene.py --all --out <dir>

Rain and snow on the mountain, the reservoir behind its dam, the river to the sea, and ground water
pumped from the layer it lies in to the houses. The camera goes slowly round; the clouds drift with
their rain, the wind turbines turn and the boat sails. The land is in `island.py`; everything on it
is placed by the height of the land under it.
"""

import math
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[2] / "python"), str(Path(__file__).resolve().parents[1])]

import island as I  # noqa: E402
import palladion  # noqa: E402
from palladion import Dot, Mobject, Scene, Text, Wait  # noqa: E402
from palladion.core import Group, Light, ParametricCurve  # noqa: E402
from palladion.expr import cos, mod, sin, time  # noqa: E402
from solid import (TAU, Orbit, ball, box, facing, join, lathe, lattice, linear, moved, polygons, rounded_union, solid, stretched,  # noqa: E402
                   tube, turn_z)

LENGTH = 10.0
t = time()
rng = np.random.default_rng(7)

scene = Scene(fps=60, background="#f3b79a")
view = Orbit(eye=(10.6, -13.6, 8.6), look=(0.46, -0.02, 0.22), fov_degrees=34.5, azimuth=0.022 * t)

# ---------------------------------------------------------------- lamps: all of them, in one place
sun = Light(kind="directional", key="sun", casts_shadows=True)  # low and warm, with long shadows
sun.rotation = facing((-0.80, 0.22, 0.52))
sun.color, sun.illuminance = (1.0, 0.76, 0.50), 7.8
evening = Light(kind="sky", key="evening", color=(0.30, 0.40, 0.66), horizon=(0.60, 0.46, 0.40), ground=(0.25, 0.20, 0.18))  # a blue evening: lavender shadows, blue water
evening.illuminance = 1.0
fill = Light(kind="fill", key="fill")  # what the island and the table send back: its colour and strength follow from theirs, the sun's and the sky's
eye = view.camera()
eye.exposure = 0.38

# ---------------------------------------------------------------- materials, and the creases of what is made of them
PAINT = {name: dict(colour=c, roughness=r) for name, c, r in (
    ("grass", "#7cc255", .8), ("meadow", "#a5cf5e", .8), ("sand", "#efd59a", .8), ("rock", "#8f8ea6", .75), ("snow", "#f4f8ff", .6),
    ("soil", "#8a5a3c", .85), ("clay", "#c07a4b", .85), ("aquifer", "#3f8fc4", .5), ("bedrock", "#5b566f", .8), ("stone", "#7e7890", .8),
    ("pine", "#2f8f63", .8), ("orange leaf", "#e8993f", .8), ("green leaf", "#58ab4e", .8), ("trunk", "#7a4d35", .8), ("wood", "#b98255", .7),
    ("cream", "#fbeede", .6), ("white", "#ffffff", .4), ("mustard", "#f3b63f", .5), ("coral", "#ef6a53", .5), ("teal", "#27798c", .5),
    ("concrete", "#d5d2cf", .7), ("road", "#6a6d80", .8), ("line", "#fff3d0", .7), ("pipe", "#28b7e6", .3), ("cloud", "#ffffff", .9),
    ("table", "#f3b79a", .9))}
for name, crease in dict(trunk=50, pine=45, pipe=50, white=40, concrete=40, wood=50).items():  # over the step between two sides
    PAINT[name]["crease"] = crease
PAINT["window"] = dict(colour="#ffd27a", roughness=.4, emission=tuple(1.1 * c for c in linear("#ffc766")))
PAINT["water"] = dict(colour="#2fa6c9", roughness=.15, opacity=.78)  # becomes water that tints by its depth and reflects
PAINT["river"] = dict(colour="#2fa6c9", roughness=.15, opacity=.85)
PAINT["fall"] = dict(colour="#dff4fa", roughness=.4, opacity=.9, crease=60)
PAINT["rain"] = dict(colour="#7fd0f0", roughness=.3, opacity=.6, crease=50)

parts = defaultdict(list)  # what stands still, by material: each is one mesh in the end
taken = []  # (x, y, radius) where no tree may stand


def put(paint, *shapes):
    parts[paint] += shapes


def land(x, y):
    return float(I.height(x, y))


# ---------------------------------------------------------------- land and water
for layers in (I.zones(), I.strata()):
    for name, shape in layers.items():
        put(name, shape)
for _ in range(46):  # stones showing in the cut faces
    x, y, top = I.EDGE[rng.integers(len(I.EDGE))]
    z = rng.uniform(-1.55, 0.15)
    r = rng.uniform(0.05, 0.13) * (1.25 if z < -1 else 0.8)
    if z < top - 0.35:
        put("stone", moved(stretched(ball(r, 12), (rng.uniform(0.8, 1.4), rng.uniform(0.8, 1.4), rng.uniform(0.6, 0.9))), (x, y, z)))
put("table", (np.array([(-400, -400, I.FLOOR), (400, -400, I.FLOOR), (400, 400, I.FLOOR), (-400, 400, I.FLOOR)]), np.array([(0, 1, 2), (0, 2, 3)])))

sea = I.water((I.Z < I.SEA) & (I.seaward(I.X, I.Y) > -1.0), I.SEA)
lake = I.water((I.Z < I.LAKE) & (I.lakeward(I.X, I.Y) < 1.42) & (I.Y > 1.55), I.LAKE)
along = np.linspace(0, 1, len(I.RIVER))
mouth = int(np.argmax((I.ground(*I.RIVER.T) < I.SEA - 0.02) & (along > 0.4))) + 4
reach = slice(12, mouth)
level = I.river_level(along[reach]) + 0.004
level += np.linspace(0, 1, 7)[np.clip(np.arange(len(level)) - len(level) + 7, 0, 6)] * (I.SEA - 0.01 - level)  # its end lies under the sea's surface
level = level[:, None]
river = I.ribbon(I.RIVER[reach], 1.96 * I.river_width(along[reach]), lambda p: np.broadcast_to(level, p.shape[:2]))

# ---------------------------------------------------------------- the dam: an arc of one cross-section, and its spillway
bend = np.linspace(-0.62, 0.62, 25)
out = np.stack([np.sin(bend), -np.cos(bend)], 1)
crest = np.array([1.55, 2.95]) + 1.58 * out


def extruded(section, where, closed):
    """A cross-section (distance outwards, height) carried along the crest."""
    s = np.array(section)
    p = np.concatenate([np.column_stack([crest[i] + out[i] * s[:, :1], s[:, 1]]) for i in where])
    n = len(s)
    faces = [(i * n + a, i * n + (a + 1) % n, (i + 1) * n + (a + 1) % n, (i + 1) * n + a) for i in range(len(where) - 1) for a in range(n if closed else n - 1)]
    if closed:
        faces += [tuple(range(n))[::-1], tuple((len(where) - 1) * n + a for a in range(n))]
    return polygons(p, faces)


top = I.LAKE
put("concrete", extruded([(0.075, top + 0.17), (0.075, top + 0.06), (0.10, top - 0.1), (0.24, 0.35), (-0.055, 0.35), (-0.055, top + 0.17)], range(25), True),
    *(moved(box(0.05, 0.05, 0.09), (*(crest[i] + out[i] * 0.06), top + 0.17), turn_z(bend[i])) for i in range(2, 24, 3)))
fall = extruded([(0, top + 0.015), (0.09, top + 0.01), (0.13, top - 0.06), (0.19, top - 0.35), (0.265, 0.74), (0.34, 0.70)], range(9, 16), False)

# ---------------------------------------------------------------- the road and its bridge
beside_river = I.distance(I.RIVER, *I.ROAD.T)[0]


def road_level(points, i=slice(None)):
    """On the land, and level over the river."""
    deck = np.where(beside_river[i] < 0.75, 0.62, -9.0)
    return np.maximum(I.height(points[..., 0], points[..., 1]), deck[:, None] if points.ndim == 3 else deck)


on_block = (np.abs(I.ROAD) <= I.HALF + 1e-3).all(1)
put("road", I.ribbon(I.ROAD, 0.27, lambda p: road_level(p, on_block) + 0.022))
for i in range(2, len(I.ROAD) - 3, 4):
    a, b = I.ROAD[i], I.ROAD[i + 2]
    middle = (a + b) / 2
    if np.abs(middle).max() < I.HALF - 0.1:
        dash = box(np.linalg.norm(b - a) * 0.62, 0.018, 0.004)
        put("line", moved(dash, (*middle, road_level(middle, i + 1) + 0.026), turn_z(math.atan2(*(b - a)[::-1]))))
k = int(np.argmin(beside_river))
across = turn_z(math.atan2(*(I.ROAD[k + 2] - I.ROAD[k - 2])[::-1]))
bridge = [moved(box(1.15, 0.035, 0.10), (0, s * 0.165, 0.60)) for s in (-1, 1)] + [moved(box(0.09, 0.32, 0.55), (s * 0.36, 0, 0.08)) for s in (-1, 1)]
put("concrete", moved(join(*bridge), (*I.ROAD[k], 0), across))


# ---------------------------------------------------------------- the village
def house(x, y, turn, w, d, h, walls, roof):
    rise, eaves, thick = d * 0.62, 0.045, 0.032
    over = eaves / (d / 2)  # the roof runs on past the wall by this share of its half width
    made = [(walls, box(w, d, h)),
            (walls, polygons([(sx * w / 2, sy * d / 2, z) for sx in (-1, 1) for sy, z in ((-1, h), (1, h), (0, h + rise - 0.02))], [(0, 2, 1), (3, 4, 5)])),
            ("cream", moved(box(0.055, 0.055, 0.17), (w * 0.24, d * 0.16, h + rise * 0.45))),
            ("wood", moved(box(0.075, 0.014, 0.145), (0, -d / 2 - 0.003, 0.03)))]
    for s in (-1, 1):
        n = np.array([0, s * rise, d / 2]) / math.hypot(rise, d / 2)
        low, high = np.array([0, s * d / 2 * (1 + over), h - rise * over]), np.array([0, -s * 0.004, h + rise])
        p = [np.array([sx * (w / 2 + eaves), 0, 0]) + q + n * z for z in (0, thick) for sx in (-1, 1) for q in (low, high)]
        made.append((roof, polygons(p, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6)])))
        made += [("window", moved(box(0.075, 0.012, 0.085), (q * w * (0.27 if s > 0 else 0.30), s * (d / 2 + 0.003), h * 0.40))) for q in (-1, 1)]
        made += [("window", moved(box(0.012, 0.07, 0.08), (s * (w / 2 + 0.003), 0, h * 0.42))),
                 ("window", moved(box(0.012, 0.05, 0.05), (s * (w / 2 + 0.003), 0, h + 0.03)))]
    for paint, shape in made:
        put(paint, moved(shape, (x, y, land(x, y) - 0.03), turn_z(turn)))
    taken.append((x, y, 0.42))


for plot in ((-3.75, -2.30, 0.25, 0.46, 0.36, 0.30, "cream", "coral"), (-3.05, -1.95, -0.05, 0.40, 0.33, 0.26, "white", "teal"),
             (-2.25, -1.85, 0.12, 0.50, 0.36, 0.30, "cream", "coral"), (-1.40, -2.02, -0.2, 0.40, 0.32, 0.27, "mustard", "teal"),
             (-3.55, -3.62, 0.1, 0.42, 0.33, 0.27, "mustard", "teal"), (-2.72, -3.38, -0.12, 0.46, 0.36, 0.30, "white", "coral"),
             (-1.75, -3.45, 0.18, 0.42, 0.33, 0.27, "cream", "teal"), (-0.85, -3.25, 0.5, 0.44, 0.34, 0.28, "cream", "coral"),
             (-2.75, -1.15, 0.3, 0.40, 0.32, 0.26, "cream", "coral"), (3.42, -0.12, 0.45, 0.46, 0.36, 0.29, "cream", "coral"),
             (2.62, -0.42, 0.30, 0.38, 0.30, 0.25, "white", "teal"), (4.25, 0.30, 0.6, 0.38, 0.30, 0.25, "mustard", "teal")):
    house(*plot)

# ---------------------------------------------------------------- water tower and treatment tanks
x, y = -1.15, -0.75
z = land(x, y)
taken.append((x, y, 0.5))
put("white", moved(lathe([(0, 0.62), (0.10, 0.63), (0.21, 0.70), (0.235, 0.78), (0.235, 1.0), (0.225, 1.02)], 32), (x, y, z)))
put("coral", moved(lathe([(0.25, 1.015), (0.25, 1.035), (0.14, 1.14), (0.03, 1.19), (0.02, 1.26), (0, 1.27)], 32), (x, y, z)))
for k in range(5):
    c, s = math.cos(k * TAU / 5 + 0.3), math.sin(k * TAU / 5 + 0.3)
    put("white", tube([(x + c * 0.24, y + s * 0.24, z - 0.04), (x + c * 0.17, y + s * 0.17, z + 0.72)], 0.016, 10))
put("pipe", tube([(x, y, z - 0.05), (x, y, z + 0.66)], 0.032, 14))
for x, y, r in ((-0.02, 0.72, 0.20), (-0.02, 1.22, 0.20), (-0.52, 0.98, 0.17)):
    z = land(x, y) - 0.02
    taken.append((x, y, 0.36))
    put("concrete", moved(lathe([(r, 0), (r, 0.17), (r - 0.025, 0.17), (r - 0.025, 0.12), (0, 0.12)], 32), (x, y, z)))
    put("pipe", moved(lathe([(r - 0.026, 0.121), (r - 0.026, 0.135)], 32), (x, y, z)))

# ---------------------------------------------------------------- wind turbines
WIND = np.array([0.55, -0.83, 0]) / math.hypot(0.55, 0.83)  # where they face
SIDE = np.array([0.83, 0.55, 0]) / math.hypot(0.55, 0.83)
rotors = []
for k, (x, y, size, start) in enumerate(((4.15, 3.55, 1.0, 0.35), (3.05, 4.25, 0.92, 1.1), (4.45, 2.15, 0.82, 0.8))):
    z = land(x, y) - 0.04
    taken.append((x, y, 0.35))
    hub = np.array([x, y, z + 1.75 * size]) + WIND * 0.08 * size
    put("white", moved(lathe([(0.05 * size, 0), (0.028 * size, 1.75 * size)], 18), (x, y, z)), moved(ball(0.062 * size, 16)[:2], hub - WIND * 0.06 * size))
    blades = [moved(ball(0.045 * size, 14)[:2], WIND * 0.015 * size)]
    for b in range(3):
        a = start + b * TAU / 3
        length = math.cos(a) * SIDE + math.sin(a) * np.array([0, 0, 1])
        chord = -math.sin(a) * SIDE + math.cos(a) * np.array([0, 0, 1])
        p = [(length * r + chord * c * w + WIND * f * 0.016) * size for r, w in ((0.02, 0.05), (0.12, 0.095), (0.5, 0.06), (0.86, 0.028))
             for c, f in ((-0.35, -0.5), (0.65, -0.5), (0.65, 0.5), (-0.35, 0.5))]
        q, tr = polygons(p, [(3, 2, 1, 0), (12, 13, 14, 15)])
        blades.append((q, np.vstack([tr, lattice(4, 4)])))
    rotor = solid(join(*blades), key=f"rotor{k}", **PAINT["white"])
    half = -math.pi * (0.24 + 0.05 * k) * t  # clockwise from the front, a turn in about four seconds
    rotor.translation = tuple(hub)
    rotor.rotation = (WIND[0] * sin(half), WIND[1] * sin(half), 0, cos(half))
    rotors.append(rotor)

# ---------------------------------------------------------------- a van on the road
a = math.atan2(*(I.ROAD[45] - I.ROAD[43])[::-1])
place = (*I.ROAD[44], road_level(I.ROAD[44], 44) + 0.03)
wheel = moved(lathe([(0.028, -0.012), (0.028, 0.012)], 14), turn=[[1, 0, 0], [0, 0, 1], [0, -1, 0]])
for paint, shape in (("coral", join(moved(box(0.27, 0.12, 0.115), (-0.02, -0.06, 0.025)), moved(box(0.075, 0.115, 0.07), (0.15, -0.06, 0.025)))),
                     ("teal", moved(box(0.045, 0.122, 0.042), (0.098, -0.06, 0.083))),
                     ("road", join(*(moved(wheel, (sx, sy, 0.028)) for sx in (-0.09, 0.12) for sy in (-0.12, 0))))):
    put(paint, moved(shape, place, turn_z(a)))

# ---------------------------------------------------------------- the boat, sailing along its heading
hull = polygons([(-0.24, 0, 0.10), (-0.18, -0.085, 0.10), (0.1, -0.09, 0.10), (0.30, 0, 0.115), (0.1, 0.09, 0.10), (-0.18, 0.085, 0.10), (-0.17, 0, -0.03), (0.16, 0, -0.03)],
                [(0, 1, 2, 3, 4, 5), (0, 6, 1), (1, 6, 7, 2), (2, 7, 3), (3, 7, 4), (4, 7, 6, 5), (5, 6, 0)])
sails = polygons([(-0.17, 0.012, 0.17), (0.035, -0.012, 0.17), (0.035, 0.012, 0.70), (0.06, 0.012, 0.17), (0.25, -0.012, 0.17), (0.06, 0.012, 0.60)], [(0, 1, 2), (3, 4, 5)])
HEADING, SAILED = 0.6, 0.055 * t
rock = 0.022 * sin(1.9 * t)  # rolls about its keel
boat = Group(solid(hull, key="hull", **PAINT["coral"]), solid(sails, key="sails", **PAINT["white"]),
             solid(tube([(0.045, 0, 0.08), (0.045, 0, 0.74)], 0.009, 8), key="mast", **PAINT["wood"]), key="boat")
boat.translation = (3.55 + math.cos(HEADING) * SAILED, -3.65 + math.sin(HEADING) * SAILED, I.SEA + 0.006 * sin(1.3 * t))
c, s = math.cos(HEADING / 2), math.sin(HEADING / 2)
boat.rotation = (c * sin(rock), s * sin(rock), s * cos(rock), c * cos(rock))  # the roll, then the heading


# ---------------------------------------------------------------- trees
def grow(count=176):
    """Trees thrown at the land one after another; one that lands on a bad place is thrown again.

    `u` is one stream of random numbers and a throw may begin at any place in it, so what decides
    is worked out for every place at once and the throwing only looks it up."""
    u = rng.random(20000)
    x, y = -4.75 + 9.5 * u[:-1], -4.75 + 9.5 * u[1:]
    h = I.height(x, y)
    to_river, along = I.distance(I.RIVER, x, y)
    e = 0.08
    steep = np.hypot(I.height(x + e, y) - I.height(x - e, y), I.height(x, y + e) - I.height(x, y - e)) / (2 * e)
    good = ((h >= 0.47) & (h <= 2.05) & (to_river >= 0.42 + 0.2 * along) & (I.distance(I.ROAD, x, y)[0] >= 0.27) & (I.lakeward(x, y) >= 1.62) & (steep <= 1.5))
    for ax, ay, r in taken:
        good &= (x - ax) ** 2 + (y - ay) ** 2 >= (r * 0.85) ** 2
    thin = I.hills(x * 0.9 + 50, y * 0.9, 3) < 0.52  # between the clumps few are kept
    done, i = np.zeros((0, 2)), 0
    while len(done) < count:
        k, i = i, i + 2
        if not good[k]:
            continue
        if thin[k]:
            i += 1
            if u[i - 1] < 0.82:
                continue
        if ((done - (x[k], y[k])) ** 2 @ (1, 1) < 0.045).any():
            continue
        done = np.vstack([done, (x[k], y[k])])
        size, turn, i = 0.75 + 0.5 * u[i], 6 * u[i + 1], i + 2
        at, pine = (x[k], y[k], h[k]), h[k] > 0.95
        if not pine:
            pine, i = u[i] < 0.55, i + 1
        if pine:
            put("trunk", moved(lathe([(0.028 * size, 0), (0.022 * size, 0.16 * size)], 8), at - np.array([0, 0, 0.03])))
            for r, low, high in ((0.155, 0.10, 0.30), (0.125, 0.215, 0.41), (0.088, 0.325, 0.54)):
                skirt = [(0, low * size + 0.012), (r * size * 0.93, low * size), (r * size, low * size + 0.016), (0.012 * size, high * size), (0, high * size + 0.006)]
                put("pine", moved(lathe(skirt, 14, turn), at - np.array([0, 0, 0.02])))
        else:
            put("trunk", moved(lathe([(0.026 * size, 0), (0.02 * size, 0.2 * size)], 8), at - np.array([0, 0, 0.03])))
            leaf, i = "orange leaf" if u[i] < 0.30 else "green leaf", i + 1
            for dx, dy, dz, r in ((0, 0, 0.27, 0.125), (0.07, 0.03, 0.22, 0.085), (-0.06, 0.05, 0.235, 0.08), (0.01, -0.07, 0.21, 0.08)):
                put(leaf, moved(stretched(ball(r * size, 16), (1, 1, 0.92)), turn_z(turn) @ np.array([dx, dy, dz]) * size + at))


grow()

# ---------------------------------------------------------------- the main in the cut face: from the ground water up to the houses
front = -I.HALF - 0.012
put("pipe", tube([(-4.55, front, -0.30), (-0.35, front, -0.30), (-0.2, front, -0.33), (-0.12, front, -0.45), (-0.12, front, -0.98)], 0.055, 18))
for x in (-4.2, -3.1, -2.0, -0.9):
    put("pipe", tube([(x, front, -0.30), (x, front, land(x, -I.HALF) + 0.02)], 0.032, 14))
    put("white", moved(lathe([(0.072, -0.05), (0.072, 0.05)], 20), (x, front, -0.30), [[0, 0, 1], [0, 1, 0], [-1, 0, 0]]))
put("white", moved(lathe([(0.10, -0.14), (0.10, 0.12), (0.06, 0.15)], 22), (-0.12, front, -0.98)))

# ---------------------------------------------------------------- clouds, and rain under the first
PUFFS = ((0, 0, .06, .50), (.52, .05, -.02, .38), (-.55, -.02, -.03, .40), (.95, 0, -.12, .25), (-1.0, .04, -.13, .26), (.24, -.22, -.08, .34),
         (-.28, -.24, -.08, .33), (.2, .2, .2, .34))
SQUASH = np.array([1.05, 1, 0.86])
sky = []
for k, (x, y, z, size) in enumerate(((-2.35, 1.35, 4.55, 1.0), (0.75, 3.2, 4.15, 0.74), (3.6, -0.9, 4.0, 0.62))):
    puffs = rounded_union([(np.array([px, py * 1.2, pz]) * size / SQUASH, r * size) for px, py, pz, r in PUFFS], 0.045 * size + 0.008, 0.045 * size)
    cloud = solid(stretched(puffs, SQUASH), key=f"cloud{k}", **PAINT["cloud"])
    drift = 0.03 + 0.008 * k
    cloud.translation = (x + drift * t, y - 0.35 * drift * t, z)
    sky.append(cloud)

# Each column of drops repeats itself every SPAN, so it may fall by one span and start again: the
# drops come out of the cloud and go into the land, and the seam is never seen.
SPAN = 0.48
drops = []
for _ in range(24):
    x, y, low, long = rng.uniform(-0.62, 0.62), rng.uniform(-0.42, 0.34), rng.uniform(0, SPAN), rng.uniform(0.12, 0.20)
    top = -0.41 + low  # inside the cloud, from its middle
    fall_to = land(x - 2.35, y + 1.35) - 4.55 - SPAN
    drops += [moved(lathe([(0, 0), (0.013, 0.02), (0.008, long), (0, long + 0.02)], 8), (x, y, z)) for z in np.arange(top, fall_to, -SPAN)]
rain = solid(join(*drops), key="rain", **PAINT["rain"])
rain.translation = (-2.35 + 0.03 * t, 1.35 - 0.0105 * t, 4.55 - mod(2.2 * t, SPAN))

# ---------------------------------------------------------------- words, and the lines that hold on to what they name
INK = "#3a2a2e"


def leader(start, to, key):
    """A line from a label to a point of the scene, wherever the camera shows it."""
    x, y = view.screen(to)
    line = ParametricCurve(lambda u: (start[0] + u * (x - start[0]), start[1] + u * (y - start[1])), (0, 1), key=key + ".line")
    line.stroke_color, line.stroke_opacity, line.stroke_width, line.fill_opacity = [int(INK[i:i + 2], 16) / 255 for i in (1, 3, 5)], 1, 0.022, 0
    dot = Dot(radius=0.045, color=INK, key=key + ".dot")
    dot.node.translation = (x, y, 0)
    return Mobject(line), dot


words = [Text("Where the tap", font_size=34, color=INK, key="title1").move_to((-5.25, 3.35, 0)),
         Text("gets its water", font_size=34, color=INK, key="title2").move_to((-5.25, 2.78, 0))]
for text, at, start, to in (("rain and snow", (-5.35, 1.55, 0), (-4.25, 1.55), (-3.0, 1.6, 3.0)), ("reservoir", (3.05, 3.6, 0), (2.62, 3.36), (2.45, 2.3, 1.32)),
                            ("ground water", (-5.4, -2.75, 0), (-4.95, -2.5), (-3.4, -5.0, -0.9))):
    words += [Text(text, font_size=22, color=INK, key=text).move_to(at), *leader(start, to, text)]

still = [solid(join(*shapes), key=paint, **PAINT[paint]) for paint, shapes in parts.items()]
still += [solid(shape, key=key, **PAINT[paint]) for key, paint, shape in (("sea", "water", sea), ("lake", "water", lake), ("river", "river", river), ("fall", "fall", fall))]
scene.add(*(Mobject(n) for n in (*still, *rotors, boat, *sky, rain, eye, sun, evening, fill)), *words)
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    palladion.run(scene)
