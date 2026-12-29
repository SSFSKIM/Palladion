"""The meshes of the ready-made solids: points, triangles and exact normals, by numpy alone (C5).

Each is `(points n x 3, triangles m x 3, normals n x 3)`, counter-clockwise seen from outside, about the
origin and along z. Most are of unit size and drawn stretched by their node, so that solids that differ in
size alone share one mesh. Normals are the formula's own, so a round side is shaded round however few sides
it has, and a flat face flat up to its edge."""

from __future__ import annotations

import functools
import math

import numpy as np

TAU = 2 * math.pi

# How many sides a round thing has: few numbers, so that like solids share a mesh.
SIDES = (24, 32, 48, 64, 96, 128, 192, 256, 384, 512)
LIVE_SIDES = 128  # of a round thing whose size is not known when it is made
PICTURE = 2160  # pixels, the height of a 4K picture
PIXELS_PER_UNIT = PICTURE / 8  # in one eight units high; what is seen from nearer is made again (`roundness.py`)
OUTLINE_ERROR = 0.1  # pixels between the polygon's side and the circle


def sides_for(radius: float, pixels: float = PIXELS_PER_UNIT) -> int:
    """The fewest sides whose outline, a circle of `radius` where a unit takes so many `pixels`, is nowhere further than
    OUTLINE_ERROR from the circle: a side of `n` misses it by r (1 - cos(pi/n))."""
    r = abs(radius) * pixels
    need = math.pi / math.acos(1 - OUTLINE_ERROR / r) if r > OUTLINE_ERROR else 0
    return next((n for n in SIDES if n >= need), SIDES[-1])


class Shape(tuple):
    """`(points, triangles, normals)`, kept and shared, so never written to; `mesh` is it as the core takes it. `uvs`: u and
    v for each point, where the shape has a place for an image; `closes`: whether u and v come round to where they began;
    `body`: whether it bounds a body."""

    def __new__(cls, points, triangles, normals, uvs=None, closes=(False, False), body=True):
        self = super().__new__(cls, (points, triangles, normals))
        self.body = body
        self.closes = closes
        self.uvs = None if uvs is None else np.ascontiguousarray(uvs, np.float64).reshape(-1)
        if uvs is not None:
            assert len(self.uvs) == 2 * len(points)
            self.uvs.flags.writeable = False
        self.mesh = (np.ascontiguousarray(points, np.float64).reshape(-1), triangles.astype(np.uint32).reshape(-1),
                     np.ascontiguousarray(normals, np.float64).reshape(-1))
        for a in (*self, *self.mesh):
            a.flags.writeable = False
        return self


def _ring(n: int) -> tuple[np.ndarray, np.ndarray]:
    """The cosines and sines of `n` even angles, exact at the quarter turns, the first given again at the end."""
    k = np.arange(n + 1)
    c, s = np.cos(TAU * k / n), np.sin(TAU * k / n)
    for a in (c, s):
        a[np.abs(a) < 1e-15] = 0.0
    c[-1], s[-1] = c[0], s[0]
    return c, s


def lattice(rows: int, columns: int) -> np.ndarray:
    """The triangles of a sheet of `rows` x `columns` points, whose outside is on the right of a row's direction as
    the next row lies above it."""
    i, j = (a.ravel() for a in np.meshgrid(np.arange(rows - 1), np.arange(columns - 1), indexing="ij"))
    a, b = i * columns + j, i * columns + j + 1
    return np.stack([a, b, b + columns, a, b + columns, a + columns], -1).reshape(-1, 3)


def join(*shapes):
    first = np.cumsum([0] + [len(p) for p, _, _ in shapes])
    return (np.vstack([p for p, _, _ in shapes]), np.vstack([t + k for (_, t, _), k in zip(shapes, first)]),
            np.vstack([n for _, _, n in shapes]))


def _solid_triangles(points: np.ndarray, triangles: np.ndarray) -> np.ndarray:
    """Without those of no area, as at a pole."""
    a, b, c = (points[triangles[:, k]] for k in range(3))
    cross = np.cross(b - a, c - a)
    size = np.ptp(points, 0).max()
    return triangles[(cross * cross).sum(1) > (1e-14 * size * size) ** 2]


def turned(profile, normals, n: int, *, cos_sin=None):
    """The (radius, height) rows of `profile`, bottom up along the outside, turned round z, with the normal of each row
    as (outwards, up). A corner is two rows at one place."""
    r, z = np.asarray(profile, float).T
    out, up = np.asarray(normals, float).T
    c, s = _ring(n) if cos_sin is None else cos_sin
    points = np.stack([np.outer(r, c), np.outer(r, s), np.repeat(z[:, None], len(c), 1)], -1).reshape(-1, 3)
    normal = np.stack([np.outer(out, c), np.outer(out, s), np.repeat(up[:, None], len(c), 1)], -1).reshape(-1, 3)
    return points, _solid_triangles(points, lattice(len(r), len(c))), normal


def _wrapped(rows, n: int) -> np.ndarray:
    """The u and v of `turned` rows: u once round, and v the row's number; or, of a flat end, whose row is `(share of its
    radius, 1 or -1 for up or down)`, a round piece out of the image, upright as it is seen from outside."""
    u, (c, s) = np.arange(n + 1) / n, _ring(n)
    return np.vstack([np.column_stack([0.5 + row[1] * row[0] * c / 2, 0.5 + row[0] * s / 2]) if isinstance(row, tuple)
                      else np.column_stack([u, np.full(n + 1, row)]) for row in rows])


@functools.lru_cache(64)
def sphere(n: int):
    """Of radius 1."""
    a = np.arange(n // 2 + 1) * TAU / n - math.pi / 2
    rows = np.column_stack([np.cos(a), np.sin(a)])
    rows[0], rows[-1] = (0, -1), (0, 1)
    if n % 4 == 0:
        rows[n // 4] = 1, 0
    return Shape(*turned(rows, rows, n), _wrapped(np.arange(n // 2 + 1) * 2 / n, n), (True, False))


@functools.lru_cache(64)
def cylinder(n: int):
    """Of radius 1 and height 1."""
    return Shape(*turned([(0, -.5), (1, -.5), (1, -.5), (1, .5), (1, .5), (0, .5)],
                           [(0, -1), (0, -1), (1, 0), (1, 0), (0, 1), (0, 1)], n),
                 _wrapped([(0, -1), (1, -1), 0, 1, (1, 1), (0, 1)], n), (True, False))


@functools.lru_cache(64)
def cone(n: int, base: bool = True):
    """Of base radius 1 and height 1, its tip up. Along the side every point has the normal of the side at that angle,
    the tip too: it is a point for each side, whose normal lies between the side's two."""
    c, s = _ring(n)
    half = (np.arange(n) + 0.5) * TAU / n
    k = math.sqrt(0.5)
    rim = np.column_stack([c, s, np.full(n + 1, -.5)])
    points = np.vstack([rim, np.tile((0., 0., .5), (n, 1))])
    normals = np.vstack([np.column_stack([c * k, s * k, np.full(n + 1, k)]),
                         np.column_stack([np.cos(half) * k, np.sin(half) * k, np.full(n, k)])])
    j = np.arange(n)
    shape = points, np.stack([j, j + 1, n + 1 + j], 1), normals
    uvs = np.vstack([_wrapped([0], n), np.column_stack([(j + 0.5) / n, np.ones(n)])])
    if base:
        shape = join(shape, turned([(0, -.5), (1, -.5)], [(0, -1), (0, -1)], n))
        uvs = np.vstack([uvs, _wrapped([(0, -1), (1, -1)], n)])
    return Shape(*shape, uvs, (True, False), base)


@functools.lru_cache(64)
def standing(make, n: int):
    """A cylinder's or a cone's mesh whose middle, here its foot, is the origin: a line drawn on from its start."""
    shape = make(n)
    points, triangles, normals = shape
    points = points + (0.0, 0.0, 0.5)
    # u along it and v once round, as on a tube through points (tubes.py): `turned` gives each row its angles in order.
    round_ = np.concatenate([np.arange(n + 1) / n, (np.arange(n) + 0.5) / n, *[np.arange(n + 1) / n] * 2]) if make is cone else np.tile(np.arange(n + 1) / n, len(points) // (n + 1))
    return Shape(points, triangles, normals, np.column_stack([points[:, 2], 1 - round_]), (False, True), shape.body)


@functools.lru_cache(64)
def rings(places: tuple, radius: float, height: float, n: int):
    """Flat round marks along z, each about its place."""
    one = cylinder(n)
    return Shape(*join(*((one[0] * (radius, radius, height) + (0.0, 0.0, z), one[1], one[2]) for z in places)))


@functools.lru_cache(64)
def torus(n: int, m: int, ratio: float):
    """Its ring of radius 1, its tube of radius `ratio`."""
    c, s = _ring(m)
    return Shape(*turned(np.column_stack([1 + ratio * c, ratio * s]), np.column_stack([c, s]), n),
                 _wrapped(np.arange(m + 1) / m, n), (True, True))


@functools.lru_cache(1)
def box():
    """Of side 1. Each face has the whole image, upright: its top is up, and away from the front (-y) on the two that lie."""
    points, triangles, normals, uvs = [], [], [], []
    for axis in range(3):
        for sign in (-1, 1):
            u, v = np.eye(3)[(axis + 1) % 3], np.eye(3)[(axis + 2) % 3]
            out = sign * np.eye(3)[axis]
            first = len(points)
            points += [out / 2 + a * u / 2 + b * v / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            normals += [out] * 4
            up = np.array([0, 1, 0]) if axis == 2 else np.array([0, 0, 1])
            right = np.cross(up, out)
            uvs += [(p @ right + 0.5, p @ up + 0.5) for p in points[first:]]
            triangles += [(first + a, first + b, first + c) if sign > 0 else (first + a, first + c, first + b)
                          for a, b, c in ((0, 1, 2), (0, 2, 3))]
    return Shape(np.array(points), np.array(triangles), np.array(normals), np.array(uvs))


@functools.lru_cache(64)
def rounded_box(x: float, y: float, z: float, bevel: float, steps: int):
    """A box whose edges and corners are rounded by `bevel`: a sphere pulled apart, its flat faces between."""
    a = np.concatenate([np.linspace(q, q + math.pi / 2, steps + 1) for q in np.arange(4) * math.pi / 2])
    a = np.append(a, a[0] + TAU)  # round to where it began
    sx = np.append(np.repeat([1, -1, -1, 1], steps + 1), 1)
    sy = np.append(np.repeat([1, 1, -1, -1], steps + 1), 1)
    b = np.concatenate([np.linspace(-math.pi / 2, 0, steps + 1), np.linspace(0, math.pi / 2, steps + 1)])
    sz = np.repeat([-1, 1], steps + 1)
    exact = lambda v: np.where(np.abs(v) < 1e-15, 0.0, v)  # noqa: E731
    ca, sa, cb, sb = exact(np.cos(a)), exact(np.sin(a)), exact(np.cos(b)), exact(np.sin(b))
    normals = np.stack([np.outer(cb, ca), np.outer(cb, sa), np.repeat(sb[:, None], len(a), 1)], -1)
    inner = np.stack(np.broadcast_arrays(sx * (x / 2 - bevel), sy * (y / 2 - bevel), sz[:, None] * (z / 2 - bevel)), -1)
    points = (inner + bevel * normals).reshape(-1, 3)
    # At the poles a whole row stands over the four corners of the flat face: two triangles close it.
    k = steps + 1
    lid = np.array([(0, k, 2 * k), (0, 2 * k, 3 * k)])
    top = (len(b) - 1) * len(a)
    triangles = np.vstack([lattice(len(b), len(a)), lid[:, ::-1], lid + top])
    return Shape(points, _solid_triangles(points, triangles), normals.reshape(-1, 3))


def _along(rows: np.ndarray, low: float = 0.0) -> np.ndarray:
    """How far along a profile each of its points is, from `low` to 1."""
    far = np.append(0.0, np.cumsum(np.linalg.norm(np.diff(rows, axis=0), axis=1)))
    return low + (1 - low) * far / far[-1]


@functools.lru_cache(64)
def rounded_cylinder(radius: float, height: float, bevel: float, n: int, steps: int):
    """A cylinder whose two rims are rounded by `bevel`. An image goes once round and from one flat end to the other, and is
    cut round for each end."""
    c, s = _arc(steps)
    flat, up = radius - bevel, height / 2 - bevel
    side = np.vstack([np.column_stack([flat + bevel * s, -up - bevel * c]), np.column_stack([flat + bevel * c, up + bevel * s])])
    facing = np.vstack([np.column_stack([s, -c]), np.column_stack([c, s])])
    h = height / 2
    if flat > 1e-9 * radius:
        rows, normals = [(0, -h), (flat, -h), *side, (flat, h), (0, h)], [(0, -1), (0, -1), *facing, (0, 1), (0, 1)]
        v = [(0, -1), (1, -1), *_along(side), (1, 1), (0, 1)]
    else:
        rows, normals, v = side, facing, list(_along(side))
    return Shape(*turned(rows, normals, n), _wrapped(v, n), (True, False))


def foot(radius: float, height: float, bevel: float) -> tuple[float, float]:
    """Of a cone whose foot is rounded by `bevel`: how far in from its rim the rounding begins, along the foot and along the
    side alike, and how far that turns, in radians."""
    lean = math.atan2(height, radius)
    return bevel / math.tan(lean / 2), math.pi - lean


@functools.lru_cache(64)
def rounded_cone(radius: float, height: float, bevel: float, n: int, steps: int):
    """A cone whose foot is rounded by `bevel` and whose tip is a tip."""
    away, turn = foot(radius, height, bevel)
    flat, h, long = radius - away, height / 2, math.hypot(radius, height)
    a = np.linspace(0, turn, max(2, math.ceil(steps * turn / (math.pi / 2))) + 1)
    c, s = np.cos(a), np.sin(a)
    out, up = np.array([height, radius]) / long
    c[-1], s[-1] = -up, out
    side = np.column_stack([flat + bevel * s, -h + bevel - bevel * c])
    rows, normals, v = side, np.column_stack([s, -c]), _along(np.vstack([side, (0, h)]))
    rims = [*v[:-1]]
    if flat > 1e-9 * radius:
        rows, normals = np.vstack([[(0, -h), (flat, -h)], rows]), np.vstack([[(0, -1), (0, -1)], normals])
        rims = [(0, -1), (1, -1), *rims]
    points, triangles, normal = turned(rows, normals, n)
    half, j, last = (np.arange(n) + 0.5) * TAU / n, np.arange(n), len(points) - (n + 1)  # a tip for each side, as `cone` has it
    tips = np.tile((0., 0., h), (n, 1)), np.column_stack([np.cos(half) * out, np.sin(half) * out, np.full(n, up)])
    return Shape(np.vstack([points, tips[0]]), np.vstack([triangles, np.stack([last + j, last + j + 1, len(points) + j], 1)]),
                 np.vstack([normal, tips[1]]), np.vstack([_wrapped(rims, n), np.column_stack([(j + 0.5) / n, np.ones(n)])]), (True, False))


def _arc(steps: int) -> tuple[np.ndarray, np.ndarray]:
    """Cosines and sines of a quarter turn in `steps`, its ends exact."""
    a = np.linspace(0, math.pi / 2, steps + 1)
    c, s = np.cos(a), np.sin(a)
    c[-1], s[0], c[0], s[-1] = 0, 0, 1, 1
    return c, s


def _fill(loops: list, what: str):
    from . import outlines

    found = outlines.triangles(loops)
    if not outlines.covers(loops, found):
        raise ValueError(f"{what} touches or crosses itself")
    return found


def _strip(columns: np.ndarray, rows: int, width: int) -> np.ndarray:
    """The triangles between pairs of columns (k x 2) of a sheet of `rows` x `width` points, outside on the right of the
    columns' order as the next row lies above."""
    i = (np.arange(rows - 1) * width)[:, None]
    a, b = (i + columns[:, 0]).ravel(), (i + columns[:, 1]).ravel()
    return np.stack([a, b, b + width, a, b + width, a + width], -1).reshape(-1, 3)


def extruded(pieces: list, height: float, bevel: float, steps: int) -> Shape:
    """`outlines.nested` pieces drawn up along z, from 0 to `height`, the edges of both ends rounded by `bevel`."""
    from . import outlines

    if bevel:
        c, s = _arc(steps)  # from the wall to the flat end
        rows = [*((bevel * (1 - a), bevel * (1 - b), a, -b) for a, b in zip(c[::-1], s[::-1])),
                *((bevel * (1 - a), height - bevel * (1 - b), a, b) for a, b in zip(c, s))]
    else:
        rows = [(0.0, 0.0, 1.0, 0.0), (0.0, height, 1.0, 0.0)]
    parts = []
    for piece in pieces:
        ways = [outlines.inwards(line) if bevel else None for line in piece]
        ends = [outlines.inset(line, bevel, way) if bevel else line.points for line, way in zip(piece, ways)]
        found = _fill(ends, "it")
        flat = np.vstack(ends)
        for z, up in ((0.0, -1.0), (height, 1.0)):
            parts.append((np.column_stack([flat, np.full(len(flat), z)]), found if up > 0 else found[:, ::-1],
                          np.tile((0.0, 0.0, up), (len(flat), 1))))
        for line, way in zip(piece, ways):
            smooth = line.smooth()
            out = lambda t: np.stack([t[:, 1], -t[:, 0]], 1)  # noqa: E731
            arrive, leave = out(line.arrive), out(line.leave)
            both = arrive + leave
            both /= np.linalg.norm(both, axis=1, keepdims=True).clip(1e-12)
            # A corner stands twice, once for the side that comes and once for the one that goes.
            twice = np.where(smooth, 1, 2)
            at = np.repeat(np.arange(len(smooth)), twice)
            comes = np.cumsum(twice) - twice
            goes = comes + twice - 1
            normal = np.empty((len(at), 2))
            normal[comes] = np.where(smooth[:, None], both, arrive)
            normal[goes] = np.where(smooth[:, None], both, leave)
            points, normals = [], []
            for by, z, a, up in rows:
                q = (outlines.inset(line, by, way) if by else line.points)[at]
                points.append(np.column_stack([q, np.full(len(q), z)]))
                normals.append(np.column_stack([a * normal, np.full(len(q), up)]))
            pairs = np.stack([goes, np.roll(comes, -1)], 1)
            parts.append((np.vstack(points), _strip(pairs, len(rows), len(at)), np.vstack(normals)))
    return Shape(*join(*parts))


def revolved(line, holes: list, angle: float, n: int) -> Shape:
    """A closed profile of (distance from z, height), material on its left, with the holes in it, turned about z by
    `angle` from the x axis, `n` steps to a whole turn."""
    whole = abs(angle - TAU) < 1e-9
    k = n if whole else max(1, math.ceil(n * angle / TAU - 1e-9))
    a = np.arange(k + 1) * angle / k
    cos, sin = _ring(n) if whole else (np.cos(a), np.sin(a))
    parts = []
    for one in (line, *holes):
        smooth = one.smooth()
        on = np.abs(one.points[:, 0]) <= 1e-9
        out = lambda t: np.stack([t[:, 1], -t[:, 0]], 1)  # noqa: E731
        arrive, leave = out(one.arrive), out(one.leave)
        both = arrive + leave
        both /= np.linalg.norm(both, axis=1, keepdims=True).clip(1e-12)
        smooth = smooth & ~on  # on the axis the two sides are the axis itself and the surface
        first, second = np.where(smooth[:, None], both, arrive), np.where(smooth[:, None], both, leave)
        m = len(on)
        # Each side of the profile is a band of its own rows; a band along the axis has no width.
        band = np.nonzero(~(on & np.roll(on, -1)))[0]
        r = np.abs(np.stack([one.points[band], one.points[(band + 1) % m]], 1))[..., 0]
        z = np.stack([one.points[band], one.points[(band + 1) % m]], 1)[..., 1]
        nr = np.stack([second[band], first[(band + 1) % m]], 1)
        P = np.stack([r[..., None] * cos, r[..., None] * sin, np.repeat(z[..., None], len(cos), -1)], -1)
        N = np.stack([nr[..., 0, None] * cos, nr[..., 0, None] * sin, np.repeat(nr[..., 1, None], len(cos), -1)], -1)
        start = np.arange(len(band)) * 2 * len(cos)
        T = (lattice(2, len(cos))[None] + start[:, None, None]).reshape(-1, 3)
        P = P.reshape(-1, 3)
        parts.append((P, _solid_triangles(P, T), N.reshape(-1, 3)))
    if not whole:
        parts += [cut(line, holes, 0.0), cut(line, holes, angle)]
    return Shape(*join(*parts))


def cut(line, holes: list, angle: float, facing: float | None = None):
    """The flat face of the profile that stands at `angle` round z: the start's looks back, the end's on."""
    loops = [line.points, *(h.points for h in holes)]
    found, q = _fill(loops, "it"), np.vstack(loops)
    c, s = math.cos(angle), math.sin(angle)
    points = np.column_stack([q[:, 0] * c, q[:, 0] * s, q[:, 1]])
    back = facing is None and angle == 0.0 or facing is not None and facing < 0
    normal = (s, -c, 0.0) if back else (-s, c, 0.0)
    return points, found if back else found[:, ::-1], np.tile(normal, (len(q), 1))
