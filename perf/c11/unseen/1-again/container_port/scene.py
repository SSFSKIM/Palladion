"""One box among thousands: a container's way through a port, in the hour the sun comes up.

A yellow box stands on a ship at night's end. A crane takes it by its four corners, sets it on a waiting vehicle, the
vehicle carries it between the stacks to a second crane, and that one sets it in the last empty place of a train. The
train leaves; the camera draws back, and a thread of light shows the way the box has come.

One unit is 2.5 m, so a box is 4.88 long. x runs along the quay, the sea lies at y < 0, the land at y > 0, z = 0 is the
ground. Everything that moves is worked out here for every frame (`follow`), and the camera follows from that. What the
things are made of, the air, the water and the sky are in `port.slang` beside this file.
"""

import math

import numpy as np

import palladion as P
from palladion import Mobject
from palladion import expr as X
from palladion.core import Light

FPS, LENGTH = 60, 60.0
T = np.linspace(0, LENGTH, int(LENGTH * FPS) + 1)          # every frame's moment
CLOCK = X.time()
TAU = 2 * math.pi
BOX = np.array([4.88, .975, 1.036])                        # a forty-foot container
TIER, ROW, BAY = 1.05, 1.03, 5.7                           # how far apart they stand on the ship


def follow(values):
    """A number a frame, as what a property follows."""
    return X.sampled(X.SampledTable(0, LENGTH, [float(v) for v in values]), CLOCK)


def ease(a, b, t=T):
    """0 before `a`, 1 after `b`, starting and stopping without a jerk."""
    u = np.clip((np.asarray(t, float) - a) / (b - a), 0, 1)
    return u * u * u * (u * (u * 6 - 15) + 10)


def keyed(keys, softness=0.0):
    """Values through (moment, value) keys, monotone between them; `softness` seconds of smoothing round off what is left."""
    k, v = np.array([q[0] for q in keys], float), np.array([q[1] for q in keys], float)
    v = v.reshape(len(k), -1)
    h, d = np.diff(k)[:, None], np.diff(v, axis=0) / np.diff(k)[:, None]
    m = np.zeros_like(v)
    same = d[1:] * d[:-1] > 0
    w1, w2 = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
    with np.errstate(divide="ignore", invalid="ignore"):
        m[1:-1] = np.where(same, (w1 + w2) / (w1 / d[:-1] + w2 / d[1:]), 0)
    i = np.clip(np.searchsorted(k, T, side="right") - 1, 0, len(k) - 2)
    u = np.clip((T[:, None] - k[i, None]) / h[i], 0, 1)
    out = ((1 + 2 * u) * (1 - u)**2 * v[i] + u * (1 - u)**2 * h[i] * m[i] + u * u * (3 - 2 * u) * v[i + 1]
           + u * u * (u - 1) * h[i] * m[i + 1])
    return smoothed(out, softness).squeeze()


def smoothed(values, seconds):
    if not seconds:
        return values
    n = int(3 * seconds * FPS)
    kernel = np.exp(-.5 * (np.arange(-n, n + 1) / (seconds * FPS))**2)
    values = np.asarray(values, float)
    flat = values.reshape(len(values), -1)
    padded = np.vstack([np.repeat(flat[:1], n, 0), flat, np.repeat(flat[-1:], n, 0)])
    out = np.stack([np.convolve(c, kernel / kernel.sum(), "valid") for c in padded.T], 1)
    return out.reshape(values.shape)


# ================================================================ where things stand
QUAY_LANE = 8.0                                            # the lane under the first crane's legs
CROSS = 10.25                                              # the lane from the quay to the yard
YARD_LANE = 31.0                                           # the lane under the yard crane
TRACKS = (42.6, 46.0, 49.4)
STS = {n: BAY * k - 4 for n, k in enumerate((0, 5, 10, -5, -11))}   # the quay's cranes, by x; the first takes our box
RTG = 36.0
DECK = 5.0                                                 # the ship's, on which its boxes stand
ON_SHIP = np.array([STS[0], -8.24, DECK + 5 * TIER + BOX[2] / 2])
ON_CART, ON_WAGON, HIGH = .80 + BOX[2] / 2, .66 + BOX[2] / 2, 16.6

# ================================================================ the box's way
GRIP, LIFT, SET, FREE = 3.7, 4.9, 15.6, 16.3               # the quay crane: touches, lifts, sets down, lets go
DRIVE, ARRIVE = 17.0, 28.2
GRIP2, LIFT2, SET2, FREE2 = 29.8, 30.5, 38.0, 38.6         # the yard crane
DEPART = 39.6

corner = 7.0
LEGS = [("line", CROSS - corner - STS[0]), ("left", corner), ("line", YARD_LANE - QUAY_LANE - 2 * corner), ("right", corner),
        ("line", RTG - CROSS - corner)]


def drive(s):
    """Where a vehicle is, and how it is turned, `s` along the lane from the quay to the yard crane."""
    s = np.asarray(s, float)
    x, y, a = np.full(s.shape, STS[0]) + np.minimum(s, 0), np.full(s.shape, QUAY_LANE), np.zeros(s.shape)
    left = np.maximum(s, 0)
    for kind, size in LEGS:
        run = size if kind == "line" else size * math.pi / 2
        here = np.clip(left, 0, run)
        if kind == "line":
            x, y = x + here * np.cos(a), y + here * np.sin(a)
        else:
            sign = 1 if kind == "left" else -1
            b = a + sign * here / size
            x, y, a = x + sign * size * (np.sin(b) - np.sin(a)), y - sign * size * (np.cos(b) - np.cos(a)), b
        left = left - here
    return x + left, y, a


ROAD = sum(size if kind == "line" else size * math.pi / 2 for kind, size in LEGS)
gone = ROAD * (.55 * ease(DRIVE, ARRIVE) + .45 * np.clip(smoothed(np.clip((T - DRIVE - 1.4) / (ARRIVE - DRIVE - 2.8), 0, 1), .5), 0, 1))
cart_x, cart_y, cart_turn = drive(gone)
arriving = 46 * (1 - ease(6.5, 13.6))                      # it comes along the quay to stand under the crane
cart_x = cart_x - arriving

SPEED = 1.95
rolled = SPEED * np.maximum(T - DEPART - 2.5, 0)
rolled = np.where(T < DEPART + 5, SPEED * 5 * (lambda u: u**3 - u**4 / 2)(np.clip((T - DEPART) / 5, 0, 1)), rolled)

swing = .10 * smoothed(np.gradient(np.gradient(ease(8.2, 12.8), T), T), .25)   # the load hangs back a little, then swings past
swing *= -(1 - ease(13.2, 14.6))
box = np.zeros((len(T), 3))
box[:, 0] = np.where(T < SET, STS[0], np.where(T < SET2, cart_x, RTG + rolled))
box[:, 1] = np.where(T < SET, ON_SHIP[1] + (QUAY_LANE - ON_SHIP[1]) * ease(8.2, 12.8) + swing * 10,
                     np.where(T < LIFT2, cart_y, YARD_LANE + (TRACKS[0] - YARD_LANE) * ease(32.6, 36.0)))
box[:, 2] = np.where(T < SET, ON_SHIP[2] + (HIGH - ON_SHIP[2]) * ease(LIFT, 9.6) - (HIGH - ON_CART) * ease(11.4, SET),
                     ON_CART + (7.4 - ON_CART) * ease(LIFT2, 33.6) - (7.4 - ON_WAGON) * ease(35.0, SET2))
box_turn = np.where((T > SET) & (T < LIFT2), cart_turn, 0)

top = BOX[2] / 2
RAISED = 17.2
claw = np.zeros((len(T), 2))                               # the first crane's spreader: y, and the height it takes hold at
claw[:, 0] = np.where(T < SET, box[:, 1], QUAY_LANE)
claw[:, 1] = np.where(T < LIFT, ON_SHIP[2] + top + (RAISED - ON_SHIP[2] - top) * (1 - ease(-1.6, GRIP)),
                      np.where(T < FREE, box[:, 2] + top, ON_CART + top + (RAISED - ON_CART - top) * ease(FREE + .2, 20.5)))
claw2 = np.zeros((len(T), 2))                              # the yard crane's
UP2 = 8.0
claw2[:, 0] = np.where(T < LIFT2, YARD_LANE, box[:, 1])
claw2[:, 1] = np.where(T < LIFT2, UP2 - (UP2 - ON_CART - top) * ease(26.8, GRIP2),
                       np.where(T < FREE2, box[:, 2] + top, ON_WAGON + top + (UP2 - ON_WAGON - top) * ease(FREE2 + .2, 41.4)))

# ================================================================ the camera: what it looks at, and from where
heading = smoothed(box, .35)
lead = keyed([(0, (-.6, .3, .9)), (5, (-.2, .1, .75)), (9, (0, 0, .5)), (14, (.3, 0, .3)), (18, (1.2, 0, .5)), (20.5, (.5, .6, .3)), (24, (.3, 1.2, .2)),
              (28, (0, 2.0, 0)), (34, (0, .8, -.6)), (39.5, (.4, 0, 1.3)), (42, (.2, 0, 1.1)), (60, (.4, 0, .9))], .4)
MAP, WORLD = np.array([24.0, 23.0, 0.0]), np.array([4.0, 2.0, 14.0])       # the two pictures of the whole port, by their middles
look = heading + lead
for to, begin, end in ((MAP, 40.0, 48.2), (WORLD, 49.3, 56.4)):
    look = look + (to - look) * ease(begin, end)[:, None]
azimuth = keyed([(0, 41), (4.5, 35), (9.2, 24), (12.5, -8), (16.2, -38), (18.4, -42), (21.4, -84), (24, -92), (27.5, -84), (30.3, -72), (33.6, -34),
                 (39.6, 66), (41.5, 66), (48.4, 42), (56, 54), (60, 56)], .5)
elevation = keyed([(0, 8), (4.6, 10), (9, 7), (12.5, 12), (16, 9), (20.6, 10), (22.2, 17), (24.8, 46), (29.8, 45), (33.4, 9), (36.5, 9), (39.6, 4), (41, 5.5), (48.6, 42),
                   (56, 4.2), (60, 3.4)], .4)
distance = keyed([(0, 12.0), (4.4, 10.2), (9, 14.5), (12.8, 18), (16.2, 12.0), (18.5, 9.8), (22, 13.0), (26.0, 19), (30, 20), (34, 18.5), (39.6, 14.5), (41, 15.5),
                  (48.8, 113), (56, 137), (60, 141)], .4)
angle = keyed([(0, 32), (30, 34), (42, 34), (56, 41), (60, 41)], .3)
a, e = np.radians(azimuth), np.radians(elevation)
eye = look + distance[:, None] * np.stack([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)], 1)

# ================================================================ the hour
DAWN = {  # moment: the sky overhead, at the horizon, the glow over the sun; the sun's height, its light and that light's colour
    0: ((.016, .040, .125), (.050, .085, .190), (.42, .13, .06), -6.0, 0, (1, .34, .12)),
    5: ((.030, .070, .200), (.115, .145, .265), (.95, .30, .11), -2.4, 0, (1, .36, .12)),
    9: ((.055, .120, .290), (.27, .26, .34), (1.9, .68, .22), .9, 3.4, (1, .42, .15)),
    14: ((.085, .175, .38), (.44, .41, .42), (2.2, .95, .36), 5.0, 9.5, (1, .52, .23)),
    19: ((.105, .225, .46), (.50, .50, .50), (1.9, .98, .46), 9.0, 13.5, (1, .60, .32)),
    24: ((.115, .250, .50), (.52, .54, .55), (1.8, .98, .50), 12.4, 16.0, (1, .66, .39)),
    60: ((.125, .270, .54), (.52, .54, .56), (2.0, 1.12, .56), 13.2, 17.5, (1, .67, .40))}
SUN_FROM = math.radians(217)


def hour(i):
    return keyed([(k, v[i]) for k, v in DAWN.items()], .4)


zenith, horizon, glow, height, sunlight, tint = (hour(i) for i in range(6))
rise = np.radians(height)
sun = np.stack([np.cos(rise) * math.cos(SUN_FROM), np.cos(rise) * math.sin(SUN_FROM), np.sin(rise)], 1)
lamps = 1 - .97 * ease(10, 24)
AIR = [(*(follow(c) for c in eye.T), .0016), (*(follow(c) for c in zenith.T), 1.0), (*(follow(c) for c in horizon.T), follow(lamps)),
       (*(follow(c) for c in glow.T), CLOCK), (*(follow(c) for c in sun.T), follow(ease(7.6, 12) * 9))]

# ================================================================ paints
def linear(colour):
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return tuple(float(q) for q in np.where(c > .04045, ((c + .055) / 1.055)**2.4, c / 12.92))


CRATES = ("#1f5a70", "#17395f", "#a5402f", "#cbc4b2", "#5d7f88", "#2f827a", "#742a37", "#bb6040", "#3b4a53", "#86b4b4", "#e0ddd2", "#2f67a0", "#ffb70f")
COMMON = np.array([15, 14, 13, 8, 9, 12, 8, 9, 5, 6, 5, 9], float) / 113
KIT = {  # colour, roughness, metal, how strongly it shines, and by what rule (port.slang)
    "white": ("#e6e8e8", .42, 0, 0, 0), "red": ("#d8432c", .42, 0, 0, 0), "steel": ("#5a6269", .45, .3, 0, 0), "dark": ("#22272d", .6, 0, 0, 0),
    "tyre": ("#121416", .85, 0, 0, 0), "rail": ("#b0a79d", .42, .15, 0, 0), "hull": ("#16304a", .40, 0, 0, 0), "keel": ("#8e2f26", .55, 0, 0, 0),
    "deck": ("#5d6b6c", .7, 0, 0, 0), "glass": ("#0c141b", .08, 0, 0, 0), "window": ("#ffd9a0", .3, 0, 2.6, 3), "lamp": ("#ffe2b0", .5, 0, 9.0, 1),
    "beam": ("#dff4ff", .5, 0, 5.0, 2), "signal": ("#ffffff", .5, 0, 5.0, 4), "blink": ("#ff3a20", .5, 0, 8.0, 5), "cyan": ("#46d9ff", .5, 0, 2.6, 2),
    "wall": ("#8f9aa0", .8, 0, 0, 0), "roof": ("#56616a", .6, 0, 0, 0), "leaf": ("#3f6136", .9, 0, 0, 0), "young": ("#6b7d38", .9, 0, 0, 0), "hill": ("#3b4a52", 1., 0, 0, 0),
    "tail": ("#ff2a18", .5, 0, 3.0, 2), "engine": ("#b3392b", .35, 0, 0, 0), "concrete": ("#a9a7a0", .85, 0, 0, 0), "cable": ("#15181b", .5, .4, 0, 0)}
NUMBER = {name: k for k, name in enumerate(KIT)}

signal = np.stack([np.interp(ease(4.0, 4.4) * (1 - ease(FREE - .1, FREE + .1)) + ease(GRIP2 + .15, GRIP2 + .45) * (1 - ease(FREE2 - .1, FREE2 + .1)),
                             (0, 1), pair) for pair in ((1.0, .12), (.30, 1.0), (.05, .42))], 1)
crate_paint = P.ShaderMaterial("port.slang", "Crate", air=AIR, paint=[(*linear(c), 1.) for c in CRATES])
kit_paint = P.ShaderMaterial("port.slang", "Kit", air=AIR, paint=[(*linear(c), r) for c, r, *_ in KIT.values()],
                             more=[(float(m), float(s), float(rule), 0.) for _, _, m, s, rule in KIT.values()], signal=tuple(follow(c) for c in signal.T))

# ================================================================ making shapes
CORNERS = np.array([(x, y, z) for z in (-.5, .5) for y in (-.5, .5) for x in (-.5, .5)])
SIDES = np.array([(0, 1, 5, 4), (3, 2, 6, 7), (1, 3, 7, 5), (2, 0, 4, 6), (4, 5, 7, 6), (2, 3, 1, 0)])
OUT = np.array([(0, -1, 0), (0, 1, 0), (1, 0, 0), (-1, 0, 0), (0, 0, 1), (0, 0, -1)], float)
QUAD = np.array([(0, 1, 2), (0, 2, 3)])


def crates(at, kinds):
    """Containers at these middles, all along x, as one mesh: points, triangles, normals, and what they are painted as."""
    at, kinds = np.asarray(at, float), np.asarray(kinds)
    points = (at[:, None, None] + (CORNERS * BOX)[SIDES][None]).reshape(-1, 3)
    square = np.array([(0, 0), (1, 0), (1, 1), (0, 1)], float)
    uv = np.zeros((6, 4, 2))
    for f, (kind, wide, tall) in enumerate(((0, BOX[0], BOX[2]), (0, BOX[0], BOX[2]), (1, BOX[1], BOX[2]), (2, BOX[1], BOX[2]), (3, BOX[0], BOX[1]), (3, BOX[0], BOX[1]))):
        uv[f] = square * (wide, tall) + (0, 4 * kind)
    uvs = np.tile(uv.reshape(-1, 2), (len(at), 1))
    uvs[:, 0] += 8. * np.repeat(kinds, 24)
    faces = (np.arange(6 * len(at))[:, None, None] * 4 + QUAD).reshape(-1, 3)
    return points, faces, np.tile(np.repeat(OUT, 4, 0), (len(at), 1)), uvs


def crate_mesh(at, kinds, key):
    points, faces, normals, uvs = crates(at, kinds)
    return P.Mesh(points, faces, normals=normals, uvs=uvs, material=crate_paint, key=key)


class Shape:
    """Blocks, beams, rods and sheets of the machines' paints, put together into one mesh."""

    def __init__(self):
        self.parts, self.count = [], 0

    def add(self, points, faces, normals, paint):
        self.parts.append((points, np.asarray(faces) + self.count, normals, np.full(len(points), NUMBER[paint] + .5)))
        self.count += len(points)
        return self

    def block(self, at, size, paint, turn=None):
        points, normals = (CORNERS * size)[SIDES].reshape(-1, 3), np.repeat(OUT, 4, 0)
        if turn is not None:
            points, normals = points @ turn.T, normals @ turn.T
        return self.add(points + np.asarray(at, float), (np.arange(6)[:, None, None] * 4 + QUAD).reshape(-1, 3), normals, paint)

    def soft(self, at, size, paint, cut=.06):
        """A block with its long edges cut off, so that they catch the light."""
        x, y, z = np.asarray(size, float) / 2
        ring = [(-y + cut, -z), (y - cut, -z), (y, -z + cut), (y, z - cut), (y - cut, z), (-y + cut, z), (-y, z - cut), (-y, -z + cut)]
        return self.prism(ring, -x, x, paint, at)

    def prism(self, ring, x0, x1, paint, at=(0, 0, 0)):
        """A closed (y, z) outline, counter-clockwise seen from +x, drawn from x0 to x1."""
        ring = np.asarray(ring, float)
        n, points, normals, faces = len(ring), [], [], []
        for i in range(n):
            (y0, z0), (y1, z1) = ring[i], ring[(i + 1) % n]
            out = np.array([0, z1 - z0, y0 - y1]) / max(math.hypot(y1 - y0, z1 - z0), 1e-9)
            faces += [(len(points) + a, len(points) + b, len(points) + c) for a, b, c in ((0, 1, 2), (0, 2, 3))]
            points += [(x0, y0, z0), (x0, y1, z1), (x1, y1, z1), (x1, y0, z0)]
            normals += [out] * 4
            if np.dot(np.cross(np.subtract(points[-3], points[-4]), np.subtract(points[-2], points[-4])), out) < 0:
                faces[-2:] = [f[::-1] for f in faces[-2:]]
        for x, way in ((x0, -1), (x1, 1)):
            start = len(points)
            points += [(x, *q) for q in ring]
            normals += [(way, 0, 0)] * n
            faces += [(start, start + i, start + i + 1)[::way] for i in range(1, n - 1)]
        return self.add(np.array(points) + np.asarray(at, float), faces, np.array(normals, float), paint)

    def beam(self, a, b, size, paint):
        """A straight member from a to b, `size` wide (level) and tall."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = b - a
        long = np.linalg.norm(d)
        d = d / long
        side = np.cross((0, 0, 1) if abs(d[2]) < .99 else (0, 1, 0), d)
        side /= np.linalg.norm(side)
        return self.block((a + b) / 2, (long, *(size if np.ndim(size) else (size, size))), paint, np.column_stack([d, side, np.cross(d, side)]))

    def rod(self, a, b, radius, paint, sides=12):
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = (b - a) / np.linalg.norm(b - a)
        u = np.cross((0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0), d)
        u /= np.linalg.norm(u)
        w = np.arange(sides + 1) * TAU / sides
        round_ = np.outer(np.cos(w), u) + np.outer(np.sin(w), np.cross(d, u))
        n, k = sides + 1, np.arange(sides)
        points = np.vstack([a + radius * round_, b + radius * round_, a + radius * round_, [a], b + radius * round_, [b]])
        normals = np.vstack([round_, round_, np.tile(-d, (n + 1, 1)), np.tile(d, (n + 1, 1))])
        faces = np.vstack([np.stack([k, k + 1, k + 1 + n], 1), np.stack([k, k + 1 + n, k + n], 1), np.stack([k + 1 + 2 * n, k + 2 * n, np.full(sides, 3 * n)], 1),
                           np.stack([k + 3 * n + 1, k + 3 * n + 2, np.full(sides, 4 * n + 1)], 1)])
        return self.add(points, faces, normals, paint)

    def ball(self, at, radius, paint, squash=1.0, rough=0.0):
        """A round thing of few faces, its skin pushed in and out by `rough`."""
        u, v = np.meshgrid(np.linspace(0, TAU, 10), np.linspace(-math.pi / 2, math.pi / 2, 7), indexing="ij")
        out = np.stack([np.cos(v) * np.cos(u), np.cos(v) * np.sin(u), np.sin(v)], -1)
        push = 1 + rough * np.sin(3.1 * out @ (1.7, 2.3, 1.1) + 9.7 * np.sum(at)) * np.cos(4.3 * out @ (-1.2, .8, 2.1))
        i, j = np.meshgrid(np.arange(9), np.arange(6), indexing="ij")
        k = (i * 7 + j).ravel()
        points = np.asarray(at) + radius * push[..., None] * out * (1, 1, squash)
        return self.add(points.reshape(-1, 3), np.vstack([np.stack([k, k + 7, k + 8], 1), np.stack([k, k + 8, k + 1], 1)]), out.reshape(-1, 3), paint)

    def sheet(self, grid, paint, flip=False):
        """A smooth skin over rows of points."""
        g = np.asarray(grid, float)
        n = np.cross(np.gradient(g, axis=1), np.gradient(g, axis=0))
        size = np.linalg.norm(n, axis=-1, keepdims=True)
        n = np.where(size > 1e-9, n / np.maximum(size, 1e-9), (0., 0., 1.))
        r, c = g.shape[:2]
        i, j = np.meshgrid(np.arange(r - 1), np.arange(c - 1), indexing="ij")
        k = (i * c + j).ravel()
        faces = np.vstack([np.stack([k, k + 1, k + c + 1], 1), np.stack([k, k + c + 1, k + c], 1)])
        if flip:
            n, faces = -n, faces[:, ::-1]
        return self.add(g.reshape(-1, 3), faces, n.reshape(-1, 3), paint)

    def mesh(self, key, **kw):
        points, faces, normals, paint = zip(*self.parts)
        paint = np.concatenate(paint)
        return P.Mesh(np.vstack(points), np.vstack(faces), normals=np.vstack(normals), uvs=np.column_stack([paint, np.zeros(len(paint))]),
                      material=kit_paint, key=key, double_sided=True, **kw)


def moving(thing, x=0., y=0., z=0., turn=None, lean=None, tall=None):
    """`thing` where these numbers a frame say: its place, its turn about z, its lean about x, how tall it is stretched."""
    said = [follow(q) if np.ndim(q) else float(q) for q in (x, y, z)]
    thing.node.translation = tuple(said)
    if turn is not None:
        thing.node.rotation = (0., 0., follow(np.sin(turn / 2)), follow(np.cos(turn / 2)))
    if lean is not None:
        thing.node.rotation = (follow(np.sin(lean / 2)), 0., 0., follow(np.cos(lean / 2)))
    if tall is not None:
        thing.node.scale = (1., 1., follow(tall))
    return thing


rng = np.random.default_rng(11)


def kinds(n, plain=.55):
    """`n` boxes as they come: colour, drawing and shade."""
    drawing = np.where(rng.random(n) < plain, 0, rng.integers(1, 4, n))
    return rng.choice(12, n, p=COMMON) + 12 * drawing + 48 * rng.integers(0, 4, n)


still, stage = Shape(), []                                 # what never moves, and the objects of the scene

# ================================================================ the ship
STERN, BOW, HALF = 61.0, -98.0, 8.75
MIDDLE = -10.2
along = np.concatenate([np.linspace(STERN, -58, 24), np.linspace(-58, BOW, 40)[1:]])
taper = np.clip((-58 - along) / (-58 - BOW), 0, 1)


def side_at(z):
    """The ship's half width at this height, along its length."""
    flare = np.clip((z + 1.6) / 7.5, 0, 1)
    power = 1.7 + 1.6 * flare
    return HALF * np.maximum(1 - (taper * (1.10 - .10 * flare))**power, 0) * np.where(z < 0, .97 + .03 * np.clip((z + 3) / 3, 0, 1), 1)


levels = {"keel": (-3.2, -2.0, -.9), "hull": (-.9, .4, 1.8, 3.0, 4.15), "white": (4.15, 4.5), "hull ": (4.5, 5.0, 5.5)}
for paint, zs in levels.items():
    for s in (-1, 1):
        rake = [np.where(taper > .8, (taper - .8) * 5 * (z - 5.5) * -.55, 0) for z in zs]
        grid = np.stack([np.stack([along + r, MIDDLE + s * side_at(z), np.full(len(along), z)], 1) for z, r in zip(zs, rake)])
        still.sheet(grid, paint.strip(), flip=s > 0)
        still.block((STERN - .02, MIDDLE, (zs[0] + zs[-1]) / 2), (.04, 2 * HALF, zs[-1] - zs[0]), paint.strip())
w = side_at(5.0)
still.sheet(np.stack([np.stack([along, MIDDLE - w, np.full(len(along), DECK - .35)], 1), np.stack([along, MIDDLE + w, np.full(len(along), DECK - .35)], 1)]), "deck")

BRIDGE, FUNNEL = -8, 7                                     # the bays where the two towers stand
bays = [k for k in range(-14, 11) if k not in (BRIDGE, FUNNEL)]
rows = MIDDLE + ROW * (np.arange(16) - 7.5)
hero_row = int(np.argmin(np.abs(rows - ON_SHIP[1])))
ON_SHIP[1] = rows[hero_row]
heights = {}
for k in bays:
    base = 6 if k < 0 else 5
    wave_ = rng.integers(0, 4)
    for j in range(16):
        if abs(rows[j] - MIDDLE) > np.interp(k * BAY - 4, along[::-1], w[::-1]) - .6:
            continue
        heights[k, j] = base - int((j + wave_) % 7 < 2) - int(rng.random() < .16)
for j in range(16):                                        # round the first box: it stands free, and what is before it lies low
    heights[0, j] = 5 if abs(j - hero_row) in (1, 2) else (6 if (j * 7 + 3) % 5 < 3 else 5)
    heights[1, j] = 5 - int(j in (hero_row + 1, hero_row + 2, hero_row + 6))
    heights[2, j] = 4 + int((j * 5) % 7 < 3)
    if (-1, j) in heights:
        heights[-1, j] = 6 - int((j * 3) % 7 < 3)
heights[0, hero_row] = 5
PICKS = {}                                                 # what the other cranes will take: (crane, round) -> bay, row
for n in range(1, 5):
    k = round((STS[n] + 4) / BAY)
    for r, j in enumerate((11, 8, 5, 13)):
        heights[k, j] = 6 if r % 2 == 0 else 5
        PICKS[n, r] = (k, j, heights[k, j])
        heights[k, j] -= 1
PICKS[0, 1] = (0, 13, heights[0, 13])
heights[0, 13] -= 1
places = [(BAY * k - 4, rows[j], DECK + TIER * h + BOX[2] / 2) for (k, j), n in heights.items() for h in range(n)
          if h >= n - 3 or j in (0, 15) or k in (bays[0], bays[-1], 0, -1, 1) or (k, j - 1) not in heights or (k, j + 1) not in heights]
stage.append(crate_mesh(places, kinds(len(places)), "on the ship"))

for k in range(-14, 12):                                   # the lashing bridges between the bays
    x = BAY * (k - .5) - 4
    half = np.interp(x, along[::-1], w[::-1]) - .4
    if half < 2:
        continue
    for j in np.arange(-half, half + .1, 2 * half / max(round(half), 1)):
        still.block((x, MIDDLE + j, DECK + 1.5), (.10, .12, 3.0), "steel")
    for z in (1.05, 2.1, 3.0):
        still.block((x, MIDDLE, DECK + z), (.34, 2 * half, .07), "steel")
        still.block((x, MIDDLE, DECK + z + .32), (.03, 2 * half, .03), "white")

x = BAY * BRIDGE - 4                                       # the bridge
still.block((x, MIDDLE, DECK + 5.6), (3.4, 12.5, 11.2), "white").block((x, MIDDLE, DECK + 11.9), (3.0, 2 * HALF, 1.4), "white")
still.block((x, MIDDLE, DECK + 12.0), (3.06, 2 * HALF - .5, .62), "window").block((x, MIDDLE, DECK + 12.75), (3.5, 2 * HALF + .4, .14), "white")
for floor in range(6, 11):
    still.block((x, MIDDLE, DECK + floor + .35), (3.46, 11.6, .36), "window")
still.rod((x, MIDDLE, DECK + 12.7), (x, MIDDLE, DECK + 16.4), .16, "white").block((x, MIDDLE, DECK + 14.4), (.3, 3.2, .16), "white")
still.block((x + .2, MIDDLE, DECK + 15.4), (.2, 1.9, .24), "steel").block((x, MIDDLE, DECK + 16.5), (.26, .26, .26), "blink")
for s in (-1, 1):
    still.block((x, MIDDLE + s * HALF, DECK + 11.0), (2.0, .4, .4), "red").block((x + 1.55, MIDDLE + s * 5, DECK + 11.05), (.12, .5, .16), "lamp")
x = BAY * FUNNEL - 4                                       # the engine's casing and its funnel
still.block((x, MIDDLE, DECK + 3.6), (3.6, 13, 7.2), "white").block((x, MIDDLE, DECK + 5.0), (3.66, 11, .34), "window")
still.soft((x, MIDDLE, DECK + 9.0), (3.0, 4.6, 4.4), "red", .5).block((x, MIDDLE, DECK + 10.6), (3.04, 4.64, .5), "white")
for s in (-.9, 0, .9):
    still.rod((x + .3, MIDDLE + s, DECK + 11), (x + .3, MIDDLE + s, DECK + 12.0), .28, "dark")

# ================================================================ cranes of the quay
GIRDER, REACH, BACK = 20.6, -24.0, 24.0


def quay_crane(x0):
    s = still
    for sx in (-4.3, 4.3):
        for y in (1.6, 13.6):
            s.beam((x0 + sx, y, .9), (x0 + sx * (.86 if y > 2 else .92), y, GIRDER - .5), (.78, .78), "white")
            for q in (-1.2, -.4, .4, 1.2):                 # its wheels
                s.rod((x0 + sx + q, y - .16, .32), (x0 + sx + q, y + .16, .32), .30, "dark", 14)
            s.soft((x0 + sx, y, .75), (3.3, .62, .5), "red", .1)
        s.beam((x0 + sx * .95, 1.6, 11.2), (x0 + sx * .95, 13.6, 11.2), (.6, .95), "white")
        for y, d in ((1.6, 1), (13.6, -1)):                # short braces in the upper corners, which leave the gate open
            s.beam((x0 + sx * .9, y, GIRDER - 3.4), (x0 + sx * .9, y + 2.7 * d, GIRDER - .7), (.30, .30), "white")
        s.beam((x0 + sx * .9, 1.0, GIRDER - .4), (x0 + sx * .9, 14.2, GIRDER - .4), (.5, .8), "white")
    for y in (1.6, 13.6):
        s.beam((x0 - 4.2, y, 1.5), (x0 + 4.2, y, 1.5), (.46, .7), "white")
        s.beam((x0 - 4, y, GIRDER - .5), (x0 + 4, y, GIRDER - .5), (.7, 1.0), "white")
        s.beam((x0 - 4.1, y, 11.2), (x0 + 4.1, y, 11.2), (.5, .8), "white")
    for sx in (-1.75, 1.75):                               # the two girders the trolley runs on
        s.block((x0 + sx, (REACH + BACK) / 2, GIRDER + .35), (.5, BACK - REACH, 1.15), "white")
        s.block((x0 + sx * 1.34, (REACH + BACK) / 2, GIRDER + .1), (.5, BACK - REACH - .6, .05), "steel")
        s.block((x0 + sx * 1.47, (REACH + BACK) / 2, GIRDER + .66), (.03, BACK - REACH - .6, .03), "steel")
        for y in np.arange(REACH + 1, BACK, 2.4):
            s.block((x0 + sx * 1.47, y, GIRDER + .38), (.03, .03, .56), "steel")
        s.block((x0 + sx, REACH + 1.4, GIRDER + .35), (.54, 2.8, 1.19), "red")
        for y in (-19.5, -13.5, -7.5, -2.0, 5.0, 11.0):    # lamps that look down
            s.block((x0 + sx, y, GIRDER - .27), (.34, .6, .10), "lamp")
        s.beam((x0 + sx * 2.2, 1.6, GIRDER), (x0 + sx * .75, 3.0, 32), (.5, .5), "white")
        s.beam((x0 + sx * 2.1, 13.6, GIRDER), (x0 + sx * .75, 3.3, 31.6), (.34, .34), "white")
        s.beam((x0 + sx * .7, 2.8, 31.8), (x0 + sx, -10.5, GIRDER + .9), (.13, .2), "white")
        s.beam((x0 + sx * .7, 2.8, 31.8), (x0 + sx, -21.5, GIRDER + .9), (.13, .2), "white")
        s.beam((x0 + sx * .7, 3.4, 31.8), (x0 + sx, 22.8, GIRDER + .9), (.13, .2), "white")
    for y in np.arange(REACH + .3, BACK, 5.9):
        s.block((x0, y, GIRDER + .5), (3.2, .3, .5), "white")
    for sx in (-3.2, -1.1, 1.1, 3.2):
        s.block((x0 + sx, 1.95, 10.72), (.8, .30, .12), "lamp").block((x0 + sx, 13.25, 10.72), (.8, .30, .12), "lamp")
    s.beam((x0 - 1.3, 3.1, 31.9), (x0 + 1.3, 3.1, 31.9), (.5, .6), "white").block((x0, 3.1, 32.5), (.28, .28, .28), "blink")
    s.beam((x0 - 2.6, 2.3, 26.2), (x0 + 2.6, 2.3, 26.2), (.3, .4), "white")
    s.block((x0, 18.2, GIRDER + 2.3), (3.9, 6.4, 2.6), "white").block((x0, 18.2, GIRDER + 2.0), (3.94, 6.44, .55), "red")
    s.block((x0, 18.2, GIRDER + 3.68), (4.2, 6.7, .14), "steel")
    for i in range(7):                                     # stairs up one leg
        z, d = 1.4 + 2.6 * i, 1 if i % 2 else -1
        s.beam((x0 - 4.9, 13.6 + .9 * d, z), (x0 - 4.9, 13.6 - .9 * d, z + 2.6), (.42, .05), "white")
        for rail in (-5.10, -4.70):
            s.beam((x0 + rail, 13.6 + .9 * d, z + .42), (x0 + rail, 13.6 - .9 * d, z + 3.02), .03, "white")
        s.block((x0 - 4.9, 13.6 - 1.2 * d, z + 2.6), (.55, .66, .05), "white").block((x0 - 4.9, 13.6 - 1.5 * d, z + 3.0), (.5, .03, .03), "white")


for x0 in STS.values():
    quay_crane(x0)

trolley = Shape().block((0, 0, GIRDER - .42), (3.3, 2.3, .22), "steel").soft((0, 0, GIRDER - .05), (2.4, 1.7, .6), "red", .12)
for s in (-1, 1):
    trolley.rod((-.9, s * .5, GIRDER + .32), (.9, s * .5, GIRDER + .32), .26, "dark")
trolley.soft((-2.35, 1.75, GIRDER - 1.75), (1.2, 1.5, 1.35), "white", .1).block((-2.35, 1.0, GIRDER - 1.8), (1.0, .06, .85), "glass")
for side_ in (-1, 1):
    trolley.block((-2.35 + side_ * .60, 1.55, GIRDER - 1.72), (.05, .92, .74), "glass")
trolley.block((-2.35, 1.5, GIRDER - 2.43), (.8, .8, .05), "glass")
trolley.block((-2.35, 1.75, GIRDER - .9), (.3, .9, .7), "steel")


def spreader():
    """The frame that takes a box by its corners; z = 0 is the box's top."""
    s = Shape()
    s.soft((0, 0, .34), (2.5, .78, .40), "dark", .08).soft((0, 0, .74), (1.7, .62, .28), "steel", .06)
    for sy in (-.27, .27):
        s.block((0, sy, .27), (4.5, .13, .22), "dark")
    for sx in (-1, 1):
        s.soft((sx * 2.34, 0, .20), (.20, .97, .26), "dark", .04)
        for sy in (-1, 1):
            at = np.array([sx * 2.375, sy * .425])
            s.rod((*at, -.10), (*at, .08), .042, "rail", 10).block((at[0], at[1], .42), (.12, .09, .10), "signal")
            s.beam((at[0] + sx * .10, at[1] + sy * .09, .16), (at[0] + sx * .13, at[1] + sy * .12, -.20), (.12, .03), "red")
            s.rod((sx * .72, sy * .22 - .05, .98), (sx * .72, sy * .22 + .05, .98), .17, "steel", 20)
        s.block((sx * 1.05, 0, .12), (.5, .3, .05), "beam")
    return s


ropes = Shape()
for sx in (-1, 1):
    for sy in (-1, 1):
        for q in (-.07, .07):
            ropes.beam((sx * .72 + q, sy * .22, 0), (sx * .72 + q, sy * .22, 1), .022, "cable")

CLAW = 1.05                                                # from a box's top to where the ropes begin


def hoist(name, x, y, z, gallery, body, hang=None):
    """A crane's moving parts: the trolley on its girders, the ropes and the spreader."""
    hang = np.zeros(len(T)) if hang is None else hang
    length = gallery - z - CLAW
    stage.extend([moving(body.mesh(f"{name} trolley"), x, y - hang, 0.), moving(spreader().mesh(f"{name} spreader"), x, y, z),
                  moving(ropes.mesh(f"{name} ropes"), x, y, z + CLAW, lean=np.arcsin(hang / np.maximum(length, 1)), tall=length)])


# ================================================================ carts, on their lanes
def cart():
    s = Shape()
    s.soft((0, 0, .52), (5.5, 1.16, .34), "white", .06).block((0, 0, .705), (5.0, .96, .05), "dark")
    s.block((0, 0, .30), (3.0, .9, .22), "dark")
    for sx in (-1, 1):
        s.soft((sx * 2.92, 0, .47), (.42, 1.10, .44), "white", .10).block((sx * 3.14, 0, .40), (.03, .96, .20), "dark")
        s.block((sx * 2.42, 0, .77), (.10, 1.0, .08), "steel")
        for q in (1.55, 2.25):
            for sy in (-1, 1):
                s.rod((sx * q, sy * .33, .28), (sx * q, sy * .60, .28), .28, "tyre", 20).rod((sx * q, sy * .60, .28), (sx * q, sy * .615, .28), .14, "steel", 12)
        for sy in (-1, 1):
            s.block((sx * 3.16, sy * .40, .54), (.03, .17, .07), "beam" if sx > 0 else "tail")
    for sy in (-1, 1):
        s.block((0, sy * .585, .43), (3.6, .012, .045), "cyan")
    return s


stage.append(moving(cart().mesh("cart"), cart_x, cart_y, 0., turn=cart_turn))
LANES = {1: 11.4, 2: 9.7, 3: 6.3, 4: 4.6, 0: QUAY_LANE}
ROUNDS = {1: (-2.0, 21.0), 2: (-9.0, 21.5), 3: (7.5, 22.0), 4: (-19.0, 24.5)}      # when each crane starts, and how long a round takes


def rounds(n, first, period, count, start=0):
    """Crane `n` at work: box after box from the ship to a cart in its lane, which drives off with it."""
    y, z = np.full(len(T), QUAY_LANE if n == 0 else LANES[n]), np.full(len(T), RAISED)
    for r in range(start, count):
        t0 = first + (r - start) * period
        k, j, tier = PICKS[n, r]
        at, high = np.array([STS[n], rows[j], DECK + TIER * (tier - 1) + BOX[2] / 2]), HIGH - .3 * r
        across, level = ease(t0 + 4.4, t0 + 9.0), at[2] + (high - at[2]) * ease(t0 + 1, t0 + 5.6) - (high - ON_CART) * ease(t0 + 7.9, t0 + 12.0)
        landed = T >= t0 + 12.0
        off = 6.8 * np.maximum(T - t0 - 15.2, 0) * ease(t0 + 13.4, t0 + 17.5)
        came = 110 * (1 - ease(t0 - 6, t0 + 9.5))
        cart_at = STS[n] + off - came
        stage.append(moving(crate_mesh([(0, 0, 0)], kinds(1), f"load {n}.{r}"), np.where(landed, cart_at, at[0]),
                            at[1] + (LANES[n] - at[1]) * across, level))
        if t0 - 6 < LENGTH:
            stage.append(moving(cart().mesh(f"cart {n}.{r}"), cart_at, LANES[n], 0.))
        held, back = (T >= t0) & (T < t0 + 12.6), T >= t0 + 12.6
        reach_down = ease(t0 - 3.4, t0)
        go = ease(t0 - 6.6, t0 - 2.2)
        before = (T < t0) & (T >= t0 - 7)
        y = np.where(before, LANES[n] + (at[1] - LANES[n]) * go, np.where(T >= t0, at[1] + (LANES[n] - at[1]) * across, y))
        z = np.where(before, RAISED + (at[2] + top - RAISED) * reach_down,
                     np.where(held, level + top, np.where(back, ON_CART + top + (RAISED - ON_CART - top) * ease(t0 + 12.8, t0 + 15.4), z)))
    return y, z


for n, (first, period) in ROUNDS.items():
    y, z = rounds(n, first, period, 3)
    hoist(f"crane {n}", STS[n], y, z, GIRDER - .5, trolley)
y0, z0 = rounds(0, 29.0, 24, 2, start=1)
hoist("crane 0", STS[0], np.where(T < 21.5, claw[:, 0], y0), np.where(T < 21.5, claw[:, 1], z0), GIRDER - .5, trolley,
      hang=np.where(T < SET, swing * 10, 0))

hero = crate_mesh([(0, 0, 0)], [192], "the box")
stage.append(moving(hero, *box.T, turn=box_turn))

# ================================================================ the yard
BLOCKS = [(CROSS - 52 * k + 4.4 - 52, CROSS - 52 * k - 4.4) for k in range(-1, 4)]    # from cross lane to cross lane
FIRST_ROWS = 18.3 + 1.12 * np.arange(7)
SECOND_ROWS = 33.6 + 1.12 * np.arange(6)
yard = []
for b, (x0, x1) in enumerate(BLOCKS):
    slots = np.arange(x0 + 2.6, x1 - 2.4, 5.2)
    for lines, most in ((FIRST_ROWS, 5), (SECOND_ROWS, 4)):
        for i, x in enumerate(slots):
            for j, y in enumerate(lines):
                n = most - int(rng.random() < .35) - int(rng.random() < .15) - int((i * 3 + j + b) % 11 == 0)
                if lines is FIRST_ROWS and 0 < x - CROSS < 26:         # low by the corner, where our box goes round it
                    n = 2 - int((i * 2 + j) % 5 == 0) + int(j < 3 and (i + j) % 3 == 0)
                if lines is SECOND_ROWS and 0 < x - CROSS < 22 and j > 3:     # high before the train, which then stands in one shade
                    n = 5
                if lines is SECOND_ROWS and abs(x - RTG) < 6:
                    n = (3, 3, 2, 3, 4, 3)[j] - int((i + j) % 3 == 0)
                yard += [(x, y, TIER * (h + .5)) for h in range(n)]
stage.append(crate_mesh(yard, kinds(len(yard)), "in the yard"))


def yard_crane(x0):
    """The frame over a block: it moves, so it is a shape of its own, about x = 0."""
    s = Shape()
    for sx in (-3.3, 3.3):
        for y in (29.0, 44.2):
            s.beam((sx, y, .9), (sx * .82, y, 9.6), (.42, .5), "white")
            for q in (-.75, .75):
                s.rod((sx + q, y - .22, .46), (sx + q, y + .22, .46), .46, "tyre", 20).rod((sx + q, y - .24, .46), (sx + q, y + .24, .46), .22, "steel", 12)
            s.soft((sx, y, .95), (2.3, .64, .34), "red", .08)
        s.beam((sx * .5, 28.0, 9.9), (sx * .5, 45.2, 9.9), (.42, .85), "white")
        s.block((sx * .5, 28.45, 9.9), (.46, 1.0, .89), "red").block((sx * .5, 44.75, 9.9), (.46, 1.0, .89), "red")
        for y in (32, 36.5, 41):
            s.block((sx * .5, y, 9.44), (.3, .5, .09), "lamp")
    for y in (29.0, 44.2):
        s.beam((-3.3, y, .93), (3.3, y, .93), (.30, .24), "white").beam((-2.7, y, 9.6), (2.7, y, 9.6), (.42, .6), "white")
        s.beam((-2.9, y, 7.4), (0, y, 9.5), (.2, .2), "white").beam((2.9, y, 7.4), (0, y, 9.5), (.2, .2), "white")
    s.soft((0, 28.7, 11.0), (2.5, .9, 1.1), "white", .1).block((0, 28.24, 11.0), (2.1, .03, .28), "red")
    s.block((0, 44.7, 10.5), (.24, .24, .24), "blink")
    return s


small_trolley = Shape().block((0, 0, 10.35), (2.5, 1.7, .16), "steel").soft((0, 0, 10.65), (1.7, 1.2, .45), "red", .1)
small_trolley.soft((1.0, 1.35, 9.0), (.8, .9, .9), "white", .08).block((1.0, .88, 8.98), (.66, .05, .55), "glass")
stage.append(moving(yard_crane(0).mesh("yard crane"), RTG))
hoist("yard", RTG, claw2[:, 0], claw2[:, 1], 10.3, small_trolley)
for n, (x0, phase) in enumerate(((-9.0, 0.), (-62.0, 9.), (93., 4.))):              # others, restacking
    beat = (T + phase) % 18
    go = ease(4, 9, beat) - ease(13, 18, beat)
    y = SECOND_ROWS[1] + (SECOND_ROWS[4] - SECOND_ROWS[1]) * go
    z = np.full(len(T), 6.3)
    stage.append(moving(yard_crane(0).mesh(f"yard crane {n}"), x0))
    hoist(f"yard {n}", x0, y, z + top, 10.3, small_trolley)
    stage.append(moving(crate_mesh([(0, 0, 0)], kinds(1), f"hanging {n}"), x0, y, z))

# ================================================================ rails and the train
rails = Shape()
for y in TRACKS:
    for s in (-.29, .29):
        for x in np.arange(-345, 350, 10.):                # in lengths, as rails are
            rails.block((x, y + s, .04), (10, .06, .14), "rail")
for y in (1.6, 13.6):
    for x in np.arange(-165, 130, 10.):
        rails.block((x, y, .01), (10, .10, .06), "rail")
stage.append(rails.mesh("rails", casts_shadows=False))     # too thin for shadows of their own
WAGON = 5.62


def wagon(s, x):
    s.soft((x, 0, .52), (5.3, .86, .22), "dark", .05).block((x, 0, .34), (2.2, .5, .16), "dark")
    for sx in (-1, 1):
        for q in (-.32, .32):
            for sy in (-1, 1):
                s.rod((x + sx * 1.85 + q, sy * .27, .36), (x + sx * 1.85 + q, sy * .34, .36), .20, "steel", 16)
        s.block((x + sx * 1.85, 0, .40), (1.0, .60, .12), "steel").block((x + sx * 2.75, 0, .48), (.3, .10, .10), "steel")
        for sy in (-1, 1):
            s.block((x + sx * 2.37, sy * .42, .645), (.13, .12, .05), "red")


train, loads = Shape(), []
AHEAD, BEHIND = 3, 30                                      # wagons before ours, and after it
for k in range(-BEHIND, AHEAD + 1):
    wagon(train, WAGON * k)
    if k:
        loads.append((WAGON * k, 0, ON_WAGON))
x = WAGON * (AHEAD + 1) + 1.5                              # the engine
nose = [(-.52, .5), (.52, .5), (.52, 1.75), (.40, 1.98), (-.40, 1.98), (-.52, 1.75)]
train.prism(nose, x - 3.4, x + 2.9, "engine").prism([(-.525, .95), (.525, .95), (.525, 1.13), (-.525, 1.13)], x - 3.41, x + 2.91, "white")
train.prism([(-.46, .5), (.46, .5), (.46, 1.2), (.38, 1.32), (-.38, 1.32), (-.46, 1.2)], x + 2.9, x + 3.5, "engine")
train.block((x + 2.92, 0, 1.55), (.03, .84, .34), "glass").block((x + 2.5, 0, 1.55), (.5, 1.06, .32), "glass").block((x, 0, .4), (6.4, .9, .24), "dark")
for sy in (-1, 1):
    train.block((x + 3.51, sy * .30, .92), (.03, .13, .10), "beam")
    for q in (-2.4, -1.8, 1.6, 2.2):
        train.rod((x + q, sy * .27, .36), (x + q, sy * .36, .36), .24, "steel", 16)
for q in (-2.2, -.8, .6):
    train.block((x + q, 0, 2.02), (.9, .62, .10), "steel")
stage.append(moving(train.mesh("train"), RTG + rolled, TRACKS[0]))
stage.append(moving(crate_mesh(loads, kinds(len(loads)), "on the train"), RTG + rolled, TRACKS[0]))
parked, others = Shape(), []
for k in range(24):
    wagon(parked, WAGON * k)
    if (k * 7) % 5:
        others.append((WAGON * k, 0, ON_WAGON))
stage.append(moving(parked.mesh("parked"), -150., TRACKS[2]))
stage.append(moving(crate_mesh(others, kinds(len(others)), "on the parked train"), -150., TRACKS[2]))

# ================================================================ masts with lamps, and what lies farther off
MASTS = [(CROSS + 52 * k - 6.3 * (1 if k < 1 else -1), 28.0) for k in range(-3, 2)] + [(CROSS + 52 * k + 14, 53.0) for k in range(-2, 1)]
for x, y in MASTS:
    still.rod((x, y, 0), (x, y, 15), .15, "steel", 10).rod((x, y, 14.8), (x, y, 15.0), .9, "steel", 16)
    for q in range(6):
        c, s = math.cos(q * TAU / 6), math.sin(q * TAU / 6)
        still.block((x + .8 * c, y + .8 * s, 14.68), (.36, .36, .14), "lamp")
for x in np.arange(-150, 150, 9.):                         # bollards along the quay
    still.rod((x, .55, 0), (x, .55, .28), .15, "dark", 10).rod((x, .55, .28), (x, .55, .38), .22, "dark", 10)
still.block((0, -.02, -1.6), (900, .5, 3.2), "concrete").block((0, .0, .05), (900, .34, .12), "concrete")
for x in np.arange(-200, 200, 4.4):
    still.block((x, -.42, -.9), (.5, .34, 1.7), "tyre")

far = np.random.default_rng(5)
for k in range(16):                                        # sheds
    x = -210 + 30 * k + far.uniform(-4, 4)
    wide_, deep_, tall_ = far.uniform(18, 25), far.uniform(14, 22), far.uniform(3.2, 5)
    y = 72 + deep_ / 2 + far.uniform(0, 5)
    y += 30 if x > -25 else 0                              # clear of where the last picture is taken from
    still.block((x, y, tall_ / 2), (wide_, deep_, tall_), "wall").block((x, y, tall_ + .12), (wide_ + .5, deep_ + .5, .24), "roof")
    for q in np.arange(-wide_ / 2 + 2, wide_ / 2 - 1.5, 2.6):
        still.block((x + q, y - deep_ / 2 - .02, .95), (1.5, .06, 1.7), "dark" if far.random() < .7 else "white")
for x, y, r, h in ((-60, 118, 6, 7), (-45, 121, 6, 7), (-30, 117, 6, 7), (96, 122, 7, 8), (113, 119, 7, 8), (30, 128, 4, 13), (39, 129, 4, 13)):
    still.rod((x, y, 0), (x, y, h), r, "white", 40).rod((x, y, h), (x, y, h + .25), r * .96, "steel", 40)
for k in range(46):                                        # a town behind them
    x, y = far.uniform(-330, 420), far.uniform(210, 330)
    h = 7 + 26 * far.random()**2.2
    still.block((x, y, h / 2), (far.uniform(6, 13), far.uniform(6, 13), h), "wall")
ridge = np.linspace(-900, 900, 160)
for y, h, seed in ((640, 46, 1.), (-760, 26, 4.)):         # hills beyond, on the land and across the water
    line = h * (.45 + .3 * np.sin(ridge / 131 + seed) + .16 * np.sin(ridge / 47 + 2 * seed) + .07 * np.sin(ridge / 19 + 3 * seed))
    still.sheet(np.stack([np.stack([ridge, np.full(160, y), np.full(160, -2.)], 1), np.stack([ridge, np.full(160, y + 30.), np.maximum(line, 0)], 1)]), "hill", flip=y < 0)
groves = [(x + far.uniform(-1.6, 1.6), far.uniform(61.5, 67), far.uniform(.9, 1.7)) for x in np.arange(-170, 130, 3.7) for _ in range(2)]
groves += [(far.uniform(-30, 85), far.uniform(69, 96), far.uniform(.9, 2.0)) for _ in range(70)]
for q, y, r in groves:                                     # trees: along the road, and a grove behind it
    leaf = "leaf" if far.random() < .7 else "young"
    still.rod((q, y, 0), (q, y, r * 1.3), .1, "dark", 6).ball((q, y, r * 1.75), r, leaf, .95, .12)
    for turn in far.uniform(0, TAU, 3):
        still.ball((q + .62 * r * math.cos(turn), y + .62 * r * math.sin(turn), r * far.uniform(1.2, 2.2)), r * far.uniform(.45, .7), leaf, .9, .12)

# the sea's side: a mole with its light, ships that wait
still.beam((-420, -150, -1.3), (-150, -118, -1.3), (5, 2.4), "concrete")
still.rod((-150, -118, 0), (-150, -118, 9), 1.0, "white", 20).rod((-150, -118, 5), (-150, -118, 6.6), 1.02, "red", 20)
still.rod((-150, -118, 9), (-150, -118, 10.4), .7, "beam", 16).rod((-150, -118, 10.4), (-150, -118, 11), .9, "red", 16)
for x, y, size, turn in ((-300, -250, 1.0, .5), (-140, -420, 1.0, -.2), (-430, -330, 1.1, .1), (70, -520, 1.0, .3)):
    c, s = math.cos(turn), math.sin(turn)
    spin = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    for at, block, paint in (((0, 0, 1), (90, 13, 6), "hull"), ((-4, 0, 6.5), (70, 12, 5), "wall"), ((36, 0, 9), (5, 12, 12), "white"), ((-3, 0, 10), (40, 12, 2.4), "roof")):
        still.block(spin @ (np.array(at) * size) + (x, y, 0), np.array(block) * size, paint, spin)

stage.append(still.mesh("still"))

# ================================================================ ground, water, sky
def plate(x0, y0, x1, y1, z, material, key):
    return P.Mesh([(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], [(0, 1, 2), (0, 2, 3)], normals=[(0, 0, 1)] * 4, material=material, key=key)


land = P.ShaderMaterial("port.slang", "Land", air=AIR, cross=CROSS, masts=[(x, y, 0., .55) for x, y in MASTS])
water = P.ShaderMaterial("port.slang", "Water", air=AIR, deep="#274d58", hull=(BOW + 12, STERN, MIDDLE - HALF, MIDDLE + HALF))
stage += [plate(-900, 0, 900, 900, 0, land, "land"), plate(-900, -900, 900, 0, -1.6, water, "sea")]
u, v = np.meshgrid(np.linspace(0, TAU, 49), np.linspace(-.12, math.pi / 2, 14), indexing="ij")
dome = 940 * np.stack([np.cos(v) * np.cos(u), np.cos(v) * np.sin(u), np.sin(v)], -1)
i, j = np.meshgrid(np.arange(48), np.arange(13), indexing="ij")
q = (i * 14 + j).ravel()
stage.append(P.Mesh(dome.reshape(-1, 3), np.vstack([np.stack([q, q + 1, q + 15], 1), np.stack([q, q + 15, q + 14], 1)]), normals=-dome.reshape(-1, 3) / 940,
                    material=P.ShaderMaterial("port.slang", "Sky", air=AIR), double_sided=True, casts_shadows=False, key="sky"))

# ================================================================ gulls over the ship, two wings each
GULLS = 14
seat = far.uniform(0, 1, (GULLS, 5))


def gull(row):
    """The middle of a gull and where it heads: wide slow rounds that drift over the ship."""
    turn = row.phase + CLOCK * row.pace
    return (row.x + row.wide * X.cos(turn), row.y + .7 * row.wide * X.sin(turn), row.z + .8 * X.sin(.7 * CLOCK + 5 * row.phase)), turn


def wing(row):
    _, turn = gull(row)
    beat = .32 + .42 * X.sin(8.5 * CLOCK + 9 * row.phase) * (.55 + .45 * X.sin(.9 * CLOCK + 4 * row.phase))
    a, b = (turn + math.pi / 2) / 2, row.hand * beat / 2             # turned about z to where it flies, after the beat about its length
    return (X.cos(a) * X.sin(b), X.sin(a) * X.sin(b), X.sin(a) * X.cos(b), X.cos(a) * X.cos(b))


hands = np.repeat((1., -1., 0.), GULLS)
flock = P.Rows(x=np.tile(-22 + 26 * seat[:, 0], 3), y=np.tile(-34 + 14 * seat[:, 1], 3), z=np.tile(17 + 9 * seat[:, 2], 3), wide=np.tile(6 + 9 * seat[:, 3], 3),
               phase=np.tile(TAU * seat[:, 4], 3), pace=np.tile(.30 + .16 * seat[:, 0], 3), hand=hands, which=np.repeat((0, 1, 2), GULLS),
               place=lambda row: gull(row)[0], turn=wing)


def feather(s):
    points = np.array([(.16, 0, 0), (-.17, 0, 0), (-.13, .34 * s, .03), (.12, .34 * s, .03), (-.16, .85 * s, -.03), (-.08, .85 * s, -.03)])
    return P.Mesh(points, [(0, 3, 2), (0, 2, 1), (3, 5, 4), (3, 4, 2)], color="#f3f1ea", double_sided=True, roughness=.7, normals="smooth", key=f"wing {s}")


u, v = np.meshgrid(np.linspace(0, TAU, 9), np.linspace(0, 1, 7), indexing="ij")
girth = .062 * np.sin(math.pi * v**.8)
skin = np.stack([.30 - .62 * v, girth * np.cos(u), girth * np.sin(u)], -1).reshape(-1, 3)
i, j = np.meshgrid(np.arange(8), np.arange(6), indexing="ij")
q = (i * 7 + j).ravel()
body = P.Mesh(skin, np.vstack([np.stack([q, q + 1, q + 8], 1), np.stack([q, q + 8, q + 7], 1)]), color="#f3f1ea", double_sided=True, roughness=.7, key="gull")
stage.append(P.Copies([feather(1), feather(-1), body], flock, key="gulls"))

# ================================================================ the thread: the way the box has come
seen_from = T > LIFT
aside = ease(0, 4, rolled)[:, None]                        # once on the train it runs along the wagons' side, up to the box
way = (box + aside * (0, .68, -.70))[seen_from]
run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))])
keep = np.concatenate([[True], np.diff(run) > 1e-5])
even = np.linspace(0, run[-1], 700)
way = smoothed(np.stack([np.interp(even, run[keep], way[keep, c]) for c in range(3)], 1), .05)
reached = np.interp(T, T[seen_from], run / run[-1]) - np.minimum(rolled, 2.55) / run[-1]        # the box's own place on it
line = [X.SampledTable(0, 1, [float(q) for q in c]) for c in way.T]
tangent = np.gradient(way, axis=0)
tangent /= np.linalg.norm(tangent, axis=1)[:, None]
side = np.stack([-tangent[:, 1], tangent[:, 0], np.zeros(700)], 1) + np.array([1e-3, 0, 0])
for k in range(1, 700):                                    # carried along without a twist
    s = side[k - 1] - tangent[k] * (side[k - 1] @ tangent[k])
    side[k] = s / np.linalg.norm(s) if k > 1 or np.linalg.norm(s) > 0 else side[k]
side[0] = side[1]
up = np.cross(tangent, side)
across_ = [X.SampledTable(0, 1, [float(q) for q in c]) for c in np.column_stack([side, up]).T]
drawn = follow(np.maximum(1e-4, reached * keyed([(0, 0), (43.6, 0), (49.6, 1), (60, 1)], .3).clip(0, 1)))
thick = follow(.02 + .17 * ease(43, 49.6))


def thread(u, v):
    s = u * drawn
    c, d = X.cos(v) * thick, X.sin(v) * thick
    return tuple(X.sampled(line[i], s) + c * X.sampled(across_[i], s) + d * X.sampled(across_[i + 3], s) for i in range(3))


glow_line = P.ShaderMaterial("port.slang", "Thread", colour="#ffc04a", strength=follow(3.2 * ease(43, 44.5)), head=drawn)
stage.append(P.ParametricSurface(thread, u_range=(0, 1), v_range=(0, TAU), resolution=(1100, 8), lines=False, material=glow_line, casts_shadows=False, key="thread"))

# ================================================================ lamps: all of them, in one place
key_ = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.007)
b = sun / np.linalg.norm(sun, axis=1)[:, None]
r = np.cross((0, 0, 1), b)
r /= np.linalg.norm(r, axis=1)[:, None]
m = np.stack([r, np.cross(b, r), b], 2)                    # its axes; it shines along its own -z
w_ = np.sqrt(np.maximum(0, 1 + m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2])) / 2
quat = np.stack([(m[:, 2, 1] - m[:, 1, 2]) / (4 * w_), (m[:, 0, 2] - m[:, 2, 0]) / (4 * w_), (m[:, 1, 0] - m[:, 0, 1]) / (4 * w_), w_], 1)
key_.rotation = tuple(follow(c) for c in quat.T)
key_.color, key_.illuminance = tuple(follow(c) for c in tint.T), follow(sunlight)

sky_light = Light(kind="sky", key="skylight", casts_shadows=True)
sky_light.color = tuple(follow(c) for c in zenith.T)
sky_light.horizon = tuple(follow(c) for c in (horizon + .10 * glow).T)
sky_light.ground = tuple(follow(c) for c in (.20 * horizon).T)
sky_light.illuminance = follow(2.4 + 1.0 * ease(10, 24))


def flood(name, x, y, z, size, lux, reach, strength):
    """A lamp that hangs from a crane and looks down; `lux` at `reach` below it."""
    lamp = Light(kind="rectangle", size=size, key=name, casts_shadows=True)
    lamp.translation = (0., 0., z)
    lamp.aim((0, 0, z - reach), illuminance=lux)
    power = float(lamp.power) if not isinstance(lamp.power, tuple) else float(lamp.power[0])
    lamp.power = follow(power * strength)
    lamp.translation = (follow(x) if np.ndim(x) else x, follow(y) if np.ndim(y) else y, z)
    lamp.color = (1.0, .70, .38)
    return lamp


night = 1 - ease(7.5, 13)
quay_night = ease(6, 11) * (1 - .92 * ease(17.5, 25))      # the quay lies in the ship's shade, and keeps its lamps the longest
floods = [flood("deck lamp", STS[0] + 2.4, -5.5, GIRDER - .8, (1.0, 2.6), 10.0, 9.0, night),
          flood("next lamp", STS[3], -8., GIRDER - .8, (1.0, 3.0), 7.0, 9.0, night),
          flood("quay lamp", STS[0] + 3.4, 4.4, 10.7, (1.6, .7), 9.0, 9.5, quay_night)]
floods[2].rotation = (0., 0., 0., 1.)
floods[2].aim((STS[0] + 1.0, QUAY_LANE + .6, 1.0))

# ================================================================ the scene
scene = P.Scene(fps=FPS, background="#0a1020", camera=P.Camera(near=.2, far=2600.))
view = scene.camera
view.look_at = tuple(follow(c) for c in look.T)
view.distance, view.azimuth, view.elevation = follow(distance), follow(np.radians(azimuth)), follow(np.radians(elevation))
view.fov = follow(np.radians(angle))
view.add_effects(P.ShaderEffect("port.slang", "Bloom", radius=1.6, amount=.60, over=.74),
                 P.ShaderEffect("port.slang", "Grade", corners=.28, bite=.45, dye=1.14, shut=follow(np.maximum(1 - ease(0, .9), ease(LENGTH - .9, LENGTH - .05)))))
scene.add(*stage, *(Mobject(q) for q in (key_, sky_light, *floods)))
scene.wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
