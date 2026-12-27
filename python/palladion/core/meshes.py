"""What a mesh `Surface` is given, checked where the author wrote it, and normals for a mesh that brings none."""

from __future__ import annotations

import math

import numpy as np

from palladion.expr import call_site, packed
from palladion.ir import builder

MOST_DIVIDED = 400_000  # triangles that `divided` makes of a mesh, about

SMOOTH = math.radians(30)  # `normals="smooth"`: what a modeller's "shade smooth by angle" starts from


def refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SURFACE_MESH_INVALID", message, file, line)


def as_array(values, width: int) -> np.ndarray:
    """`np.asarray(values)`, quicker for a list of numbers or of rows of `width` of them."""
    got = packed(values, width) if type(values) is list else None
    if got is None:
        return np.asarray(values)
    data, ints, in_rows = got
    a = np.frombuffer(data, np.int64 if ints else np.float64)
    return a.reshape(-1, width) if in_rows else a


def numbers(values, what: str, each: int, of: str, holes: bool = False) -> np.ndarray:
    """`values` as float64 rows of `each`, finite, or with `holes` none at all (nan) in some places."""
    a = as_array(values, each)
    if a.dtype == object or not np.issubdtype(a.dtype, np.number) or np.issubdtype(a.dtype, np.complexfloating):
        raise TypeError(f"{what}: a numeric array (the package stores numbers, never objects)")
    if a.size % each or (a.ndim > 1 and a.shape[-1] != each):
        refuse(f"Surface({what}=...) has the shape {a.shape}: give {of}")
    a = a.astype(np.float64, order="C").reshape(-1, each)  # np.array would leave a Mac's longdouble
    with np.errstate(all="ignore"):
        plain = math.isfinite(a.sum())  # where one is not finite no sum is: most meshes need no closer look
    if not plain and not (finite := np.isfinite(a) | holes & np.isnan(a)).all():
        bad = np.flatnonzero(~finite.all(1))
        refuse(f"Surface({what}=...)[{bad[0]}] is {tuple(a[bad[0]].tolist())}, which is not finite")
    return a


def triangles(indices, vertices: int) -> np.ndarray:
    a = as_array(indices, 3)
    if a.dtype == object or not (np.issubdtype(a.dtype, np.integer) or a.size == 0):
        raise TypeError("indices: an array of whole numbers, three vertices a triangle")
    if a.size % 3 or (a.ndim > 1 and a.shape[-1] != 3):
        refuse(f"Surface(indices=...) has the shape {a.shape}: give three vertices a triangle "
               "(cut a face of more corners into triangles)")
    if not a.size:
        refuse("Surface(indices=...) is empty, so the mesh has no triangle to draw")
    a = a.reshape(-1, 3)
    if a.min() < 0 or a.max() >= vertices:
        i, k = np.argwhere((a < 0) | (a >= vertices))[0].tolist()
        refuse(f"Surface(indices=...)[{i}] names vertex {a[i, k]}, and there are {vertices} positions (0 to {vertices - 1})")
    return a.astype(np.uint32, order="C")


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


def _against(n: np.ndarray, positions: np.ndarray, tri: np.ndarray) -> tuple[np.ndarray, int, float, float]:
    """An author's normals `n` at length 1; the first vertex that has none and is a corner of a triangle with an area (one
    without lights nothing), or -1; and the sum over the triangles of how far each agrees with its corners' normals, and
    of its size. Compiled, in place and a twentieth of the time, where the SDK's build is; else here, the same bits."""
    if (unit_normals := builder.compiled("unit_normals")) is not None:
        return n, *unit_normals(n, positions, tri)
    n = _unit(n)
    face = _faces(positions, tri)
    used = np.unique(tri[face.any(1)])
    zero = used[~n[used].any(1)]
    agree = np.einsum("ij,ij->i", face, n[tri].sum(1))
    return n, int(zero[0]) if zero.size else -1, float(agree.sum()), float(np.abs(agree).sum())


def author_normals(normals, positions: np.ndarray, tri: np.ndarray) -> np.ndarray:
    """An author's normals at length 1. A few of no length, up to one in a hundred, become those of the triangles about them."""
    n = numbers(normals, "normals", 3, "x, y, z for each position")
    if len(n) != len(positions):
        refuse(f"Surface(normals=...) has {len(n)} normals for {len(positions)} positions: give one for each. A corner "
               "that needs a normal on each side of a crease is a position written twice, or give "
               'normals="smooth" and have them computed')
    n, zero, agree, whole = _against(n, positions, tri)
    if zero >= 0 and (np.count_nonzero(bare := ~n.any(1)) * 100 <= len(n)):  # a tool's own slip, at a needle's tip or a fold
        face = _faces(positions, tri)
        sums = np.zeros_like(n)
        for k in range(3):
            np.add.at(sums, tri[:, k], face)
        for k in range(3):  # where they fold back on each other, any one of them
            left = bare[tri[:, k]] & ~sums[tri[:, k]].any(1) & face.any(1)
            sums[tri[left, k]] = face[left]
        n[bare] = _unit(sums[bare])
        n, zero, agree, whole = _against(n, positions, tri)
    if zero >= 0:
        refuse(f"Surface(normals=...)[{zero}] is zero, and a normal has a direction: leave normals= out, or give "
               'normals="smooth" to have them computed')
    # A triangle's front is the side it runs counter-clockwise on, and shading turns a normal over on the back.
    # Clearly most: a shell given with both its sides has as many on either.
    if -agree > 0.01 * whole:
        refuse("Surface(normals=...) point to the back of most triangles, whose front is the side they run "
               "counter-clockwise on, so the light would fall on the wrong side: reverse each triangle "
               "(np.asarray(indices)[:, ::-1]) or turn the normals (-np.asarray(normals))")
    return n


def per_vertex(values, what: str, each: int, vertices: int, holes: bool = False) -> np.ndarray:
    a = numbers(values, what, each, {"values": "a number for each position", "tangents": "x, y, z and 1 or -1 for each position",
                                     "colors": "red, green and blue for each position"}.get(what, "u, v for each position"), holes)
    if len(a) != vertices:
        refuse(f"Surface({what}=...) has {len(a)} rows for {vertices} positions: give one for each" +
               (". A corner that lies in two places on an image is a position written twice" if what.startswith("uvs") else ""))
    return a


def with_tangents(mesh, skin, uv_set: int):
    """`mesh` and its `(uvs, uvs2, tangents)`, flat arrays, with the tangents worked out from the coordinates of `uv_set`:
    `(positions, indices, normals, uvs, uvs2, tangents)`, and after them whatever else `skin` has for each vertex.
    The rule is MikkTSpace's, which normal maps are made by (Mikkelsen 2008): at a corner the way in which u grows over its triangle, laid into the plane across the corner's
    normal; a vertex has the mean over its triangles, by the corners' angles, of those whose image lies the same way
    round. A vertex between two ways round is written twice, and one of a flat mesh for each triangle."""
    positions, tri, normals = mesh[0].reshape(-1, 3), mesh[1].reshape(-1, 3).astype(np.int64), mesh[2].reshape(-1, 3)
    uv = skin[uv_set].reshape(-1, 2)
    corner = tri.reshape(-1)
    p, q = positions[tri], uv[tri]
    e1, e2, d1, d2 = p[:, 1] - p[:, 0], p[:, 2] - p[:, 0], q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]
    area = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    side = np.where(area < 0, -1.0, 1.0)
    way = _unit((d2[:, 1:] * e1 - d1[:, 1:] * e2) * side[:, None])
    way[area == 0] = 0
    across = _unit(np.repeat(_faces(positions, tri), 3, 0)) if not len(normals) else normals[corner]

    def laid(v):
        return _unit(v - across * np.einsum("ij,ij->i", v, across)[:, None])

    if not len(normals):
        source, name, turn = corner, np.arange(len(corner)), np.repeat(side, 3)
        n = across
    else:
        # Where the image has no way round at a triangle, the vertex's other triangles say.
        known = np.repeat(area != 0, 3)
        minus = np.zeros(len(positions), bool)
        plus = minus.copy()
        minus[corner[known & np.repeat(side < 0, 3)]] = True
        plus[corner[known & np.repeat(side > 0, 3)]] = True
        other = np.where(known, np.repeat(side < 0, 3), (minus & ~plus)[corner])
        pairs, name = np.unique(corner * 2 + other, return_inverse=True)
        source, turn = pairs // 2, np.where(pairs % 2, -1.0, 1.0)
        n = normals[source]
    into, out = np.roll(p, 1, 1) - p, np.roll(p, -1, 1) - p
    into, out = laid(into.reshape(-1, 3)), laid(out.reshape(-1, 3))
    wide = np.arccos(np.clip(np.einsum("ij,ij->i", into, out), -1, 1))
    total = np.zeros((len(source), 3))
    np.add.at(total, name.reshape(-1), laid(np.repeat(way, 3, 0)) * wide[:, None])
    t = _unit(total)
    lost = ~t.any(1)  # nothing says a way: any across the normal
    aside = np.where(np.abs(n[lost, :1]) < 0.9, (1.0, 0.0, 0.0), (0.0, 1.0, 0.0))
    t[lost] = _unit(np.cross(np.cross(n[lost], aside), n[lost]))
    old = [None if a is None else a.reshape(-1, k)[source].reshape(-1) for a, k in ((skin[0], 2), (skin[1], 2))]
    return (positions[source].reshape(-1), name.astype(np.uint32).reshape(-1), normals[source].reshape(-1) if len(normals) else mesh[2],
            *old, np.column_stack([t, turn]).reshape(-1),
            *(None if a is None else a.reshape(len(positions), -1)[source].reshape(-1) for a in skin[3:]))


def crease_angle(crease) -> float:
    angle = SMOOTH if crease is None else float(crease)
    if not 0 < angle <= math.pi:
        refuse(f"Surface(crease={crease!r}): the sharpest crease drawn smooth, in radians, above 0 and up to pi "
               "(30 degrees unless stated)")
    return angle


def _partners(start, end, triangle, face, points: int) -> np.ndarray:
    """For each directed edge the one that runs back along it, or -1. An edge that two triangles share pairs them; one
    of four, two each way, as where a shell is drawn from both its sides, pairs those whose normals agree best. Any
    other has no pair: one side of it is open, or a triangle is turned over, or more sheets than one meet there."""
    count = len(start)
    lo, hi = np.minimum(start, end).astype(np.int64), np.maximum(start, end).astype(np.int64)
    order = np.lexsort((start > end, hi, lo))
    edge = lo[order] * (points + 1) + hi[order]
    first = np.flatnonzero(np.r_[True, edge[1:] != edge[:-1]])
    size = np.diff(np.r_[first, count])
    back = np.add.reduceat((start > end)[order].astype(np.int64), first)
    out = np.full(count, -1, np.int64)

    def join(e, f) -> None:
        out[e], out[f] = f, e

    two = first[(size == 2) & (back == 1)]
    join(order[two], order[two + 1])
    four = first[(size == 4) & (back == 2)]
    a, b, c, d = (order[four + k] for k in range(4))
    agree = lambda e, f: np.einsum("ij,ij->i", face[triangle[e]], face[triangle[f]])
    crossed = agree(a, d) + agree(b, c) > agree(a, c) + agree(b, d) + 1e-9  # a tie is not left to rounding
    c, d = np.where(crossed, d, c), np.where(crossed, c, d)
    join(a, c)
    join(b, d)
    return out


def _joined(one: np.ndarray, other: np.ndarray, count: int) -> np.ndarray:
    """The least member of the group of each of `count` things, `one[k]` and `other[k]` being in one group."""
    group = np.arange(count)
    while True:
        low = np.minimum(group[one], group[other])
        new = group.copy()
        np.minimum.at(new, group[one], low)
        np.minimum.at(new, group[other], low)
        while not np.array_equal(new, new[new]):
            new = new[new]
        if np.array_equal(new, group):
            return group
        group = new


def _near(positions: np.ndarray) -> float:
    """How far apart two of these are at one place all the same: about what a coordinate of 32 bits tells apart."""
    return 2.0**-22 * float(max(np.ptp(positions, 0).max(), np.abs(positions).max()))


def _places(points: np.ndarray, near: float) -> np.ndarray:
    """A number for the place of each point, one for those no further than `near` apart on every axis. They are looked
    for in cells four times as wide, on eight grids each moved half a cell on some axes: wherever two such points lie,
    on one of the grids no border runs between them."""
    points, given = np.unique(points + 0.0, axis=0, return_inverse=True)  # + 0.0: -0 and 0 are one place
    given = given.reshape(-1)
    if not near > 0 or len(points) < 2:
        return given
    at = (points - points.min(0)) / (4 * near)
    one, other = [], []
    for move in np.ndindex(2, 2, 2):
        x, y, z = np.floor(at + np.array(move) / 2).astype(np.int64).T
        cell = (x << 42) | (y << 21) | z  # each below 2^21, as `near` has it
        order = np.argsort(cell, kind="stable")
        same = np.flatnonzero(cell[order[1:]] == cell[order[:-1]])
        one.append(order[same])
        other.append(order[same + 1])
    return _joined(np.concatenate(one), np.concatenate(other), len(points))[given]


def _refuse_flat():
    refuse('Surface(normals="smooth"): no triangle of the mesh has an area, so none has a normal')


def smoothed(positions: np.ndarray, tri: np.ndarray, angle: float) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Normals across every edge whose two triangles turn by at most `angle`: (positions, triangles, normals, source),
    `source` the given vertex each new one came from. Corners that smooth edges join share a normal, the
    mean of their faces' weighted by the corner's angle, which does not depend on how a flat face was cut; a sharper
    edge splits it, and one that has no pair (`_partners`). An edge joins two triangles that name the same vertices, or
    else, where a seam gives vertices twice, that lie at the same places as nearly as 32 bits say.

    Compiled where the SDK's build is (cpp/pywire/src/smooth.cpp), the same in all but a normal's last bits; else here."""
    if (compiled := builder.compiled("smooth_normals")) is not None:
        made = compiled(np.ascontiguousarray(positions, np.float64), np.ascontiguousarray(tri, np.uint32), angle)
        if made is None:
            _refuse_flat()
        p, t, n, source = made
        return (np.frombuffer(p).reshape(-1, 3), np.frombuffer(t, np.uint32).reshape(-1, 3), np.frombuffer(n).reshape(-1, 3),
                np.frombuffer(source, np.uint32))
    near = _near(positions)
    side = positions[np.roll(tri, -1, 1)] - positions[tri]
    tri = tri[(np.abs(side).max(2) > near).all(1)]  # one with two corners in one place is an edge
    face = _faces(positions, tri)
    if not face.any():
        _refuse_flat()
    count = 3 * len(tri)
    start, end = tri.reshape(-1), np.roll(tri, -1, 1).reshape(-1)
    of, flat = np.repeat(np.arange(len(tri)), 3), _unit(face)
    partner = _partners(start, end, of, flat, len(positions))
    left = np.flatnonzero(partner < 0)
    if left.size:
        ends = _places(positions[np.r_[start[left], end[left]]], near)
        seam = _partners(*np.split(ends, 2), of[left], flat, len(ends))
        partner[left] = np.where(seam >= 0, left[seam], -1)

    # A sliver, three corners on a line as far as its numbers say, has a normal made of rounding. It lies in its longest
    # edge, so it takes the normal of the triangle across that one, and no part in any mean.
    side = positions[np.roll(tri, -1, 1)] - positions[tri]
    long = np.sqrt((side * side).sum(2))
    longest = long.argmax(1)
    height = np.sqrt((face * face).sum(1)) / long.max(1)
    sliver = height <= np.maximum(1e-6 * long.max(1), near)
    face = np.where(sliver[:, None], 0.0, flat)
    across = partner[3 * np.arange(len(tri)) + longest]
    todo = np.flatnonzero(sliver & (across >= 0))
    while todo.size:  # one of a run of them in its turn
        face[todo] = face[across[todo] // 3]
        still = ~face[todo].any(1)
        if still.all():
            break
        todo = todo[still]

    corner = np.arange(count).reshape(-1, 3)
    last = np.roll(corner, -1, 1).reshape(-1)
    e = np.flatnonzero(partner > np.arange(count))
    f = partner[e]
    level = np.einsum("ij,ij->i", face[e // 3], face[f // 3]) >= math.cos(angle) - 1e-12
    e, f = e[level], f[level]

    # The corners joined over those edges, each group named by its lowest corner.
    one, other = np.r_[e, last[e]], np.r_[last[f], f]
    group = _joined(one, other, count)

    p = positions[tri]
    into, out = np.roll(p, 1, 1) - p, np.roll(p, -1, 1) - p
    into, out = _unit(into.reshape(-1, 3)), _unit(out.reshape(-1, 3))
    wide = np.arctan2(np.sqrt((np.cross(out, into) ** 2).sum(1)), np.einsum("ij,ij->i", out, into))
    wide[np.repeat(sliver, 3)] = 0
    total = np.zeros((count, 3))
    np.add.at(total, group, np.repeat(face, 3, 0) * wide[:, None])
    total[np.abs(total).max(1) <= 1e-9 * np.bincount(group, wide, count)] = 0  # cancelled but for rounding

    # A new vertex for each group and vertex given, in the order the triangles first name them.
    given = tri.reshape(-1).astype(np.int64)
    _, seen, name = np.unique(group * (len(positions) + 1) + given, return_index=True, return_inverse=True)
    rank = np.empty(len(seen), np.int64)
    rank[np.argsort(seen)] = np.arange(len(seen))
    seen = np.sort(seen)
    source = given[seen]
    normal = _unit(total)[group[seen]]
    # Faces that fold back on each other can cancel, and a sliver may stand alone; there the corner keeps its face's.
    lost = ~normal.any(1)
    normal[lost] = face[seen[lost] // 3]
    normal[~normal.any(1)] = (0.0, 0.0, 1.0)  # of a sliver with nothing beside it, which shows nothing
    return positions[source], rank[name.reshape(-1)].astype(np.uint32).reshape(-1, 3), normal, source.astype(np.uint32)


# -- whether a mesh bounds a body ---------------------------------------------------------------
_MIX = np.uint64(0x9E3779B97F4A7C15), np.uint64(0xBF58476D1CE4E5B9), np.uint64(0x94D049BB133111EB)


def _mixed(x: np.ndarray) -> np.ndarray:
    """Each number of 64 bits as another that shows nothing of it (splitmix64)."""
    x = (x ^ (x >> np.uint64(30))) * _MIX[1]
    x = (x ^ (x >> np.uint64(27))) * _MIX[2]
    return x ^ (x >> np.uint64(31))


def _welded(p: np.ndarray, low, size: float) -> np.ndarray:
    """A number for the place of each point. Places a millionth of `size` apart are one; the grid is set off so that round
    numbers fall in the middle of a cell."""
    cell = np.floor((p - low) * (1 / (size * 1.2345678e-6)) + 0.3141592).astype(np.int64).astype(np.uint64)
    with np.errstate(over="ignore"):
        return _mixed(_mixed(_mixed(cell[:, 0] + _MIX[0]) + cell[:, 1]) + cell[:, 2])


def closed(positions: np.ndarray, corners: np.ndarray) -> bool:
    """Whether along every edge as many triangles run one way as the other, two corners in one place being one: then how
    often the mesh winds round a point is a whole number everywhere. Shells that touch or stand in one another are asked
    together.

    Each edge is a number that shows nothing of it, counted up one way and down the other, and a sum of 0 over all of them
    is what is asked: nothing is sorted, so a million triangles take a tenth of a second. An open mesh passes once in 2^64."""
    p, t = positions.reshape(-1, 3), corners.reshape(-1, 3)
    low = p.min(0)
    size = float((p.max(0) - low).max())
    if not size > 0:
        return False
    at = _welded(p, low, size)
    with np.errstate(over="ignore"):
        a, b, c = (at[t[:, k]] for k in range(3))
        total = np.uint64(0)
        for x, y in ((a, b), (b, c), (c, a)):
            total += _mixed(x * _MIX[0] + y).sum(dtype=np.uint64) - _mixed(y * _MIX[0] + x).sum(dtype=np.uint64)
    return not int(total)


def volume(positions: np.ndarray, corners: np.ndarray) -> float:
    """The volume a closed mesh bounds, below zero where it faces inwards. 0 where it is less than rounding can tell."""
    p = positions.reshape(-1, 3)
    p = p - (p.min(0) + p.max(0)) / 2
    a, b, c = (p[corners.reshape(-1, 3)[:, k]] for k in range(3))
    six = float((a[:, 0] * (b[:, 1] * c[:, 2] - b[:, 2] * c[:, 1]) + a[:, 1] * (b[:, 2] * c[:, 0] - b[:, 0] * c[:, 2])
                 + a[:, 2] * (b[:, 0] * c[:, 1] - b[:, 1] * c[:, 0])).sum())
    return six / 6 if abs(six) > 1e-14 * float(np.abs(p).max()) ** 3 else 0.0


def _rim(at: np.ndarray, t: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The edges where a mesh is open: a number for each, and how many more of its triangles run one way along it than the
    other."""
    a, b = at[t].reshape(-1), at[np.roll(t, -1, 1)].reshape(-1)
    a, b = a[a != b], b[a != b]
    up = a < b
    with np.errstate(over="ignore"):
        edge, which = np.unique(_mixed(np.where(up, a, b) * _MIX[0] + np.where(up, b, a)), return_inverse=True)
    more = np.bincount(which.reshape(-1), np.where(up, 1, -1), len(edge)).astype(np.int64)
    return edge[more != 0], more[more != 0]


def bodies(parts: list, turns: bool = False, said: bool = False) -> list[tuple]:
    """Which of `parts`, meshes in one space as (positions, corners), bound a body together: `(their numbers, the numbers of
    those to be listed the other way round)` for each body. Those that share an open edge belong together, and are a body
    where no edge stays open and the volume is above zero. `turns`: a part may be turned round, so that all face outwards.
    `said`: all of them are one body, whatever stays open."""
    if not parts:
        return []
    low = np.min([p.min(0) for p, _ in parts], 0)
    size = float((np.max([p.max(0) for p, _ in parts], 0) - low).max())
    if not size > 0:
        return []
    rims = [_rim(_welded(p, low, size), t) for p, t in parts]
    edge, more = np.concatenate([e for e, _ in rims]), np.concatenate([m for _, m in rims])
    who = np.repeat(np.arange(len(parts)), [len(e) for e, _ in rims])
    order = np.lexsort((who, edge))
    edge, more, who = edge[order], more[order], who[order]
    same = np.flatnonzero(edge[1:] == edge[:-1])
    group = np.zeros(len(parts), np.int64) if said else _joined(who[same], who[same + 1], len(parts))
    out = []
    by = np.argsort(group, kind="stable")
    at_edge = np.argsort(group[who], kind="stable")  # which keeps those of one edge together
    of_edge = group[who][at_edge]
    for some in np.split(by, np.flatnonzero(np.diff(group[by])) + 1):
        g = group[some[0]]
        mine = at_edge[np.searchsorted(of_edge, g):np.searchsorted(of_edge, g, "right")]
        e, m, w = edge[mine], more[mine], who[mine]
        way = np.ones(len(parts), np.int64)
        if turns and not _even(e, m):
            _turn(e, m, w, way)
        if not said and not _even(e, m * way[w]):
            continue
        counts = np.cumsum([0, *(len(parts[i][0]) for i in some)])
        found = volume(np.concatenate([parts[i][0] for i in some]),
                       np.concatenate([(parts[i][1] if way[i] > 0 else parts[i][1][:, ::-1]) + n for i, n in zip(some, counts)]))
        if found < 0 and turns:
            found, way = -found, -way
        if found > 0:
            out.append((tuple(map(int, some)), tuple(int(i) for i in some if way[i] < 0)))
    return out


def _runs(edge: np.ndarray) -> np.ndarray:
    return np.r_[0, np.flatnonzero(edge[1:] != edge[:-1]) + 1]


def _even(edge: np.ndarray, more: np.ndarray) -> bool:
    """Whether as much runs one way as the other along every edge, equal ones being beside one another."""
    return not len(edge) or not np.add.reduceat(more, _runs(edge)).any()


def _turn(edge: np.ndarray, more: np.ndarray, who: np.ndarray, way: np.ndarray) -> None:
    """Turns parts, `way` -1, so that two that share an edge run along it in opposite ways: each by one turned before it.
    An edge of more than two says nothing."""
    starts = _runs(edge)
    beside: dict[int, list] = {}
    for k in starts[np.diff(np.r_[starts, len(edge)]) == 2].tolist():
        a, b, way_on = int(who[k]), int(who[k + 1]), 1 if more[k] * more[k + 1] < 0 else -1
        beside.setdefault(a, []).append((b, way_on))
        beside.setdefault(b, []).append((a, way_on))
    seen: set = set()
    for first in beside:
        if first in seen:
            continue
        seen.add(first)
        stack = [first]
        while stack:
            a = stack.pop()
            for b, way_on in beside[a]:
                if b not in seen:
                    seen.add(b)
                    way[b] = way[a] * way_on
                    stack.append(b)


class BoundsBody:
    """Whether a mesh bounds a body (package.fbs Surface.body): it is closed, and its volume is above zero. Asked of it once,
    when something first cuts it."""

    def __init__(self, mesh: tuple):
        self.mesh, self.known = mesh, None

    def __call__(self) -> bool:
        if self.known is None:
            positions, corners = self.mesh[:2]
            self.known, self.mesh = volume(positions, corners) > 0 and closed(positions, corners), None
        return self.known


def divided(points: np.ndarray, tri: np.ndarray, more: list, most: float) -> tuple[np.ndarray, np.ndarray, list]:
    """The same mesh with every edge longer than `most` halved, and halved again, until none is: finer where it has to bend.
    `more`: what else each point has, rows of numbers or None, mixed halfway as the places are. What two triangles have at one
    place they still have after it, by whatever numbers they name their corners, so no gap opens."""
    points, tri = np.asarray(points, dtype=np.float64), np.asarray(tri, dtype=np.int64)
    more = [None if a is None else np.asarray(a, dtype=np.float64) for a in more]
    if not most > 0 or not len(tri):
        return points, tri, more
    sides = points[tri[:, [1, 2, 0]]] - points[tri]
    area = float(np.linalg.norm(np.cross(sides[:, 0], sides[:, 1]), axis=1).sum()) / 2
    most = max(most, math.sqrt(area / (.2 * MOST_DIVIDED)))
    for _ in range(24):
        ends = np.stack([tri, tri[:, [1, 2, 0]]], 2)
        long = ((points[ends[..., 0]] - points[ends[..., 1]]) ** 2).sum(2) > most * most
        if not long.any():
            break
        ends = np.sort(ends[long], axis=1)
        _, first, name = np.unique(ends[:, 0] << 32 | ends[:, 1], return_index=True, return_inverse=True)
        pairs, middle = ends[first], np.full(tri.shape, -1)
        middle[long] = len(points) + name.reshape(-1)
        points = np.concatenate([points, (points[pairs[:, 0]] + points[pairs[:, 1]]) / 2])
        more = [None if a is None else np.concatenate([a, (a[pairs[:, 0]] + a[pairs[:, 1]]) / 2]) for a in more]
        count, out = long.sum(1), [tri[~long.any(1)]]
        for halved, turn in ((1, long.argmax(1)), (2, (long.argmin(1) + 1) % 3), (3, np.zeros(len(tri), int))):
            of = count == halved
            corner = (turn[of, None] + np.arange(3)) % 3  # so that its first edges are the long ones
            (a, b, c), (ab, bc, ca) = np.take_along_axis(tri[of], corner, 1).T, np.take_along_axis(middle[of], corner, 1).T
            out += [np.stack(t, 1) for t in {
                1: ((a, ab, c), (ab, b, c)),
                2: ((ab, b, bc), (a, ab, bc), (a, bc, c)),
                3: ((a, ab, ca), (ab, b, bc), (bc, c, ca), (ab, bc, ca))}[halved]]
        tri = np.concatenate(out)
    return points, tri, more
