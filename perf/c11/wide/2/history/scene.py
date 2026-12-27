"""The Delaware, the night of December 25, 1776. One light; the man behind it; then all who follow him.

Everything stands in the boat's own frame: its bow looks along +x, and the river, the ice and the far trees go by. The
shapes are modelled out of numpy by make.py (sculpt.py, crew.py, cloth.py, river.py) and kept in shapes/.
"""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np
import palladion as P
from palladion import expr as X

from crew import PERIOD, STAFF, SWING, strokes as _strokes
from make import FLOOR, STAND
from river import BEAM, HALF, OUTBOARD, PIN, SEATS, gunwale

HERE = Path(__file__).resolve().parent
SHAPES = {f"{p.stem}.{k}": a for p in sorted((HERE / "shapes").glob("*.npz")) for k, a in np.load(p).items()}
WARM, COLD = "#ffae5c", "#9dbcf0"
SPEED = 1.15                       # how fast the boat goes through the ice, m/s
strokes = P.cached(_strokes)
rng = np.random.default_rng(1776)


def shape(name, roughness=.85, **look):
    """One of the modelled things, in the colours of its points."""
    return P.Mesh(SHAPES[name + ".v"], SHAPES[name + ".f"], vertex_colors=SHAPES[name + ".c"],
                  normals="smooth", crease=50*P.DEGREES, roughness=roughness, double_sided=True, **look)


def build():
    now = X.time()

    # THE SHOT. One light in the dark, close; the camera draws back and finds the General whom it lights, then his men; it
    # rises, the moon comes through as the snow thins, and there is a light for every boat that follows.
    eye = tuple(P.stops(way) for way in (
        {-1: 6.98, .8: 6.92, 2.5: 6.3, 4.3: 4.6, 6.4: 2.2, 9: 1.5},
        {-1: -.88, .8: -1.04, 2.5: -4.3, 4.3: -9.0, 6.4: -13.3, 9: -15.0},
        {-1: 1.99, .8: 1.97, 2.5: 1.75, 4.3: 1.75, 6.4: 3.7, 9: 4.7}))
    aim = tuple(P.stops(way) for way in (
        {-1: 6.40, .8: 6.30, 2.5: 4.75, 4.3: 3.0, 6.4: 1.6, 9: 1.35},
        {-1: 0, .8: 0, 2.5: 0, 4.3: 0, 6.4: 0, 9: 0},
        {-1: 2.06, .8: 2.05, 2.5: 2.0, 4.3: 2.05, 6.4: 2.2, 9: 2.35}))
    moonlit = P.stops({.5: .3, 5.5: 1})                                               # the moon behind the storm
    clear = P.stops({-1: 5, 1.2: 5.5, 2.7: 14, 4.2: 28, 5.6: 52, 7.2: 80, 9: 92}, ratio=True)                     # how far one sees

    s = P.Scene(fps=60, background="#0b1420", sky=P.SkyPicture(night(), strength=.19, casts_shadows=False), fill_light=0)
    s.camera.set(at=eye, look_at=aim, fov=33*P.DEGREES, exposure=0)

    # The light: a moon behind the storm, a candle before his face.
    moonward = (.11, 1, .40)
    flicker = 1 + .06*X.sin(11*now) + .05*X.sin(17.3*now + 1) + .04*X.sin(5.1*now + 2)
    light = (6.42, 0, 2.02)
    held, crook, lit, glow = lantern(light, flicker)
    near = [held, crook]                                                              # what is too close to the candle has a lamp of its own
    s.add(P.Lamp(direction=moonward, color=COLD, illuminance=1.4, angular_size=.09, specular=.6).set(strength=moonlit),
          P.Lamp(direction=(-.5, -1, .55), color=COLD, illuminance=.34, angular_size=.6, specular=.3, casts_shadows=False),        # the cloud on our side
          P.Lamp((light[0] - .1, 0, light[2]), size=(.1, .1), aim=(3.3, 0, 1.75), color=WARM, illuminance=3.9, exclude=near).set(strength=flicker),
          P.Lamp((light[0] + .1, 0, light[2] - .1), size=(.12, .12), aim=(8.2, -1.2, 0), color=WARM, illuminance=2.2, exclude=near).set(strength=flicker), *lit)

    # The boat, its men, its light.
    boat = [shape("hull"), general(), cloak(), *crew(), colours(), *oars([(0, 0, 0, 0)]), held, crook, *glow, *breath()]
    rock = lambda m: (m.rotate(.011*X.sin(2.1*now + .5), axis=P.RIGHT, about_point=(0, 0, 0)).rotate(.006*X.sin(1.7*now), axis=P.UP, about_point=(0, 0, 0))
                      .shift((0, 0, .02*X.sin(1.9*now + 1))))
    s.add(rock(P.Group(*boat)))

    # Those who follow.
    others = fleet()
    s.add(*others)

    # The river: black water, ice, snow in the air, the far bank.
    s.add(P.Sea(wind=(-3.4, 1.2), fetch=700, color="#040b10", current=(-SPEED, 0), foam=.15, shape_by=wake), ice(), bank(), snow(eye, aim))
    s.add(P.ShaderVolume("look.slang", "NightMist", cold="#22374d", glow="#a9c6e6", moon=(.12, 1, .10), half_at=clear, level=.3 + .25*moonlit, bright=moonlit, blown=2.2*now))
    s.camera.set(bloom=1.1, grain=1, vignette=1.1)
    s.wait(8)
    return s


def wake(x, y):
    """The waves that a bow leaves on both sides, which stand still beside the boat."""
    back = HALF - x
    off = X.abs(y) - .36*back - .22
    return .06*X.smoothstep(0, 1.2, back)*X.exp(-X.maximum(back, 0)/9)*X.exp(-(off/.6)**2)*X.cos(5.2*off)


def night():
    """The light of an overcast sky at night: a little more of it where the moon is, behind +y."""
    high, wide = 128, 256
    up = np.sin(np.pi/2 - (np.arange(high) + .5)*np.pi/high)[:, None]
    round_ = (np.arange(wide) + .5)*2*np.pi/wide
    glow = np.exp(-((round_ - np.pi/2)/.7)**2)[None]*np.exp(-((up - .15)/.35)**2)
    light = .25 + .5*np.clip(up, 0, 1) + 1.2*glow
    light = np.where(up < 0, .06, light)
    return (light[..., None]*np.array([.42, .62, 1.0])).astype(np.float32)


def general():
    """He stands on the fore deck, his foot on the bench before him; he lifts his eyes from the light to the far side."""
    neck, now = (0, 0, 1.6), X.time()
    head = shape("genhead").rotate(P.stops({2.5: .16, 4.0: -.05, 9: -.09}), axis=P.UP, about_point=neck).rotate(P.stops({2.3: -.34, 4.1: .03, 5.4: .03, 7.2: .34}), about_point=neck)
    return P.Group(shape("general"), head, shape("brass", roughness=.35, metalness=.8)).rotate(.008*X.sin(1.3*now + 1), axis=P.RIGHT, about_point=P.ORIGIN).shift((3.62, .02, .54))


def cloak():
    place = SHAPES["cloak.v"]
    r = np.repeat(np.linspace(0, 1, 60), 76)
    from sculpt import hexa, noise
    lie = np.clip(1.25 - 5.5*r + 1.1*noise(place[0], .09, 3), 0, 1)[:, None]*.85
    colours = hexa("#1b2233")*(1 - lie) + hexa("#dfe8f2")*lie
    return P.Mesh.from_samples(24, place, SHAPES["cloak.f"], vertex_colors=colours, roughness=.9, double_sided=True).shift((3.62, .02, .54))


def colours():
    """The flag flies astern from its staff amidships."""
    staff = STAFF/np.linalg.norm(STAFF)
    lean = math.atan2(-staff[0], staff[2])
    flag = P.Mesh.from_samples(24, SHAPES["flag.v"], SHAPES["flag.f"], vertex_colors=SHAPES["flag.c"], roughness=.9, double_sided=True)
    flag.rotate(-lean, axis=P.UP, about_point=P.ORIGIN).shift(tuple(np.array([.28, 0, .02]) + .955*STAFF))
    return P.Group(shape("ensign"), flag).rotate(.012*X.sin(1.5*X.time()), axis=P.RIGHT, about_point=P.ORIGIN).shift((-2.25, .08, FLOOR))


def crew():
    """The rowers, whose points go through one stroke again and again, and those who stand."""
    men, seconds = [], (X.time() + .6) % PERIOD
    kinds = {(0, 1): 0, (0, -1): 1, (1, 1): 2, (1, -1): 0, (2, 1): 3, (2, -1): 2, (3, 1): 1, (3, -1): 3}
    for (bench, side), kind in kinds.items():
        n = f"rower{kind}{'lr'[side < 0]}"
        men.append(P.Mesh.from_samples(36/PERIOD, strokes(SHAPES[n + ".v"], SHAPES[n + ".w"], side), SHAPES[n + ".f"], vertex_colors=SHAPES[n + ".c"], roughness=.85, time=seconds)
                   .shift((SEATS[bench], 0, 0)))
    for i, (kind, x, y, turn, size) in enumerate(STAND):
        sway = .014*X.sin(1.7*X.time() + 1.9*i)
        men.append(shape(f"man{kind}").scale(size, about_point=P.ORIGIN).rotate(turn, about_point=P.ORIGIN).rotate(sway, axis=P.RIGHT, about_point=P.ORIGIN)
                   .rotate(.6*sway, axis=P.UP, about_point=P.ORIGIN).shift((x, y, FLOOR)))
    return men


def oars(boats):
    """Eight to a boat, in time: each turns about its pin as `crew.stroke` says."""
    rows = [(x, y, z, late, seat, side) for x, y, z, late in boats for seat in SEATS for side in (1, -1)]
    t = np.array(rows, float)
    out, up = gunwale(0)
    pin = np.c_[t[:, 0] + t[:, 4] - PIN, t[:, 1] + t[:, 5]*(out - .03), t[:, 2] + up + .06]

    def way(r):
        a = 2*math.pi*((X.time() + .6)/PERIOD + r.late)
        k = X.sin(a)
        round_, down = SWING*X.cos(a), -.272 - .066*k*(1.5 - .5*k*k)
        return X.sin(round_)*X.cos(down), r.side*X.cos(round_)*X.cos(down), X.sin(down)
    table = P.Rows(place=pin, late=t[:, 3], side=t[:, 5], turn=lambda r: P.turn(y=way(r), z=(0, 0, 1)))
    return [P.Copies(shape("oar", roughness=.55), table)]


def lantern(at, flicker):
    """The lantern on its crook at the bow: what hangs, what it hangs from, the lamps that light only these, the light in the air round it."""
    now = X.time()
    swing = .05*X.sin(3.1*now)
    hang = lambda m: m.rotate(swing, axis=P.UP, about_point=(0, 0, .27)).rotate(.6*swing + .02, axis=P.RIGHT, about_point=(0, 0, .27)).shift(at)
    flame = P.Mesh(SHAPES["flame.v"], SHAPES["flame.f"], color="#ffce86", emission="#ffb052", emission_strength=15*flicker, lights_others=0)
    flame.stretch(1 + .10*X.sin(9*now) + .07*X.sin(15.7*now + 1), 2, about_point=(0, 0, -.024)).rotate(.10*X.sin(7.3*now) - .05, axis=P.UP, about_point=(0, 0, -.024)).shift((0, 0, -.006))
    glass = P.Box(.118, .118, .2, color="#ffb866", opacity=.07, roughness=.1)
    tin = shape("tin", roughness=.55)
    bands = -.105 + .075*(np.arange(20) + .5)/20                                      # the wax lets the flame's light through near it
    wax = [P.Cylinder(radius=.0172, height=.0751/20, color="#b39a68", roughness=.5, emission="#ff8a34", emission_strength=(.12 + 1.9*math.exp((z + .03)/.017))*flicker, lights_others=0)
           .move_to((0, 0, z)) for z in bands]
    held = hang(P.Group(tin, P.Line3D((0, 0, -.032), (.001, 0, -.012), thickness=.0011, color="#0c0806", unlit=True), *wax, flame, glass))
    bend = np.array([(HALF - .13, 0, 1.2), (HALF - .10, 0, 1.6), (HALF - .05, 0, 2.08), (HALF + .0, 0, 2.38), (HALF + .13, 0, 2.47), (HALF + .23, 0, 2.40), (HALF + .22, 0, 2.30)])
    for _ in range(4):                                                                # corners cut off until it is round
        bend = np.concatenate([bend[:1], np.stack([.75*bend[:-1] + .25*bend[1:], .25*bend[:-1] + .75*bend[1:]], 1).reshape(-1, 3), bend[-1:]])
    crook = P.Curve3D(bend, thickness=.0085, color="#1a1511", roughness=.6)
    lit = [P.Lamp(tuple(np.array(at) + d), size=(.04, .04), aim=tuple(np.array(at) + a), color=WARM, illuminance=e, only=[tin, crook], casts_shadows=False).set(strength=flicker)
           for d, a, e in (((.0, 0, .02), (-.2, -.02, .05), 1.6), ((0, 0, .06), (0, 0, -.13), 1.5), ((.0, 0, -.06), (0, 0, .13), .8))]
    glow = [P.Halo((at[0], at[1], at[2] - .012), radius=.075, color="#ffc070", strength=1.1*flicker), P.Halo(at, radius=.42, color=WARM, strength=.55*flicker), P.Halo(at, radius=1.5, color=WARM, strength=.09*flicker)]
    return held, crook, lit, glow


def breath():
    """What the men breathe out with each stroke, which the wind takes."""
    puffs = []
    for k, (x, y, z, way) in enumerate([(SEATS[i] - .42, side*.5, 1.52, -1) for i in range(4) for side in (1, -1)] + [(3.80, -.02, 2.27, 1)]):
        own = PERIOD if way < 0 else 3.4
        t = ((X.time() + .6 - .1*(k % 3) - .55*own) % own)
        puffs.append(P.Halo((x + way*.10*X.sqrt(t + .01) - .55*t, y + .05*t, z - .03 + .05*t), radius=.05 + .20*X.sqrt(t + .001), color=COLD,
                            strength=.16*X.smoothstep(0, .25, t)*X.exp(-2.2*t)))
    return puffs


# Where the others are: none stands between the camera and the light behind the General.
OTHERS = np.array([(-13, 16), (23, 25), (-30, 26), (-6, 33), (-21, 43), (25, 46), (-47, 49), (-4, 57), (40, 60), (-29, 68), (-12, 80), (31, 84), (-56, 82), (1, 97),
                   (54, 98), (-37, 103), (-18, 116), (37, 120), (-72, 118), (7, 134), (-46, 138), (62, 140), (-6, 152), (-28, 158), (26, 160)], float)


def fleet():
    """The other boats, near ones first, each with its light, which is seen as the air clears."""
    n = len(OTHERS)
    turn, late = rng.uniform(-.10, .10, n), rng.uniform(0, 1, n)
    place = np.c_[OTHERS, np.zeros(n)]
    boats = P.Copies([shape("boatload0"), shape("boatload1")], P.Rows(place=place, turn=turn, which=np.arange(n) % 2))
    lit = 2.9 + 3.0*np.linspace(0, 1, n)**.8 + rng.uniform(-.2, .2, n)              # when each is seen
    seen = [X.smoothstep(float(t), float(t) + .9, X.time()) for t in lit]
    at = np.c_[OTHERS[:, 0] + 6.4*np.cos(turn), OTHERS[:, 1] + 6.4*np.sin(turn), np.full(n, 1.95)]
    glass = [P.Sphere(tuple(p), .004 + .081*k, color="#120c06", emission="#ffb45e", emission_strength=34*k, lights_others=0) for p, k in zip(at, seen)]
    halos = [P.Halo(tuple(p), radius=1.7, color=WARM, strength=.75*k) for p, k in zip(at, seen)]
    lamps = [P.Lamp(tuple(p), size=(.25, .25), aim=tuple(p + np.array([-4.0, -7, -2.2])), color=WARM, power=70, casts_shadows=False).set(strength=k) for p, k in zip(at[:12], seen)]
    return [boats, *oars([(*p, l) for p, l in zip(place, late)]), *glass, *halos, *lamps]


def ice():
    """Plates of all sizes, which the river carries past; the boat shoulders those in its way aside."""
    long = 190.0
    size, spots = [], []
    cells = {}
    near = lambda x, y: [q for i in (-1, 0, 1) for k in (-1, 0, 1) for q in cells.get((int(x//5) + i, int(y//5) + k), ())]
    for r in np.r_[rng.uniform(1.3, 2.4, 420), rng.uniform(.6, 1.3, 1800), rng.uniform(.2, .6, 9000), rng.uniform(.07, .2, 16000)]:
        x, y = rng.uniform(0, long), rng.uniform(-22, 120) if r > .6 else rng.uniform(-22, 38)
        crowd = .5 + .5*math.sin(.11*x + .7*math.sin(.09*y)) + .35*math.sin(.23*y + 1.3)
        if rng.uniform(0, 1) > crowd + .3:
            continue
        if abs(y) < 1.25 + (r if r > .5 else 0) or (r > .2 and 2.7 - r < abs(y) < 4.7 + r) or np.min(np.abs(OTHERS[:, 1] - y)) < 1.4 + r:
            continue
        if any((x - a)**2 + (y - b)**2 < (.97*(r + q))**2 for a, b, q in near(x, y)):
            continue
        cells.setdefault((int(x//5), int(y//5)), []).append((x, y, r))
        spots.append((x, y))
        size.append(r)
    spots, size = np.array(spots), np.array(size)
    n = len(size)

    def place(r):
        x = (r.x - SPEED*X.time()) % long - 95
        near_ = X.smoothstep(HALF + 3.5, HALF - 1.5, x)
        y = r.side*X.sqrt(r.y*r.y + near_*r.shove)
        return x, y, r.high + .012*X.sin(1.3*X.time() + 5*r.late)
    shove = np.where(np.abs(spots[:, 1]) < 6, (1.35 + .8*size)**2*np.exp(-(np.abs(spots[:, 1])/3)**2), 0)
    rows = P.Rows(x=spots[:, 0], y=np.abs(spots[:, 1]), side=np.sign(spots[:, 1]), late=rng.uniform(0, 1, n), shove=shove, high=np.where(size < .3, -.005, .0),
                  place=place, turn=rng.uniform(0, 6.28, n), size=np.c_[size, size, np.clip(size, .24, 1.1)], which=rng.integers(0, 6, n))
    return P.Copies([shape(f"floe{k}", roughness=.6) for k in range(6)], rows)


def bank():
    """The far side, nearer by the second: a low bluff and its winter trees."""
    n = 170
    x, y = rng.uniform(-190, 190, n), rng.uniform(196, 226, n)
    trees = P.Copies([shape(f"tree{k}") for k in range(3)], P.Rows(place=np.c_[x, y, 2 + .12*(y - 196)], turn=rng.uniform(0, 6.28, n), size=rng.uniform(.8, 1.7, n), which=rng.integers(0, 3, n)))
    land = P.ParametricSurface(lambda u, v: (u, 190 + v, 5.5*X.smoothstep(0, 22, v)*(1 + .25*X.sin(.05*u) + .12*X.sin(.13*u + 1)) - .3), u_range=(-260, 260), v_range=(0, 60),
                               color="#aab7c6", lines=False, roughness=1)
    return P.Group(land, trees).shift((-.3*X.time(), 0, 0))


def snow(eye, aim):
    """Flakes that fill the air before the camera: each comes round again on the other side of the box that goes with it."""
    n, wide, high = 26000, 15., 8.
    ahead = 6.6/X.sqrt((aim[0] - eye[0])**2 + (aim[1] - eye[1])**2)
    middle = (eye[0] + ahead*(aim[0] - eye[0]), eye[1] + ahead*(aim[1] - eye[1]), eye[2])

    def place(r):
        t = X.time()
        x = r.x - (2.7 + .7*r.k)*t + .10*X.sin(3*t + 40*r.k)
        y = r.y + (.5 + .5*r.k)*t + .12*X.sin(2.3*t + 60*r.k)
        z = r.z - (1.05 + .4*r.k)*t
        around = lambda v, m, w: (v - m + w/2) % w + m - w/2
        return around(x, middle[0], wide), around(y, middle[1], wide), around(z, middle[2], high)

    def size(r):                                       # what drifts right before the lens would be a ball
        x, y, z = r.place
        far = X.sqrt((x - eye[0])**2 + (y - eye[1])**2 + (z - eye[2])**2)
        one = .0050*r.large*X.clip(far/4.5, .5, 1)*X.smoothstep(1.2, 1.7, far)
        return 1.9*one, one, one                       # drawn out along its way, as the eye sees it
    rows = P.Rows(x=rng.uniform(0, wide, n), y=rng.uniform(0, wide, n), z=rng.uniform(0, high, n), k=rng.uniform(0, 1, n), large=rng.uniform(.6, 1.5, n)**1.4, place=place, size=size,
                  which=rng.integers(0, 3, n), turn=lambda r: P.turn(x=(-2.7 - .7*r.k, .5 + .5*r.k, -1.05 - .4*r.k), z=(0, 0, 1)))
    flakes = [P.Mesh(SHAPES[f"flake{k}.v"], SHAPES[f"flake{k}.f"], color="#eef3fa", roughness=1, emission="#8fb0dc", emission_strength=.22, lights_others=0, casts_shadows=False) for k in range(3)]
    return P.Copies(flakes, rows)


if __name__ == "__main__":
    P.run(build())
