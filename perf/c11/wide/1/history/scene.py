"""Boston, the night of 18 April 1775, as Paul Revere, an engraver, might have cut it in copper.

The moon comes out over HMS Somerset. A boat with muffled oars goes under her guns. In the steeple across the water a
lantern is shown, and a second; the oars stop, and the man in the bow gets up to look.

`model.py` makes what stands there, `plate.slang` the lines it is cut in. Everything that moves is worked out here, a
row a frame, and the water is told of it: where the oars went in, where the boat is and who stands in it.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

import model as M

FPS, LENGTH = 60, 8.0
FRAMES = int(FPS * LENGTH) + 1
T = np.arange(FRAMES) / FPS

FIRST, SECOND = 3.05, 4.25  # the lanterns
CATCHES = (-0.45, 1.85)     # when the oars go in
RISE = (4.75, 6.25)         # the man gets up

APART = .00262              # from line to line, as an angle: five and a half pixels of 1080
MOON = np.array((-.232, 1.0, .232))


def ease(x, a, b):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * t * (t * (6 * t - 15) + 10)


def table(values):
    """A value a frame, or several, to read at any moment."""
    v = np.asarray(values, float).reshape(FRAMES, -1)
    t = X.SampledTable(0, LENGTH, v)
    got = tuple(X.sampled(t, X.time(), k) for k in range(v.shape[1]))
    return got if len(got) > 1 else got[0]


# ---------------------------------------------------------------- the light
moon = .08 + .92 * ease(T, .2, 2.0)
sweep = ease(T, .1, 2.3)


def kindled(at):
    """A wick that catches: up, a little over, then steady but alive."""
    t = T - at
    up = np.where(t > 0, 1 - np.exp(-np.maximum(t, 0) / .10), 0) * (1 + .35 * np.exp(-np.maximum(t, 0) / .22))
    return up * (1 + .035 * np.sin(11.3 * T + at) + .03 * np.sin(17.9 * T + 2 * at))


lamps = np.column_stack([kindled(FIRST), kindled(SECOND)])

# ---------------------------------------------------------------- the boat's way: it surges with each stroke, then glides
PERIOD, DRIVE = 2.3, .95
push = np.zeros(FRAMES)
for c in CATCHES:
    push += np.where((T > c) & (T < c + DRIVE), np.sin(np.pi * np.clip((T - c) / DRIVE, 0, 1)) ** 1.2, 0)
speed = np.zeros(FRAMES)
speed[0] = 1.62
for i in range(1, FRAMES):
    speed[i] = speed[i - 1] + (1.25 * push[i - 1] - .24 * speed[i - 1] ** 1.6) / FPS
gone = np.r_[0, np.cumsum((speed[1:] + speed[:-1]) / 2)] / FPS
HEADING = math.radians(-24)
ahead = np.array((math.cos(HEADING), math.sin(HEADING)))
START = np.array((3.46, 17.6)) - gone[-1] * ahead
boat = START + gone[:, None] * ahead
standing = ease(T, *RISE)
bob = .020 * np.sin(1.9 * T + .4) + .012 * np.sin(3.1 * T)
pitch = np.radians(.7 * np.sin(1.7 * T) + 1.2 * np.gradient(speed, T) * .6)
roll = np.radians(1.3 * np.sin(1.35 * T + 1.0) + 1.5 * np.sin(4.2 * (T - RISE[0])) * np.exp(-np.maximum(T - RISE[0], 0) / 1.3) * ease(T, RISE[0], RISE[0] + .5))

# ---------------------------------------------------------------- the camera
s = ease(T, -1.5, 8.8)
eye = np.column_stack([-1.0 + 3.8 * s, -.7 + 4.2 * s, 2.25 - .15 * s])
yaw = np.radians(-6.5 + 6.9 * ease(T, -.6, 6.6))
tilt = np.full(FRAMES, math.radians(5.5))
FOV = 30 * P.DEGREES
look = eye + 20 * np.column_stack([np.sin(yaw) * np.cos(tilt), np.cos(yaw) * np.cos(tilt), np.sin(tilt)])


# ---------------------------------------------------------------- turns, as matrices and as four numbers
def about(axis, a):
    a = np.asarray(a, float)
    c, s, o, i = np.cos(a), np.sin(a), np.zeros_like(a), np.ones_like(a)
    rows = {"x": ((i, o, o), (o, c, -s), (o, s, c)), "y": ((c, o, s), (o, i, o), (-s, o, c)), "z": ((c, -s, o), (s, c, o), (o, o, i))}[axis]
    return np.stack([np.stack(np.broadcast_arrays(*r), -1) for r in rows], -2)


def frame_of(x, up):
    """The turn that takes +x to `x` and keeps +z as near to `up` as it can."""
    x = x / np.linalg.norm(x, axis=-1, keepdims=True)
    y = np.cross(np.broadcast_to(up, x.shape), x)
    y /= np.linalg.norm(y, axis=-1, keepdims=True)
    return np.stack([x, y, np.cross(x, y)], -1)


def four(m):
    from scipy.spatial.transform import Rotation

    q = Rotation.from_matrix(m).as_quat()
    for i in range(1, len(q)):
        if q[i] @ q[i - 1] < 0:
            q[i] = -q[i]
    return q


hold = about("z", np.full(FRAMES, HEADING)) @ about("y", -pitch) @ about("x", roll)
where = np.column_stack([boat, bob])


# ---------------------------------------------------------------- rowing
def stroke(t):
    """Where the oars and the backs are: lean (+ towards the stern), sweep of the blade (+ towards the bow), dip, feather."""
    lean, swing, dip, feather = (np.zeros(len(t)) for _ in range(4))
    for i, now in enumerate(t):
        k = max([c for c in CATCHES if c <= now], default=CATCHES[0])
        a = (now - k) / DRIVE
        last = k == CATCHES[-1]
        if a < 1:  # the drive
            q = a * a * (3 - 2 * a)
            lean[i], swing[i] = 33 - 50 * q, 40 - 72 * (.35 * a + .65 * q)
            dip[i] = 17.5 - 4.4 * (1 - min(1, a / .10)) ** 2 - 6.5 * max(0, (a - .88) / .12) ** 2
            feather[i] = max(0, (a - .92) / .08)
        else:      # the way back; after the last stroke they stop half-way and hold the blades clear
            b = min((now - k - DRIVE) / (PERIOD - DRIVE), 1)
            q = float(ease(b, .06, .97))
            if last:
                q = .46 * float(ease(now - k - DRIVE, .05, 1.35))
            lean[i], swing[i] = -17 + 50 * q, -32 + 72 * q
            dip[i] = 8.0 - 2.2 * math.sin(math.pi * min(b * 1.0, .5 if last else 1)) + (0 if last else 2.1 * max(0, (b - .9) / .1))
            feather[i] = 1 if last else 1 - float(ease(b, .72, .95))
            if last:
                dip[i] += .5 * math.sin(2.1 * now) * float(ease(now, 3.2, 4.2))
    return np.radians(lean), np.radians(swing), np.radians(dip), feather


SIDE = {s: M.boat_side(s / M.HALF, 1.0) for s in M.PINS}
parts, kinds, places, turns = [], {}, [], []


def part(name, make):
    if name not in kinds:
        kinds[name] = len(parts)
        parts.append(make())
    return kinds[name]


which = []


def put(name, make, at, turn):
    """One rigid thing, its place and turn in the boat."""
    which.append(part(name, make))
    places.append(where + np.einsum("tij,tj->ti", hold, np.broadcast_to(at, (FRAMES, 3))))
    turns.append(four(hold @ turn))


dips = []
toward_steeple = math.atan2(M.CHURCH[1] - 21, M.CHURCH[0] - 4)
for n, seat in enumerate(M.SEATS):
    late = .05 * n
    lean, swing, dip, feather = stroke(T - late)
    hip = np.array((seat, 0, M.HIP_Z))
    back = about("z", np.full(FRAMES, math.pi)) @ about("y", lean)
    put("torso", M.torso, hip, back)
    put("legs", M.legs, hip, about("z", np.full(FRAMES, math.pi)))
    neck = hip + np.einsum("tij,j->ti", back, np.array((0, 0, M.NECK)))
    # the heads: down at the oars, then over the shoulder to the light
    turned = ease(T, FIRST + .30 + .22 * n, FIRST + 1.05 + .25 * n)
    face = about("z", math.pi - turned * (math.radians(84 + 10 * n))) @ about("y", .55 * lean * (1 - turned) - .13 * turned)
    put(("cap", "round")[n], lambda n=n: M.head(("cap", "round")[n]), neck, face)
    pin = SIDE[M.PINS[n]] + (0, 0, .06)
    for s in (1, -1):
        d = np.column_stack([np.sin(swing) * np.cos(dip), s * np.cos(swing) * np.cos(dip), -np.sin(dip)])
        up = np.cross(d, np.column_stack([np.cos(swing), -s * np.sin(swing), np.zeros(FRAMES)])) * s
        level = np.cross(up, d)
        a = feather[:, None] * math.radians(78)
        put("oar", M.oar, pin * (1, s, 1), frame_of(d, np.cos(a) * up + np.sin(a) * level))
        hand = pin * (1, s, 1) - .72 * d
        shoulder = hip + np.einsum("tij,j->ti", back, M.SHOULDER * (1, -s, 1))
        reach = hand - shoulder
        far = np.linalg.norm(reach, axis=1)
        r = np.minimum(far, (M.UPPER + M.FORE) * .995)
        way = reach / far[:, None]
        bend = (M.UPPER ** 2 + r ** 2 - M.FORE ** 2) / (2 * r)
        out = np.array((.25, s * .55, -.8)) - way * (way @ np.array((.25, s * .55, -.8)))[:, None]
        out /= np.linalg.norm(out, axis=1)[:, None]
        elbow = shoulder + way * bend[:, None] + out * np.sqrt(np.maximum(M.UPPER ** 2 - bend ** 2, 0))[:, None]
        put("upper", M.upper_arm, shoulder, frame_of(elbow - shoulder, (0, 0, 1)))
        put("fore", M.forearm, elbow, frame_of(hand - elbow, (0, 0, 1)))
        for c in CATCHES:  # where the blade goes in, and where it comes out
            for t, hard in ((c + late, .8), (c + late + DRIVE, 1.0)):
                if s < 0 or t > 0:
                    i = int(np.clip(round(t * FPS), 0, FRAMES - 1))
                    w = where[i] + hold[i] @ (pin * (1, s, 1) + 1.95 * d[i])
                    w[:2] += min(t, 0) * 1.6 * ahead
                    dips.append((w[0], w[1], t, hard))
dips = sorted(dips, key=lambda d: (d[1] > 23.0, -d[2]))[:10]
dips += [(0, 0, 99, 0)] * (10 - len(dips))
put("boat", M.rowboat, (0, 0, 0), about("z", np.zeros(FRAMES)))

# ---------------------------------------------------------------- the man in the bow: a cloak, a cape, a hat
BOW = 2.0
long = .80 + .62 * standing - .03 * np.sin(np.pi * ease(T, RISE[0] - .5, RISE[0] + .4))  # from the hem to the neck; he gathers himself first
SITS, WATCHES = math.radians(196), math.radians(219)  # turned to the rowers, and his face a little more to us
faces = SITS - (SITS - toward_steeple + HEADING - math.radians(8)) * ease(T, FIRST + .75, FIRST + 2.9)
looks = WATCHES - (WATCHES - toward_steeple + HEADING) * ease(T, FIRST + .28, FIRST + 1.25)
tip = .10 * np.sin(np.pi * ease(T, *RISE)) - .02
neck = np.column_stack([BOW + .20 * np.sin(np.pi * np.clip((T - RISE[0]) / (RISE[1] - RISE[0]), 0, 1)) * .5, np.zeros(FRAMES), .13 + long])
put("tricorne", lambda: M.head("tricorne"), neck + (0, 0, -.01), about("z", looks) @ about("y", tip - .16 * ease(T, FIRST + .4, FIRST + 1.2)))


def cloak(length, wide, sway, folds, lift=0.0):
    """A cloth round him from the neck down: `length` and what follows are values that change. v runs from neck to hem."""
    bx, by, bz, st, fc = table(np.column_stack([where + np.einsum("tij,tj->ti", hold, neck), standing, faces + HEADING]))
    t = X.time()

    def at(u, v):
        a = P.TAU * u
        down = length * v                                            # metres of cloth from the neck
        sh = X.minimum(down / .125, 1.0)                              # out over the shoulders,
        sh = sh * sh * (3 - 2 * sh)
        low = X.maximum(down - .13, 0.0)                             # and falling from there
        rx = .096 + .150 * sh + low * (.12 + .50 * (1 - st) * low) * wide + lift
        ry = .096 + .078 * sh + low * (.15 + .40 * (1 - st) * low) * wide + lift
        fold = 1 + folds * low * (.62 * X.sin(7 * a + .7 + 1.2 * v) + .38 * X.sin(11 * a + 2.0 - v)) + .05 * low * X.sin(3 * a + 1.3 * t + 3 * v)
        x, y = ry * X.sin(a) * fold, rx * X.cos(a) * fold            # u = 0 and 1/2 are his sides, 1/4 is before him
        x = x + .16 * (1 - st) * X.maximum(X.sin(a), 0) * low        # over his knees, and over the hands that hold it shut
        x = x + X.maximum(X.sin(a), 0) * (.05 + .07 * (1 - st)) * X.exp(-((down - .30) / .13) * ((down - .30) / .13)) * wide
        wind = sway * low * low * (1 + .30 * X.sin(2.3 * t + 2.0 * v) + .16 * X.sin(3.9 * t + 1.1))
        c, s = X.cos(fc), X.sin(fc)
        return bx + c * x - s * y - .62 * wind, by + s * x + c * y - .25 * wind, bz + .055 - down
    return at


# ---------------------------------------------------------------- what the shaders are told
E = table(eye)
lampA, lampB = (tuple(float(v) for v in l) + (0.,) for l in M.LANTERNS)
cut = dict(eye=E,  apart=APART, moon=table(moon), lamps=table(lamps), lampA=lampA, lampB=lampB)
def cut_in(**kw):
    return P.ShaderMaterial("plate.slang", "Cut", **(dict(near=0., glow=0., air=1., gain=1., time=X.time()) | cut | kw))


town_cut, church_cut, ship_cut = cut_in(air=1., gain=.38), cut_in(air=.40, gain=1.), cut_in(air=.12, gain=.95)
boat_cut, crew_cut = cut_in(near=1., glow=.5, air=0., apart=APART * .85), cut_in(near=1., glow=1., air=0., gain=.55, apart=APART * .60)
cloth = P.ShaderMaterial("plate.slang", "Cloth", cape=0., girth=2., **cut)
cape = P.ShaderMaterial("plate.slang", "Cloth", cape=1., girth=2., **cut)

rng = np.random.default_rng(18)
waves = []
for k in range(14):  # from long swell to ripples, most of them across the view
    long_ = 11.0 * .74 ** k
    a = math.radians(90 + rng.normal(0, 26 + 2.2 * k))
    waves.append((2 * math.pi / long_ * math.cos(a), 2 * math.pi / long_ * math.sin(a), .020 + .0021 * k, rng.uniform(0, 6.28)))

SHIP = np.array((-35.5, 131.0, 0.0))
SHIP_TURN = math.radians(48)


@P.cached
def standing_things():
    near, far = M.town()
    hull, rig, peak = M.ship()
    turn = M.turn_z(SHIP_TURN)
    return near, far, M.church(), M.moved(hull, (0, 0, 0), turn), M.moved(rig, (0, 0, 0), turn), turn @ peak + SHIP, turn @ np.array((-25.2, 0, 21.2)) + SHIP


@P.cached
def mirrored(which, box, size):
    near, far, church, hull, rig, _, _ = standing_things()
    a = M.silhouette((M.moved(hull, SHIP), M.moved(rig, SHIP)) if which == "ship" else (near, far, church), box[0], box[1], 0, box[2], *size)
    return np.repeat((np.clip(a, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)[..., None], 4, 2) | np.array((0, 0, 0, 255), np.uint8)


near_town, far_town, steeple, hull, rig, peak, staff = standing_things()
SHIP_BOX, TOWN_BOX = (-72., 8., 46., float(SHIP[1])), (-150., 190., 74., 190.)
water = P.ShaderMaterial(
    "plate.slang", "Water", eye=E, apart=APART * 1.06, moon=table(moon), sweep=table(sweep), time=X.time(), to_moon=tuple(MOON / np.linalg.norm(MOON)),
    lamps=table(lamps), lampA=lampA, lampB=lampB, boat=table(np.column_stack([boat, np.tile(ahead, (FRAMES, 1))])),
    man=table(np.column_stack([np.full(FRAMES, BOW), .13 + long + .30, .30 + .07 * (1 - standing), speed / 1.6])),
    rowers=table(np.column_stack([v for n, seat in enumerate(M.SEATS) for v in (np.full(FRAMES, seat), -stroke(T - .05 * n)[0])])),
    waves=waves, dips=dips, ship_box=SHIP_BOX, town_box=TOWN_BOX, ship=mirrored("ship", SHIP_BOX, (320, 184)), town=mirrored("town", TOWN_BOX, (680, 148)),
    smooth=P.ShaderSampler())
middle = M.LANTERNS.mean(0)
sky = P.ShaderMaterial("plate.slang", "Sky", eye=E, apart=APART * 1.05, moon=table(moon), time=X.time(), at_moon=(MOON[0], MOON[2]),
                       at_lamp=table((middle[None, [0, 2]] - eye[:, [0, 2]]) / (middle[1] - eye[:, 1:2])), bare=table(-1.1 + 2.4 * ease(T, -.5, 2.6)), gold=table(lamps.sum(1) * .62), reach=table(np.maximum(T - FIRST, 0) * 2.6))


def mesh(shape, material, **kw):
    p, t, m = shape
    return P.Mesh(p, t, uvs=m, normals="smooth", crease=38 * P.DEGREES, material=material, double_sided=True, **kw)


# she rolls a little at her anchor, about her keel, and her colours stream with the wind
keel, half = np.array((math.cos(SHIP_TURN), math.sin(SHIP_TURN), 0.)), np.radians(.42) * np.sin(.95 * T + .6) / 2
heel = table(np.column_stack([np.sin(half)[:, None] * keel, np.cos(half)]))
tilt_at = lambda p: table(p + np.sin(2 * half)[:, None] * np.cross(keel, p - SHIP))  # noqa: E731


def at_anchor(m):
    m.node.translation = tuple(SHIP)
    m.node.rotation = heel
    return m


def streaming(root, length, height, beat, sag, taper):
    """Bunting from a hoist at `root`, away to the left."""
    x0, y0, z0 = tilt_at(np.asarray(root, float))
    t = X.time()

    def at(u, v):
        wave = P.TAU * (beat * v - .62 * t)
        far = v * (1.5 - .5 * v)
        return (x0 - length * v * (.97 - .02 * X.sin(wave)), y0 + .055 * length * far * X.sin(wave),
                z0 - sag * v * v + height * (.5 - u) * (1 - taper * v) + .035 * length * far * X.sin(wave * .93 + 1.1 + .8 * u))
    return at


scene = P.Scene(fps=FPS, background="#000000", look="vivid", fill_light=0)
scene.camera.set(look_at=table(look), distance=20, azimuth=-90 * P.DEGREES - table(yaw), elevation=-table(tilt), fov=FOV)

scene.add(P.Mesh([(-950, 900, -100), (950, 900, -100), (950, 900, 620), (-950, 900, 620)], [(0, 1, 2), (0, 2, 3)], material=sky, double_sided=True, key="sky"))
rows = np.r_[np.geomspace(4, 170, 40)]
scene.add(P.Mesh([(x, y, 0) for y in rows for x in (-260, 260)], [t for i in range(len(rows) - 1) for t in ((2 * i, 2 * i + 1, 2 * i + 3), (2 * i, 2 * i + 3, 2 * i + 2))], material=water, double_sided=True, key="water"))
scene.add(mesh(far_town, town_cut, key="far town"), mesh(near_town, town_cut, key="near town"), mesh(steeple, church_cut, key="church"), at_anchor(mesh(hull, ship_cut, key="hull")), at_anchor(mesh(rig, ship_cut, key="rig")))

for k, (l, chamber) in enumerate(zip(M.LANTERNS, M.chambers())):
    lit = table(lamps[:, k])
    scene.add(mesh(chamber, P.ShaderMaterial("plate.slang", "Chamber", eye=E, apart=APART, bright=lit, flame=tuple(l)), key=f"chamber {k}"),
              P.Sphere(radius=.30, material=P.ShaderMaterial("plate.slang", "Flame", bright=lit), key=f"flame {k}").shift(tuple(l)),
              mesh(M.moved(M.lantern(), l), church_cut, key=f"lantern {k}"))

for k, (w, at, turn) in enumerate(zip(which, places, turns)):  # `Copies` don't take a shader's material: each part is a mesh of its own
    body = mesh(parts[w], boat_cut if w in (kinds["boat"], kinds["oar"]) else crew_cut, key=f"part {k}")
    body.node.translation, body.node.rotation = table(at), table(turn)
    scene.add(body)
long_now = table(long - .30)  # the hem ends inside the boat
scene.add(P.ParametricSurface(cloak(long_now, .62, .10, .24), resolution=(120, 48), material=cloth, key="cloak"),
          P.ParametricSurface(cloak(.45, 1.9, .30, .30, .016), resolution=(120, 24), material=cape, key="cape"))

bunting = P.ShaderMaterial("plate.slang", "Cloth", cape=1., girth=3., **(cut | dict(lamps=(0., 0.), apart=APART * 1.3)))
scene.add(P.ParametricSurface(streaming(peak, 13., .8, 1.5, 1.6, .8), resolution=(4, 90), material=bunting, key="pennant"),
          P.ParametricSurface(streaming(staff - np.array((0, 0, 1.6)), 5.6, 3.3, .8, 1.5, .06), resolution=(16, 60), material=bunting, key="ensign"))

dark = Light(kind="directional", key="no lamp")  # all light here is drawn; without a lamp of its own the scene would be given three
dark.illuminance = 0.
scene.add(P.Mobject(dark))
far_moon = MOON * 900
sheet = P.ShaderEffect("plate.slang", "Sheet", lampA=scene.camera.project(tuple(M.LANTERNS[0]))[:2], lampB=scene.camera.project(tuple(M.LANTERNS[1]))[:2], lamps=table(lamps),
                       moon=table(moon), at_moon=scene.camera.project(tuple(X.lift(float(a)) + E[i] for i, a in enumerate(far_moon)))[:2])
scene.camera.add_effects(P.ShaderEffect("plate.slang", "Burnish", smooth=P.ShaderSampler()), sheet)
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
