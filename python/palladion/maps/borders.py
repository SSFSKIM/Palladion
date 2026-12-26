"""From outlines to borders: areas given as rings of points become lines, each once, cut where three areas meet, with what each point is worth
(`areas.Areas` puts them together again). `tools/maps/build_world.py` makes the file of the world by the same functions."""

from __future__ import annotations

import numpy as np

_NOBODY = -1


def denser(at: np.ndarray, rings: np.ndarray, step: int, closed: bool = True) -> tuple[np.ndarray, np.ndarray]:
    """Closed rings, or one open line, one after another (`rings`: which each point is of), with no two neighbours farther apart than `step` units: an edge along
    a parallel is a curve on the ball, and its two ends alone don't say so. The points between are the same from either side."""
    to = _next(rings)
    a, b = at, at[to]
    if not closed:
        b = b.copy()
        b[-1] = a[-1]
    d = b - a
    n = np.maximum(1, np.ceil(np.hypot(*d.T.astype(float)) / step)).astype(np.int64)
    if n.max(initial=1) == 1:
        return at, rings
    k = np.repeat(np.arange(len(at)), n)
    i = np.arange(len(k)) - np.repeat(np.r_[0, np.cumsum(n)[:-1]], n)
    back = (d[:, 0] < 0) | (d[:, 0] == 0) & (d[:, 1] < 0)  # always counted from the same end
    low, way = np.where(back[:, None], b, a), np.where(back[:, None], -d, d)
    i = np.where(back[k], n[k] - i, i)
    return low[k] + np.rint(way[k] * (i / n[k])[:, None]).astype(np.int64), rings[k]


def with_corners(at: np.ndarray, rings: np.ndarray, near: int) -> tuple[np.ndarray, np.ndarray]:
    """Closed rings that also have, on their edges, the corners that others have there, within `near` units: where three areas meet, one of them often has
    a straight edge and no point."""
    if not len(at):
        return at, rings
    to = _next(rings)
    a, b = at.astype(float), at[to].astype(float)
    corners = np.unique(at, axis=0)
    cell = max(float(np.ptp(at, axis=0).max()) / 2000, 8.0 * near)
    long = np.hypot(*(b - a).T)
    many = np.maximum(np.ceil(long / cell), 1).astype(np.int64)
    k = np.repeat(np.arange(len(at)), many)  # each edge in pieces no longer than a cell, and each piece in the cells about it
    i = np.arange(len(k)) - np.repeat(np.r_[0, np.cumsum(many)[:-1]], many)
    p, q = (a[k] + (b - a)[k] * ((i + e) / many[k])[:, None] for e in (0, 1))
    low, high = np.floor((np.minimum(p, q) - near) / cell).astype(np.int64), np.floor((np.maximum(p, q) + near) / cell).astype(np.int64)
    wide = 1 << 32
    cells, edges = [], []
    for x in range(3):
        for y in range(3):
            here = (low[:, 0] + x <= high[:, 0]) & (low[:, 1] + y <= high[:, 1])
            cells.append((low[here, 0] + x) * wide + low[here, 1] + y), edges.append(k[here])
    pairs = np.unique(np.stack([np.concatenate(cells), np.concatenate(edges)], axis=1), axis=0)
    home = np.floor(corners / cell).astype(np.int64)
    home = home[:, 0] * wide + home[:, 1]
    order = np.argsort(home, kind="stable")
    first, last = np.searchsorted(home[order], pairs[:, 0], "left"), np.searchsorted(home[order], pairs[:, 0], "right")
    n = last - first
    e = np.repeat(pairs[:, 1], n)
    c = order[np.arange(n.sum()) - np.repeat(np.r_[0, np.cumsum(n)[:-1]], n) + np.repeat(first, n)]
    off, way = corners[c] - a[e], (b - a)[e]
    t = np.divide((off * way).sum(1), (way * way).sum(1), out=np.zeros(len(e)), where=long[e] > 0)
    on = (np.abs(off[:, 0] * way[:, 1] - off[:, 1] * way[:, 0]) <= near * long[e]) & (t * long[e] > near) & ((1 - t) * long[e] > near)
    if not on.any():
        return at, rings
    e, c, t = e[on], c[on], t[on]
    new = np.concatenate([at, corners[c]])
    which, where = np.r_[np.arange(len(at)), e], np.r_[np.zeros(len(at)), t]
    order = np.lexsort((where, which))
    return new[order], rings[which[order]]


def _next(rings: np.ndarray) -> np.ndarray:
    to = np.arange(1, len(rings) + 1)
    first = np.flatnonzero(np.r_[True, rings[1:] != rings[:-1]])
    to[np.r_[first[1:], len(rings)] - 1] = first
    return to


def worth(lines: list[np.ndarray], unit: float) -> list[np.ndarray]:
    """For each point of a line the largest error, in radii of the Earth, at which it is still needed (Douglas and Peucker): how far it lies from the
    straight way between its neighbours in the coarser line, in space, so that the ball's own bend counts as any other. Infinite at the ends."""
    if not lines:
        return []
    starts = np.r_[0, np.cumsum([len(p) for p in lines])]
    x, y = np.concatenate(lines).T * np.radians(unit)
    p = np.stack([np.cos(y) * np.cos(x), np.cos(y) * np.sin(x), np.sin(y)], axis=1)
    out = np.zeros(len(p))
    out[starts[:-1]] = out[starts[1:] - 1] = np.inf
    i, j = starts[:-1], starts[1:] - 1
    limit = np.full(len(i), np.inf)
    while True:
        go = j - i > 1
        i, j, limit = i[go], j[go], limit[go]
        if not len(i):
            break
        n = j - i - 1
        first = np.r_[0, np.cumsum(n)[:-1]]
        which = np.repeat(np.arange(len(i)), n)
        q = np.arange(len(which)) - first[which] + i[which] + 1
        r, s = p[i], p[j] - p[i]
        long = (s * s).sum(1)
        off = p[q] - r[which]
        t = np.clip(np.divide((off * s[which]).sum(1), long[which], out=np.zeros(len(q)), where=long[which] > 0), 0, 1)
        e = np.linalg.norm(off - t[:, None] * s[which], axis=1)
        most = np.maximum.reduceat(e, first)
        top = np.flatnonzero(e == most[which])
        top = top[np.unique(which[top], return_index=True)[1]]
        k = q[top]
        out[k] = limit = np.minimum(most, limit)
        more = most > 1e-9  # what is left is straight
        i, j, limit = np.r_[i[more], k[more]], np.r_[k[more], j[more]], np.r_[limit[more], limit[more]]
    return np.split(out, starts[1:-1])


def lines_of(at: np.ndarray, rings: np.ndarray, owners: np.ndarray, unit: float) -> list[tuple[tuple, tuple, np.ndarray]]:
    """The lines between areas: whose is on the left, whose on the right, and the points in units. `at`: the points of closed rings, one after
    another; `rings`: which ring each is of; `owners`: whose each ring is, a number. Outer rings go one way round and holes the other. What a ring
    has along the poles, and what the same owner has on both sides, is no line: so areas of one owner that touch are one, and cuts at
    180 degrees are gone. Areas may overlap: a line then has all whose it is."""
    turn, half, pole = round(360 / unit), round(180 / unit), round(90 / unit)
    at, rings = _met(at, rings, half, max(round(2e-3 / unit), 1))
    while len(at) and (still := (at == at[to := _next(rings)]).all(1)).any():
        at, rings = at[~still], rings[~still]
    if not len(at):
        return []
    key = (at[:, 0] % turn) * (2 * pole + 1) + at[:, 1] + pole
    _, u = np.unique(key, return_inverse=True)
    v, who = u[to], owners[rings]
    count = int(u.max()) + 1
    real = (u != v) & ~((np.abs(at[:, 1]) >= pole - 2) & (np.abs(at[to, 1]) >= pole - 2))
    ahead = u < v
    _, edge = np.unique(np.where(ahead, u, v) * count + np.where(ahead, v, u), return_inverse=True)
    edges, people = int(edge.max()) + 1, int(owners.max()) + 1

    # Who is on which side of each edge, and nobody who is on both.
    side = np.unique((edge[real] * people + who[real]) * 2 + ahead[real])
    both = np.flatnonzero(side[1:] >> 1 == side[:-1] >> 1)
    side = np.delete(side, np.r_[both, both + 1])
    of, owner, way = side // 2 // people, side // 2 % people, side % 2
    marks = np.random.default_rng(1).integers(0, 1 << 63, (people, 2), dtype=np.uint64)
    sides = np.zeros((edges, 2), np.uint64)  # a number for whose it is, seen along the edge and against it
    np.add.at(sides[:, 1], of, marks[owner, way])
    np.add.at(sides[:, 0], of, marks[owner, 1 - way])
    there = np.zeros(edges, bool)
    there[of] = True

    here = real & there[edge]
    seen = sides[edge, ahead.astype(int)]
    before = np.empty(len(to), np.int64)
    before[to] = np.arange(len(to))
    ways = np.unique(np.r_[u[here] * edges + edge[here], v[here] * edges + edge[here]]) // edges
    ends = np.bincount(ways, minlength=count) != 2
    ends[u[~here]] = ends[v[~here]] = True
    ends[u[here & here[before] & (seen != seen[before])]] = True
    cut = ends[u]

    out, done = [], set()
    first = np.flatnonzero(np.r_[True, rings[1:] != rings[:-1]])
    whose = np.searchsorted(of, np.arange(edges + 1))
    for a, b in zip(first, np.r_[first[1:], len(rings)]):
        cuts = np.flatnonzero(cut[a:b])
        n = b - a
        closed = not len(cuts)
        for i, j in [(0, n)] if closed else zip(cuts, np.r_[cuts[1:], cuts[0] + n]):
            if not here[a + i]:
                continue
            k = a + np.arange(i, j + 1) % n
            name = int(edge[k[:-1]].min())
            if name in done:
                continue
            done.add(name)
            p = at[k].copy()
            step = np.diff(p[:, 0])
            p[1:, 0] = p[0, 0] + np.cumsum((step + half) % turn - half)
            e = edge[k[0]]
            mine = slice(whose[e], whose[e + 1])
            left = way[mine] == ahead[k[0]]
            out.append((tuple(owner[mine][left].tolist()), tuple(owner[mine][~left].tolist()), p))
    return joined(out, turn)


def _met(at: np.ndarray, rings: np.ndarray, half: int, near: int) -> tuple[np.ndarray, np.ndarray]:
    """Rings that were cut at 180 degrees, with the same latitudes on both sides of the cut, wherever either side has one."""
    on = np.abs(at[:, 0]) == half
    if not on.any():
        return at, rings
    at = at.copy()
    y = np.unique(at[on, 1])
    first = np.maximum.accumulate(np.where(np.r_[True, np.diff(y) > near], np.arange(len(y)), 0))
    at[on, 1] = y[first[np.searchsorted(y, at[on, 1])]]
    y = np.unique(y[first])
    to = _next(rings)
    along = np.flatnonzero(on & on[to] & (at[:, 0] == at[to, 0]))
    a, b = np.searchsorted(y, at[along, 1]), np.searchsorted(y, at[to[along], 1])
    more = {int(k): np.arange(i + 1, j) if j > i else np.arange(i - 1, j, -1) for k, i, j in zip(along, a, b) if abs(j - i) > 1}
    if not more:
        return at, rings
    parts, last = [], 0
    for k, i in more.items():
        parts += [at[last:k + 1], np.c_[np.full(len(i), at[k, 0]), y[i]]]
        last = k + 1
    count = np.ones(len(at), np.int64)
    count[list(more)] += [len(i) for i in more.values()]
    return np.concatenate([*parts, at[last:]]), np.repeat(rings, count)


def joined(lines: list, turn: int) -> list:
    """Lines between the same areas that go on in each other, where no other line meets them, made one."""
    def key(p) -> tuple[int, int]:
        return int(p[0]) % turn, int(p[1])

    at: dict[tuple, set] = {}
    lines = dict(enumerate(lines))
    for i, (_, _, p) in lines.items():
        for q in (p[0], p[-1]):
            at.setdefault(key(q), set()).add(i)
    closed = {i for i, (_, _, p) in lines.items() if key(p[0]) == key(p[-1])}
    for here, who in at.items():
        if len(who) != 2 or who & closed:
            continue
        i, j = who
        (a, b, p), (c, d, q) = lines[i], lines[j]
        if {a, b} != {c, d}:
            continue
        if key(p[-1]) != here:
            a, b, p = b, a, p[::-1]
        if key(q[0]) != here:
            c, d, q = d, c, q[::-1]
        if (a, b) != (c, d):
            continue
        p = np.concatenate([p, q[1:] + [round((p[-1, 0] - q[0, 0]) / turn) * turn, 0]])
        lines[i] = a, b, p
        del lines[j]
        end = key(p[-1])
        at[end] = {i if k == j else k for k in at[end]}
        if key(p[0]) == end:
            closed.add(i)
    return list(lines.values())
