"""Eight seconds of "Why Some Fruits Won't Ripen On Your Counter": a week goes over a kitchen counter in one move of the
camera. Bananas, tomatoes and an avocado ripen from one to the next. The strawberry does not."""

import functools
import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

LENGTH, FPS = 8.0, 60
t = X.time()
rng = np.random.default_rng(11)
TAU = 2 * math.pi


# ------------------------------------------------------------------------------------------------ small tools
def smooth(x, a=0.0, b=1.0):
    x = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return x * x * (3 - 2 * x)


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def turned(axis, spin=0.0):
    """The rotation that takes +z to `axis`, after a turn by `spin` about z."""
    z = unit(axis)
    x = unit(np.cross((0, 1, 0) if abs(z[1]) < .9 else (1, 0, 0), z))
    c, s = math.cos(spin), math.sin(spin)
    return np.column_stack([x, np.cross(z, x), z]) @ np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def lattice(rows, columns, closed=True):
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(columns if closed else columns - 1), indexing="ij")
    a, b = i * columns + j, i * columns + (j + 1) % columns
    return np.stack([a, b, b + columns, a, b + columns, a + columns], -1).reshape(-1, 3)


def join(*shapes):
    parts = list(zip(*shapes))
    first = np.cumsum([0] + [len(p) for p in parts[0]])
    return np.vstack(parts[0]), np.vstack([f + n for f, n in zip(parts[1], first)]), *(np.vstack(p) for p in parts[2:])


def through(points, n):
    """`n` points of a smooth curve through `points`."""
    p = np.asarray(points, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    s = np.linspace(0, len(p) - 3 - 1e-9, n)
    k, w = s.astype(int), (s % 1)[:, None]
    a, b, c, d = p[k], p[k + 1], p[k + 2], p[k + 3]
    return .5 * (2 * b + (c - a) * w + (2 * a - 5 * b + 4 * c - d) * w**2 + (3 * b - a - 3 * c + d) * w**3)


def tube(line, radius, sides=14, up=(0, 0, 1), section=None):
    """A tube along a line, its ends closed: points, triangles, and u round and v along."""
    p = np.asarray(line, float)
    d = unit(np.gradient(p, axis=0))
    r = np.broadcast_to(np.asarray(radius, float), len(p))
    a = np.linspace(0, TAU, sides + 1)
    k = np.ones_like(a) if section is None else section(a)
    u = np.cross(np.cross(d[0], up), d[0])
    rings = []
    for at, along, q in zip(p, d, r):
        u = unit(u - along * (u @ along))
        rings.append(at + q * k[:, None] * (np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(along, u))))
    v = np.linspace(0, 1, len(p))
    uv = np.stack([np.tile(np.linspace(0, 1, sides + 1), len(p)), np.repeat(v, sides + 1)], 1)
    pts, tri = np.vstack(rings), lattice(len(p), sides + 1, closed=False)
    n, e = len(pts), (len(p) - 1) * (sides + 1)
    j = np.arange(sides)
    caps = np.vstack([np.stack([np.full(sides, n), j + 1, j], 1), np.stack([np.full(sides, n + 1), e + j, e + j + 1], 1)])
    return np.vstack([pts, p[:1], p[-1:]]), np.vstack([tri, caps]), np.vstack([uv, [(.5, 0), (.5, 1)]])


def strip(line, width, across_, fold=.25, across=7):
    """A leaf along a line, `across_` the way it is wide: points, triangles, u across and v along."""
    p = np.asarray(line, float)
    d = unit(np.gradient(p, axis=0))
    side = np.broadcast_to(np.asarray(across_, float), p.shape)
    side = unit(side - (side * d).sum(1)[:, None] * d)
    n = np.cross(side, d)
    w = np.linspace(-1, 1, across)
    q = np.asarray(width, float)[:, None, None]
    pts = p[:, None] + q * (w[None, :, None] * side[:, None] + fold * (np.abs(w)[None, :, None] - .4) * n[:, None])
    uv = np.stack(np.broadcast_arrays((w[None] + 1) / 2, np.linspace(0, 1, len(p))[:, None]), -1)
    return pts.reshape(-1, 3), lattice(len(p), across, closed=False), uv.reshape(-1, 2)


# ------------------------------------------------------------------------------------------------ time: a week in five seconds
clock = np.linspace(0, LENGTH, int(LENGTH * 120) + 1)
DAY = .78  # the share of a day's turn that the sun is up: the nights go by quicker
START, DAYS, END = .24, 5, .60  # how far the first day is as it starts, the nights that go by, and how far the last one is


def week(s):
    """Days gone by at second `s`, each counted from its sunrise: slow, then fast, then slow."""
    s = np.asarray(s, float)
    run = np.cumsum(np.interp(clock, [0, .8, 1.7, 4.7, 6.0, 8], [.02, .05, 1.45, 1.45, .035, .02]))
    run = (run - run[0]) / (run[-1] - run[0])
    return START + (DAYS + END - START) * np.interp(s, clock, run)


def sun_at(day):
    """The sun, and by night the moon: where it stands, how strong and of what colour."""
    u = np.asarray(day, float) % 1
    up, down = np.clip(u / DAY, 0, 1), np.clip((u - DAY) / (1 - DAY), 0, 1)
    night = u > DAY
    azimuth = np.radians(np.where(night, 160 + 40 * down, 146 + 68 * up))
    elevation = np.radians(np.where(night, 34, 9 + 31 * np.sin(np.pi * up)))
    strength = np.where(night, .26 * np.sin(np.pi * down) ** .6, smooth(up, 0, .12) * (1 - smooth(up, .88, 1)))
    low = (1 - np.sin(np.pi * up)) ** 1.3
    colour = np.stack([np.ones_like(up), .84 - .30 * low, .66 - .42 * low], -1)
    return azimuth, elevation, strength, np.where(night[:, None], (.36, .55, 1.0), colour)


def over(values):
    """Numbers for each moment of `clock`, as values of the scene."""
    values = np.asarray(values, float)
    table = X.SampledTable(0, LENGTH, values)
    return X.sampled(table, t) if values.ndim == 1 else tuple(X.sampled(table, t, k) for k in range(values.shape[1]))


def ripens(begin, end):
    """0 before `begin`, 1 after `end`, in seconds, going as the days go."""
    a, b = week(begin), week(end)
    return over(smooth(week(clock), a, b))


# ------------------------------------------------------------------------------------------------ the sun's way and the camera's
azimuth, elevation, LUX, colour = sun_at(week(clock))
TOWARD = np.stack([np.cos(elevation) * np.cos(azimuth), np.cos(elevation) * np.sin(azimuth), np.sin(elevation)], 1)
move = smooth(clock, -.6, 8.6)
move = (move - move[0]) / (move[-1] - move[0])
A = dict(look=(-.35, .3, 1.35), distance=15.5, azimuth=-98.0, elevation=13.0)
Z = dict(look=(.66, -1.4, 1.0), distance=7.9, azimuth=-78.5, elevation=8.2)
FOV = math.radians(27)
mix = lambda a, b: np.outer(1 - move, np.atleast_1d(a)) + np.outer(move, np.atleast_1d(b))  # noqa: E731
look, distance, round_, height = mix(A["look"], Z["look"]), mix(A["distance"], Z["distance"])[:, 0], np.radians(mix(A["azimuth"], Z["azimuth"])[:, 0]), np.radians(mix(A["elevation"], Z["elevation"])[:, 0])
back = np.stack([np.cos(height) * np.cos(round_), np.cos(height) * np.sin(round_), np.sin(height)], 1)
right = np.stack([-np.sin(round_), np.cos(round_), 0 * round_], 1)
up = np.cross(back, right)
eye = look + distance[:, None] * back

scene = P.Scene(fps=FPS)
solids, movers = [], []  # what stands on the counter, for the lens: what is still, and what turns


def put(shape, material, crease=60, double=False, nod=None):
    """Adds a mesh. `nod`: a point, an axis and the angles by which it turns about them, one for each moment of `clock`."""
    points, triangles, *uv = shape
    mesh = P.Mesh(points, triangles, uvs=uv[0] if uv else None, normals="smooth", crease=math.radians(crease), material=material, double_sided=double)
    if nod is None:
        solids.append((points, triangles))
    else:
        pivot, axis, angles = nod
        mesh.rotate(over(angles), axis=axis, about_point=pivot)
        movers.append((points, triangles, pivot, axis, angles))
    scene.add(mesh)


def leaf_nod(k, root, R, way, rise):
    """How a sepal goes over the week: it dries and curls away by `rise` degrees, and it opens by day and closes by night."""
    days = week(clock)
    angles = -rise * smooth(days, 1, 5.5) - 3.2 * np.sin(TAU * days + 1.3 * k) - 1.2 * np.sin(2.7 * TAU * days + 2.1 * k)
    calm = 3.2 * math.sin(TAU * days[0] + 1.3 * k) + 1.2 * math.sin(2.7 * TAU * days[0] + 2.1 * k)
    return root, R @ np.array([-math.sin(way), math.cos(way), 0]), np.radians(angles + calm)


# ------------------------------------------------------------------------------------------------ tomatoes on the vine
GREEN = P.ShaderMaterial("look.slang", "Leaf", dry=over(.55 * smooth(week(clock), week(3), week(7))), green="#4d6b23", pale="#8ba14b")
VINE = through([(-4.5, -.5, 1.05), (-3.6, -.1, 1.75), (-2.1, .25, 2.12), (-.6, .32, 2.22), (.9, .1, 2.12), (2.0, -.15, 2.0), (3.1, -.55, 1.7), (3.7, -.95, 1.35)], 160)
TOMATOES = [  # where, how large, which way its stalk points, when it begins to turn and when it is red
    ((-2.95, -.75), .97, (-.02, .34, 1), 2.5, 4.9),
    ((-1.85, 1.35), 1.02, (.05, -.42, 1), 2.1, 4.4),
    ((-.72, -.72), 1.05, (.05, .36, 1), 2.8, 5.2),
    ((.45, 1.28), .98, (-.05, -.42, 1), 2.6, 4.9),
    ((2.05, .72), 1.0, (-.10, -.38, 1), 3.2, 5.6),
]


def tomato(k, spot, size, stalk, begin, end):
    R = turned(stalk, k * 1.9)
    a, b = np.meshgrid(np.linspace(0, TAU, 176, endpoint=False), np.linspace(-np.pi / 2, np.pi / 2, 120))
    out, s = np.cos(b), np.sin(b)
    lobes = .022 * np.cos(5 * a + k) + .014 * np.cos(3 * a + 2 * k) + .010 * np.cos(8 * a + 3 * k)
    q = out * (1 + lobes * np.clip(s + .6, 0, 1) * smooth(out, 0, .5))
    z = (.86 + .02 * math.sin(3 * k)) * s - .27 * np.exp(-(out / .30) ** 2) * (s > 0) * (1 + 1.4 * lobes) + .03 * np.exp(-(out / .2) ** 2) * (s < 0)
    p = np.stack([q * np.cos(a), q * np.sin(a), z], -1).reshape(-1, 3) * size @ R.T
    middle = np.array([*spot, -p[:, 2].min() - .004])
    put((p + middle, lattice(120, 176)), P.ShaderMaterial("look.slang", "Tomato", ripe=ripens(begin, end), middle=tuple(middle), turn=R.T.tolist(),
                                                          eye=over(eye), values={"size": size, "own": 3.7 * k}))
    green, n = [], 5 + k % 2
    for j in range(n):  # the star of sepals
        way, s = TAU * j / n + .4 * math.sin(5 * j + k), np.linspace(0, 1, 18)
        long = (.80 + .14 * math.sin(7 * j + 2 * k)) * size
        r = .05 + long * s
        top = size * (.86 * np.sqrt(np.clip(1 - (r / size) ** 2, .05, 1)) - .27 * np.exp(-(r / size / .30) ** 2))
        lift = .035 + .10 * s * (1 - s) + (.20 + .22 * math.sin(3 * j + k) ** 2) * s**3
        bend = way + .25 * math.sin(4 * j + k) * s**2
        line = np.stack([r * np.cos(bend), r * np.sin(bend), top + lift], 1)
        put(strip(line @ R.T + middle, .125 * size * np.sin(np.pi * np.clip(s * .93 + .07, 0, 1)) ** .8 * (1 - .55 * s), R @ (math.sin(way), -math.cos(way), 0)), GREEN, double=True,
            nod=leaf_nod(3 * k + j, middle + R @ line[0], R, way, 13))
    root = middle + R @ np.array([0, 0, .60 * size])
    at = VINE[np.argmin(np.linalg.norm(VINE - (root + 1.0 * R[:, 2] * size), axis=1) + .25 * np.linalg.norm(VINE[:, :2] - root[:2], axis=1))]
    knee = root + R @ np.array([0, 0, .52 * size])
    line = through([root, (root + knee) / 2 + (.02, 0, 0), knee, .45 * knee + .55 * at + (0, 0, .06), at], 60)
    s = np.linspace(0, 1, 60)
    green.append(tube(line, .058 + .05 * np.exp(-((s - .5) / .045) ** 2) + .035 * smooth(s, .82, 1) + .03 * np.exp(-(s / .06) ** 2), 12))
    return green


green = []
for k, row in enumerate(TOMATOES):
    green += tomato(k, *row)
s = np.linspace(0, 1, len(VINE))
wobble = .012 * np.sin(23 * s) + .010 * np.sin(51 * s + 1)
green.append(tube(VINE, .098 - .030 * s + wobble, 16))
put(join(*green), GREEN, double=True)


# ------------------------------------------------------------------------------------------------ bananas
def banana(k, roll, long, aside, begin, end):
    """One finger of a hand that lies on its side: from the crown, at the left, they part and go on beside each other."""
    n = 140
    s = np.linspace(0, 1, n)
    half = .98 + .05 * math.sin(2 * k)  # of the arc, in radians
    radius = long / (2 * half)
    a = (s - .47) * 2 * half
    x, h = radius * (np.sin(a) - math.sin(a[0])), radius * (np.cos(a) - math.cos(a[0]))
    way = np.array([0, -math.sin(roll), math.cos(roll)])
    line = np.outer(x, (1, 0, 0)) + np.outer(h, way) + np.outer(smooth(s, 0, .42) + .25 * s**2, aside)
    c, w = math.cos(-.12), math.sin(-.12)
    line = line @ np.array([[c, -w, 0], [w, c, 0], [0, 0, 1]]).T + (-6.15, 4.35, .80)
    fat = .60 * (.27 + .73 * smooth(s, .06, .34)) * (1 - .34 * smooth(s, .70, .93)) * (1 - .66 * smooth(s, .915, .975))
    fat = fat + .05 * np.exp(-(s / .03) ** 2) + .02 * np.exp(-((s - .985) / .01) ** 2)
    line[:, 2] = np.maximum(line[:, 2], 1.02 * fat)
    put(tube(line, fat, 60, up=way, section=lambda a: 1 + .036 * np.cos(5 * a) + .012 * np.cos(10 * a)),
        P.ShaderMaterial("look.slang", "Banana", ripe=ripens(begin, end), own=5.1 * k))


for k, (roll, long, aside) in enumerate(((66, 6.5, (0, -.55, -.45)), (44, 7.2, (.1, -.10, .55)), (26, 6.6, (-.1, .75, 1.25)), (4, 7.0, (.2, 1.75, 1.15)))):
    banana(k, math.radians(roll), long, np.array(aside), 1.35 + .12 * k, 4.6 + .15 * k)
crown = tube(through([(-6.62, 4.42, 1.02), (-6.35, 4.40, .93), (-5.95, 4.30, .92)], 22), .27 + .10 * smooth(np.linspace(0, 1, 22)) + .025 * np.sin(9 * np.linspace(0, 1, 22)), 28,
             section=lambda a: 1 + .24 * np.cos(2 * a) + .07 * np.cos(5 * a + 1) + .03 * np.cos(9 * a))
put(crown, P.ShaderMaterial("look.slang", "Leaf", dry=.42, green="#66702a", pale="#8d8a40"))


# ------------------------------------------------------------------------------------------------ an avocado
def avocado(spot, way, begin, end):
    R = turned(way)
    a, b = np.meshgrid(np.linspace(0, TAU, 160, endpoint=False), np.linspace(0, np.pi, 130))
    r = 1.20 * np.sin(b) * (1 - .30 * np.cos(b) - .06 * np.cos(2 * b)) * (1 + .012 * np.cos(3 * a + 1))
    p = np.stack([r * np.cos(a), r * np.sin(a), 1.66 * np.cos(b)], -1)[::-1].reshape(-1, 3) @ R.T
    middle = np.array([*spot, -p[:, 2].min() - .004])
    put((p + middle, lattice(130, 160)), P.ShaderMaterial("look.slang", "Avocado", ripe=ripens(begin, end), middle=tuple(middle), turn=R.T.tolist()))
    put(tube(np.array([(0, 0, 1.60), (0, 0, 1.66), (0, 0, 1.74)]) @ R.T + middle, (.15, .15, .12), 16),
        P.ShaderMaterial("look.slang", "Leaf", dry=.6, green="#5a4a22", pale="#80602f"))


avocado((4.75, 1.75), (-.72, .10, .34), 3.0, 5.8)


# ------------------------------------------------------------------------------------------------ the strawberry
BERRY, SIZE = np.array([1.75, -2.75]), .70


OUTLINE = through([(0, .74), (.26, .84), (.58, .86), (.86, .66), (.98, .32), (.93, -.10), (.77, -.55), (.54, -.96), (.28, -1.25), (0, -1.36)], 400)


def berry_shape(a, b):
    """The skin at angles round the axis and, from the stalk (0) to the tip (1), without its dimples."""
    k = np.clip(np.asarray(b, float), 0, 1) * (len(OUTLINE) - 1)
    r, z = (np.interp(k, np.arange(len(OUTLINE)), OUTLINE[:, i]) for i in (0, 1))
    r = r * (1 + .035 * np.cos(2 * a + .6) + .035 * np.cos(3 * a + 1.3) * np.clip(1.2 * b, 0, 1))
    return np.stack([r * np.cos(a) + .07 * b**2, r * np.sin(a) - .04 * b**2, z], -1)


def berry_normal(a, b):
    e = 2e-3
    b = np.clip(b, .004, .996)
    return unit(np.cross(berry_shape(a, b + e) - berry_shape(a, b - e), berry_shape(a + e, b) - berry_shape(a - e, b)))


def strawberry():
    R = turned((.84, -.24, .46), .5)
    # The seeds: a spiral, as many to each bit of skin.
    fine = np.linspace(0, 1, 2000)
    r, z = np.interp(fine, np.linspace(0, 1, len(OUTLINE)), OUTLINE[:, 0]), np.interp(fine, np.linspace(0, 1, len(OUTLINE)), OUTLINE[:, 1])
    skin = np.r_[0, np.cumsum(.5 * (r[1:] + r[:-1]) * np.hypot(np.diff(r), np.diff(z)))]
    count = 300
    i = np.arange(count) + .5
    b, a = np.interp(i / count * skin[-1], skin, fine), i * math.pi * (3 - math.sqrt(5))
    keep = b > .27
    a, b = (a + .05 * rng.normal(size=count))[keep] % TAU, np.clip(b + .004 * rng.normal(size=count), 0, .995)[keep]
    seat, normal = berry_shape(a, b), berry_normal(a, b)
    along = unit(berry_shape(a, np.minimum(b + .002, 1)) - berry_shape(a, b - .002))
    A, B = np.meshgrid(np.linspace(0, TAU, 460, endpoint=False), np.linspace(0, 1, 330))
    p, n = berry_shape(A, B).reshape(-1, 3), berry_normal(A, B).reshape(-1, 3)
    d = ((p[:, None].astype(np.float32) - seat[None].astype(np.float32)) ** 2).sum(-1)
    pit = np.exp(-d / .074**2).sum(1)
    p = p + (.022 - .060 * pit)[:, None] * n
    p = p.reshape(330, 460, 3)[::-1].reshape(-1, 3)
    skin_uv = np.stack([pit, B.reshape(-1)], 1).reshape(330, 460, 2)[::-1].reshape(-1, 2)
    seeds = []
    u, v = np.meshgrid(np.linspace(0, TAU, 12, endpoint=False), np.linspace(0, np.pi, 9))
    drop = np.stack([.021 * np.sin(v) * np.cos(u) * (1 + .35 * np.cos(v)), .015 * np.sin(v) * np.sin(u), .034 * np.cos(v)], -1)[::-1].reshape(-1, 3)
    for at, m, w in zip(seat, normal, along):
        seeds.append((drop @ np.column_stack([np.cross(m, w), m, w]).T + at - .036 * m, lattice(9, 12)))
    green, sepals = [], []
    for ring, (n, long, lift, first) in enumerate(((8, 1.02, .10, 0), (7, .84, .40, .42))):
        for j in range(n):
            s = np.linspace(0, 1, 26)
            size = long * (1 + .13 * math.sin(4 * j + ring))
            way = first + TAU * j / n + .12 * math.sin(3 * j)
            q = .04 + size * s * (1 - .16 * s)
            top = np.interp(q, OUTLINE[:140, 0], OUTLINE[:140, 1])
            z = top + .05 + lift * s + (.17 + .15 * math.sin(5 * j + 2 * ring + 1)) * s**2.6
            bend = way + .24 * math.sin(6 * j + ring) * s**2
            line = np.stack([q * np.cos(bend), q * np.sin(bend), z], 1)
            sepals.append((strip(line, .205 * np.sin(np.pi * np.clip(s * .80 + .20, 0, 1)) ** .85 * (1 - .15 * s), (math.sin(way), -math.cos(way), 0), fold=.32, across=9), way, line[0]))
    s = np.linspace(0, 1, 40)
    green.append(tube(through([(0, 0, .70), (.02, 0, 1.0), (.10, .03, 1.35), (.28, .08, 1.70)], 40), .058 + .03 * np.exp(-(s / .2) ** 2) + .012 * smooth(s, .9, 1), 12))
    low = min((p @ R.T)[:, 2].min(), min((shape[0] @ R.T)[:, 2].min() for shape, *_ in sepals) + .12) * SIZE
    middle = np.array([*BERRY, -low - .004])
    world = lambda shape: (shape[0] * SIZE @ R.T + middle, *shape[1:])  # noqa: E731
    skin = P.ShaderMaterial("look.slang", "Strawberry", age=over(smooth(week(clock), week(2.5), week(7))), sun=over(.75 * LUX[:, None] * colour),
                            toward=over(TOWARD), middle=tuple(middle), turn=R.T.tolist(), values={"size": SIZE})
    put(world((p, lattice(330, 460), skin_uv)), skin, crease=80)
    put(world(join(*seeds)), P.ShaderMaterial("look.slang", "Seed", green="#b8a045"))
    leaf = P.ShaderMaterial("look.slang", "Leaf", dry=over(.46 * smooth(week(clock), week(3), week(7.5))), green="#4c7a26", pale="#93b356")
    put(world(join(*green)), leaf, double=True)
    for j, (shape, way, root) in enumerate(sepals):
        put(world(shape), leaf, double=True, nod=leaf_nod(j, middle + R @ root * SIZE, R, way, 7))
    return middle


berry = strawberry()

# ------------------------------------------------------------------------------------------------ the kitchen
scene.add(P.Box(60, 40, .4, material=P.ShaderMaterial("look.slang", "Wood", plank=3.1)).shift((0, -8, -.2)))
WALL = 7.2
scene.add(P.Box(60, .4, 24, material=P.ShaderMaterial("look.slang", "Tiles", side=2.35, glaze="#4f7a78", deep="#33585b", grout="#8b8f86")).shift((0, WALL + .2, 12)))

WINDOW, SILL, LINTEL, NEAR, FAR = -11.0, 1.3, 10.4, -9.4, 6.4
frame = dict(color="#e9e4da", roughness=.5)


def beam(y0, y1, z0, z1, deep=.3):
    scene.add(P.Box(deep, y1 - y0, z1 - z0, **frame).move_to((WINDOW, (y0 + y1) / 2, (z0 + z1) / 2)))


beam(-40, NEAR, 0, 24), beam(FAR, WALL + .4, 0, 24), beam(NEAR, FAR, 0, SILL), beam(NEAR, FAR, LINTEL, 24)
for y in np.linspace(NEAR, FAR, 5)[1:-1]:
    beam(y - .11, y + .11, SILL, LINTEL, .2)
beam(NEAR, FAR, 5.7, 5.9, .2)

# ------------------------------------------------------------------------------------------------ light
sun = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.022)
tilt, turn = .5 * (math.pi / 2 - elevation), .5 * (azimuth + math.pi / 2)
sun.rotation = over(np.stack([np.cos(turn) * np.sin(tilt), np.sin(turn) * np.sin(tilt), np.sin(turn) * np.cos(tilt), np.cos(turn) * np.cos(tilt)], 1))
sun.color, sun.illuminance = over(colour), over(17 * LUX)

sky = Light(kind="rectangle", size=(FAR - NEAR, LINTEL - SILL), key="window", casts_shadows=True)
sky.translation = (WINDOW + .3, (NEAR + FAR) / 2, (SILL + LINTEL) / 2)
sky.aim((0, 0, .8), illuminance=1.0)
bright = float(np.asarray(sky.power)[0]) if not isinstance(sky.power, float) else sky.power
h = week(clock) % 1
day = smooth(h, -.06, .12) * (1 - smooth(h, DAY - .12, DAY + .06)) + smooth(h, .95, 1.06)
sky.power = over(bright * (.60 + .90 * day))
sky.color = over(np.array([.30, .50, 1.0]) * (1 - day[:, None]) + np.array([.80, .90, 1.0]) * day[:, None])

fill = Light(kind="fill", key="fill")
round_about = Light(kind="environment", key="round about")
round_about.color, round_about.illuminance = (.45, .62, 1.0), over(.30 - .16 * day)
for lamp in (sun, sky, fill, round_about):
    scene.add(P.Mobject(lamp))

# ------------------------------------------------------------------------------------------------ the branch before the window
def branch():
    leaves = []
    for k in range(46):
        at = np.array([-13.5 - 1.5 * rng.random(), -6.5 + 7.5 * rng.random() ** .8, 7.6 + 6.4 * rng.random() ** 1.1])
        way, long = unit((.3 * rng.normal(), rng.normal(), -.7 + .5 * rng.normal())), 1.0 + .7 * rng.random()
        s = np.linspace(0, 1, 9)
        line = at + np.outer(s * long, way) + np.outer(-.25 * s**2, (0, 0, 1))
        leaves.append(strip(line, .27 * long * np.sin(np.pi * np.clip(.94 * s + .06, 0, 1)) ** .8, np.cross(way, (1, .4 * rng.normal(), .4)), across=5))
    p, f, _ = join(*leaves)
    m = P.Mesh(p, f, normals="smooth", color="#41602a", double_sided=True)
    gone = over(week(clock))
    m.rotate(.030 * X.sin(9 * gone + 1.7 * t) + .018 * X.sin(23 * gone + 2.9 * t), axis=P.RIGHT, about_point=(-14, -7, 14))
    scene.add(m)


branch()

# ------------------------------------------------------------------------------------------------ the camera
view = scene.camera
view.set(look_at=over(look), distance=over(distance), azimuth=over(round_), elevation=over(height), fov=FOV)
view.node.exposure = .35

# ------------------------------------------------------------------------------------------------ the lens
# The library's own lens acts on drawings alone, so this one is worked out here: how far off everything is, for 30 moments a
# second, as how wide a point there becomes; and a filter spreads the picture by it.
WIDE, TALL, ACROSS, RATE, MOST = 640, 360, 10, 30, .15  # MOST: the widest spread, a radius in units of the frame


def dense(points, triangles, step=.022):
    """Points all over a mesh, no further apart than `step`."""
    p = points[triangles]
    long = np.linalg.norm(p - np.roll(p, 1, 1), axis=2).max(1)
    many, out = np.ceil(long / step).astype(int).clip(1, 12), [points]
    for n in np.unique(many):
        i, j = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
        a = np.concatenate([np.stack([i, j], -1)[i + j < n] + 1 / 3, np.stack([i, j], -1)[i + j < n - 1] + 2 / 3]) / n
        q = p[many == n]
        out.append((q[:, None, 0] + a[None, :, :1] * (q[:, None, 1] - q[:, None, 0]) + a[None, :, 1:] * (q[:, None, 2] - q[:, None, 0])).reshape(-1, 3))
    return np.vstack(out)


@P.cached
def spread(still, turning, whose, pivots, axles, angles, eye, axes, focus, opening, wall):
    count, W, H = len(eye), 2 * WIDE, 2 * TALL
    sheet = np.full((math.ceil(math.ceil(count / 3) / ACROSS) * TALL, ACROSS * WIDE, 3), 128, np.uint8)
    f = H / 2 / math.tan(FOV / 2)
    px, py = np.meshgrid(np.arange(W) + .5 - W / 2, H / 2 - np.arange(H) - .5)
    arm, axle = turning - pivots[whose], axles[whose]
    along, aside = (arm * axle).sum(1)[:, None] * axle, np.cross(axle, arm)
    for k in range(count):
        back, right, up = axes[k].astype(np.float32)
        ray_y, ray_z = (px * right[1] + py * up[1]) / f - back[1], (px * right[2] + py * up[2]) / f - back[2]  # of depth 1
        with np.errstate(all="ignore"):
            floor, far = -eye[k][2] / ray_z, (wall - eye[k][1]) / ray_y
        z = np.where(far > 0, far, 1e3)
        z = np.where((floor > 0) & (floor < z), floor, z)
        c, s = np.cos(angles[k])[whose][:, None], np.sin(angles[k])[whose][:, None]
        q = np.vstack([still, pivots[whose] + along + c * (arm - along) + s * aside]).astype(np.float32) - eye[k].astype(np.float32)
        deep = -(q @ back)
        x, y = np.floor(q @ right / deep * f + W / 2).astype(int), np.floor(H / 2 - q @ up / deep * f).astype(int)
        seen = (x >= 0) & (x < W) & (y >= 0) & (y < H) & (deep > .1)
        near = np.full(W * H, 1e3, np.float32)
        at, d = y[seen] * W + x[seen], deep[seen]
        order = np.argsort(-d)
        near[at[order]] = d[order]
        near = near.reshape(H, W)
        for pick, reach in ((np.minimum, 2), (np.maximum, 1)):  # what lies between the points, and an edge's own width
            for axis in (0, 1):
                near = functools.reduce(pick, (np.roll(near, i, axis) for i in range(-reach, reach + 1)))
        z = np.minimum(z, near)
        c = np.clip(opening[k] * (z - focus[k]) / z / MOST, -1, 1).reshape(TALL, 2, WIDE, 2).mean((1, 3)) * .5 + .5
        tile, channel = divmod(k, 3)
        i, j = divmod(tile, ACROSS)
        sheet[i * TALL:(i + 1) * TALL, j * WIDE:(j + 1) * WIDE, channel] = np.rint(255 * c)
    return sheet


ahead = lambda p: ((eye - np.asarray(p)) * back).sum(1)  # noqa: E731
rack = smooth(clock, 4.6, 6.6)
focus = (1 - rack) * ahead((-.4, -.9, .9)) + rack * ahead(berry + np.array([-.25, -.55, .1]))
opening = .09 + .14 * rack
step = slice(None, None, 120 // RATE)
turning = [dense(p, f) for p, f, *_ in movers]
sheet = spread(np.vstack([dense(p, f) for p, f in solids]).astype(np.float32), np.vstack(turning), np.repeat(np.arange(len(movers)), [len(p) for p in turning]),
               np.array([m[2] for m in movers]), np.array([m[3] for m in movers]), np.stack([m[4][step] for m in movers], 1),
               eye[step], np.stack([back, right, up], 1)[step], focus[step], opening[step], WALL)
# In the still seconds at both ends dust hangs in the light.
dust = LUX * (.55 - .55 * smooth(clock, .7, 1.4) + smooth(clock, 5.7, 7.0))
lens = P.ShaderEffect("lens.slang", "Lens", reach=MOST, spread=sheet, near=P.ShaderSampler(), moment=t * RATE, most=MOST, across=ACROSS,
                      rows=sheet.shape[0] // TALL, last=len(eye[step]) - 1, eye=over(eye), rightward=over(right), upward=over(up), backward=over(back),
                      focus=over(focus), opening=over(opening), scale_=4 / math.tan(FOV / 2), dust=over(dust), drift=t)
finish = P.ShaderEffect("lens.slang", "Finish", radius=1.1, amount=.10, vignette=over(.30 + .16 * rack), middle=over(np.outer(rack, (2.0, -1.2))))
view.add_effects(lens, finish)

scene.wait(LENGTH)
P.run(scene)
