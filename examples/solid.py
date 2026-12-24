"""Solids and a camera for the 3D examples: plain numpy, no modelling program.

A shape is `(points, triangles)`, an n x 3 and an m x 3 array, its triangles counter-clockwise
seen from outside; one whose maker knows its form exactly has a third array, a normal for each
point. The makers below return one; `join`, `moved` and `stretched` put shapes together; `solid`
makes the Surface that draws one. `Orbit` is a camera that turns round a point and says where a
point of the scene lands on the screen, so that a label can follow it.
"""

import math

import numpy as np

from palladion import expr as E
from palladion.core import Camera, Surface

TAU = 2 * math.pi


def linear(colour: str) -> tuple:
    """'#rrggbb' as linear reflectance, which a lit surface takes."""
    c = np.array([int(colour[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return tuple(np.where(c > 0.04045, ((c + 0.055) / 1.055) ** 2.4, c / 12.92))


def solid(shape, colour, key: str, *, crease=30, metalness=0.0, roughness=0.6, opacity=None, emission=None, ink=False):
    """The Surface of a shape in one material, its colour as '#rrggbb' or as linear reflectance. A shape without normals of its own is shaded round
    over edges of up to `crease` degrees and sharp over the others: more than the step between two
    sides of its roundest part, less than its bluntest edge. `ink`: an unlit colour, as 2D content has."""
    points, triangles, *normals = shape
    shading = dict(normals=normals[0]) if normals else dict() if ink else dict(normals="smooth", crease=math.radians(crease))
    s = Surface(positions=points, indices=triangles, **shading, double_sided=True, key=key, domain="display" if ink else "inherit")
    s.base_color = linear(colour) if isinstance(colour, str) else colour
    if opacity is not None:
        s.opacity = opacity
    if not ink:
        s.metalness, s.roughness = metalness, roughness
        if emission is not None:
            s.emission = emission
    return s


# ---------------------------------------------------------------- putting shapes together

def join(*shapes):
    """The shapes as one; all of them have normals, or none."""
    points, triangles, *normals = zip(*shapes, strict=True)
    first = np.cumsum([0] + [len(p) for p in points])
    return np.vstack(points), np.vstack([t + n for t, n in zip(triangles, first)]), *map(np.vstack, normals)


def polygons(points, faces):
    """Flat convex faces, each a sequence of indices, as triangles."""
    return np.asarray(points, float), np.array([(f[0], f[i], f[i + 1]) for f in faces for i in range(1, len(f) - 1)])


def turn_z(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


TO_VIEWER = np.array([[1.0, 0, 0], [0, 0, -1], [0, 1, 0]])  # what stands along +z comes to lie along -y


def moved(shape, at=(0, 0, 0), turn=None):
    points, triangles, *normals = shape
    turn = np.eye(3) if turn is None else np.asarray(turn)
    return points @ turn.T + np.asarray(at, float), triangles, *(n @ turn.T for n in normals)


def stretched(shape, by):
    points, triangles, *normals = shape
    return points * by, triangles, *(n / by for n in normals)  # what is stretched along an axis leans less along it


def lattice(rows: int, columns: int, closed=True):
    """The triangles of a sheet of points, `rows` by `columns`, joined round its columns when closed."""
    i, j = np.meshgrid(np.arange(rows - 1), np.arange(columns if closed else columns - 1), indexing="ij")
    a, b = i * columns + j, i * columns + (j + 1) % columns
    return np.stack([a, b, b + columns, a, b + columns, a + columns], -1).reshape(-1, 3)


# ---------------------------------------------------------------- shapes

def lathe(profile, sides=24, start=0.0):
    """(radius, height) pairs, from the bottom up along the outside, turned round the z axis; the
    ends are closed."""
    r, z = np.array(profile, float).T
    a = start + np.arange(sides) * TAU / sides
    p = np.stack([np.outer(r, np.cos(a)), np.outer(r, np.sin(a)), np.repeat(z[:, None], sides, 1)], -1).reshape(-1, 3)
    n = len(r) * sides
    ends = np.array([[0, 0, z[0]], [0, 0, z[-1]]])
    k, k1 = np.arange(sides), (np.arange(sides) + 1) % sides
    caps = [np.stack([np.full(sides, n), k1, k], 1), np.stack([np.full(sides, n + 1), n - sides + k, n - sides + k1], 1)]
    t = np.vstack([lattice(len(r), sides), *caps])
    q = np.vstack([p, ends])[t]  # drop the triangles of no area, where the profile meets the axis
    area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1)
    return np.vstack([p, ends]), t[area > 1e-12]


def ball(radius=1.0, sides=24):
    a = np.linspace(-math.pi / 2, math.pi / 2, sides // 2 + 1)
    points, triangles = lathe(np.column_stack([radius * np.abs(np.cos(a)).round(12), radius * np.sin(a)]), sides)
    return points, triangles, points / radius


CUBE = np.array([(x, y, z) for z in (0, 1) for y in (-0.5, 0.5) for x in (-0.5, 0.5)])
CUBE_SIDES = [(0, 2, 3), (0, 3, 1), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4), (2, 6, 7), (2, 7, 3), (0, 4, 6), (0, 6, 2), (1, 3, 7), (1, 7, 5)]


def box(x, y, z):
    """A box standing on z = 0, centred in x and y."""
    return CUBE * (x, y, z), np.array(CUBE_SIDES)


def soft_box(x, y, z, radius, steps=4):
    """A box centred at the origin with rounded edges: a ball pulled apart at its equators."""
    a = np.concatenate([np.linspace(q, q + math.pi / 2, steps + 1) for q in np.arange(4) * math.pi / 2])
    b = np.concatenate([np.linspace(-math.pi / 2, 0, steps + 1), np.linspace(0, math.pi / 2, steps + 1)])
    sx = np.repeat([1, -1, -1, 1], steps + 1)
    sy = np.repeat([1, 1, -1, -1], steps + 1)
    sz = np.repeat([-1, 1], steps + 1)
    B, A = np.meshgrid(b, a, indexing="ij")
    n = np.stack([np.cos(B) * np.cos(A), np.cos(B) * np.sin(A), np.sin(B)], -1)
    p = radius * n + np.stack(np.broadcast_arrays(sx * (x / 2 - radius), sy * (y / 2 - radius), sz[:, None] * (z / 2 - radius)), -1)
    rows, columns = B.shape
    lid = np.array([[0, columns // 2, columns // 4], [0, 3 * columns // 4, columns // 2]])  # the poles are open squares
    return p.reshape(-1, 3), np.vstack([lattice(rows, columns), lid, lid[:, ::-1] + (rows - 1) * columns]), n.reshape(-1, 3)


def tube(line, radius, sides=16):
    """A round tube along a line of points, its ends closed."""
    p = np.asarray(line, float)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d[0], (0, 0, 1) if abs(d[0][2]) < 0.9 else (1, 0, 0))
    a = np.arange(sides) * TAU / sides
    rings = []
    for at, along in zip(p, d):  # carry the first ring along the line without twisting it
        u = u - along * (u @ along)
        u /= np.linalg.norm(u)
        rings.append(at + radius * (np.outer(np.cos(a), u) + np.outer(np.sin(a), np.cross(along, u))))
    n, k, k1 = len(p) * sides, np.arange(sides), (np.arange(sides) + 1) % sides
    return (np.vstack([*rings, p[:1], p[-1:]]),
            np.vstack([lattice(len(p), sides), np.stack([np.full(sides, n), k1, k], 1),
                       np.stack([np.full(sides, n + 1), n - sides + k, n - sides + k1], 1)]))


def cone(base, tip, radius, sides=28):
    base, tip = np.asarray(base, float), np.asarray(tip, float)
    return lathe([(radius, 0), (0, np.linalg.norm(tip - base))], sides)[0] @ _along(tip - base).T + base, lathe([(1, 0), (0, 1)], sides)[1]


def _along(d):
    """The rotation that takes +z to the direction d."""
    d = np.asarray(d, float) / np.linalg.norm(d)
    u = np.cross((0, 0, 1) if abs(d[2]) < 0.9 else (1, 0, 0), d)
    u /= np.linalg.norm(u)
    return np.column_stack([u, np.cross(d, u), d])


def rounded_union(balls, step, blend):
    """The surface round a set of balls ((x, y, z), radius), grown together where they meet over
    `blend`: the zero of a distance field on a grid of `step`, one point per cell that it crosses."""
    c, r = np.array([b[0] for b in balls], float), np.array([b[1] for b in balls], float)
    lo, hi = (c - r[:, None]).min(0) - 2 * step, (c + r[:, None]).max(0) + 2 * step
    axes = [np.arange(a, b + step, step) for a, b in zip(lo, hi)]
    g = np.stack(np.meshgrid(*axes, indexing="ij"), -1)
    d = np.linalg.norm(g[..., None, :] - c, axis=-1) - r
    f = -blend * np.log(np.exp(-d / blend).sum(-1))  # a smooth minimum of the distances
    corner = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)])
    m = np.array(f.shape) - 1
    pick = lambda a, o: a[o[0]:m[0] + o[0], o[1]:m[1] + o[1], o[2]:m[2] + o[2]]  # noqa: E731
    total, hits = np.zeros((*m, 3)), np.zeros(tuple(m))
    for a in range(8):  # a cell's point is the middle of the crossings on its twelve edges
        for axis in range(3):
            b = corner[a].copy()
            b[axis] = 1
            if corner[a][axis]:
                continue
            fa, fb = pick(f, corner[a]), pick(f, b)
            crossed = (fa < 0) != (fb < 0)
            t = np.where(crossed, fa / np.where(crossed, fa - fb, 1), 0)[..., None]
            total += np.where(crossed[..., None], corner[a] + t * (b - corner[a]), 0)
            hits += crossed
    cell = np.full(tuple(m), -1)
    inside = hits > 0
    cell[inside] = np.arange(inside.sum())
    points = lo + step * (np.argwhere(inside) + total[inside] / hits[inside][:, None])
    triangles = []
    for axis in range(3):  # an edge that crosses joins the four cells round it
        u, v = (axis + 1) % 3, (axis + 2) % 3
        at = np.argwhere((np.take(f, range(m[axis]), axis) < 0) != (np.take(f, range(1, m[axis] + 1), axis) < 0))
        at = at[(at[:, u] > 0) & (at[:, v] > 0) & (at[:, u] < m[u]) & (at[:, v] < m[v])]
        du, dv = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[v]
        q = np.stack([cell[tuple((at - s).T)] for s in (du + dv, dv, 0 * du, du)], 1)
        q[f[tuple(at.T)] >= 0] = q[f[tuple(at.T)] >= 0][:, ::-1]
        triangles += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    away = points[:, None] - c
    far = np.linalg.norm(away, axis=-1)
    share = np.exp((r - far) / blend)  # the field's slope: each ball's own, by how near its surface is
    normals = (away * (share / far)[..., None]).sum(1)
    return points, np.vstack(triangles), normals


# ---------------------------------------------------------------- camera and lamps

def facing(back, up=(0.0, 0.0, 1.0)) -> tuple:
    """The rotation (x, y, z, w) that turns local +z to `back`: a camera looks, and a directional
    light shines, the other way."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    u = np.cross(b, r)
    w = math.sqrt(max(0.0, 1 + r[0] + u[1] + b[2])) / 2
    return (math.copysign(math.sqrt(max(0.0, 1 + r[0] - u[1] - b[2])) / 2, u[2] - b[1]),
            math.copysign(math.sqrt(max(0.0, 1 - r[0] + u[1] - b[2])) / 2, b[0] - r[2]),
            math.copysign(math.sqrt(max(0.0, 1 - r[0] - u[1] + b[2])) / 2, r[1] - u[0]), w)


class Orbit:
    """A camera at `eye` looking at `look`, turned round it by `azimuth` (radians, +z up) with its
    distance times `closer`; both may vary with time."""

    def __init__(self, eye, look, fov_degrees, azimuth=0.0, closer=1.0):
        self.look = np.asarray(look, float)
        back = np.asarray(eye, float) - self.look
        self.distance = float(np.linalg.norm(back)) * closer
        self.back = back / np.linalg.norm(back)
        self.right = np.cross((0, 0, 1), self.back)
        self.right /= np.linalg.norm(self.right)
        self.up = np.cross(self.back, self.right)
        self.cos, self.sin = E.cos(azimuth), E.sin(azimuth)
        self.half = E.cos(azimuth / 2), E.sin(azimuth / 2)
        self.fov = math.radians(fov_degrees)

    def camera(self, key="camera") -> Camera:
        c = Camera(key=key)
        c.vertical_fov = self.fov
        (bx, by, bz), d = self.back, self.distance
        c.translation = (self.look[0] + d * (self.cos * bx - self.sin * by), self.look[1] + d * (self.sin * bx + self.cos * by),
                         self.look[2] + d * bz)
        x, y, z, w = facing(self.back)
        hc, hs = self.half  # the turn about +z, then the rotation at azimuth 0
        c.rotation = (hc * x - hs * y, hc * y + hs * x, hc * z + hs * w, hc * w - hs * z)
        return c

    def screen(self, point) -> tuple:
        """Where a point of the scene lands, in the frame's units (8 high)."""
        x, y, z = (point[i] - self.look[i] for i in range(3))
        p = (self.cos * x + self.sin * y, self.cos * y - self.sin * x, z)
        across, up, near = (p[0] * a[0] + p[1] * a[1] + p[2] * a[2] for a in (self.right, self.up, self.back))
        k = 4 / math.tan(self.fov / 2) / (self.distance - near)
        return across * k, up * k
