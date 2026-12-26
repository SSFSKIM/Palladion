"""A mesh as a closed body, by numpy alone: what a clear solid has to be, whose light goes in at one place of its skin and out at
another. Equal places are one, small holes are filled, faces that are wound the other way than their neighbours are turned, and
so is a whole that is inside out. A mesh that is closed already comes back as it was, the same arrays."""

from __future__ import annotations

import weakref
from typing import NamedTuple

import numpy as np

HOLE = 1 / 20  # a hole up to this share of the body's size is filled
_SLIT = 1 / 200  # and a longer one up to this share wide, a seam that doesn't meet
_NEAR = 2e-5  # of the body's size: two rims this near one another are one
_MOST = 200_000  # open edges that are gone round one by one


class Body(NamedTuple):
    """What became of a mesh."""

    mesh: tuple  # positions, triangles, normals, each flat
    source: np.ndarray | None  # which vertex given each one stands for; None where they are those given
    open: int  # edges that a face is missing at
    holes: int  # and in how many rims they lie
    thickness: float  # four times its volume over its area, the mean way of light through it; 0 of one that holds nothing
    turned: bool = False  # whether all of it was inside out


_KNOWN: dict = {}  # by the arrays' ids: many things have one mesh


def closed(mesh: tuple) -> Body:
    """`mesh`, flat arrays as a Surface holds them, as a closed body as far as it can be one."""
    key = id(mesh[0]), id(mesh[1])
    kept = _KNOWN.get(key)
    if kept is not None and kept[0]() is mesh[0] and kept[1]() is mesh[1]:
        found = kept[2]
        return found._replace(mesh=mesh) if found.mesh is None else found
    found = _closed(mesh)
    _keep(mesh, found._replace(mesh=None) if found.mesh is mesh else found)
    if found.mesh is not mesh:
        _keep(found.mesh, found._replace(mesh=None, source=None))
    return found


def _keep(mesh: tuple, found: Body) -> None:
    key = id(mesh[0]), id(mesh[1])
    gone = lambda _: _KNOWN.pop(key, None)  # noqa: E731
    _KNOWN[key] = weakref.ref(mesh[0], gone), weakref.ref(mesh[1], gone), found


def _closed(mesh: tuple) -> Body:
    points, faces = mesh[0].reshape(-1, 3), mesh[1].reshape(-1, 3).astype(np.int64)
    normals = mesh[2].reshape(-1, 3) if len(mesh[2]) else None
    used = points[faces.reshape(-1)] if len(points) > 3 * len(faces) else points
    size = float(np.linalg.norm(np.ptp(used, axis=0)))
    source, changed, turned, whole = None, False, False, False
    place = _places(points)
    edges = _Edges(place[faces])
    if len(edges.open) and (joined := _near_rims(points, place, edges, _NEAR * size)) is not None:
        points, place = joined
        changed, edges = True, _Edges(place[faces])
    if (flip := edges.against()) is not None:
        faces = np.where(flip[:, None], faces[:, ::-1], faces)
        changed = turned = True
        edges = _Edges(place[faces])
    holes = 0
    if len(edges.open) and len(edges.open) <= _MOST:
        rims = _rims(edges)
        small = [r for r in rims if _is_small(points[_vertices(faces, r)], size)]
        holes = len(rims) - len(small)
        if small:
            points, faces, normals, source = _filled(points, faces, normals, small)
            changed, place = True, _places(points)
            edges = _Edges(place[faces])
    volume, area = _volumes(points, faces)
    if not len(edges.open):
        inside_out = _inside_out(points, faces, place, volume)
        if inside_out.any():
            faces = np.where(inside_out[:, None], faces[:, ::-1], faces)
            changed = turned = True
            whole, volume = bool(inside_out.all()), np.where(inside_out, -volume, volume)
    if turned and normals is not None:
        normals = _outwards(points, faces, normals)
    if changed:
        mesh = points.reshape(-1), faces.astype(np.uint32).reshape(-1), mesh[2] if normals is None else normals.reshape(-1)
    skin = float(area.sum())
    thickness = 4 * float(volume.sum()) / skin if skin > 0 else 0.0
    return Body(mesh, source, len(edges.open), holes, thickness if thickness > 1e-7 * size else 0.0, whole)


def thickness(mesh: tuple, over: np.ndarray) -> float:
    """That of a closed mesh as the 3 x 3 matrix `over` makes it."""
    stretch = np.linalg.svd(over, compute_uv=False)
    if stretch[0] - stretch[2] <= 1e-6 * stretch[0]:
        return closed(mesh).thickness * float(stretch[0])
    volume, area = _volumes(mesh[0].reshape(-1, 3) @ over.T, mesh[1].reshape(-1, 3))
    skin = float(area.sum())
    return 4 * abs(float(volume.sum())) / skin if skin > 0 else 0.0


def _places(points: np.ndarray) -> np.ndarray:
    """A number for the place of each point, one for those at the same."""
    bits = np.ascontiguousarray(points + 0.0, np.float64).view(np.uint64)  # + 0.0: -0 and 0 are one place
    with np.errstate(over="ignore"):
        mixed = np.zeros(len(points), np.uint64)
        for k, odd in enumerate((0x9E3779B97F4A7C15, 0xC2B2AE3D27D4EB4F, 0x165667B19E3779F9)):
            mixed = (mixed ^ bits[:, k]) * np.uint64(odd)
            mixed ^= mixed >> np.uint64(29)
    return np.unique(mixed, return_inverse=True)[1].reshape(-1)


class _Edges:
    """The edges of triangles of places: `open` are the corners (3 x face + k, the edge from corner k to the next) at which one
    more face runs along the edge than back."""

    def __init__(self, faces: np.ndarray):
        self.faces, count = faces, int(faces.max()) + 1
        a, b = faces.reshape(-1), np.roll(faces, -1, 1).reshape(-1)
        key = np.minimum(a, b) * count + np.maximum(a, b)
        self.order = np.argsort(key)
        key = key[self.order]
        way = np.sign(b - a)[self.order]  # 0: both ends of it are one place
        self.first = np.flatnonzero(np.r_[True, key[1:] != key[:-1]])
        self.net, self.long = np.add.reduceat(way, self.first), way[self.first] != 0
        self.size = np.diff(np.r_[self.first, len(key)])
        of = np.repeat(np.arange(len(self.first)), self.size)
        more = (self.net[of] != 0) & (way == np.sign(self.net)[of])
        nth = np.cumsum(more) - (np.cumsum(more) - more)[self.first][of]  # among those of its edge that run that way
        self.open = self.order[more & (nth <= np.abs(self.net)[of])]

    def against(self) -> np.ndarray | None:
        """Which faces are to be turned for all to be wound alike; None where they are, or can't be."""
        two = (self.size == 2) & self.long
        if not (np.abs(self.net[two]) == 2).any():
            return None
        from scipy.sparse import coo_array
        from scipy.sparse.csgraph import connected_components

        # Each face stands there twice, as it is and turned; the neighbours that agree are joined.
        n = len(self.faces)
        f, g = self.order[self.first[two]] // 3, self.order[self.first[two] + 1] // 3
        other = np.where(self.net[two] == 0, 0, n)
        one, two_ = np.r_[f, f + n], np.r_[g + other, g + (n - other)]
        label = connected_components(coo_array((np.ones(len(one), bool), (one, two_)), shape=(2 * n, 2 * n)), directed=False)[1]
        flip = label[:n] > label[n:]
        # Of each piece as few as can be.
        piece = np.minimum(label[:n], label[n:])
        most = 2 * np.bincount(piece, flip) > np.bincount(piece)
        flip = flip ^ most[piece]
        return flip if flip.any() else None


def _volumes(points: np.ndarray, faces: np.ndarray) -> tuple:
    """Of each triangle, the volume between it and the middle, below 0 where it faces that, and its area."""
    points = points - points.mean(0)
    a, b, c = (points[faces[:, k]] for k in range(3))
    across = np.cross(b - a, c - a)
    return np.einsum("ij,ij->i", across, a) / 6, np.sqrt(np.einsum("ij,ij->i", across, across)) / 2


def _inside_out(points: np.ndarray, faces: np.ndarray, place: np.ndarray, volume: np.ndarray) -> np.ndarray:
    """Which triangles of a closed mesh face into it: all of them, or those of a piece that is inside out and stands beside the
    others. One within another that faces inwards is a hollow."""
    from scipy.sparse import coo_array
    from scipy.sparse.csgraph import connected_components

    all_ = np.full(len(faces), volume.sum() < 0)
    corner, count = place[faces], int(place.max()) + 1
    pair = np.r_[corner[:, 0], corner[:, 1]], np.r_[corner[:, 1], corner[:, 2]]
    pieces, label = connected_components(coo_array((np.ones(len(pair[0]), bool), pair), shape=(count, count)), directed=False)
    of = label[corner[:, 0]]
    each = np.bincount(of, volume, pieces) * (-1 if all_[0] else 1)
    wrong = np.flatnonzero(each < 0)
    if not len(wrong) or len(wrong) > 4096:
        return all_
    low, high = np.full((pieces, 3), np.inf), np.full((pieces, 3), -np.inf)
    np.minimum.at(low, np.repeat(of, 3), points[faces.reshape(-1)])
    np.maximum.at(high, np.repeat(of, 3), points[faces.reshape(-1)])
    turn = np.zeros(pieces, bool)
    for k in wrong:
        turn[k] = not ((each > -each[k]) & (low <= low[k]).all(1) & (high >= high[k]).all(1)).any()
    return all_ ^ turn[of]


def _outwards(points: np.ndarray, faces: np.ndarray, normals: np.ndarray) -> np.ndarray:
    """The normals on the side that most of the triangles at each point face."""
    a, b, c = (points[faces[:, k]] for k in range(3))
    across = np.cross(b - a, c - a)
    agree = np.einsum("ikj,ij->ik", normals[faces], across).reshape(-1)
    return np.where((np.bincount(faces.reshape(-1), agree, len(points)) < 0)[:, None], -normals, normals)


def _near_rims(points: np.ndarray, place: np.ndarray, edges: _Edges, near: float) -> tuple | None:
    """The points and their places with the ends of open edges that stand `near` one another at one place; None where none do."""
    from scipy.spatial import cKDTree

    corner = edges.open
    ends = np.unique(np.r_[edges.faces.reshape(-1)[corner], np.roll(edges.faces, -1, 1).reshape(-1)[corner]])
    at = np.empty(int(place.max()) + 1, np.int64)
    at[place] = np.arange(len(place))  # one point of each place
    pairs = cKDTree(points[at[ends]]).query_pairs(near, output_type="ndarray")
    if not len(pairs):
        return None
    from palladion.core.meshes import _joined

    to = np.arange(len(at))
    to[ends] = ends[_joined(pairs[:, 0], pairs[:, 1], len(ends))]
    new = to[place]
    points = np.where((new != place)[:, None], points[at[new]], points)
    return points, new


def _rims(edges: _Edges) -> list:
    """The open edges as rims that run round holes, each the corners along it."""
    start, end = edges.faces.reshape(-1), np.roll(edges.faces, -1, 1).reshape(-1)
    on: dict = {}
    for c in edges.open.tolist():
        on.setdefault(int(start[c]), []).append(c)
    rims = []
    for first in list(on):
        while on.get(first):
            path, seen, at = [], {first: 0}, first
            while on.get(at):
                c = on[at].pop()
                path.append(c)
                at = int(end[c])
                if at in seen:  # a rim is closed: what is before it goes on
                    k = seen[at]
                    rims.append(path[k:])
                    for q in path[k:]:
                        if int(end[q]) != at:
                            del seen[int(end[q])]
                    del path[k:]
                else:
                    seen[at] = len(path)
            if path:
                rims.append(path)
    return rims


def _vertices(faces: np.ndarray, rim: list) -> np.ndarray:
    return faces.reshape(-1)[rim]


def _is_small(points: np.ndarray, size: float) -> bool:
    if np.linalg.norm(np.ptp(points, axis=0)) <= HOLE * size:
        return True
    from_middle = points - points.mean(0)
    across = np.linalg.svd(from_middle, full_matrices=False)[2]
    return len(across) < 2 or float(np.ptp(from_middle @ across[1])) <= _SLIT * size


def _filled(points, faces, normals, rims: list) -> tuple:
    """With each rim closed by a fan about its middle, wound as its neighbours. Where the skin goes on smoothly over the hole its
    normals do, and where the fan is a face of its own it has its own. Last, which vertex each one came from."""
    count = len(points)
    more, tri, facing, source = [], [], [], []
    ends = np.roll(faces, -1, 1).reshape(-1)
    for rim in rims:
        a, b = faces.reshape(-1)[rim], ends[rim]  # the skin runs from a to b, so the fan runs back
        middle = points[a].mean(0)
        up = np.cross(points[b] - middle, points[a] - middle).sum(0)
        length = float(np.linalg.norm(up))
        up = up / length if length > 0 else None
        own = None
        if normals is not None and (up is None or (normals[np.r_[a, b]] @ up < .5).any()):
            own = up if up is not None else normals[a[0]]
        if own is not None:  # its rim once more, facing its way
            at = count + len(source)
            source += [*a.tolist(), *b.tolist()]
            more += [points[a], points[b]]
            facing += [np.tile(own, (2 * len(a), 1))]
            a, b = at + np.arange(len(a)), at + len(a) + np.arange(len(a))
        if len(rim) == 3:
            tri.append([[b[0], a[0], b[1]]])
            continue
        c = count + len(source)
        source.append(int(faces.reshape(-1)[rim[0]]))
        more.append(middle[None])
        if normals is not None:
            mean = own if own is not None else normals[a].mean(0)
            facing.append((mean / np.linalg.norm(mean))[None])
        tri.append(np.stack([b, a, np.full(len(a), c)], 1))
    points = np.concatenate([points, *more])
    if normals is not None and facing:
        normals = np.concatenate([normals, *facing])
    return points, np.concatenate([faces, *tri]), normals, np.r_[np.arange(count), np.array(source, np.int64)]
