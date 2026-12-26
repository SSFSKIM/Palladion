"""A planetary gearbox behind glass: 4.5 turns of the brass gear are one turn of the planets.

    python3 examples/gearbox/scene.py --all --out <dir>

The ring (56 teeth) stands still. The sun (16) is the input, the carrier of the three planets (20
each) the output. In a frame that turns with the carrier the train is an ordinary one, so

    (sun - carrier) * 16 = -(ring - carrier) * 56, and with ring = 0: sun = (1 + 56/16) carrier
    (planet - carrier) * 20 = (ring - carrier) * 56, so planet = -1.8 carrier

The scene is one turn of the carrier. A coral dot marks the sun and one planet's axle, for counting.
The teeth are involutes and mesh: each planet's tooth stands in a gap of the sun and of the ring.
"""

import math
import sys
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[2] / "python"), str(Path(__file__).resolve().parents[1])]

import palladion  # noqa: E402
from palladion import MathTex, Mobject, Scene, Text, Wait  # noqa: E402
from palladion.core import Light  # noqa: E402
from palladion.expr import cos, sin, time  # noqa: E402
from solid import TAU, TO_VIEWER, Orbit, join, lathe, moved, soft_box, solid, turn_z  # noqa: E402

LENGTH = 10.0
MODULE, SUN, PLANET, RING = 0.066, 16, 20, 56
CARRIER_TURNS = time() / LENGTH
SUN_TURNS = CARRIER_TURNS * (1 + RING / SUN)
PLANET_TURNS = CARRIER_TURNS * (1 - RING / PLANET)
FIRST = math.radians(104)  # where the first planet stands at the start
CENTRES = MODULE * (SUN + PLANET) / 2
RING_R = MODULE * RING / 2
CASE_R = RING_R + 0.52
DESK = -CASE_R - 0.235

scene = Scene(fps=60, background="#9b928a")
view = Orbit(eye=(4.1, -9.1, 1.55), look=(0.12, 0, -0.30), fov_degrees=34.5, closer=1 - 0.005 * time())

# ---------------------------------------------------------------- lamps: all of them, in one place
# (what stands where, its size in metres, its lumens and its colour in linear light), each shining at the gears.
LAMPS = {"key": ((-4.8, -3.0, 4.8), (3.2, 3.2), 1050, (1.0, 0.90, 0.78)),  # warm, high on the left
         "strip": ((5.2, -2.2, 1.4), (1.0, 5.0), 310, (0.62, 0.80, 1.0)),  # cool and narrow, along the right side
         "card": ((-6.4, -8.2, 0.9), (2.6, 4.2), 295, (1.0, 0.95, 0.88))}  # beside the camera, for the metal to reflect


def panel(name):
    """One of LAMPS."""
    at, size, power, colour = LAMPS[name]
    lamp = Light(kind="rectangle", size=size, key=name, casts_shadows=True)
    lamp.translation, lamp.power, lamp.color = at, power, colour
    return lamp.aim((0, 0, -0.2 if name == "strip" else 0))


lamps = [panel(name) for name in LAMPS]
fill = Light(kind="fill", key="fill")  # what the room and the gears send back, as the build measures it
haze = Light(kind="environment", key="haze", color=(0.95, 0.96, 1.0), casts_shadows=True)  # a little light from all round, so that the far wall isn't black
haze.illuminance = 0.10
eye = view.camera()
eye.exposure = 0.5

# ---------------------------------------------------------------- materials
STEEL = dict(colour="#c2c7cd", metalness=0.9, roughness=0.32)
PALE_STEEL = dict(colour="#c9cdd2", metalness=0.9, roughness=0.32)
BRASS = dict(colour="#d8a742", metalness=0.9, roughness=0.30)
BOLT = dict(colour="#8e949c", metalness=0.9, roughness=0.3)
CHROME = dict(colour="#d9dde2", metalness=1.0, roughness=0.15)
ENAMEL = dict(colour="#157f8c", roughness=0.4)
GLASS = dict(colour="#edf6f7", roughness=0.05, opacity=0.07)  # becomes glass that reflects the lamps
CORAL = dict(colour="#e4572e", roughness=0.4)


# ---------------------------------------------------------------- flat parts, in the x-z plane
def gear(teeth, phase=0.0, inside=False):
    """The outline of an involute gear as (radius, angle), counter-clockwise, a tooth centred at
    `phase`. `inside`: the hole of a ring gear, whose gaps are centred there."""
    add, ded = (1.18, 0.95) if inside else (0.95, 1.18)
    pitch = MODULE * teeth / 2
    base = pitch * math.cos(math.radians(20))
    tip, root = pitch + add * MODULE, pitch - ded * MODULE
    involute = lambda r: (lambda a: math.tan(a) - a)(math.acos(min(1, base / r)))  # noqa: E731
    play = 0.025 if inside else -0.025  # clearance between the flanks, half of it on each part
    half = (math.pi / 2 + 2 * play) / teeth + involute(pitch)
    flank = np.linspace(max(base, root), tip, 7)
    lean = np.array([half - involute(r) for r in flank])
    gap = math.pi / teeth
    r, a = [*flank, *flank[::-1], root], [*-lean, *lean[::-1], gap]
    if base > root:  # below the base circle there is no involute: the flank runs on to the root
        foot = lean[0] + 0.15 * (gap - lean[0])
        r, a = [root, *r[:-1], root, root], [-foot, *a[:-1], foot, gap]
    return np.array([(q, phase + TAU * k / teeth + b) for k in range(teeth) for q, b in zip(r, a)])


def round_outline(radius, n=160):
    return np.column_stack([np.full(n, radius), np.arange(n) * TAU / n])


def plate(outline, hole, front, back, edge=0.010, steps=1):
    """A part cut from sheet: an outline (radius, angle) and a round or toothed hole with one point
    for each of the outline's, or None; from depth `front` to `back` (y). Its edges are cut at 45
    degrees, `edge` wide, or rounded in `steps`. Its normals are exact, so a flat face is shaded flat
    right up to its edge."""
    n = len(outline)
    k, k1 = np.arange(n), (np.arange(n) + 1) % n
    q = np.linspace(0, math.pi / 2, steps + 1)
    strips = []  # from the front face to the back one, each strip as its two sides: how far out, y, and the normal's part outwards and along y
    for sides in zip(q, q[1:]):
        facing = sides if steps > 1 else (math.pi / 4, math.pi / 4)
        strips.append([(math.sin(a), front + edge * (1 - math.cos(a)), math.sin(f), -math.cos(f)) for a, f in zip(sides, facing)])
    behind = [[(out, front + back - y, away, -along) for out, y, away, along in strip[::-1]] for strip in strips[::-1]]
    strips += [[(1, front + edge, 1, 0), (1, back - edge, 1, 0)], *behind]

    def wall(outline, side):
        """The rim (`side` 1) or the hole (-1), and its two edges in the flat faces."""
        p = np.column_stack([outline[:, 0] * np.cos(outline[:, 1]), outline[:, 0] * np.sin(outline[:, 1])])
        e = p[k1] - p
        n0 = side * np.stack([e[:, 1], -e[:, 0]], 1) / np.linalg.norm(e, axis=1)[:, None]  # out of the metal, for each edge
        n1 = np.roll(n0, 1, 0)
        miter = n0 + n1
        miter = miter / np.maximum((miter * miter).sum(1, keepdims=True) / 2, 0.5)
        corners = np.repeat(miter, 2, 0)[np.r_[1:2 * n, 0]]  # an edge's two ends: its point, and the next
        soft = (n0 * n1).sum(1) > math.cos(math.radians(30))  # an arc or a flank, not the corner of a tooth
        lean = [np.where(soft[i][:, None], (n0 + n1)[i], n0) for i in (k, k1)]  # shaded round over the first, sharp at the second
        lean = np.stack(lean, 1).reshape(-1, 2)
        lean /= np.linalg.norm(lean, axis=1)[:, None]
        at = np.repeat(p, 2, 0)[np.r_[1:2 * n, 0]]
        rings, normals = [], []
        for out, y, away, along in sum(strips, []):
            xz = at - edge * (1 - out) * corners
            rings.append(np.column_stack([xz[:, 0], np.full(2 * n, y), xz[:, 1]]))
            normals.append(np.column_stack([away * lean[:, 0], np.full(2 * n, along), away * lean[:, 1]]))
        a = np.arange(len(strips))[:, None] * 4 * n + 2 * k
        b, c, d = a + 1, a + 1 + 2 * n, a + 2 * n
        t = np.vstack([np.stack([a, c, b], -1).reshape(-1, 3), np.stack([a, d, c], -1).reshape(-1, 3)])
        return (np.vstack(rings), t if side > 0 else t[:, ::-1], np.vstack(normals)), rings[0][::2], rings[-1][::2]

    def flat(points, triangles, y):
        return points, triangles, np.tile((0.0, y, 0.0), (len(points), 1))

    rim, near, far = wall(outline, 1)
    if hole is None:
        fan = np.stack([np.full(n, n), k, k1], 1)
        return join(rim, flat(np.vstack([near, (0, front, 0)]), fan, -1), flat(np.vstack([far, (0, back, 0)]), fan[:, ::-1], 1))
    bore, near_in, far_in = wall(hole, -1)
    ring = np.vstack([np.stack([k, k1, n + k1], 1), np.stack([k, n + k1, n + k], 1)])
    return join(rim, bore, flat(np.vstack([near, near_in]), ring, -1), flat(np.vstack([far, far_in]), ring[:, ::-1], 1))


def bored(outline, radius):
    """A round hole with a point under each point of the outline."""
    return np.column_stack([np.full(len(outline), radius), outline[:, 1]])


def turned(profile, sides=64, at=(0, 0, 0)):
    """A lathe with its axis towards the viewer; heights run forwards."""
    return moved(lathe(profile, sides), at, TO_VIEWER)


# ---------------------------------------------------------------- how the teeth mesh
def planet_phase(a):
    """The planet at angle `a` turns so that a gap of it faces a tooth of the sun, whose first is at the top."""
    into = (a - math.pi / 2) * SUN / TAU % 1  # how far, in teeth, the line of centres is past a tooth of the sun
    return a + math.pi + (into - 0.5) * TAU / PLANET


# The ring's gaps stand where the first planet's teeth do; 56 + 16 divides by 3, so the other two fit as well.
RING_PHASE = FIRST - (FIRST - planet_phase(FIRST)) * PLANET / RING

# ---------------------------------------------------------------- what stands still
ears = np.arange(8) * TAU / 8
a = np.linspace(0, TAU, 720, endpoint=False)
swell = sum(np.exp(-((np.angle(np.exp(1j * (a - e)))) / 0.085) ** 2) for e in ears)
case = np.column_stack([CASE_R + 0.085 * np.minimum(swell, 1), a])
teeth = gear(RING, RING_PHASE, inside=True)

casting = [plate(case, bored(case, RING_R + 0.19), -0.16, 0.62, edge=0.045, steps=5)]
bolts, washers = [], []
for side in (-1, 1):
    casting += [moved(soft_box(0.95, 0.72, 0.20, 0.04), (side * 1.35, 0.24, -CASE_R - 0.13)),
                moved(soft_box(0.34, 0.52, 0.85, 0.05), (side * 1.38, 0.24, -CASE_R + 0.325))]
    bolts += [moved(lathe([(0.085, 0), (0.085, 0.075), (0.07, 0.09)], 6, 0.3), (side * 1.35 + q, 0.02, -CASE_R - 0.03)) for q in (-0.3, 0.3)]
for e in ears:
    x, z = (CASE_R - 0.10) * math.cos(e), (CASE_R - 0.10) * math.sin(e)
    bolts.append(turned([(0.078, 0), (0.078, 0.06), (0.066, 0.072)], 6, (x, -0.182, z)))
    washers.append(turned([(0.105, 0), (0.105, 0.016)], 32, (x, -0.160, z)))
posts, gaskets = [], []
for e in np.radians((30, 150, 270)):  # what holds the glass
    x, z = (RING_R + 0.075) * math.cos(e), (RING_R + 0.075) * math.sin(e)
    posts += [turned([(0.034, 0), (0.034, 0.34)], 24, (x, -0.10, z)),
              turned([(0.082, 0), (0.088, 0.008), (0.088, 0.062), (0.080, 0.072)], 36, (x, -0.462, z))]
    gaskets.append(turned([(0.06, 0), (0.06, 0.012)], 24, (x, -0.388, z)))
bezel = [(0.33, 0), (0.33, 0.03), (0.30, 0.045), (0.245, 0.045), (0.225, 0.03), (0.225, 0)]
p, t = lathe([(RING_R + r, h) for r, h in bezel], 160)
bezel = moved((p, t[(t < len(p) - 2).all(1)]), (0, -0.158, 0), TO_VIEWER)  # a hoop: without the lathe's two ends

sweep = [(-60, 0)] + [(5 + 5 * math.sin(q), 5 - 5 * math.cos(q)) for q in np.linspace(0, math.pi / 2, 28)] + [(10, 40)]
backdrop = (np.array([(x, y, DESK + z) for y, z in sweep for x in (-60, 60)]),
            np.vstack([[(2 * i, 2 * i + 1, 2 * i + 3), (2 * i, 2 * i + 3, 2 * i + 2)] for i in range(len(sweep) - 1)]))

spare = moved(plate(gear(PLANET), bored(gear(PLANET), 0.17), -0.12, 0.25), turn=TO_VIEWER)  # lying on the desk
loose = []
for x, y, q in ((1.62, -0.95, 0.7), (2.0, -1.28, 2.4)):
    lying = np.array([[math.cos(q), 0, math.sin(q)], [math.sin(q), 0, -math.cos(q)], [0, 1, 0]]) @ np.diag([-1, 1, 1])
    bolt = join(lathe([(0.055, 0), (0.055, 0.42), (0.045, 0.43)]), lathe([(0.105, -0.085), (0.105, 0)], 6))
    loose.append(moved(bolt, (x, y, DESK + 0.093), lying))

still = [
    solid(plate(np.column_stack([np.full(len(teeth), RING_R + 0.20), teeth[:, 1]]), teeth, -0.10, 0.30), key="ring", **STEEL),
    solid(join(*casting), key="casting", **ENAMEL),
    solid(plate(round_outline(RING_R + 0.25, 128), None, 0.42, 0.60), key="back", colour="#30343d"),
    solid(bezel, key="bezel", **CHROME),
    solid(join(*bolts, *loose), key="bolts", **BOLT),
    solid(join(*washers), key="washers", **CHROME),
    solid(join(*posts), key="posts", **BRASS),
    solid(moved(spare, (3.0, -0.15, DESK + 0.121), turn_z(0.3)), key="spare", **BRASS),
    solid(join(*gaskets), key="gaskets", colour="#23252b", roughness=0.7),
    solid(backdrop, key="desk", colour="#9b928a", roughness=0.6),
    solid(turned([(RING_R + r, h) for r, h in ((0.16, 0), (0.185, 0.012), (0.19, 0.03), (0.185, 0.048), (0.16, 0.06))], 192, (0, -0.40, 0)),
          key="cover", crease=20, **GLASS),
]


# ---------------------------------------------------------------- what turns
def turning(node, turns, at=(0.0, 0.0, 0.0)):
    """The node at `at`, turned counter-clockwise as the camera sees it: about -y."""
    half = turns * math.pi
    node.rotation = (0, -sin(half), 0, cos(half))
    node.translation = at
    return node


moving = []
wheel = gear(SUN, math.pi / 2)
dot = turned([(0.032, 0), (0.032, 0.006)], 24, (0, -0.13, 0.36))
moving += [turning(solid(plate(wheel, bored(wheel, 0.13), -0.13, 0.26), key="sun gear", **BRASS), SUN_TURNS),
           turning(solid(turned([(0.20, 0), (0.20, 0.10), (0.18, 0.12), (0.13, 0.12)], 48, (0, -0.13, 0)), key="collar", **BRASS), SUN_TURNS),
           turning(solid(turned([(0.128, -0.45), (0.128, 0.30), (0.118, 0.315)], 48), key="shaft", **CHROME), SUN_TURNS),
           turning(solid(dot, key="mark.in", **CORAL), SUN_TURNS)]
a = np.linspace(0, TAU, 360, endpoint=False)
away = np.min([np.abs(np.angle(np.exp(1j * (a - FIRST - k * TAU / 3)))) for k in range(3)], axis=0)
arms = np.column_stack([0.40 + (CENTRES - 0.21) * np.exp(-((away / 0.235) ** 2.6)), a])
moving.append(turning(solid(plate(arms, None, 0.27, 0.40, edge=0.02), key="carrier", **CORAL), CARRIER_TURNS))
for k in range(3):
    start = FIRST + k * TAU / 3
    outline = gear(PLANET, planet_phase(start))
    now = start + CARRIER_TURNS * TAU
    centre = (CENTRES * cos(now), 0, CENTRES * sin(now))
    hub = turned([(0.44, 0), (0.44, 0.012), (0.40, 0.02), (0.28, 0.02), (0.25, 0)], 96, (0, -0.12, 0))
    pin = turned([(0.168, -0.02), (0.168, 0.05), (0.15, 0.066), (0.075, 0.066), (0.06, 0.05)], 48, (0, -0.12, 0))
    moving += [turning(solid(plate(outline, bored(outline, 0.17), -0.12, 0.25), key=f"planet{k}", **PALE_STEEL), PLANET_TURNS, centre),
               turning(solid(hub, key=f"hub{k}", **PALE_STEEL), PLANET_TURNS, centre),
               turning(solid(pin, key=f"axle{k}", **(CORAL if k == 0 else CHROME)), CARRIER_TURNS, centre)]

# ---------------------------------------------------------------- words
words = [Text("4.5 turns in,", font_size=36, key="in").move_to((-5.35, 1.75, 0)),
         Text("1 turn out", font_size=36, key="out").move_to((-5.53, 1.2, 0)),
         MathTex(r"1 + \frac{56}{16} = 4.5", font_size=40, key="ratio").move_to((-5.45, 0.1, 0))]

scene.add(*(Mobject(n) for n in (*still, *moving, eye, *lamps, fill, haze)), *words)
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    palladion.run(scene)
