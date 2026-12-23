"""The land of the diorama: a height field cut by a river, a road and the sea, and what is cut from it.

Units are arbitrary: the block is 10 by 10, its base at FLOOR and the sea at SEA.
"""

import math

import numpy as np
from solid import lattice

HALF, FLOOR, SEA, LAKE = 5.0, -1.75, 0.30, 1.30
GRID = 250
_LATTICE = np.random.default_rng(3).random((256, 256))


# ---------------------------------------------------------------- noise
def noise(x, y):
    """Smooth random heights in [0, 1], one per unit square."""
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    u, v = x - i, y - j
    u, v = u * u * u * (u * (u * 6 - 15) + 10), v * v * v * (v * (v * 6 - 15) + 10)
    at = lambda a, b: _LATTICE[a & 255, b & 255]  # noqa: E731
    return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v


def _octaves(f, x, y, count, dx, dy):
    return sum(0.5**k * f(noise(x * 2**k + dx * k, y * 2**k + dy * k)) for k in range(count)) / sum(0.5**k for k in range(count))


def hills(x, y, count=5):
    return _octaves(lambda n: n, x, y, count, 17.3, 5.1)


def ridges(x, y):
    return _octaves(lambda n: 1 - np.abs(2 * n - 1), x, y, 5, 9.7, 31.0)


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


# ---------------------------------------------------------------- the river and the road
def curve(points, count=140):
    """A smooth line through the points (Catmull-Rom)."""
    p = np.vstack([2 * points[0] - points[1], points, 2 * points[-1] - points[-2]])
    out = []
    for i in range(1, len(p) - 2):
        a, b, c, d = p[i - 1:i + 3]
        t = np.linspace(0, 1, count // (len(p) - 3), endpoint=False)[:, None]
        out.append(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t**2 + (3 * b - a - 3 * c + d) * t**3))
    return np.vstack([*out, p[-2:-1]])


RIVER = curve(np.array([(1.55, 1.35), (1.25, 0.85), (0.78, 0.35), (0.62, -0.25), (0.95, -0.85), (1.55, -1.35), (2.25, -1.85), (3.1, -2.6), (3.8, -3.2)]))
ROAD = curve(np.array([(-5.2, -3.35), (-4.2, -3.2), (-3.2, -2.75), (-2.3, -2.55), (-1.3, -2.7), (-0.4, -2.35), (0.35, -1.5), (1.1, -0.72),
                       (2.0, -0.10), (3.0, 0.22), (4.1, 0.78), (5.2, 1.15)]))


def distance(line, x, y):
    """How far a point is from a line of points, and how far along it, in [0, 1], the nearest place is."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    a, d = line[:-1], np.diff(line, axis=0)
    d2, far, along = (d * d).sum(1), [], []
    for i in range(0, x.size, 4096):  # every point against every piece, some thousands at a time
        px, py = x.reshape(-1, 1)[i:i + 4096] - a[:, 0], y.reshape(-1, 1)[i:i + 4096] - a[:, 1]
        t = ((px * d[:, 0] + py * d[:, 1]) / d2).clip(0, 1)
        q = (px - t * d[:, 0]) ** 2 + (py - t * d[:, 1]) ** 2
        k = q.argmin(1)
        row = np.arange(len(k))
        far.append(np.sqrt(q[row, k]))
        along.append((k + t[row, k]) / len(d))
    return np.concatenate(far).reshape(x.shape), np.concatenate(along).reshape(x.shape)


def river_level(t):
    return np.interp(t, [0, 0.10, 0.22, 1], [LAKE - 0.62, 0.72, 0.56, SEA])


def river_width(t):
    return 0.17 + 0.16 * t


# ---------------------------------------------------------------- the height field
def lakeward(x, y):
    """1 on the ellipse through the reservoir's shore, 0 at its centre."""
    return np.hypot((x - 1.75) / 1.25, y - 2.45)


def seaward(x, y):
    """Grows from the coast into the sea."""
    return (x - 1.9) * 0.62 - (y + 1.75) * 0.80


def ground(x, y):
    """The land before the river and the road cut it."""
    h = 0.60 + 0.52 * (hills(x * 0.55 + 3, y * 0.55, 4) - 0.5)
    for cx, cy, r, top in ((-2.65, 2.75, 2.35, 3.55), (-0.55, 3.75, 1.7, 2.15), (-4.3, 1.2, 1.5, 1.35), (4.0, 3.5, 1.9, 1.25)):
        d = np.hypot(x - cx, y - cy) / r
        h = h + top * np.exp(-(d**2) * 2.1) * (0.62 + 0.62 * ridges(x * 0.85 + cx, y * 0.85 + cy))
    village = np.exp(-(np.hypot((x + 2.6) / 2.3, (y + 2.6) / 1.7) ** 4))
    h = h * (1 - village) + 0.66 * village
    basin = step(1.5, 0.75, lakeward(x, y))
    h = h * (1 - basin) + (LAKE - 0.55) * basin
    rim = np.exp(-(((lakeward(x, y) - 1.52) / 0.28) ** 2))
    h = np.maximum(h, (LAKE + 0.16) * rim * step(0.9, 1.7, y + 0.3))
    sea = step(-0.55, 1.35, seaward(x, y) + 0.60 * (hills(x * 0.8, y * 0.8, 3) - 0.5))
    return h * (1 - sea) - 0.62 * sea


def height(x, y):
    x, y = np.asarray(x, float), np.asarray(y, float)
    whole = h = ground(x, y)
    d, t = distance(RIVER, x, y)
    bed, w = river_level(t) - 0.16, river_width(t)
    k = step(w * 2.3, w * 0.75, d)
    h = np.where(h > bed, h * (1 - k) + bed * k, h)
    d, _ = distance(ROAD, x, y)
    k = step(0.42, 0.17, d) * step(0.34, 0.52, h)
    return h * (1 - k) + np.maximum(whole * 0.35 + 0.429, 0.60) * k


# ---------------------------------------------------------------- the block, as meshes
def _square(n=GRID, corner=0.55):
    """A grid pressed into a square with round corners."""
    u = np.linspace(-HALF, HALF, n)
    x, y = np.meshgrid(u, u, indexing="ij")
    c = HALF - corner
    dx, dy = np.maximum(np.abs(x) - c, 0), np.maximum(np.abs(y) - c, 0)
    k = np.maximum(dx, dy) / np.maximum(np.hypot(dx, dy), 1e-9)
    return np.sign(x) * (np.minimum(np.abs(x), c) + dx * k), np.sign(y) * (np.minimum(np.abs(y), c) + dy * k)


X, Y = _square()
Z = height(X, Y)
_CELLS = lattice(GRID, GRID, closed=False)[:, ::-1]  # facing up


def zones():
    """The surface of the land cut into five colours along smooth lines: {name: shape}. Its normals
    are the land's own slope, so that no line of light runs along a border between two colours."""
    gx, gy = np.gradient(Z, X[:, GRID // 2], axis=0), np.gradient(Z, Y[GRID // 2], axis=1)
    slope, n = np.hypot(gx, gy), hills(X * 1.7, Y * 1.7, 4)
    fields = {  # each is positive where its colour lies; an earlier one covers a later one
        "snow": np.minimum(Z - (2.62 + 1.3 * (n - 0.5)), (3.0 - slope) * 0.6),
        "rock": np.minimum(np.maximum(Z - (1.72 + 0.9 * (n - 0.5)), (slope - 1.22) * 0.5), Z - SEA - 0.22),
        "sand": np.maximum(np.minimum(SEA + 0.13 + 0.10 * (n - 0.5) - Z, (seaward(X, Y) + 1.1) * 0.3),
                           np.minimum(LAKE + 0.055 - Z, (1.47 - lakeward(X, Y)) * 0.3)),
        "meadow": n + 0.08 * np.sin(X * 1.3 + Y) - 0.55}
    corners = np.stack([X, Y, Z, -gx, -gy, np.ones_like(Z), *fields.values()], -1).reshape(-1, 6 + len(fields))
    rest, out = corners[_CELLS], {}
    for k, name in enumerate(fields):
        inside, rest = _cut(rest, 6 + k)
        out[name] = _welded(inside)
    out["grass"] = _welded(rest)
    return out


def _cut(t, k):
    """Triangles cut where the k-th value of their corners is zero: those above, those below."""
    f = t[:, :, k] > 0
    above, below = [t[f.sum(1) == 3]], [t[f.sum(1) == 0]]
    for one, two, alone in ((above, below, f), (below, above, ~f)):
        q, lone = t[alone.sum(1) == 1], alone[alone.sum(1) == 1].argmax(1)
        r = np.arange(len(q))
        a, b, c = (q[r, (lone + i) % 3] for i in range(3))
        ab = a + (b - a) * (a[:, k] / (a[:, k] - b[:, k]))[:, None]
        ac = a + (c - a) * (a[:, k] / (a[:, k] - c[:, k]))[:, None]
        one.append(np.stack([a, ab, ac], 1))
        two += [np.stack([ab, b, c], 1), np.stack([ab, c, ac], 1)]
    return np.concatenate(above), np.concatenate(below)


def _welded(t):
    """Triangles of loose corners as points and indices, corners within 10 micro-units as one."""
    p, normals = t[:, :, :3].reshape(-1, 3), t[:, :, 3:6].reshape(-1, 3)
    grid = np.round((p + 8) * 1e5).astype(np.int64)
    _, first, index = np.unique(grid @ np.array([1 << 42, 1 << 21, 1]), return_index=True, return_inverse=True)
    f = index.reshape(-1, 3)
    return p[first], f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 0] != f[:, 2])], normals[first]


RIM = np.concatenate([np.stack(np.broadcast_arrays(*ij), 1) for ij in (
    (np.arange(GRID), 0), (GRID - 1, np.arange(1, GRID)), (np.arange(GRID - 2, -1, -1), GRID - 1), (0, np.arange(GRID - 2, 0, -1)))])
EDGE = np.stack([a[tuple(RIM.T)] for a in (X, Y, Z)], 1)  # the block's outline, counter-clockwise


def strata():
    """The four cut faces, in layers from the turf down to the bedrock: {name: shape}."""
    m, top = len(EDGE), EDGE[:, 2]
    s = np.arange(m) * (8 * HALF / m)
    fade = np.minimum(1, np.minimum(s, 8 * HALF - s) / HALF)
    wave = lambda k, a: a * (noise(s * 0.9 + 40 * k, s * 0 + k * 3.3) - 0.5) * 2 * fade  # noqa: E731
    levels = [top, top - 0.085 - np.abs(wave(1, 0.03)), np.minimum(top - 0.2, -0.18 + wave(2, 0.16) + 0.45 * np.maximum(top - 0.8, 0)),
              np.minimum(top - 0.28, -0.72 + wave(3, 0.12)), np.minimum(top - 0.36, -1.12 + wave(4, 0.10)), np.full(m, FLOOR)]
    along = np.roll(EDGE, -1, 0) - np.roll(EDGE, 1, 0)
    outwards = np.tile(np.column_stack([along[:, 1], -along[:, 0], np.zeros(m)]), (2, 1))
    out = {}
    for name, a, b in zip(("grass", "soil", "clay", "aquifer", "bedrock"), levels, levels[1:]):
        out[name] = np.vstack([np.column_stack([EDGE[:, :2], b]), np.column_stack([EDGE[:, :2], a])]), lattice(2, m), outwards
    return out


def water(mask, level):
    """A closed body of water: flat on top, the land below it, and cut faces at the block's sides."""
    wet = (mask[:-1, :-1] | mask[1:, :-1] | mask[1:, 1:] | mask[:-1, 1:]).reshape(-1)
    t = _CELLS[np.repeat(wet, 2)]
    used, index = np.unique(t, return_inverse=True)
    t, k = index.reshape(-1, 3), len(used)
    xy = np.column_stack([X.reshape(-1)[used], Y.reshape(-1)[used]])
    xy[np.abs(xy).max(1) > HALF - 0.56] *= 1.0015  # just outside the cut face
    bottom = np.minimum(Z.reshape(-1)[used] - 0.012, level - 0.02)
    a, b = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]).T
    shore = ~np.isin(a * k + b, b * k + a)
    a, b = a[shore], b[shore]
    sides = np.vstack([np.stack([b, a, a + k], 1), np.stack([b, a + k, b + k], 1)])
    return np.vstack([np.column_stack([xy, np.full(k, level)]), np.column_stack([xy, bottom])]), np.vstack([t, t[:, ::-1] + k, sides])


def ribbon(line, width, level):
    """A strip along a line; `level(points)` is its height, for an array of rows of seven points."""
    d = np.gradient(line, axis=0)
    side = np.stack([-d[:, 1], d[:, 0]], 1) / np.linalg.norm(d, axis=1)[:, None]
    across = np.linspace(1, -1, 7)[None, :, None] * np.broadcast_to(width, len(line))[:, None, None] / 2
    p = line[:, None] + side[:, None] * across
    p = p[(np.abs(line) <= HALF + 1e-3).all(1)]
    return np.dstack([p, level(p)]).reshape(-1, 3), lattice(len(p), 7, closed=False)
