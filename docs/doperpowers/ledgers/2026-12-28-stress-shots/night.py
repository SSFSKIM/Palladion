"""At a ship's rail at night: she has heard him before the lens has. Five seconds, one set-up; the focus goes from her to him.

Everything is in metres. LENS=0 draws it sharp. STILL=2.4 holds everything as it stands about then, in every frame. PINS=1 on top of
that draws frame k through one point of the lens, the k-th of 1597 that lie evenly over it, 1.1 times as wide and high: `mean.py` makes the
exact picture of them, the mean of their light before the look. PLAIN=1 leaves out what the camera's finish adds.
"""
import math
import os

import numpy as np
import palladion as P

D = P.DEGREES
END, FPS = 5.0, 24
OPEN = .045 * float(os.environ.get("LENS", "1"))                  # how wide the lens is: 75 mm at T1.7
STILL = float(os.environ["STILL"]) if os.environ.get("STILL") else None
PINS = bool(os.environ.get("PINS"))
PLAIN = bool(os.environ.get("PLAIN")) or PINS
FOV = 21 * D

scene = P.Scene(fps=FPS, sky="#27395c", background="#000000")
scene.sky.strength = .10
view = scene.camera


def person(name, at, turn, **more):
    return P.Figure(name, **more).rotate(turn * D, axis=P.OUT).shift((*at, 0))


her, him = person("two-mother", (-.13, 0), 32, eye_light=.8), person("two-roman", (.42, 3.15), 6, eye_light=.8)

# ---------------------------------------------------------------- where the camera stands, and what is sharp
t = P.time() if STILL is None else STILL
goes = P.stops({-1: 0, 6: 1}, time=t)
eye = (.03 + .10 * goes, -1.52 + .05 * goes, 1.50 + .015 * goes)
aim = (.135, 2.0, 1.475)
NEAR, FAR = 1.46, 4.55                                              # to her eyes, and to his
sharp = P.stops({1.75: NEAR, 3.05: FAR}, ratio=True, time=t)

# ---------------------------------------------------------------- the ship: a deck, a rail along its side, ropes that go up from it
WOOD, IRON, HEMP = "#5a3b25", "#23262b", "#8d7a58"
SIDE = .86                                                          # where the rail runs, away from us
planks = [P.Box(.135, 14, .04, bevel=.004, color=c, roughness=r).move_to((x, 4.6, -.02))
          for x, c, r in zip(np.arange(-3.0, SIDE, .14), np.random.default_rng(3).choice(["#4c3524", "#5a4029", "#44301f", "#503823"], 40), np.random.default_rng(4).uniform(.28, .5, 40))]
rail = P.Box(.10, 14, .045, bevel=.015, color=WOOD, roughness=.42).move_to((SIDE, 4.7, 1.02))
foot = P.Box(.09, 14, .10, bevel=.01, color=WOOD, roughness=.55).move_to((SIDE, 4.7, .05))


def turned(y):
    """A turned post of the rail."""
    radius = lambda z: .016 + .013 * math.exp(-((z - .30) / .10) ** 2) + .009 * math.exp(-((z - .74) / .07) ** 2) + .006 * math.exp(-((z - .97) / .03) ** 2)
    n, z = 20, np.linspace(.08, 1.0, 46)
    a = np.arange(n) / n * 2 * np.pi
    pts = np.array([(SIDE + radius(h) * math.cos(b), y + radius(h) * math.sin(b), h) for h in z for b in a])
    tri = [(i * n + j, i * n + (j + 1) % n, (i + 1) * n + j) for i in range(len(z) - 1) for j in range(n)] + [(i * n + (j + 1) % n, (i + 1) * n + (j + 1) % n, (i + 1) * n + j) for i in range(len(z) - 1) for j in range(n)]
    return pts, np.array(tri)


def joined(parts):
    pts, tri, k = [], [], 0
    for p, f in parts:
        pts.append(p), tri.append(f + k)
        k += len(p)
    return np.concatenate(pts), np.concatenate(tri)


posts = P.Mesh(*joined([turned(y) for y in np.arange(-1.2, 11, .22)]), normals="smooth", color="#6b4a30", roughness=.45)


def tube(points, radius, n=8):
    """A round tube through points, each with its radius."""
    points = np.asarray(points, float)
    way = np.gradient(points, axis=0)
    way /= np.linalg.norm(way, axis=1, keepdims=True)
    side = np.cross(way, (.31, .87, .38))
    side /= np.linalg.norm(side, axis=1, keepdims=True)
    up = np.cross(way, side)
    a = np.arange(n) / n * 2 * np.pi
    r = np.broadcast_to(radius, len(points))[:, None, None]
    pts = points[:, None] + r * (np.cos(a)[None, :, None] * side[:, None] + np.sin(a)[None, :, None] * up[:, None])
    m = len(points)
    tri = [(i * n + j, i * n + (j + 1) % n, (i + 1) * n + j) for i in range(m - 1) for j in range(n)] + [(i * n + (j + 1) % n, (i + 1) * n + (j + 1) % n, (i + 1) * n + j) for i in range(m - 1) for j in range(n)]
    return pts.reshape(-1, 3), np.array(tri)


def rope(a, b, radius):
    """A laid rope: three strands about one line."""
    a, b = np.array(a, float), np.array(b, float)
    long = np.linalg.norm(b - a)
    s = np.linspace(0, 1, max(8, int(long / (radius * 1.1))))
    way = (b - a) / long
    x = np.cross(way, (0.2, 1, .1)); x /= np.linalg.norm(x)
    y = np.cross(way, x)
    strands = []
    for k in range(3):
        turn = 2 * np.pi * (s * long / (radius * 7) + k / 3)
        strands.append(tube(a + s[:, None] * (b - a) + .5 * radius * (np.cos(turn)[:, None] * x + np.sin(turn)[:, None] * y), .55 * radius, 6))
    return joined(strands)


# the shrouds: two stand between the lens and him, more go on behind
top = (SIDE - .5, 1.9, 7.5)
ropes = [rope((SIDE, y, 1.0), (SIDE + (top[0] - SIDE) * .5, y + (top[1] - y) * .5, 4.2), .0095) for y in (1.30, 1.72, 2.14, 5.4, 5.8, 6.2)]
along = lambda y, z: (SIDE + (top[0] - SIDE) * (z - 1) / 6.4, y + (top[1] - y) * (z - 1) / 6.4, z)
steps = [rope(along(1.30, z), along(2.14, z), .0045) for z in (1.32, 1.64, 1.96, 2.28)]
shrouds = P.Mesh(*joined(ropes + steps), normals="smooth", color=HEMP, roughness=.85)

# ---------------------------------------------------------------- the lamp far back on the ship, and those of the harbour
LAMP = (.06, 8.2, 2.02)
flame = P.Sphere(radius=.028, color="#000000", emission="#ffb35a", emission_strength=90).stretch(1.5, 2).move_to(LAMP)
cage = [P.Cylinder(radius=.0045, height=.24, color=IRON, metalness=1, roughness=.5).move_to((LAMP[0] + .075 * math.cos(a), LAMP[1] + .075 * math.sin(a), LAMP[2])) for a in np.arange(6) * math.pi / 3 + .3]
hood = P.Cone(.11, .09, color=IRON, metalness=1, roughness=.45).move_to((LAMP[0], LAMP[1], LAMP[2] + .165))
base = P.Cylinder(radius=.09, height=.025, color=IRON, metalness=1, roughness=.45).move_to((LAMP[0], LAMP[1], LAMP[2] - .13))
post = P.Box(.10, .10, 3.2, bevel=.01, color=WOOD, roughness=.6).move_to((LAMP[0] - .16, LAMP[1] + .10, 1.6))
arm = P.Box(.22, .035, .035, color=IRON, metalness=1, roughness=.5).move_to((LAMP[0] - .07, LAMP[1] + .03, LAMP[2] + .235))

rng = np.random.default_rng(11)
WATER = -2.6
shore, far_lamps = [], []
for k in range(26):                                                 # houses along the shore, black against the sky, some windows lit
    wide, high = rng.uniform(7, 15), rng.uniform(5, 13)
    x, y = -46 + 5.6 * k + rng.uniform(-1, 1), 118 + rng.uniform(-6, 22)
    shore.append(P.Box(wide, 8, high, color="#10141c", roughness=.9).move_to((x, y, WATER + 1 + high / 2)))
    for _ in range(rng.integers(1, 4)):
        far_lamps.append(P.Box(.7, .1, 1.0, color="#000000", emission=str(rng.choice(["#ffb765", "#ffa94d", "#ffd08a"])), emission_strength=float(rng.uniform(5, 14))).move_to(
            (x + rng.uniform(-.38, .38) * wide, y - 4.06, WATER + 1 + rng.uniform(.25, .85) * high)))
for k in range(15):                                                 # lamps on the quay, small and strong
    far_lamps.append(P.Sphere(radius=.11, color="#000000", emission=str(rng.choice(["#ffc37a", "#ffb052", "#ffe2b8", "#9fd0ff"], p=[.4, .35, .15, .1])), emission_strength=float(rng.uniform(90, 250))).move_to(
        (-40 + 6.1 * k + rng.uniform(-2, 2), 104 + rng.uniform(-3, 3), WATER + rng.uniform(3.0, 5.0))))
night = P.Box(520, .5, 150, color="#000000", emission="#1c2d4b", emission_strength=.28, casts_shadows=False).move_to((20, 175, 55))      # the sky behind it all, as light
quay = P.Box(260, 30, 3, color="#0d1118", roughness=.95).move_to((20, 122, WATER - .5))


def ripples(nx=420, ny=520):
    """The harbour's water, finer near us: waves of some centimetres on a sheet that goes to the shore."""
    v = np.linspace(0, 1, ny)
    y = 2.0 + 106 * v ** 2.2
    u = np.linspace(-1, 1, nx)
    x = u[None, :] * (4 + .42 * y[:, None]) + .12 * y[:, None]
    y = np.broadcast_to(y[:, None], x.shape)
    z = np.zeros_like(x)
    r = np.random.default_rng(5)
    for _ in range(46):
        long = r.uniform(.5, 5.0); a = r.normal(1.9, .7); k = 2 * np.pi / long
        fade = np.clip(long / (.012 * y + .25) - .6, 0, 1)
        z += .0045 * long * fade * np.sin(k * (x * math.cos(a) + y * math.sin(a)) + r.uniform(0, 6.3))
    pts = np.stack([x, y, WATER + z], -1).reshape(-1, 3)
    i = np.arange(ny - 1)[:, None] * nx + np.arange(nx - 1)[None]
    i = i.reshape(-1)
    return pts, np.concatenate([np.stack([i, i + 1, i + nx], 1), np.stack([i + 1, i + nx + 1, i + nx], 1)])


water = P.Mesh(*ripples(), normals="smooth", color="#04070c", roughness=.09).shift((.10 * t, -.22 * t, 0))

# ---------------------------------------------------------------- hair that the wind has loosened, over her cheek and out to his side
FACE, LEFT = np.array([math.sin(32 * D), -math.cos(32 * D), 0]), np.array([math.cos(32 * D), math.sin(32 * D), 0])      # where her face looks, and her left
BROW = np.array([-.041, -.144, 1.583])                              # the middle of her forehead as she stands


def lock(seed, many, root, spread, way, long, bow):
    r = np.random.default_rng(seed)
    out = []
    for _ in range(many):
        a = root + r.normal(0, spread, 3)
        l, s = long * r.uniform(.5, 1.15), np.linspace(0, 1, 30)[:, None]
        w = np.array(way) + r.normal(0, .13, 3); w /= np.linalg.norm(w)
        b = np.array(bow) * r.uniform(.4, 1.4) + r.normal(0, .010, 3)
        curl = .007 * r.uniform(.3, 1.4) * np.sin(s * r.uniform(5, 12) + r.uniform(0, 6)) * np.array([.3, .3, 1.])
        out.append(tube(a + s * l * w + s ** 2 * b + s * curl, .00021 * float(os.environ.get('HAIR', 1)) * (1 - .7 * s[:, 0]), 5))
    return joined(out)


side = BROW - .055 * FACE + .072 * LEFT                             # her left temple, at the line of her hair
parts = ((1, 34, side + (0, 0, .015), (.93, -.16, .02), .21, (.02, .0, -.060)), (2, 24, side + (0, 0, -.025), (.90, -.05, -.25), .24, (.03, .02, -.045)),
         (3, 16, side + (0, 0, .040), (.88, -.30, .22), .16, (.05, .0, -.080)), (4, 7, BROW - .012 * FACE + .010 * LEFT + (0, 0, .045), (.70, -.32, -.60), .15, (.03, -.01, -.02)))
middle, own = np.array(her["head"].get_center(), float), np.stack([LEFT, -FACE, (0, 0, 1)])
on_head = lambda p: (np.asarray(p) - middle) @ own.T                # what is added to a part of her lies in its own directions: x to her left, -y forward
locks = []
for k, (seed, many, root, way, long, bow) in enumerate(parts):       # each swings a little by itself about its root
    root, (points, faces) = on_head(root), lock(seed, many, root, .006, way, long, bow)
    one = P.Mesh(on_head(points), faces, normals="smooth", color="#2b1a12", roughness=.34)
    locks.append(one.rotate((3.0 * P.expr.sin(2.1 * t + 1.7 * k) + 1.6 * P.expr.sin(5.3 * t + k)) * D, axis=P.OUT, about_point=tuple(root)))
her["head"].add(*locks)

# ---------------------------------------------------------------- the light: a brazier on deck that we don't see, his lantern, a moon behind
fire = P.Lamp((-.95, -1.75, 2.05), size=(.45, .45), aim=tuple(BROW - (0, 0, .08)), color="#ffbd80", strength=1.4 + .05 * P.expr.sin(7.3 * t) + .03 * P.expr.sin(17.1 * t + 1), only=[her], casts_shadows=True)
deck = P.Lamp((-1.6, 1.1, 2.5), size=(.35, .35), aim=(.42, 3.05, 1.62), color="#ffb878", strength=1.6 + .05 * P.expr.sin(6.1 * t + 2), exclude=[her])
moon = P.Lamp(direction=(.55, .62, .55), color="#9dbcff", strength=.6)

SEA = (7, -5.5, 1.35)
HERS = {0: {"gaze": {"at": SEA, "head": .3}, "left hand": {"at": "belly"}, "right hand": {"at": "right side", "relaxed": 1}, "brows": {"sad": .35}, "mouth": {"press": .1}},
        1.15: {"gaze": {"at": (2.2, .25, 1.50), "head": .10, "blink": False}, "eyes": {"wide": .25}, "mouth": {"oh": .08}, "breath": .6},   # she has heard something, and doesn't turn
        2.55: {"eyes": {"low": .35}, "mouth": {"smile": .35}, "brows": {"sad": .5}},
        3.6: {"gaze": {"at": (1.1, -1.4, 1.15), "head": .5}}}
HIS = {0: {"gaze": {"at": her["head"], "head": .5}, "left hand": {"at": (SIDE - .02, 3.02, 1.05), "palm": "down", "hold": .4}, "right hand": {"at": "right side", "relaxed": 1}, "brows": {"sad": .4}},
       3.35: {"brows": {"sad": .9}, "mouth": {"press": .3}},
       3.75: {"gaze": {"at": (.35, 1.6, .75), "head": .55}, "head": {"nod": .10}}}

scene.add(night, her, him, *planks, rail, foot, posts, shrouds, flame, *cage, hood, base, post, arm, *shore, *far_lamps, quay, water, fire, deck, moon)

# ---------------------------------------------------------------- the camera
ahead = [a - e for a, e in zip(aim, eye)]
size = P.expr.sqrt(sum(c * c for c in ahead))
f = [c / size for c in ahead]
if not PINS:
    view.set(at=eye, look_at=aim, fov=FOV)
    if OPEN:
        view.set(aperture=OPEN, focus=tuple(e + c * sharp for e, c in zip(eye, f)))
else:
    # drawn 1.1 times as wide and high; `mean.py` puts each picture back by the whole number of pixels that the point is aside, and cuts the rest off
    pins = MANY = 1597
    k, part = P.expr.floor(P.time() * FPS + .5), lambda x: x - P.expr.floor(x)
    dense = 1080 / (2 * sharp * math.tan(FOV / 2))                  # pixels to a metre at what is sharp
    r, a = .5 * OPEN * dense * P.expr.sqrt((k + .5) / MANY), 2 * math.pi * part(k * 987 / MANY)      # in pixels
    u, v = (2 * P.expr.floor(.5 * w + .5) / dense for w in (r * P.expr.cos(a), r * P.expr.sin(a)))    # an even number of them
    flat = P.expr.sqrt(f[0] * f[0] + f[1] * f[1])
    right = (f[1] / flat, -f[0] / flat, 0)
    up = (right[1] * f[2] - right[2] * f[1], right[2] * f[0] - right[0] * f[2], right[0] * f[1] - right[1] * f[0])
    off = [u * p + v * q for p, q in zip(right, up)]
    view.set(at=tuple(e + o for e, o in zip(eye, off)), look_at=tuple(a_ + o for a_, o in zip(aim, off)), fov=2 * math.atan(1.1 * math.tan(FOV / 2)))
    if STILL is not None:
        print("sharp at", float(sharp), "m; a metre there is", float(dense), "pixels")
if PLAIN:
    view.finish = None

if STILL is None:
    scene.play(P.Act(her, HERS, blinks=(.55, 2.35)), P.Act(him, HIS, blinks=(2.95,)), P.Wait(END))
else:
    for who, says in ((her, HERS), (him, HIS)):
        now = {}
        for at, pose in says.items():
            now |= pose if at <= STILL else {}
        who.alive.set_value(0)
        who.set_pose(now)
    scene.play(P.Wait((1597 if PINS else 24) / FPS))
P.run(scene)
