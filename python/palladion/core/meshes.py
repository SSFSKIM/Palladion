"""What a mesh `Surface` is given, checked where the author wrote it, and normals for a mesh that brings none."""

from __future__ import annotations

import math

import numpy as np

from palladion.expr import call_site

SMOOTH = math.radians(30)  # `smooth=True`: what a modeller's "shade smooth by angle" starts from


def refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SURFACE_MESH_INVALID", message, file, line)


def numbers(values, what: str, each: int, of: str) -> np.ndarray:
    """`values` as float64 rows of `each`, finite."""
    a = np.asarray(values)
    if a.dtype == object or not np.issubdtype(a.dtype, np.number) or np.issubdtype(a.dtype, np.complexfloating):
        raise TypeError(f"{what}: a numeric array (the package stores numbers, never objects)")
    if a.size % each or (a.ndim > 1 and a.shape[-1] != each):
        refuse(f"Surface({what}=...) has the shape {a.shape}: give {of}")
    a = np.array(a, np.float64, order="C").reshape(-1, each)
    bad = np.flatnonzero(~np.isfinite(a).all(1))
    if bad.size:
        refuse(f"Surface({what}=...)[{bad[0]}] is {tuple(a[bad[0]].tolist())}, which is not finite")
    return a


def triangles(indices, vertices: int) -> np.ndarray:
    a = np.asarray(indices)
    if a.dtype == object or not (np.issubdtype(a.dtype, np.integer) or a.size == 0):
        raise TypeError("indices: an array of whole numbers, three vertices a triangle")
    if a.size % 3 or (a.ndim > 1 and a.shape[-1] != 3):
        refuse(f"Surface(indices=...) has the shape {a.shape}: give three vertices a triangle "
               "(cut a face of more corners into triangles)")
    if not a.size:
        refuse("Surface(indices=...) is empty, so the mesh has no triangle to draw")
    a = a.reshape(-1, 3)
    bad = np.argwhere((a < 0) | (a >= vertices))
    if bad.size:
        i, k = bad[0].tolist()
        refuse(f"Surface(indices=...)[{i}] names vertex {a[i, k]}, and there are {vertices} positions (0 to {vertices - 1})")
    return np.array(a, np.uint32, order="C")


def _unit(v: np.ndarray) -> np.ndarray:
    """Rows of length 1; a zero row stays zero. Scaled first, so that no square overflows or vanishes."""
    top = np.abs(v).max(1, initial=0.0, keepdims=True)
    v = np.divide(v, top, out=np.zeros_like(v), where=top > 0)
    length = np.sqrt((v * v).sum(1, keepdims=True))
    return np.divide(v, length, out=v, where=length > 0)


def _faces(positions: np.ndarray, tri: np.ndarray) -> np.ndarray:
    """Each triangle's normal, twice its area long; zero for one without area."""
    a, b, c = (positions[tri[:, k]] for k in range(3))
    return np.cross(b - a, c - a)


def author_normals(normals, positions: np.ndarray, tri: np.ndarray) -> np.ndarray:
    n = numbers(normals, "normals", 3, "x, y, z for each position")
    if len(n) != len(positions):
        refuse(f"Surface(normals=...) has {len(n)} normals for {len(positions)} positions: give one for each. A corner "
               "that needs a normal on each side of a crease is a position written twice, or give smooth= instead "
               "and have them computed")
    n = _unit(n)
    used = np.unique(tri)
    zero = used[~n[used].any(1)]
    if zero.size:
        refuse(f"Surface(normals=...)[{zero[0]}] is zero, and a normal has a direction: leave normals= out, or give "
               "smooth= to have them computed")
    # A triangle's front is the side it runs counter-clockwise on, and shading turns a normal over on the back.
    face = _faces(positions, tri)
    agree = np.einsum("ij,ij->i", face, n[tri].sum(1))
    if -np.minimum(agree, 0).sum() > np.maximum(agree, 0).sum():
        refuse("Surface(normals=...) point to the back of most triangles, whose front is the side they run "
               "counter-clockwise on, so the light would fall on the wrong side: reverse each triangle "
               "(np.asarray(indices)[:, ::-1]) or turn the normals (-np.asarray(normals))")
    return n


def crease_angle(smooth) -> float | None:
    if smooth is None or smooth is False:
        return None
    if smooth is True:
        return SMOOTH
    angle = float(smooth)
    if not 0 < angle <= math.pi:
        refuse(f"Surface(smooth={smooth!r}): the sharpest crease drawn smooth, in radians, above 0 and up to pi "
               "(True for 30 degrees)")
    return angle


def smoothed(positions: np.ndarray, tri: np.ndarray, angle: float) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Normals across every edge whose two triangles turn by at most `angle`: (positions, triangles, normals, source),
    `source` the given vertex each new one came from. Corners at one place that smooth edges join share a normal, the
    mean of their faces' weighted by the corner's angle, which does not depend on how a flat face was cut; a sharper
    edge, an open one, and one that more than two triangles share split it. Vertices given twice at one place (a seam
    of a texture) are one place here."""
    _, place = np.unique(positions + 0.0, axis=0, return_inverse=True)  # + 0.0: -0 and 0 are one place
    tri = tri[_faces(positions, tri).any(1)]  # one without area shows nothing and has no normal
    if not len(tri):
        refuse("Surface(smooth=...): no triangle of the mesh has an area, so none has a normal")
    face = _unit(_faces(positions, tri))
    at = place.reshape(-1)[tri]
    count = 3 * len(tri)

    # Every directed edge, from corner k to the next, met by the one that runs the other way.
    corner = np.arange(count).reshape(-1, 3)
    start, end = at.reshape(-1), np.roll(at, -1, 1).reshape(-1)
    last = np.roll(corner, -1, 1).reshape(-1)
    lo, hi = np.minimum(start, end).astype(np.int64), np.maximum(start, end).astype(np.int64)
    order = np.lexsort((hi, lo))
    edge = lo[order] * (len(positions) + 1) + hi[order]
    first = np.flatnonzero(np.r_[True, edge[1:] != edge[:-1]])
    pair = first[np.diff(np.r_[first, count]) == 2]
    e, f = order[pair], order[pair + 1]
    turned = start[e] == end[f]  # else the two run the same way: one of them is turned over
    level = np.einsum("ij,ij->i", face[e // 3], face[f // 3]) >= math.cos(angle) - 1e-12
    e, f = e[turned & level], f[turned & level]

    # The corners joined over those edges, each group named by its lowest corner.
    one, other = np.r_[e, last[e]], np.r_[last[f], f]
    group = np.arange(count)
    while True:
        low = np.minimum(group[one], group[other])
        new = group.copy()
        np.minimum.at(new, group[one], low)
        np.minimum.at(new, group[other], low)
        while not np.array_equal(new, new[new]):
            new = new[new]
        if np.array_equal(new, group):
            break
        group = new

    p = positions[tri]
    into, out = np.roll(p, 1, 1) - p, np.roll(p, -1, 1) - p
    into, out = _unit(into.reshape(-1, 3)), _unit(out.reshape(-1, 3))
    wide = np.arctan2(np.sqrt((np.cross(out, into) ** 2).sum(1)), np.einsum("ij,ij->i", out, into))
    total = np.zeros((count, 3))
    np.add.at(total, group, np.repeat(face, 3, 0) * wide[:, None])

    # A new vertex for each group and vertex given, in the order the triangles first name them.
    given = tri.reshape(-1).astype(np.int64)
    _, seen, name = np.unique(group * (len(positions) + 1) + given, return_index=True, return_inverse=True)
    rank = np.empty(len(seen), np.int64)
    rank[np.argsort(seen)] = np.arange(len(seen))
    seen = np.sort(seen)
    source = given[seen]
    normal = _unit(total)[group[seen]]
    # Faces that fold back on each other can cancel; there the corner keeps its own face's.
    lost = ~normal.any(1)
    normal[lost] = face[seen[lost] // 3]
    return positions[source], rank[name.reshape(-1)].astype(np.uint32).reshape(-1, 3), normal, source.astype(np.uint32)
