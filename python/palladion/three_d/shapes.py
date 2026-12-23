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
PIXELS_PER_UNIT = 2160 / 8  # in a 4K picture eight units high
OUTLINE_ERROR = 0.1  # pixels between the polygon's side and the circle


def sides_for(radius: float) -> int:
    """The fewest sides whose outline, a circle of `radius` in a 4K picture eight units high, is nowhere further than
    OUTLINE_ERROR from the circle: a side of `n` misses it by r (1 - cos(pi/n))."""
    r = abs(radius) * PIXELS_PER_UNIT
    need = math.pi / math.acos(1 - OUTLINE_ERROR / r) if r > OUTLINE_ERROR else 0
    return next((n for n in SIDES if n >= need), SIDES[-1])


class Shape(tuple):
    """`(points, triangles, normals)`, kept and shared, so never written to; `mesh` is it as the core takes it."""

    def __new__(cls, points, triangles, normals):
        self = super().__new__(cls, (points, triangles, normals))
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


@functools.lru_cache(64)
def sphere(n: int):
    """Of radius 1."""
    a = np.arange(n // 2 + 1) * TAU / n - math.pi / 2
    rows = np.column_stack([np.cos(a), np.sin(a)])
    rows[0], rows[-1] = (0, -1), (0, 1)
    if n % 4 == 0:
        rows[n // 4] = 1, 0
    return Shape(*turned(rows, rows, n))


@functools.lru_cache(64)
def cylinder(n: int):
    """Of radius 1 and height 1."""
    return Shape(*turned([(0, -.5), (1, -.5), (1, -.5), (1, .5), (1, .5), (0, .5)],
                           [(0, -1), (0, -1), (1, 0), (1, 0), (0, 1), (0, 1)], n))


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
    if base:
        shape = join(shape, turned([(0, -.5), (1, -.5)], [(0, -1), (0, -1)], n))
    return Shape(*shape)


@functools.lru_cache(64)
def torus(n: int, m: int, ratio: float):
    """Its ring of radius 1, its tube of radius `ratio`."""
    c, s = _ring(m)
    return Shape(*turned(np.column_stack([1 + ratio * c, ratio * s]), np.column_stack([c, s]), n))


@functools.lru_cache(1)
def box():
    """Of side 1."""
    points, triangles, normals = [], [], []
    for axis in range(3):
        for sign in (-1, 1):
            u, v = np.eye(3)[(axis + 1) % 3], np.eye(3)[(axis + 2) % 3]
            out = sign * np.eye(3)[axis]
            first = len(points)
            points += [out / 2 + a * u / 2 + b * v / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            normals += [out] * 4
            triangles += [(first + a, first + b, first + c) if sign > 0 else (first + a, first + c, first + b)
                          for a, b, c in ((0, 1, 2), (0, 2, 3))]
    return Shape(np.array(points), np.array(triangles), np.array(normals))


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
