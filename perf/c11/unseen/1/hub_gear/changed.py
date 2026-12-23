"""A bicycle's hub gear: how the gears inside a wheel's hub change its speed.

Orange is what the chain drives, blue is what turns the wheel, bare steel stands still or idles.
Everything that turns follows from one number, how far the chain has turned the sprocket, and from
the teeth: a sun of 20 fixed to the axle, four planets of 20 in a cage, a ring of 60. Hence

    ring = cage * (1 + 20/60),    planet = 2 * cage

First gear drives the ring and takes the wheel from the cage, 3/4; second joins ring and wheel, 1;
third drives the cage and takes the wheel from the ring, 4/3.
"""

import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Camera, Group, Light, Surface

TAU, FPS = 2 * math.pi, 60
SUN, PLANET, RING, MODULE = 20, 20, 60, 0.1
R_CENTRE, R_RING = MODULE * (SUN + PLANET) / 2, MODULE * RING / 2
UP_BY = 1 + SUN / RING                                   # how much faster the ring goes than the cage
WHEEL = 20.0                                             # the tyre's radius; the hub is drawn larger than life
CHAIN_TEETH, RING_TEETH, PITCH = 20, 40, 1.068           # sprocket, chainring, and the chain's pitch
R_SPROCKET, R_CHAINRING = CHAIN_TEETH * PITCH / TAU, RING_TEETH * PITCH / TAU
CRANK = np.array((25.0, 0, -3.3))                        # the crank's axle, from the rear one
FRONT = np.array((59.0, 0, 0))

# ================================================================ when things happen
class Beat:
    clock = 0.0

    def __init__(self, seconds):
        self.start, self.length = Beat.clock, seconds
        Beat.clock = self.end = self.start + seconds

    def at(self, share):
        return self.start + share * self.length


ride, open_up, naming, close_up = Beat(7.0), Beat(6.0), Beat(3.0), Beat(3.0)
lap1, shift1, lap2, shift2, lap3, rest3 = Beat(6.4), Beat(1.9), Beat(4.4), Beat(2.4), Beat(6.0), Beat(1.5)
leave, race, finish = Beat(5.6), Beat(6.6), Beat(3.0)
LENGTH = Beat.clock
FRAMES = round(LENGTH * FPS)
T = np.arange(FRAMES + 1) / FPS
now = X.time()


def curve(values):
    """A value for every frame, as an expression of time."""
    table = X.SampledTable(0, FRAMES / FPS, np.asarray(values, float))
    return X.sampled(table, now) if table.dims == 1 else tuple(X.sampled(table, now, k) for k in range(table.dims))


def smooth(a, b, t=T):
    """0 before a, 1 after b, and in between without a jerk."""
    q = np.clip((t - a) / (b - a), 0, 1)
    return q ** 3 * (q * (6 * q - 15) + 10)


def swing(a, b, t=T, lead=0.22, m=np):
    """0 to 1 at a steady speed with a soft start and a soft end, each `lead` of the way in time. With `t=now, m=X`
    an expression, which a surface that grows needs: it takes no table."""
    q = m.minimum(1, m.maximum(0, (t - a) / (b - a)))
    v = 1 / (1 - lead)
    return m.where(q < lead, v * q * q / (2 * lead), m.where(q > 1 - lead, 1 - v * (1 - q) ** 2 / (2 * lead), v * (q - lead / 2)))


def pulse(a, b, soft=0.6):
    """1 from a to b, 0 before and after."""
    return smooth(a, a + soft) * (1 - smooth(b, b + soft))


def total(rate):
    """The running sum of a rate per second, by the trapezium rule."""
    return np.concatenate([[0], np.cumsum((rate[1:] + rate[:-1]) / 2 / FPS)])


# ---------------------------------------------------------------- turns of the sprocket, and what follows from them
stroll = 0.36 * (1 - smooth(ride.at(0.45), open_up.at(0.2))) + 0.05 * pulse(open_up.at(0.0), close_up.at(0.3), 1.4)
stroll = total(stroll)
laps = sum(swing(b.start, b.end) for b in (lap1, lap2, lap3))
sprint = swing(race.start, race.end)                     # and once more on the road, three bicycles at a time
turns_in = stroll - stroll[-1] + laps - 2 + sprint       # 0 where the third lap starts, at noon as each does
second, third = T >= shift1.at(0.5), T >= shift2.at(0.5)
step = np.diff(turns_in, prepend=turns_in[0])
cage = np.cumsum(step * np.where(third, 1, 1 / UP_BY))
wheel = np.cumsum(step * np.select((third, second), (UP_BY, 1), 1 / UP_BY))
at_noon = lambda turns: turns - turns[round(lap3.start * FPS)]
cage, wheel = at_noon(cage), at_noon(wheel)
ring = cage * UP_BY
ROLL = TAU * WHEEL                                       # the way of one turn of the wheel
RATIOS = (1 / UP_BY, 1, UP_BY)
rolled = [ROLL * (r * sprint + (stroll - stroll[-1]) / UP_BY) for r in RATIOS]
hub_x = rolled[2]

# ================================================================ colours
INK = dict(orange="#ff7a1c", blue="#35c4ee", white="#f3efe6", dim="#7d8896")
ORANGE, BLUE, SHELL, IDLE, WELL = "#ff5508", "#1597ea", "#0a6cb4", "#9aa3ad", "#0c1c2c"
NIGHT = "#06080d"
STEEL = dict(metalness=1.0, roughness=0.30)
PAINT = dict(metalness=0.82, roughness=0.36)


def linear(colour):
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)


# ================================================================ shapes: (points, triangles), the wheel's axle along y
TO_VIEWER = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # what stands along +z comes to lie along -y


def join(*shapes):
    points, triangles = zip(*shapes, strict=True)
    first = np.cumsum([0] + [len(p) for p in points])
    return np.vstack(points), np.vstack([t + n for t, n in zip(triangles, first)])


def moved(shape, at=(0, 0, 0), turn=None):
    points, triangles = shape
    return points @ (np.eye(3) if turn is None else np.asarray(turn)).T + np.asarray(at, float), triangles


def about_axle(a):
    """The turn by `a`, counter-clockwise as the viewer sees it."""
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, -s], [0, 1, 0], [s, 0, c]])


def around(count, shape, start=0.0):
    return join(*(moved(shape, turn=about_axle(start + k * TAU / count)) for k in range(count)))


def sheet(rows, columns, closed=True):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(columns if closed else columns - 1), indexing="ij")
    a, b = i * columns + j, i * columns + (j + 1) % columns
    return np.stack([a, b, b + columns, a, b + columns, a + columns], -1).reshape(-1, 3)


def turned(profile, sides=96, hoop=False):
    """(radius, forwards) pairs from the back to the front along the outside, turned about the axle. A
    hoop's profile closes on itself; else both ends are closed."""
    r, h = np.array(profile, float).T
    if hoop:
        r, h = np.r_[r, r[0]], np.r_[h, h[0]]
    a = np.arange(sides) * TAU / sides
    p = np.stack([np.outer(r, np.cos(a)), np.repeat(-h[:, None], sides, 1), np.outer(r, np.sin(a))], -1).reshape(-1, 3)
    t = sheet(len(r), sides)
    if not hoop:
        n, k, k1 = len(p), np.arange(sides), (np.arange(sides) + 1) % sides
        p = np.vstack([p, [(0, -h[0], 0), (0, -h[-1], 0)]])
        t = np.vstack([t, np.stack([np.full(sides, n), k1, k], 1),
                       np.stack([np.full(sides, n + 1), n - sides + k, n - sides + k1], 1)])
    q = p[t]
    area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1)
    return p, t[area > 1e-12]


def polar(points):
    points = np.asarray(points, float)
    return np.column_stack([np.hypot(*points.T), np.arctan2(points[:, 1], points[:, 0])])


def circle(radius, like):
    """A round outline, or hole, with a point at the angle of each point of `like`."""
    return np.column_stack([np.full(len(like), radius), like[:, 1]])


def plate(outline, hole, front, back, edge=0.03):
    """A part cut from sheet between two depths y: its outline as (radius, angle), counter-clockwise, a hole
    with as many points or None, and its edges cut at 45 degrees."""
    n = len(outline)
    k, k1 = np.arange(n), (np.arange(n) + 1) % n

    def wall(line, side):
        p = np.column_stack([line[:, 0] * np.cos(line[:, 1]), line[:, 0] * np.sin(line[:, 1])])
        e = p[k1] - p
        out = side * np.stack([e[:, 1], -e[:, 0]], 1) / np.maximum(np.linalg.norm(e, axis=1), 1e-9)[:, None]
        miter = out + np.roll(out, 1, 0)
        miter /= np.maximum((miter * miter).sum(1, keepdims=True) / 2, 0.5)
        rows = [(1, front), (0, front + edge), (0, back - edge), (1, back)]
        points = np.vstack([np.insert(p - edge * inner * miter, 1, y, 1) for inner, y in rows])
        t = sheet(4, n)
        return points, t if side < 0 else t[:, ::-1]

    rim, m = wall(outline, 1), 3 * n
    if hole is None:
        middle = (np.array([(0, front, 0), (0, back, 0)]), np.zeros((0, 3), int))
        fan = np.stack([np.full(n, 4 * n), k, k1], 1)
        points, triangles = join(rim, middle)
        return points, np.vstack([triangles, fan, np.stack([np.full(n, 4 * n + 1), m + k1, m + k], 1)])
    points, triangles = join(rim, wall(hole, -1))
    a, b = k, 4 * n + k
    a1, b1 = k1, 4 * n + k1
    face = np.vstack([np.stack([a, a1, b1], 1), np.stack([a, b1, b], 1)])
    return points, np.vstack([triangles, face, (face + m)[:, ::-1]])


def block(x, y, z, radius=0.04):
    """A box centred at the origin whose edges are cut."""
    s = np.array([(i, j, k) for i in (-1, 1) for j in (-1, 1) for k in (-1, 1)], float)
    half = np.array((x, y, z)) / 2
    points = np.vstack([s * (half - radius * (np.arange(3) != axis)) for axis in range(3)])
    from itertools import combinations
    faces = []
    index = lambda axis, c: axis * 8 + c
    for axis in range(3):
        for side in (0, 1):
            faces.append([index(axis, c) for c in range(8) if (c >> (2 - axis) & 1) == side])
    for a, b in combinations(range(3), 2):
        for i in (0, 1):
            for j in (0, 1):
                corners = [c for c in range(8) if (c >> (2 - a) & 1) == i and (c >> (2 - b) & 1) == j]
                faces.append([index(q, c) for q in (a, b) for c in corners])
    faces += [[index(q, c) for q in range(3)] for c in range(8)]
    triangles = []
    for f in faces:
        q = points[f]
        centre = q.mean(0)
        normal = np.linalg.svd(q - centre)[2][-1]
        normal *= np.sign(normal @ centre) or 1
        u = q[0] - centre
        u /= np.linalg.norm(u)
        f = [f[i] for i in np.argsort(np.arctan2((q - centre) @ np.cross(normal, u), (q - centre) @ u))]
        triangles += [(f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1)]
    return points, np.array(triangles)


def pipe(line, radius, sides=16):
    """A round tube along a line of points; `radius` may be one for each."""
    p = np.asarray(line, float)
    radius = np.broadcast_to(radius, len(p))
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 1, 0) if abs(d[0][1]) < 0.9 else (1, 0, 0))
    a = np.arange(sides) * TAU / sides
    rings = []
    for at, along, r in zip(p, d, radius):
        u = u - along * (u @ along)
        u /= np.linalg.norm(u)
        rings.append(at + r * (np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(along, u))))
    n, k, k1 = len(p) * sides, np.arange(sides), (np.arange(sides) + 1) % sides
    return (np.vstack([*rings, p[:1], p[-1:]]),
            np.vstack([sheet(len(p), sides), np.stack([np.full(sides, n), k1, k], 1),
                       np.stack([np.full(sides, n + 1), n - sides + k, n - sides + k1], 1)]))


def bend(points, steps=10):
    """A smooth line through points (Catmull and Rom's)."""
    p = np.asarray(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    q = np.linspace(0, 1, steps, endpoint=False)[:, None]
    out = [0.5 * (2 * b + (c - a) * q + (2 * a - 5 * b + 4 * c - d) * q**2 + (3 * b - a - 3 * c + d) * q**3)
           for a, b, c, d in zip(p, p[1:], p[2:], p[3:])]
    return np.vstack([*out, p[-2:-1]])


def ball(radius, sides=24):
    a = np.linspace(-math.pi / 2, math.pi / 2, sides // 2 + 1)
    return turned(np.column_stack([radius * np.abs(np.cos(a)).round(12), radius * np.sin(a)]), sides)


def gear(teeth, phase=0.0, inside=False):
    """An involute gear's outline as (radius, angle), a tooth centred at `phase`; `inside`: the hole of a
    ring gear, whose gaps are centred there."""
    add, ded = (1.15, 0.92) if inside else (0.92, 1.15)
    pitch = MODULE * teeth / 2
    base = pitch * math.cos(math.radians(20))
    tip, root = pitch + add * MODULE, pitch - ded * MODULE
    involute = lambda r: (lambda a: math.tan(a) - a)(math.acos(min(1, base / r)))
    play = 0.03 if inside else -0.03
    half = (math.pi / 2 + 2 * play) / teeth + involute(pitch)
    flank = np.linspace(max(base, root), tip, 6)
    lean = np.array([half - involute(r) for r in flank])
    gap = math.pi / teeth
    r, a = [*flank, *flank[::-1], root], [*-lean, *lean[::-1], gap]
    if base > root:
        foot = lean[0] + 0.15 * (gap - lean[0])
        r, a = [root, *r[:-1], root, root], [-foot, *a[:-1], foot, gap]
    return np.array([(q, phase + TAU * k / teeth + b) for k in range(teeth) for q, b in zip(r, a)])


def sprocket_teeth(teeth, pitch_radius):
    a = np.arange(teeth * 12) * TAU / (teeth * 12)
    bump = np.clip((np.cos(teeth * a) + 0.45) / 1.45, 0, 1) ** 0.9
    return np.column_stack([pitch_radius - 0.32 + 0.74 * bump, a])


# ================================================================ surfaces
made = {}


def solid(shape, colour, key, *, crease=32, metalness=0.0, roughness=0.5, opacity=None, visible=None, ink=False):
    """The surface of a shape in one colour. `ink`: a flat colour, not lit."""
    if id(shape) not in made or made[id(shape)][0] is not shape:
        s = Surface(positions=shape[0], indices=shape[1], normals="smooth", crease=math.radians(crease), key="made")
        made[id(shape)] = shape, [np.array(q) for q in s.mesh]
    p, t, n = made[id(shape)][1]
    s = Surface(positions=p.reshape(-1, 3), indices=t.reshape(-1, 3), normals=n.reshape(-1, 3), double_sided=True, key=key,
                domain="display" if ink else "inherit")
    s.base_color = tuple(linear(colour)) if isinstance(colour, str) else colour
    if not ink:
        s.metalness, s.roughness = metalness, roughness
    if opacity is not None:
        s.opacity = opacity
    if visible is not None:
        s.visible = visible
    return s


def mix(*steps):
    """A colour over time: (share, colour) pairs, each share a value for every frame and all of them adding up to 1."""
    return curve(sum(np.asarray(share)[:, None] * linear(colour) for share, colour in steps))


def turning(node, turns, at=(0.0, 0.0, 0.0)):
    """The node at `at`, turned clockwise as the viewer sees it, by an expression in turns."""
    half = turns * math.pi
    node.rotation, node.translation = (0, X.sin(half), 0, X.cos(half)), at
    return node


# ================================================================ inside the hub
NOON = TAU / 4
DOG = math.asin(0.36 / 3.15)                             # from a clutch arm to the dog it pushes
PIN = math.asin(0.44 / R_CENTRE)                         # and to the planet's pin it pushes
SUN_PHASE = NOON
cage0 = NOON - PIN                                       # the first planet at the moment the clutch takes the cage


def planet_phase(a):
    """The planet at angle `a` turns so that a gap of it faces a tooth of the sun."""
    into = (a - SUN_PHASE) * SUN / TAU % 1
    return a + math.pi + (into - 0.5) * TAU / PLANET


RING_PHASE = cage0 - (cage0 - planet_phase(cage0)) * PLANET / RING
R_IN, R_CUP, R_OUT = 3.0, 3.30, 3.62                     # the ring's wall
SHELL_IN, SHELL_OUT, FLANGE = 4.0, 4.55, 5.70
HOLES = 5.46                                             # where the spokes hook into the flange


def ring_shape():
    teeth = gear(RING, RING_PHASE, inside=True)
    toothed = plate(circle(R_OUT - 0.02, teeth), teeth, -0.36, 0.36)
    cup = turned([(R_CUP, 0.30), (R_OUT, 0.30), (R_OUT, 1.44), (R_OUT - 0.06, 1.5), (R_CUP + 0.06, 1.5), (R_CUP, 1.44)], 192, hoop=True)
    dog = moved(block(0.46, 0.38, 0.30), (3.16, -1.31, 0))
    return join(toothed, cup, around(4, dog, NOON - DOG))


def key_shape():
    return around(4, moved(block(0.62, 0.5, 0.36), (3.50, -1.18, 0)), NOON + TAU / 8 - DOG)


def shell_shape():
    n = 24
    a = np.concatenate([(k + np.array((-0.30, -0.26, 0.26, 0.30))) * TAU / n for k in range(n)]) + NOON + TAU / 8 - DOG
    r = np.tile((SHELL_IN, SHELL_IN + 0.24, SHELL_IN + 0.24, SHELL_IN), n)
    notches = np.column_stack([r, a])
    fine = []
    for (r0, a0), (r1, a1) in zip(notches, np.roll(notches, -1, 0)):
        span = (a1 - a0) % TAU
        fine += [(r0 + (r1 - r0) * q, a0 + span * q) for q in np.linspace(0, 1, 6, endpoint=False)]
    notches = np.array(fine)
    spline = plate(circle(SHELL_OUT - 0.05, notches), notches, -1.62, -0.72)
    drum = turned([(4.24, -2.0), (4.35, -2.12), (SHELL_OUT, -2.0), (4.42, -1.6), (4.42, 1.1), (SHELL_OUT, 1.45), (SHELL_OUT, 1.62), (4.5, 1.7),
                   (4.32, 1.7), (4.24, 1.62)], 192, hoop=True)
    hoop = lambda r0, r1, h: turned([(r0 + 0.04, -h), (r1 - 0.04, -h), (r1, 0.04 - h), (r1, h - 0.04), (r1 - 0.04, h), (r0 + 0.04, h), (r0, h - 0.04), (r0, 0.04 - h)], 192, hoop=True)
    web = around(18, moved(block(0.62, 0.17, 0.42, 0.03), (4.90, 0, 0)), math.radians(10))
    flange = join(hoop(4.40, 4.70, 0.13), hoop(5.06, FLANGE, 0.12), web)
    return join(spline, drum, moved(flange, (0, -1.15, 0)), moved(flange, (0, 1.75, 0), about_axle(math.radians(10))))


def well_shape():
    """The dark inside of the shell."""
    return turned([(4.21, 0.6), (4.21, -1.60), (3.1, -1.60), (2.9, -1.75), (0.9, -1.75), (0.9, -1.90), (4.3, -1.90), (4.3, 0.6)], 192, hoop=True)


def spoke_ends():
    """Where the 36 spokes leave the flanges and meet the rim: crossed three times, as wheels are laced."""
    for k in range(36):
        rear, lead = k % 2, k // 2 % 2
        hole = (k // 2) * 20 + 10 * rear
        yield hole, hole + (60 if lead else -60), rear, lead


def spokes_shape():
    out = []
    for hole, end, rear, lead in spoke_ends():
        y = (1.75 if rear else -1.15) + (0.17 if lead else -0.17)
        a, b = math.radians(hole), math.radians(end)
        foot = np.array((HOLES * math.cos(a), y, HOLES * math.sin(a)))
        out.append(pipe([foot, (18.1 * math.cos(b), 0.35 if rear else 0.05, 18.1 * math.sin(b))], 0.062, 8))
        out.append(moved(ball(0.15, 10), foot))
        out.append(moved(ball(0.13, 8), (17.9 * math.cos(b), 0.2, 17.9 * math.sin(b))))
    return join(*out)


def wheel_shapes():
    rim = turned([(17.85, -0.75), (18.55, -0.85), (18.85, -0.8), (18.85, 0.8), (18.55, 0.85), (17.85, 0.75), (17.62, 0.35), (17.62, -0.35)], 192, hoop=True)
    loop = lambda keep, grow: [(18.98 + (1.02 + grow) * math.cos(q), (1.05 + grow) * math.sin(q)) for q in keep]
    side = turned(loop(np.linspace(-math.pi, math.pi, 41)[:-1], -0.012), 192, hoop=True)
    q = np.linspace(-1.05, 1.05, 17)
    tread = turned(loop(q, 0.012) + loop(q[::-1], -0.03), 192, hoop=True)
    valve = moved(pipe([(0, 0, 0), (0, 0, 1.5)], 0.11, 10), (0, 0.2, 16.2))
    return dict(rim=moved(rim, (0, 0.2, 0)), side=moved(side, (0, 0.2, 0)), tread=moved(tread, (0, 0.2, 0)), valve=valve)


def cross_outline(length, half_width, boss):
    corner = math.atan2(half_width, length)
    root = math.atan2(half_width, math.sqrt(boss**2 - half_width**2))
    a = np.unique(np.concatenate([q * TAU / 4 + np.r_[np.linspace(-corner, corner, 5), np.linspace(corner, root, 14), np.linspace(root, TAU / 4 - root, 10),
                                                      np.linspace(TAU / 4 - root, TAU / 4 - corner, 14)] for q in range(4)]).round(9))
    c, s = np.maximum(np.abs(np.cos(a)), 1e-9), np.maximum(np.abs(np.sin(a)), 1e-9)
    bar = lambda x, y: np.minimum(length / x, half_width / y)
    keep = np.r_[True, np.diff(a % TAU) != 0]
    return np.column_stack([np.maximum(np.maximum(bar(c, s), bar(s, c)), boss), a])[keep & (a < TAU - corner - 1e-9)]


def clutch_shape():
    outline = cross_outline(3.2, 0.18, 0.92)
    return join(plate(outline, circle(0.5, outline), -0.13, 0.13, edge=0.045),
                turned([(0.5, -0.32), (0.78, -0.32), (0.82, -0.28), (0.82, 0.30), (0.76, 0.36), (0.5, 0.36)], 64, hoop=True))


def cage_shapes():
    ring_band = turned([(1.80, 0.42), (2.20, 0.42), (2.20, 0.52), (2.16, 0.56), (1.84, 0.56), (1.80, 0.52)], 144, hoop=True)
    pins = around(4, moved(turned([(0.17, -0.6), (0.17, 0.42), (0.33, 0.56), (0.33, 0.60), (0.26, 0.64), (0.26, 0.98), (0.20, 1.04)], 40), (R_CENTRE, 0, 0)), cage0)
    a = np.linspace(0, TAU, 360, endpoint=False)
    near = np.min([np.abs(np.angle(np.exp(1j * (a - cage0 - k * TAU / 4)))) for k in range(4)], axis=0)
    arms = np.column_stack([1.5 + 2.4 * np.exp(-((near / 0.26) ** 4)), a])
    return join(ring_band, pins), plate(arms, circle(0.62, arms), 0.46, 0.76, edge=0.05)


def planet_shape(phase):
    outline = gear(PLANET, phase)
    boss = turned([(0.62, 0.30), (0.62, 0.385), (0.58, 0.41), (0.42, 0.41), (0.38, 0.385), (0.38, 0.30)], 64, hoop=True)
    return join(plate(outline, circle(0.19, outline), -0.35, 0.35), boss)


def sun_shape():
    outline = gear(SUN, SUN_PHASE)
    return join(plate(outline, None, -0.36, 0.36), turned([(0.62, 0.30), (0.62, 0.44), (0.56, 0.5), (0.34, 0.5)], 64))


def axle_shape():
    thread = [q for k in range(9) for q in ((0.335, 4.0 + 0.09 * k), (0.37, 4.045 + 0.09 * k))]
    return turned([(0.30, -5.4), (0.36, -5.3), (0.36, 4.0), *thread, (0.31, 4.86)], 48)


def driver_shape():
    return turned([(0.42, 0.62), (0.50, 0.62), (0.50, 2.30), (0.46, 2.36), (0.42, 2.36)], 64, hoop=True)


def cover_shape():
    disc = turned([(4.5, 1.70), (4.5, 1.80), (4.40, 1.90), (4.05, 1.95), (4.0, 1.89), (3.9, 1.89), (3.85, 1.97), (3.2, 2.05), (2.55, 2.05), (2.45, 2.14), (2.2, 2.14),
                   (2.1, 2.05), (1.95, 2.05), (1.85, 2.38), (1.7, 2.44), (0.9, 2.44), (0.9, 1.9), (4.3, 1.62)], 192, hoop=True)
    screw = turned([(0.0, 1.95), (0.17, 1.95), (0.17, 2.06), (0.13, 2.10), (0.0, 2.10)], 24)
    return join(disc, around(6, moved(screw, (3.55, 0, 0)), NOON))


def spider(radius_in, radius_out, arms, half, y, thick):
    arm = moved(block(radius_out - radius_in, thick, 2 * half, 0.05), ((radius_out + radius_in) / 2, y, 0))
    return around(arms, arm, NOON)


def sprocket_shape():
    teeth = sprocket_teeth(CHAIN_TEETH, R_SPROCKET)
    y = -2.95
    return join(plate(teeth, circle(2.42, teeth), y - 0.13, y + 0.13, edge=0.05), spider(0.9, 2.5, 5, 0.26, y, 0.2),
                moved(turned([(0.44, -0.5), (1.05, -0.5), (1.12, -0.42), (1.12, 0.14), (1.02, 0.24), (0.44, 0.24)], 64, hoop=True), (0, y, 0)))


# ================================================================ the rest of the bicycle
def crank_shapes():
    teeth = sprocket_teeth(RING_TEETH, R_CHAINRING)
    y = -2.95
    chainring = join(plate(teeth, circle(5.55, teeth), y - 0.13, y + 0.13, edge=0.05), spider(1.0, 5.6, 5, 0.36, y - 0.1, 0.3),
                     moved(turned([(0.0, -0.4), (1.5, -0.4), (1.6, -0.3), (1.6, 0.5), (1.4, 0.7), (0.0, 0.7)], 64), (0, y, 0)))
    arms, pedals = [], []
    for side in (-1, 1):
        z = side * np.linspace(0, 10, 9)
        x_y = side * np.interp(np.linspace(0, 1, 9), (0, .25, .6, 1), (4.2, 4.7, 5.1, 5.2))
        flat = pipe(np.column_stack([np.zeros(9), x_y, z]), np.linspace(0.78, 0.52, 9), 20)
        arms.append(flat)
        arms.append(moved(turned([(0.72, -0.35), (0.72, 0.35)], 32), (0, side * 5.2, side * 10)))
        arms.append(moved(turned([(0.95, -0.4), (0.95, 0.4)], 32), (0, side * 4.2, 0)))
        pedals.append((side, join(block(3.0, 3.4, 0.95, 0.2), turned([(0.2, -2.6), (0.2, 2.6)], 16))))
    return chainring, join(*arms), pedals


def bicycle_frame():
    head_top, head_low = np.array((47.0, 0, 30.2)), np.array((49.7, 0, 21.0))
    along = (head_low - head_top) / np.linalg.norm(head_low - head_top)
    seat_top = np.array((15.6, 0, 27.4))
    bb = CRANK
    tubes = [pipe([bb, seat_top], 0.92, 24), pipe([seat_top - (0, 0, 1.2), head_top + along * 2.0], 0.80, 24),
             pipe([bb, head_top + along * 7.6], 0.98, 24), pipe([head_top, head_low], 1.12, 24),
             moved(turned([(1.35, -2.3), (1.35, 2.3)], 32), bb),
             moved(ball(1.0, 24), seat_top)]
    tubes += [pipe([head_top - along * 0.0, head_top - along * 0.25], 1.3, 24), pipe([head_low, head_low + along * 0.3], 1.3, 24)]
    sides = {}
    for side in (-1, 1):
        drop = np.array((0, side * 4.15, 0))
        stays = [pipe(bend([bb + (-1.2, side * 0.9, 0), (17.5, side * 2.4, -2.4), (5.0, side * 4.1, -0.7), drop + (0.6, 0, -0.05)]), 0.46, 16),
                 pipe(bend([seat_top + (-0.3, side * 0.6, -0.6), (12.5, side * 1.9, 21.9), (5, side * 3.9, 8.8), drop + (0.35, 0, 0.6)]), 0.40, 16),
                 moved(turned([(0.95, -0.13), (0.95, 0.13)], 40), drop)]
        sides[side] = join(*stays)
        crown = head_low + along * 0.9
        tubes.append(pipe(bend([crown + (0, side * 0.5, 0.2), crown + (0.1, side * 1.9, -0.6), (53.6, side * 2.3, 9.5), (55.9, side * 2.6, 3.4), FRONT + (0, side * 2.7, 0)]),
                          np.linspace(0.75, 0.42, 41), 16))
        tubes.append(moved(turned([(0.7, -0.13), (0.7, 0.13)], 32), FRONT + (0, side * 2.7, 0)))
    metal = [pipe([seat_top, (13.0, 0, 36.3)], 0.66, 20), pipe([head_top - along * 0.2, head_top - along * 3.2], 0.62, 20),
             pipe(bend([head_top - along * 2.7, (48.2, 0, 34.0), (52.2, 0, 34.6)]), 0.62, 20)]
    bar = [(40.5, -12.2, 34.0), (45.5, -12.6, 34.6), (50.2, -10.4, 35.0), (52.0, -5.5, 34.8), (52.2, 0, 34.6)]
    bar += [(x, -y, z) for x, y, z in bar[-2::-1]]
    metal.append(pipe(bend(bar), 0.42, 16))
    leather = [pipe(bend([(x, s * y, z) for x, y, z in ((39.8, -12.1, 33.92), (43, -12.45, 34.35), (45.8, -12.6, 34.62))]), 0.62, 16) for s in (1, -1)]
    leather.append(saddle())
    return join(*tubes), sides, join(*metal), join(*leather)


def saddle():
    u = np.linspace(0, 1, 26)
    half = np.interp(u, (0, .06, .25, .45, .7, .93, 1), (2.6, 3.9, 4.3, 2.6, 1.35, 1.05, 0.5))
    top = 38.4 + 0.55 * np.cos(u * math.pi) ** 2
    rows = []
    q = np.linspace(-1, 1, 15)
    for x, w, h in zip(7.6 + 13.2 * u, half, top):
        across, drop = w * np.sin(q * math.pi / 2), np.abs(q) ** 3 * np.minimum(1.9, w * 0.75)
        rows.append(np.column_stack([np.full(15, x), across, h - drop]))
    upper = np.vstack(rows)
    lower = upper + (0, 0, -0.28)
    a = sheet(26, 15, closed=False)
    ends = np.r_[np.arange(26) * 15, 25 * 15 + np.arange(1, 15), (24 - np.arange(25)) * 15 + 14, np.arange(13, 0, -1)]
    k, k1 = ends, np.roll(ends, -1)
    m = len(upper)
    return np.vstack([upper, lower]), np.vstack([a[:, ::-1], a + m, np.stack([k, k1, k1 + m], 1), np.stack([k, k1 + m, k + m], 1)])


def front_hub():
    out = [turned([(0.5, -2.5), (0.9, -2.4), (0.9, -1.75), (1.9, -1.7), (1.9, -1.5), (0.95, -1.3), (0.8, 0), (0.95, 1.3), (1.9, 1.5), (1.9, 1.7), (0.9, 1.75), (0.9, 2.4), (0.5, 2.5)], 64)]
    for k in range(32):
        side, lead = (-1, 1)[k % 2], (-1, 1)[k // 2 % 2]
        a = math.radians(k * 11.25)
        b = a + lead * math.radians(50)
        out.append(pipe([(1.75 * math.cos(a), side * 1.6, 1.75 * math.sin(a)), (18.1 * math.cos(b), 0.2 * side, 18.1 * math.sin(b))], 0.062, 8))
    return join(*out)


# ---------------------------------------------------------------- the chain's path: sprocket, lower run, chainring, upper run
def chain_path(samples=1600):
    d = math.hypot(CRANK[0], CRANK[2])
    line = math.atan2(CRANK[2], CRANK[0])
    lean = math.asin((R_CHAINRING - R_SPROCKET) / d)
    up, down = line + math.pi / 2 + lean, line - math.pi / 2 - lean  # where the two runs touch both wheels
    on = lambda c, r, a: np.column_stack([c[0] + r * np.cos(a), c[2] + r * np.sin(a)])
    origin = np.zeros(3)
    a1 = np.linspace(down + TAU, up, 200)                # over the back of the sprocket, clockwise: from the lower run to the upper
    a2 = np.linspace(up, down, 260)
    path = np.vstack([on(origin, R_SPROCKET, a1)[:-1], np.linspace(on(origin, R_SPROCKET, np.array([up]))[0], on(CRANK, R_CHAINRING, np.array([up]))[0], 200)[:-1],
                      on(CRANK, R_CHAINRING, a2)[:-1], np.linspace(on(CRANK, R_CHAINRING, np.array([down]))[0], on(origin, R_SPROCKET, np.array([down]))[0], 200)])
    s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]
    even = np.linspace(0, s[-1], samples)
    p = np.column_stack([np.interp(even, s, path[:, 0]), np.interp(even, s, path[:, 1])])
    d = np.gradient(p, axis=0)
    return s[-1], p, np.unwrap(np.arctan2(d[:, 1], d[:, 0]))


def link_shape(wide):
    y, r = (0.30, 0.40) if wide else (0.19, 0.37)
    ends = [(s * PITCH / 2 + r * math.cos(a), r * math.sin(a)) for s in (-1, 1) for a in np.linspace(-2.05, 2.05, 15) + (math.pi if s < 0 else 0)]
    waist = [(x, s * 0.21) for s in (-1, 1) for x in (-0.12, 0, 0.12)]
    side = np.array(sorted(((math.hypot(x, z), math.atan2(z, x)) for x, z in ends + waist), key=lambda q: q[1]))
    parts = [plate(side, None, s * y - 0.05, s * y + 0.05, edge=0.02) for s in (-1, 1)]
    if wide:
        parts += [moved(turned([(0.24, -0.26), (0.24, 0.26)], 16), (s * PITCH / 2, 0, 0)) for s in (-1, 1)]
        parts += [moved(turned([(0.13, -0.40), (0.13, 0.40)], 12), (s * PITCH / 2, 0, 0)) for s in (-1, 1)]
    return join(*parts)


# ================================================================ the scene
scene = P.Scene(fps=FPS, background=NIGHT)
lamps = []
risen = {"rim left": 0.55 + 0.45 * smooth(0, 1.2), "rim right": 0.35 + 0.65 * smooth(0, 1.5), "top": 0.2 + 0.8 * smooth(0.2, 2.0)}
for name, back, colour, lux in (
        ("key", (-0.55, -0.80, 0.62), (1.0, 0.93, 0.84), 2.6),
        ("face", (-0.42, -1.0, 0.12), (0.95, 0.97, 1.0), 0.75),
        ("cheek", (0.42, -1.0, 0.30), (0.80, 0.90, 1.0), 0.45),
        ("top", (0.15, -0.15, 1.0), (0.85, 0.93, 1.0), 1.8),
        ("rim left", (-0.90, 0.55, 0.22), (0.45, 0.66, 1.0), 4.0),
        ("rim right", (0.92, 0.42, 0.28), (1.0, 0.62, 0.38), 3.2),
        ("low", (0.25, -0.62, -0.75), (0.30, 0.42, 1.0), 0.9),
        ("strip", (0.95, -0.45, 0.10), (0.75, 0.86, 1.0), 1.1)):
    lamp = Light(kind="directional", key=name)
    b = np.array(back) / np.linalg.norm(back)
    r = np.cross((0, 0, 1), b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(max(0, 1 + np.trace(m))) / 2
    lamp.rotation = tuple(math.copysign(math.sqrt(max(0, 1 + 2 * m[i, i] - np.trace(m))) / 2, d)
                          for i, d in enumerate((m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]))) + (w,)
    lamp.color, lamp.illuminance = colour, curve(lux * risen.get(name, smooth(0.5, 2.6)))
    lamps.append(lamp)
sky = Light(kind="environment", key="sky")
sky.color, sky.illuminance = (0.55, 0.68, 1.0), 0.14
lamps.append(sky)

# ---------------------------------------------------------------- where the parts are, and what they look like
opening = smooth(open_up.at(0.10), open_up.at(0.62))
apart = opening * (1 - smooth(close_up.at(0.0), close_up.at(0.85)))
gone = smooth(naming.at(0.92), close_up.at(0.80)) * (1 - smooth(leave.at(0.0), leave.at(0.42)))  # sprocket and cover, out past the camera
into_cage = smooth(shift2.at(0.15), shift2.at(0.6))
keyed = smooth(shift1.at(0.25), shift1.at(0.6))
bare = smooth(ride.at(0.60), open_up.at(0.12)) * (1 - smooth(leave.at(0.36), leave.at(0.68)))  # only the rear wheel is left
opened = (T > open_up.at(0.05)) & (T < leave.at(0.50))   # when there is an inside to be seen
wide = (T < ride.at(0.66)) | (T > leave.at(0.42))         # when the road shows a reflection
road_on = 1 - smooth(ride.at(0.67), ride.at(0.98)) * (1 - smooth(leave.at(0.12), leave.at(0.40)))
woken = smooth(close_up.at(0.35), close_up.at(1.0))      # colour runs into the parts that work
ring_orange = woken * (1 - smooth(shift2.at(0.10), shift2.at(0.42)))  # let go of, it is bare steel before it is blue
ring_blue = smooth(shift2.at(0.46), shift2.at(0.85))
cage_blue = woken * (1 - smooth(shift1.at(0.2), shift1.at(0.8)))
cage_orange = smooth(shift2.at(0.2), shift2.at(0.8))
RING_COLOUR = mix((1 - ring_orange - ring_blue, IDLE), (ring_orange, ORANGE), (ring_blue, BLUE))
CAGE_COLOUR = mix((1 - cage_blue - cage_orange, IDLE), (cage_blue, BLUE), (cage_orange, ORANGE))
lit = 1 - 0.86 * smooth(naming.at(0.70), close_up.end) * (1 - smooth(leave.at(0.05), leave.at(0.6)))  # the wheel steps back while the hub works
while_true = lambda test: curve(np.asarray(test) * 1.0)

shapes = dict(shell=shell_shape(), well=well_shape(), spokes=spokes_shape(), cover=cover_shape(), sprocket=sprocket_shape(), axle=axle_shape(),
              front=front_hub(), **wheel_shapes())
chainring, cranks, pedals = crank_shapes()
frame, stays, metal, leather = bicycle_frame()
frame = join(frame, *stays.values())
CREAM = dict(colour="#cbbd9e", roughness=0.36, metalness=0.25)
RUBBER, TAN = dict(colour="#14161a", roughness=0.7), dict(colour="#94683a", roughness=0.75)
length, path, lean = chain_path()
LINKS = 2 * round(length / PITCH / 2)
P_X, P_Z, P_A = (X.SampledTable(0, length, q) for q in (path[:, 0], path[:, 1], lean))
links = [link_shape(False), link_shape(True)]


def bicycle(name, wheels, at, *, hero=False, opacity=None, shown=None):
    """A bicycle, its rear axle at `at`; `wheels`: the turns of its wheels, for every frame. The `hero` is the one that is opened."""
    turn_in, turn = curve(turns_in), curve(wheels)
    rest = dict(opacity=curve(1 - bare), visible=while_true(bare < 0.998)) if hero else dict(opacity=opacity)
    parts = []

    def add(shape, key, **material):
        parts.append(solid(shape, key=f"{name}.{key}", **material))
        return parts[-1]

    def dimmed(colour, least=0.0):
        share = np.maximum(lit, least)
        return mix((share, colour), (1 - share, NIGHT)) if hero else colour

    add(frame, "frame", **CREAM, **rest)
    add(metal, "bar", colour="#c9ccd0", **STEEL, **rest)
    add(leather, "leather", colour="#7a3f1d", roughness=0.55, **rest)
    for key, place, fade in (("rear", (0.0, 0.0, 0.0), dict(opacity=opacity)), ("front", tuple(FRONT), rest)):
        for part, colour, look in (("rim", "#b9bfc6", STEEL), ("side", TAN["colour"], dict(roughness=0.75)), ("tread", "#14161a", dict(roughness=0.7)),
                                   ("valve", "#c9ccd0", STEEL)):
            turning(add(shapes[part], f"{key} {part}", colour=dimmed(colour) if key == "rear" else colour, **look, **fade), turn, place)
    turning(add(shapes["front"], "front hub", colour="#c9ced6", **STEEL, **rest), turn, tuple(FRONT))
    turning(add(shapes["spokes"], "spokes", colour=dimmed("#cdd3da", 0.42), opacity=opacity, **STEEL), turn)
    turning(add(shapes["shell"], "shell", colour=SHELL, opacity=opacity, **PAINT), turn)
    out = curve(-18.4 * apart - 60 * gone) if hero else 0.0
    chain_out = curve(-21.6 * apart - 66 * gone) if hero else 0.0
    here = dict(visible=while_true(gone < 0.97)) if hero else dict(opacity=opacity)
    turning(add(shapes["cover"], "cover", colour="#aab3bd", **STEEL, **here), turn, (0.0, out, 0.0))
    turning(add(shapes["sprocket"], "sprocket", colour=ORANGE, **PAINT, **here), turn_in, (0.0, chain_out, 0.0))
    add(shapes["axle"], "axle", colour="#d5d9de", opacity=opacity, **STEEL)
    half = curve(turns_in / 2 + 0.11)
    turning(add(chainring, "chainring", colour=ORANGE, **PAINT, **rest), half, tuple(CRANK))
    turning(add(cranks, "cranks", colour="#c9ccd0", **STEEL, **rest), half, tuple(CRANK))
    for s, shape in pedals:                              # they stay level as the cranks go round
        a = half * TAU
        add(shape, f"pedal{s}", **RUBBER, **rest).translation = (CRANK[0] + s * 10 * X.sin(a), s * 7.0, CRANK[2] + s * 10 * X.cos(a))
    for k in range(LINKS):
        s = X.mod((k + 0.5) * length / LINKS + turn_in * (CHAIN_TEETH * length / LINKS), length)
        link = add(links[k % 2], f"link{k}", colour=("#7d2c08", "#e85a12")[k % 2], crease=40, **PAINT, **rest)
        a = X.sampled(P_A, s) / 2
        link.translation, link.rotation = (X.sampled(P_X, s), -2.95, X.sampled(P_Z, s)), (0, -X.sin(a), 0, X.cos(a))
    group = Group(*parts, key=name)
    group.translation = at
    if shown is not None:
        group.visible = while_true(shown)
    return group


LANE = 60.0
spread, faded_in = smooth(leave.at(0.54), leave.at(1.0)), curve(smooth(leave.at(0.56), leave.at(0.80)))
riders = [(3, wheel, hub_x, 0 * T, {}, None)]
riders += [(g, RATIOS[g - 1] * sprint + 0.013 * g, rolled[g - 1], (3 - g) * LANE * spread, dict(opacity=faded_in), T > leave.at(0.565)) for g in (2, 1)]
bikes = []
for g, wheels, x, y, extra, shown in riders:
    at = (curve(x), curve(y), 0.0)
    bikes.append(bicycle(f"bike{g}", wheels, at, hero=g == 3, shown=shown, **extra))
    glass = Group(bicycle(f"under{g}", wheels, at, hero=g == 3, shown=shown, **extra), key=f"mirror{g}")   # the same again, under the road
    glass.translation, glass.scale = (0, 0, -2 * WHEEL), (1, 1, -1)
    glass.visible = while_true(wide)
    bikes.append(glass)

# ---------------------------------------------------------------- the inside of the hub
inside = []
seen = while_true(opened)


def add(shape, key, offset=0.0, turns=None, at=(0.0, 0.0, 0.0), **material):
    s = solid(shape, key=key, visible=seen, **material)
    y = curve(offset * apart) + at[1]
    if turns is None:
        s.translation = (at[0], y, at[2])
    else:
        turning(s, turns, (at[0], y, at[2]))
    inside.append(s)
    return s


TRAIN, RING_OUT, CLUTCH_OUT = -6.2, -11.6, -15.2
cage_t, ring_t, in_t = curve(cage), curve(ring), curve(turns_in)
front_cage, back_cage = cage_shapes()
add(shapes["well"], "well", 0.0, curve(wheel), colour=WELL, metalness=0.5, roughness=0.5)
add(sun_shape(), "sun", TRAIN, colour="#eceae4", **STEEL)
front = add(front_cage, "cage", TRAIN, cage_t, colour=CAGE_COLOUR, **PAINT)
add(back_cage, "cage back", TRAIN, cage_t, colour=CAGE_COLOUR, **PAINT)
for k in range(4):
    start = cage0 + k * TAU / 4
    a = start - cage_t * TAU
    add(planet_shape(planet_phase(start)), f"planet{k}", TRAIN, 2 * cage_t, (R_CENTRE * X.cos(a), 0.0, R_CENTRE * X.sin(a)), colour="#f0cd78", **STEEL)
add(ring_shape(), "ring", RING_OUT, ring_t, colour=RING_COLOUR, **PAINT)
keys = add(key_shape(), "keys", RING_OUT, ring_t, colour=RING_COLOUR, **PAINT)
grow = curve(0.95 + 0.15 * keyed)
struck = lambda t: np.where(T >= t - 0.12, np.minimum(1, (T - t + 0.12) / 0.12) * np.exp(-np.maximum(T - t, 0) / 0.38), 0)
front.emission = curve(np.outer(struck(shift2.at(0.56)), 0.9 * linear("#ff9a4a")))
keys.emission = curve(np.outer(struck(shift1.at(0.56)), 1.6 * linear("#ff9a4a")))
keys.scale = (grow, 1, grow)
clutch_y = curve(-1.30 + 0.5 * into_cage)
add(clutch_shape(), "clutch", CLUTCH_OUT, in_t, (0.0, clutch_y, 0.0), colour=ORANGE, **PAINT)
add(driver_shape(), "driver", CLUTCH_OUT, in_t, colour=ORANGE, **PAINT)
together = 1 - smooth(0.0, 0.25, apart)
for k in range(6):                                       # the clutch's soft shadow on the gears
    outline = cross_outline(3.1 + 0.05 * k, 0.10 + 0.055 * k, 0.80 + 0.055 * k)
    flat = np.column_stack([outline[:, 0] * np.cos(outline[:, 1]), np.zeros(len(outline)), outline[:, 0] * np.sin(outline[:, 1])])
    n = len(flat)
    shade = np.vstack([flat, (0, 0, 0)]), np.stack([np.full(n, n), np.arange(n), (np.arange(n) + 1) % n], 1)
    depth = -clutch_y - 0.42
    inside.append(solid(shade, "#000000", f"shade{k}", ink=True, opacity=curve(0.13 * together), visible=seen))
    turning(inside[-1], in_t, (0.62 * depth, -0.425 - 0.002 * k, -0.62 * depth))
dashes = join(*(turned([(0.035, 2.6 + 0.62 * k), (0.035, 2.98 + 0.62 * k)], 8) for k in range(40)))
inside.append(solid(dashes, "#5f7288", "centre line", ink=True, opacity=curve(0.8 * smooth(0.5, 1.0, apart)), visible=while_true(apart > 0.5)))
hub = Group(*inside, key="inside")
hub.translation = (curve(hub_x), 0, 0)

# ---------------------------------------------------------------- the dial: one turn of the chain, and what the wheel makes of it
dial = []
R_BLUE, R_ORANGE, STEP, FACE = 6.35, 7.0, 0.30, -1.40
dial_on = smooth(close_up.at(0.55), close_up.end) * (1 - smooth(leave.at(0.0), leave.at(0.25)))


def flat_ring(r0, r1, sides=192, a0=0.0, sweep=TAU):
    a = a0 + np.linspace(0, sweep, sides + 1)
    p = np.vstack([np.column_stack([r * np.cos(a), np.zeros(sides + 1), r * np.sin(a)]) for r in (r0, r1)])
    k = np.arange(sides)
    n = sides + 1
    return p, np.vstack([np.stack([k, k + 1, n + k + 1], 1), np.stack([k, n + k + 1, n + k], 1)])


def ink(shape, colour, key, y, opacity, turns=None, x_z=(0.0, 0.0)):
    s = solid(shape, colour, key, ink=True, opacity=curve(opacity), visible=while_true(np.asarray(opacity) > 0.002))
    s.translation = (x_z[0], y, x_z[1])
    if turns is not None:
        turning(s, turns, (x_z[0], y, x_z[1]))
    dial.append(s)
    return s


ink(flat_ring(R_BLUE - 0.36, R_ORANGE + 0.36), "#070b12", "dial", FACE + 0.02, 0.72 * dial_on)
for k in range(12):
    main = k % 3 == 0
    ink(flat_ring(R_BLUE - 0.36, R_BLUE - (0.10 if main else 0.22), 4, NOON - k * TAU / 12 - 0.006 * (1.6 if main else 1), 0.012 * (1.6 if main else 1)),
        INK["white"], f"tick{k}", FACE, (0.8 if main else 0.45) * dial_on)
for r, name in ((R_BLUE, "blue"), (R_ORANGE, "orange")):
    ink(flat_ring(r - 0.02, r + 0.02), INK[name], f"track {name}", FACE, 0.35 * dial_on)

lap_beats = (lap1, lap2, lap3)
progress = [swing(b.start, b.end) for b in lap_beats]
lap_on = [smooth(b.start - 0.5, b.start - 0.05) * (1 - smooth(after - 0.55, after - 0.05)) for b, after in zip(lap_beats, (lap2.start - 0.45, lap3.start - 0.45, leave.at(0.25)))]


def arc(radius, width, beat, ratio, colour, key, y, opacity, step=0.0):
    """An arc from noon that grows by `ratio` turns in a lap; past a whole turn it steps outwards by `step`."""
    go = swing(beat.start, beat.end, now, m=X) * ratio

    def point(u, v):
        a = u * go
        r = radius + step * X.minimum(1, X.maximum(0, (a - 1.0) / 0.06)) + (v - 0.5) * width
        return r * X.sin(a * TAU), -0.05 * X.minimum(1, X.maximum(0, a - 1)), r * X.cos(a * TAU)

    s = Surface(point, samples=(241, 2), double_sided=True, domain="display", key=key)
    s.base_color = tuple(linear(colour))
    s.opacity = curve(opacity)
    s.visible = while_true((T > beat.start + 0.1) & (np.asarray(opacity) > 0.002))
    s.translation = (0, y, 0)
    return s


for i, (share, on, ratio) in enumerate(zip(progress, lap_on, RATIOS)):
    dial += [arc(R_ORANGE, 0.26, lap_beats[i], 1, INK["orange"], f"arc in {i}", FACE - 0.02, on),
             arc(R_BLUE, 0.26, lap_beats[i], ratio, INK["blue"], f"arc out {i}", FACE - 0.02, on, step=STEP)]
    for name, r, turn, inner in (("orange", R_ORANGE, share, 3.3), ("blue", R_BLUE, share * ratio, 5.2)):
        out = curve(r + STEP * (np.clip((turn - 1) / 0.06, 0, 1) if name == "blue" else 0 * T))
        bar = np.array([(-0.05, 0, inner), (0.05, 0, inner), (0.035, 0, r), (-0.035, 0, r)]), np.array([(0, 1, 2), (0, 2, 3)])
        ink(bar, INK[name], f"hand {name}{i}", FACE - 0.32, on, curve(turn))
        ink(flat_ring(0.0, 0.25, 40), INK[name], f"bead {name}{i}", FACE - 0.33, on, None, (out * X.sin(curve(turn) * TAU), out * X.cos(curve(turn) * TAU)))
        ink(flat_ring(0.0, 0.11, 32), INK["white"], f"spot {name}{i}", FACE - 0.35, on, None, (out * X.sin(curve(turn) * TAU), out * X.cos(curve(turn) * TAU)))
dial = Group(*dial, key="dial face")
dial.visible = while_true(dial_on > 0.002)

counts = []                                              # the same count round every hub on the road: one turn of the chain
count_on = smooth(leave.at(0.85), race.start + 0.2)
for g, _, x, y, *_ in riders:
    track = solid(flat_ring(7.9, 8.1), INK["orange"], f"count track{g}", ink=True, opacity=curve(0.4 * count_on), visible=while_true(count_on > 0.002))
    sweep = arc(8.0, 0.9, race, 1, INK["orange"], f"count{g}", 0.0, count_on)
    bead = solid(flat_ring(0, 0.85, 40), INK["orange"], f"count bead{g}", ink=True, opacity=curve(count_on), visible=while_true(count_on > 0.002))
    turned_by = curve(sprint) * TAU
    bead.translation = (8.0 * X.sin(turned_by), -0.05, 8.0 * X.cos(turned_by))
    count = Group(track, sweep, bead, key=f"count of {g}")
    count.translation = (curve(x), curve(y - 5.1), 0.0)
    counts.append(count)

# ================================================================ the camera
def through(*stops):
    """A smooth way through (time, values...) stops, for every frame: it slows where two of them agree."""
    stops = np.array(stops, float)
    t, v = stops[:, 0], stops[:, 1:]
    h = np.diff(t)[:, None]
    d = np.diff(v, axis=0) / h
    m = np.zeros_like(v)
    w1, w2 = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
    with np.errstate(divide="ignore", invalid="ignore"):  # Fritsch and Carlson's slopes: no overshoot
        m[1:-1] = np.where(d[:-1] * d[1:] > 0, (w1 + w2) / (w1 / d[:-1] + w2 / d[1:]), 0)
    i = np.clip(np.searchsorted(t, T, side="right") - 1, 0, len(t) - 2)
    span = (t[i + 1] - t[i])[:, None]
    q = np.clip((T - t[i]) / (t[i + 1] - t[i]), 0, 1)[:, None]
    return ((1 + 2 * q) * (1 - q)**2 * v[i] + q * (1 - q)**2 * span * m[i] + q * q * (3 - 2 * q) * v[i + 1] + q * q * (q - 1) * span * m[i + 1])


FOV = 26
#            when                 look at (from the rear axle)  how far   round   above
way = through((ride.start,         30, 0, 4,                 math.log(230), 36, 4.5),
              (ride.at(0.5),       16, 0, 1,                 math.log(115), 6, 6),
              (ride.end,           0.6, 0, 0,                math.log(40), -30, 9),
              (open_up.at(0.55),   0, -11.5, -0.6,           math.log(48), -55, 14),
              (naming.end,         0, -11.5, -0.6,           math.log(44), -65, 11),
              (close_up.end,       -4.6, -1.0, 0,            math.log(38), -20, 11),
              (lap2.at(0.5),       -4.6, -1.0, 0,            math.log(37), 8, 9),
              (lap3.at(0.6),       -4.6, -1.0, 0,            math.log(36.5), 20, 8),
              (rest3.end,          -4.4, -1.0, 0,            math.log(37), 23, 8),
              (leave.at(0.38),     2, 0, 0,                  math.log(66), 16, 8),
              (leave.end,          32, 56, 3,                math.log(395), 22, 16),
              (race.at(0.45),      70, 56, 1,                math.log(430), 17, 20),
              (race.end,           104, 56, 1,               math.log(485), 9, 24),
              (finish.end,         105, 56, 1,               math.log(492), 7.5, 24))
look, far, az, el = way[:, :3].copy(), np.exp(way[:, 3]), np.radians(way[:, 4]), np.radians(way[:, 5])
look[:, 0] += np.where(T < lap1.start, hub_x, 0)
back = np.column_stack([np.sin(az) * np.cos(el), -np.cos(az) * np.cos(el), np.sin(el)])
eye = look + far[:, None] * back
tilt = (math.pi / 2 - el) / 2
aim = curve(np.column_stack([np.cos(az / 2) * np.sin(tilt), np.sin(az / 2) * np.sin(tilt), np.sin(az / 2) * np.cos(tilt), np.cos(az / 2) * np.cos(tilt)]))
camera = Camera(key="camera")
camera.vertical_fov, camera.far = math.radians(FOV), 9000.0
camera.translation, camera.rotation = curve(eye), aim

# ---------------------------------------------------------------- how far each one has come: a stripe behind it on the road, and a line where one turn of the wheel ends
marks = []
marks_on = smooth(leave.at(0.65), leave.end)
quad = lambda x0, x1, y0, y1: (np.array([(x0, y0, 0), (x1, y0, 0), (x1, y1, 0), (x0, y1, 0)], float), np.array([(0, 1, 2), (0, 2, 3)]))
NAMES = {1: "¾", 2: "1", 3: "1⅓"}
for g in (1, 2, 3):
    lane = (3 - g) * LANE
    way_g = rolled[g - 1]
    stripe = solid(quad(0, 1, lane - 2.6, lane + 2.6), INK["blue"], f"stripe{g}", ink=True, opacity=curve(0.92 * marks_on), visible=while_true(way_g > 0.05))
    stripe.scale, stripe.translation = (curve(np.maximum(way_g, 0.01)), 1, 1), (0, 0, 0.10 - WHEEL)
    marks.append(stripe)
for name, x, on in (("start", 0, 0.55 * marks_on), ("one turn", ROLL, 0.55 * smooth(leave.at(0.8), race.at(0.15)))):
    line = solid(quad(x - 0.5, x + 0.5, -0.45 * LANE, 2.45 * LANE), INK["white"], f"line {name}", ink=True, opacity=curve(on), visible=while_true(on > 0.002))
    line.translation = (0, 0, 0.16 - WHEEL)
    marks.append(line)
painted = []
for g, name in NAMES.items():
    word = P.Text(name, font_size=48, color=INK["blue"], key=f"painted{g}")
    card = P.InWorld(word, key=f"card{g}")
    card.node.translation, card.node.scale = (-27, (3 - g) * LANE, 0.1 - WHEEL), (46, 46, 1)
    card.node.opacity = curve(marks_on)
    painted.append(card)

# ---------------------------------------------------------------- the road and the dark behind it: rings of flat colour, each a shade from the next
def glow(centre, edge, rings, key, opacity=None, power=1.6):
    """Rings from `centre` to `edge`, the last one endless; `opacity`: of each by its share of the way, or none."""
    out = []
    encoded = [np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)]) / 255 for c in (centre, edge)]
    for k in range(rings):
        q = (k + 0.5) / rings
        c = encoded[0] + (encoded[1] - encoded[0]) * (1 - (1 - q) ** power)
        c = np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92)
        points, triangles = flat_ring(k / rings, (k + 1) / rings if opacity or k < rings - 1 else 40, 96)
        out.append(solid((points[:, (0, 2, 1)], triangles), tuple(c), f"{key}{k}", ink=True, opacity=opacity and opacity(q)))
    return Group(*out, key=key)


backdrop = glow("#1a2536", NIGHT, 120, "dark")
backdrop.translation, backdrop.rotation = curve(eye - 5000 * back), aim
backdrop.scale = (2300, 1500, 1)

road = glow("#141c29", "#0b111b", 100, "road", opacity=lambda q: curve(0.90 * (1 - smooth(0.45, 1.0, q)) * road_on), power=2.0)
road.translation = (curve(look[:, 0]), curve(look[:, 1]), -WHEEL)
road.scale = (curve(0.9 * far + 60), curve(0.75 * far + 40), 1)
road.visible = while_true(road_on > 0.002)

# ================================================================ the parts by name, while they hang apart
def on_screen(y, z, x=0.0):
    """Where the point (x, y, z) of the hub, for every frame, lands in the frame, 8 units high."""
    from_look = np.column_stack([hub_x + x, y + 0 * T, z + 0 * T]) - look
    right = np.column_stack([np.cos(az), np.sin(az), 0 * T])
    k = 4 / math.tan(math.radians(FOV) / 2) / (far - (from_look * back).sum(1))
    return (from_look * right).sum(1) * k, (from_look * np.cross(back, right)).sum(1) * k


names, ROW, LOW_ROW = [], 3.05, -1.62
upper = cage0 - cage * TAU                               # the planet that is uppermost meanwhile
upper = upper + TAU / 4 * round((NOON - upper[round(naming.at(0.3) * FPS)]) / (TAU / 4))
#                     how far out, its own place, the height it is held at, and the row its name stands in
for i, (word, offset, y, z, row) in enumerate((("shell", 0, -1.15, FLANGE, ROW), ("planets", TRAIN, 0.0, 3.0, ROW), ("sun", TRAIN, -0.5, -0.35, LOW_ROW),
                                               ("ring", RING_OUT, -0.6, R_OUT, ROW), ("clutch", CLUTCH_OUT, -1.2, 0.95, ROW),
                                               ("cover", -18.4, -1.9, 4.45, ROW), ("sprocket", -21.6, -2.95, 3.75, ROW))):
    come = open_up.at(0.66) + 0.24 * i
    shown = smooth(come, come + 0.45) * (1 - smooth(naming.at(0.78), naming.at(0.96)))
    x, tip = on_screen(offset * apart + y, z)
    side = 1 if row > 0 else -1
    touch, tip = on_screen(offset * apart - 0.4, (R_CENTRE + 0.4) * np.sin(upper), (R_CENTRE + 0.4) * np.cos(upper)) if word == "planets" else (x, tip + side * 0.06)
    x, near, touch, end = curve(x), row - side * 0.30, curve(touch), curve(tip)
    pointer = P.Line((x, near, 0), (touch, end, 0), stroke_width=2.5, color=INK["dim"], key=f"pointer {word}")
    label = P.Text(word, font_size=30, color=INK["white"], key=f"name {word}")
    label.node.translation = (x, row + (0.0 if set(word) & set("pg") or word in ("cover", "sun") else 0.05), 0)  # on one line of writing
    dot = P.Dot((touch, end, 0), radius=0.05, color=INK["white"], key=f"touch {word}")
    for k in range(12 if i < 3 else 0):                  # these three stand before the spokes
        shade = P.Ellipse(width=0.21 * len(word) + 0.035 * k, height=0.30 + 0.05 * k, stroke_width=0, fill_color="#0a0f18", fill_opacity=0.16, key=f"dark {word}{k}")
        shade.node.translation = (x, row, 0)
        names.append(shade)
        shade.node.opacity = curve(shown)
    for mob in (pointer, dot, label):
        mob.node.opacity = curve(shown)
        names.append(mob)

# ================================================================ what the wheel makes of one turn, gear by gear
words = []
for i, (beat, name) in enumerate(zip(lap_beats, NAMES.values())):
    here = smooth(beat.start - 0.6, beat.start)
    told = smooth(beat.end - 0.5, beat.end + 0.1)
    left = 1 - smooth(leave.at(0.0), leave.at(0.2))
    for k in range(14):                                  # the spokes fade away behind a row
        shade = P.Ellipse(width=2.35 + 0.045 * k, height=0.75 + 0.075 * k, stroke_width=0, fill_color="#0c131d", fill_opacity=0.17, key=f"shade{i}{k}")
        shade.move_to((-3.02, 1.4 - 1.4 * i, 0))
        shade.node.opacity = curve(here * left)
        words.append(shade)
    for text, colour, x, on in (("1", INK["orange"], -4.10, here), ("→", INK["dim"], -3.47, here), (name, INK["blue"], -2.57, told)):
        word = P.Text(text, font_size=54, color=colour, key=f"row{i}{x}").move_to((x, 1.4 - 1.4 * i, 0), aligned_edge=P.LEFT)
        word.node.opacity = curve(on * left)
        words.append(word)

scene.add(*(P.Mobject(n) for n in (backdrop, road, *marks, *bikes, *counts, hub, dial, camera, *lamps)), *painted, *names, *words)
scene.timeline = P.Wait(LENGTH, key="length")

if __name__ == "__main__":
    P.run(scene)
