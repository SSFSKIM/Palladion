"""What is wrong with a mesh that was generated, mended: faces there twice or turned over, holes, shells that nobody can see,
loose specks. Only triangles are left out, turned over or added between points that are there; no point is moved."""

from __future__ import annotations

from collections import Counter
from typing import NamedTuple

import numpy as np

from .rays import Rays, across, dot, unit

SEEN = 0.002  # the share of rays that get out from a shell that is seen: less comes through chinks
WAYS = 24  # rays from a place


class Mesh(NamedTuple):
    points: np.ndarray  # where they stand in the scene
    faces: np.ndarray
    piece: np.ndarray  # of each face: which primitive it is of
    source: np.ndarray  # of each face: which it was, -1 for one that closes a hole
    turned: np.ndarray  # of each face: whether it was turned over


def places(points: np.ndarray) -> np.ndarray:
    """A number for each place: a file splits its points where its texture coordinates part."""
    fine = max(float(np.ptp(points, axis=0).max()), 1e-12) * 1e-7
    _, one = np.unique(np.round(points / fine).astype(np.int64), axis=0, return_inverse=True)
    return one.reshape(-1)


def groups(count: int, one: np.ndarray, other: np.ndarray) -> np.ndarray:
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    return connected_components(coo_matrix((np.ones(len(one), "i1"), (one, other)), (count, count)), directed=False)[1]


def _edges(t: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The three edges of each triangle as a number for the two places, and whether it runs from the higher to the lower."""
    a, b = t, np.roll(t, -1, 1)
    return np.minimum(a, b) * (int(t.max()) + 1) + np.maximum(a, b), a > b


def _pairs(t: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Triangles that share an edge which no third has, and whether they run along it the same way, which two sides of one
    surface don't."""
    key, down = (v.ravel() for v in _edges(t))
    order = np.argsort(key, kind="stable")
    k = key[order]
    start = np.flatnonzero(np.r_[True, k[1:] != k[:-1]])
    two = start[np.diff(np.r_[start, len(k)]) == 2]
    a, b = order[two], order[two + 1]
    return a // 3, b // 3, down[a] == down[b]


def cleaned(points: np.ndarray, faces: np.ndarray, piece: np.ndarray, part: np.ndarray, *, clear: np.ndarray, acts: bool,
            faces_too: bool, holes: float, shells: bool, specks: float) -> tuple[Mesh, dict[str, int]]:
    """``part`` and ``clear`` are of each piece: which part of the thing it is of, and whether one sees through it. A part never
    goes as a whole. A thing that ``acts`` (bones, shapes) may show later what can't be seen now. Also how many of what."""
    m = Mesh(points, faces, piece, np.arange(len(faces)), np.zeros(len(faces), bool))
    place, found = places(points), Counter()
    size = float(np.linalg.norm(np.ptp(points[faces.ravel()], axis=0)))
    t = place[m.faces]
    m = _some(m, (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 2] != t[:, 0]))  # what has no width shows nothing
    if faces_too:
        m = _once(m, place, found)
        m = _agreeing(m, place, found)
    if holes:
        m = _filled(m, place, holes * size, found)
    if faces_too or (shells and not acts):
        m = _seen(m, place, part, clear, shells and not acts, faces_too, found)
    if specks:
        m = _without_specks(m, place, part, specks * size, found)
    return m, {k: n for k, n in found.items() if n}


def _some(m: Mesh, keep: np.ndarray) -> Mesh:
    return m if keep.all() else Mesh(m.points, m.faces[keep], m.piece[keep], m.source[keep], m.turned[keep])


def _over(m: Mesh, which: np.ndarray) -> Mesh:
    faces = m.faces.copy()
    faces[which] = faces[which][:, ::-1]
    return m._replace(faces=faces, turned=m.turned ^ which)


def _once(m: Mesh, place: np.ndarray, found: Counter) -> Mesh:
    """A triangle that is there twice in one piece, once: two pieces may part, or are of two materials. A sheet drawn from both its
    sides, all of it double, is meant so."""
    t = place[m.faces]
    same = np.column_stack([np.sort(t, 1), m.piece])
    order = np.lexsort(same.T)
    s = same[order]
    new = np.r_[True, (s[1:] != s[:-1]).any(1)]
    group = np.empty(len(t), np.int64)
    group[order] = np.cumsum(new) - 1
    many = np.bincount(group)[group] > 1
    if not many.any():
        return m
    p = m.points[m.faces]
    n = unit(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]))
    # Which of a group goes along with its neighbours: those run the other way along the edges they share.
    key, down = _edges(t)
    near = ~np.repeat(many, 3) & np.isin(key.ravel(), key[many])
    beside = Counter(zip(key.ravel()[near].tolist(), down.ravel()[near].tolist()))
    whole = groups(int(place.max()) + 1, t[:, [0, 1]].ravel(), t[:, [1, 2]].ravel())[t[:, 0]]
    sheet = np.bincount(whole, ~many) == 0
    first, best = order[np.flatnonzero(new)], {}
    twins = np.flatnonzero(many)
    for i in twins.tolist():
        fits = sum(beside[k, not d] - beside[k, d] for k, d in zip(key[i].tolist(), down[i].tolist()))
        g = (int(group[i]), bool(sheet[whole[i]] and n[i] @ n[first[group[i]]] < 0))
        if g not in best or fits > best[g][0]:
            best[g] = (fits, i)
    keep = ~many
    keep[[i for _, i in best.values()]] = True
    found["doubled faces"] += int((~keep).sum())
    return _some(m, keep)


def _agreeing(m: Mesh, place: np.ndarray, found: Counter) -> Mesh:
    """Turns over what runs against its neighbours, the smaller side of it. Two copies of each triangle, as it is and turned
    over, are joined where they agree: what hangs together then is one way round."""
    t = place[m.faces]
    n = len(t)
    a, b, against = _pairs(t)
    if not against.any():
        return m
    other = np.where(against, n, 0)
    label = groups(2 * n, np.r_[a, a + n], np.r_[b + other, b + n - other])
    body = np.minimum(label[:n], label[n:])
    area = np.sqrt((across(m.points, m.faces) ** 2).sum(1))
    as_is = label[:n] == body
    total = np.zeros((2, int(label.max()) + 1))
    np.add.at(total, (as_is.astype(int), body), area)
    turn = np.where(total[1][body] >= total[0][body], ~as_is, as_is)
    turn &= label[:n] != label[n:]  # a band with one side only has no way round
    found["faces turned over"] += int(turn.sum())
    return _over(m, turn)


def _filled(m: Mesh, place: np.ndarray, most: float, found: Counter) -> Mesh:
    """Closes holes narrower than ``most`` that are small beside what they are in: a wider one may be meant, and the rim of a
    sheet is as large as the sheet."""
    t = place[m.faces]
    key, _ = _edges(t)
    _, back, count = np.unique(key.ravel(), return_inverse=True, return_counts=True)
    rim = np.flatnonzero(count[back.ravel()] == 1)
    if not len(rim):
        return m
    one, other, _ = _pairs(t)
    body = groups(len(t), one, other)  # what hangs together by its edges: a leaf that touches its twig at a point is a sheet of its own
    low, high = np.full((int(body.max()) + 1, 3), np.inf), np.full((int(body.max()) + 1, 3), -np.inf)
    corner = m.points[m.faces.ravel()]
    np.minimum.at(low, np.repeat(body, 3), corner)
    np.maximum.at(high, np.repeat(body, 3), corner)
    wide = np.linalg.norm(high - low, axis=1)
    # A hole is walked round the other way than the triangles about it.
    after = np.roll(m.faces, -1, 1).ravel()[rim]
    leaves: dict[int, list[tuple[int, int, int]]] = {}
    for start, end, f in zip(after.tolist(), m.faces.ravel()[rim].tolist(), (rim // 3).tolist()):
        leaves.setdefault(int(place[start]), []).append((start, int(place[end]), f))
    new, of = [], []
    while leaves:
        at = next(iter(leaves))
        path, seen = [], {}
        while True:
            if at in seen:  # a loop is closed: it may be one of several through this place
                loop = path[seen[at]:]
                path = path[:seen[at]]
                for v, _ in loop:
                    seen.pop(int(place[v]), None)
                its = [v for v, _ in loop]
                pieces = {int(m.piece[f]) for _, f in loop}
                span = float(np.linalg.norm(np.ptp(m.points[its], axis=0)))
                if len(its) > 2 and len(pieces) == 1 and span <= min(most, wide[body[loop[0][1]]] / 2):
                    cap = _cap(m.points[its])
                    new += [(its[i], its[j], its[k]) for i, j, k in cap]
                    of += [pieces.pop()] * len(cap)
                    found["holes closed"] += 1
            out = leaves.get(at)
            if not out:
                break
            v, end, f = out.pop()
            if not out:
                del leaves[at]
            seen[at] = len(path)
            path.append((v, f))
            at = end
    if not new:
        return m
    k = len(new)
    return Mesh(m.points, np.concatenate([m.faces, new]), np.concatenate([m.piece, of]), np.r_[m.source, np.full(k, -1)],
                np.r_[m.turned, np.zeros(k, bool)])


def _cap(p: np.ndarray) -> list[tuple[int, int, int]]:
    """Triangles over a loop of points, the corner that stands out most evenly first."""
    q = p - p.mean(0)
    n = np.cross(q, np.roll(q, -1, 0)).sum(0)
    left, out = list(range(len(p))), []

    def worth(i: int) -> float:
        a, b, c = (p[left[(i + k) % len(left)]] for k in (-1, 0, 1))
        x = np.cross(b - a, c - b)
        return float(x @ n) / (float((b - a) @ (b - a) + (c - b) @ (c - b) + (a - c) @ (a - c)) or 1)

    value = [worth(i) for i in range(len(left))]
    while len(left) > 3:
        i = int(np.argmax(value))
        out.append((left[i - 1], left[i], left[(i + 1) % len(left)]))
        del left[i], value[i]
        for j in (i - 1, i % len(left)):
            value[j] = worth(j)
    return [*out, tuple(left)]


def _around(n: np.ndarray, count: int, seed: int) -> np.ndarray:
    """Directions over the half that each normal looks into, evenly."""
    v = unit(np.random.default_rng(seed).normal(size=(len(n), count, 3)))
    return np.where(dot(v, n[:, None])[..., None] < 0, -v, v)


def _seen(m: Mesh, place: np.ndarray, part: np.ndarray, clear: np.ndarray, drop: bool, turn: bool, found: Counter) -> Mesh:
    """Leaves out shells that light can't get out from, and turns over those that show their backs."""
    t = place[m.faces]
    a, b, _ = _pairs(t)
    n = len(t)
    body = groups(n, a, b)
    count = np.bincount(body)
    rng = np.random.default_rng(0)
    # Up to 400 triangles of each shell are asked.
    order = np.lexsort([rng.random(n), body])
    nth = np.arange(n) - np.r_[0, np.cumsum(count)[:-1]][body[order]]
    asked = order[nth < 400]
    normal = across(m.points, m.faces)
    area = np.sqrt(dot(normal, normal))
    normal /= np.where(area > 0, area, 1)[:, None]
    solid = ~clear[m.piece]
    size = float(np.ptp(m.points[m.faces.ravel()], axis=0).max())
    middle = m.points[m.faces[asked]].mean(1)
    out = np.zeros((2, len(count)))
    if solid.any():
        rays = Rays(m.points, m.faces[solid])
        for side, sign in enumerate((1, -1)):
            way = _around(sign * normal[asked], WAYS, side).reshape(-1, 3)
            start = np.repeat(middle + sign * size * 1e-5 * normal[asked], WAYS, 0)
            free = rays.free(start, way).reshape(-1, WAYS).mean(1)
            out[side] = np.bincount(body[asked], free, len(count)) / np.bincount(body[asked], minlength=len(count))
    else:
        out[0] = 1
    keep = np.ones(n, bool)
    if drop:
        keep = _but_whole_parts(m, part, (out.max(0) >= SEEN)[body])
        found["triangles inside that nobody sees"] += int((~keep).sum())
    if turn:
        edge, _ = _edges(t)
        _, back, many = np.unique(edge.ravel(), return_inverse=True, return_counts=True)
        open_ = np.bincount(body, (many[back.ravel()].reshape(-1, 3) == 1).any(1)) > 0
        p = m.points[m.faces] - m.points[m.faces.ravel()].mean(0)
        room = np.bincount(body, dot(p[:, 0], np.cross(p[:, 1], p[:, 2])))
        # A closed shell has an inside; an open one shows its front more than its back, or both alike, as a sheet does.
        over = np.where(open_, out[1] > 3 * out[0], (room < 0) & (out[1] > out[0]))[body] & keep
        found["faces turned over"] += int(over.sum())
        m = _over(m, over)
    return _some(m, keep)


def _but_whole_parts(m: Mesh, part: np.ndarray, keep: np.ndarray) -> np.ndarray:
    of = part[m.piece]
    return keep | (np.bincount(of, keep, len(part)) == 0)[of]


def _without_specks(m: Mesh, place: np.ndarray, part: np.ndarray, small: float, found: Counter) -> Mesh:
    """Leaves out what is smaller than ``small`` and hangs in the air, further from the rest than a quarter of its own size."""
    from scipy.spatial import cKDTree

    t = place[m.faces]
    body = groups(int(place.max()) + 1, t[:, [0, 1]].ravel(), t[:, [1, 2]].ravel())[t[:, 0]]
    _, body = np.unique(body, return_inverse=True)
    corner, its = m.points[m.faces.ravel()], np.repeat(body, 3)
    count = int(body.max()) + 1
    low, high = np.full((count, 3), np.inf), np.full((count, 3), -np.inf)
    np.minimum.at(low, its, corner)
    np.maximum.at(high, its, corner)
    wide = np.linalg.norm(high - low, axis=1)
    little = wide < small
    if not little.any() or little.all():
        return m
    rest = Rays(m.points, m.faces[~little[body]])
    near = cKDTree(corner[~little[its]])
    speck = little[its]
    far = near.query(corner[speck], distance_upper_bound=small, workers=-1)[0]  # from its corners to theirs, and to their faces:
    ways = np.concatenate([np.identity(3), -np.identity(3), unit(np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float))])
    points = corner[speck]
    met = rest.cast(np.repeat(points, len(ways), 0), np.tile(ways, (len(points), 1)), small)
    far = np.minimum(far, np.where(met.face < 0, np.inf, met.far).reshape(len(points), -1).min(1))
    gap = np.full(count, np.inf)
    np.minimum.at(gap, its[speck], far)
    keep = _but_whole_parts(m, part, ~(little & (gap > wide / 4))[body])
    found["loose pieces"] += len(np.unique(body[~keep]))
    return _some(m, keep)
