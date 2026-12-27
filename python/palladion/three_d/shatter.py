"""Cuts a closed mesh into pieces that fit into each other: to each place the seed that is nearest, in a space that is bent a little, so that no
break is flat. What was its skin stays where it was, to the bit; the breaks are new."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

import numpy as np

_SKIN = -1  # of a triangle that was there before; of a break, the seed on its other side


@dataclass
class Shard:
    """One piece. `corners`: of each triangle's corners, what was given of the skin's there; nothing of a break's."""

    points: np.ndarray  # triangles x 3 x 3
    corners: np.ndarray  # triangles x 3 x whatever was given
    of: np.ndarray  # of each triangle, _SKIN or the seed beyond the break
    seed: int
    beside: list[tuple[int, np.ndarray, float]] = field(default_factory=list)  # which other shard it breaks from, some places of the break, and its area


def shatter(points: np.ndarray, faces: np.ndarray, corners: np.ndarray, seeds: np.ndarray, rough: float, fine: float, draw: int = 0) -> list[Shard]:
    """`corners`: triangles x 3 x k numbers that go with the skin; `rough`: how far a break strays from flat; `fine`: how long a triangle's side is at most
    where one is made. All lengths in one unit."""
    tris, corners = _finer(np.asarray(points, float)[faces], np.asarray(corners, float), fine)
    bend = _Bend(points, seeds, rough, draw)
    all_ = np.concatenate([bend(tris.reshape(-1, 3)).reshape(-1, 3, 3), tris, corners], 2)  # bent, as it was, what goes with it
    from scipy.spatial import cKDTree

    seeds = bend(np.asarray(seeds, float))
    bend.nearest = cKDTree(seeds)
    out: list[Shard] = []
    bent = all_[..., :3].copy()
    for i, beyond in enumerate(_neighbours(seeds)):
        T, of = _Some(all_, bent, np.arange(len(all_)), all_[:0]), np.full(len(all_), _SKIN)
        beyond = sorted(beyond, key=lambda j: (float(((seeds[j] - seeds[i]) ** 2).sum()), j))
        for j in beyond:
            T, of = _cut(T, of, seeds[i], seeds[j], i, j, fine, bend)
            if not len(T):
                break
        T = T.whole()
        for some in _apart(T) if len(T) else ():
            t = T[some]
            if _volume(t[:, :, 3:6]) > 1e-9 * np.ptp(points, 0).max() ** 3:
                out.append(Shard(t[:, :, 3:6], t[:, :, 6:], of[some], i))
    _meet(out)
    return out


class _Bend:
    """Space bent by a few long waves, so little that no two places come to one."""

    def __init__(self, points: np.ndarray, seeds: np.ndarray, rough: float, draw: int):
        rng = np.random.default_rng((draw, 77))
        volume = float(np.prod(np.maximum(np.ptp(points, 0), 1e-9)))
        size = (volume / max(len(seeds), 1)) ** (1 / 3)  # of a piece
        ways = rng.normal(size=(18, 3))
        ways /= np.linalg.norm(ways, axis=1, keepdims=True)
        scale = np.repeat([1.6, .8, .4], 6) * max(size, 1e-9)
        self.k = ways * (2 * math.pi / scale)[:, None]
        push = rng.normal(size=(18, 3))
        push -= ways * (push * ways).sum(1, keepdims=True)
        push /= np.linalg.norm(push, axis=1, keepdims=True)
        self.a = push * (rough * np.repeat([.45, .22, .1], 6) / math.sqrt(3))[:, None]
        steep = np.linalg.norm(self.a, axis=1) @ np.linalg.norm(self.k, axis=1)
        if steep > .6:
            self.a *= .6 / steep
        self.phase = rng.uniform(0, 2 * math.pi, 18)

    def off(self, p: np.ndarray) -> np.ndarray:
        return np.sin(p @ self.k.T + self.phase) @ self.a

    def __call__(self, p: np.ndarray) -> np.ndarray:
        p, which = np.unique(p + 0., axis=0, return_inverse=True)  # one place goes to one place, to the bit
        return (p + self.off(p))[which.reshape(-1)]

    def back(self, q: np.ndarray) -> np.ndarray:
        p = q.copy()
        for _ in range(60):
            p = q - self.off(p)
        return p


def _finer(tris: np.ndarray, corners: np.ndarray, longest: float) -> tuple[np.ndarray, np.ndarray]:
    """Every side halved until none is longer: by its length alone, so two triangles agree on the side they share."""
    all_ = np.concatenate([tris, corners], 2)
    for _ in range(24):
        a, b = all_, np.roll(all_, -1, 1)
        long = np.linalg.norm(a[..., :3] - b[..., :3], axis=2) > longest
        if not long.any() or len(all_) > 400_000:
            break
        mid, many, out = (a + b) / 2, long.sum(1), [all_[~long.any(1)]]
        three = many == 3
        t, m = all_[three], mid[three]
        out += [np.stack(q, 1) for q in ((t[:, 0], m[:, 0], m[:, 2]), (m[:, 0], t[:, 1], m[:, 1]), (m[:, 2], m[:, 1], t[:, 2]), (m[:, 0], m[:, 1], m[:, 2]))]
        for k in range(3):
            one, two = (many == 1) & long[:, k], (many == 2) & ~long[:, k]
            t, m = np.roll(all_[one], -k, 1), mid[one, k]
            out += [np.stack(q, 1) for q in ((t[:, 0], m, t[:, 2]), (m, t[:, 1], t[:, 2]))]
            t, m1, m2 = np.roll(all_[two], -k, 1), mid[two, (k + 1) % 3], mid[two, (k + 2) % 3]
            out += [np.stack(q, 1) for q in ((t[:, 2], m2, m1), (t[:, 0], t[:, 1], m1), (t[:, 0], m1, m2))]
        all_ = np.concatenate(out)
    return all_[..., :3], all_[..., 3:]


class _Some:
    """Some of the triangles that all pieces begin with, by their numbers, and others that are this piece's own, which count on from there."""

    def __init__(self, all_, bent, ix, own):
        self.all, self.bent, self.ix, self.own = all_, bent, ix, own

    def __len__(self):
        return len(self.ix)

    def places(self):
        n, old = len(self.all), self.ix < len(self.all)
        if old.all():
            return self.bent[self.ix]
        out = np.empty((len(self.ix), 3, 3))
        out[old], out[~old] = self.bent[self.ix[old]], self.own[self.ix[~old] - n, :, :3]
        return out

    def __getitem__(self, some):
        ix, n = self.ix[some], len(self.all)
        old = ix < n
        out = np.empty((len(ix), *self.all.shape[1:]))
        out[old], out[~old] = self.all[ix[old]], self.own[ix[~old] - n]
        return out

    def whole(self):
        return self[slice(None)]

    def but(self, keep, more):
        """Those, and these more."""
        ix, n = self.ix[keep], len(self.all)
        mine = ix >= n
        ix[mine] = n + np.arange(int(mine.sum()))
        own = np.concatenate([self.own[self.ix[keep][mine] - n], *more])
        return _Some(self.all, self.bent, np.concatenate([ix, n + np.arange(int(mine.sum()), len(own))]), own)


def _neighbours(seeds: np.ndarray) -> list[list[int]]:
    n = len(seeds)
    if n >= 6:
        from scipy.spatial import Delaunay, QhullError

        try:
            start, to = Delaunay(seeds).vertex_neighbor_vertices
            if all(start[i] < start[i + 1] for i in range(n)):
                return [[int(j) for j in to[start[i]:start[i + 1]]] for i in range(n)]
        except QhullError:
            pass  # they lie in a plane
    return [[j for j in range(n) if j != i] for i in range(n)]


def _cut(T, of, here, there, i, j, fine, bend):
    """What of it is nearer to `here` than to `there`, and closed again."""
    way = there - here
    way /= np.linalg.norm(way)
    at = T.places()
    size = max(1e-300, float(np.abs(at - here).max()))
    d = at - (here + there) / 2
    s = d[..., 0] * way[0] + d[..., 1] * way[1] + d[..., 2] * way[2]  # not by @, whose last bits hang on where in the list a place is
    s[np.abs(s) < 1e-11 * size] = 0
    flat = (s == 0).all(1)
    keep = (s <= 0).all(1)
    if flat.any():  # it lies in the plane: its own skin if it looks out of the piece
        n = np.cross(at[flat, 1] - at[flat, 0], at[flat, 2] - at[flat, 0])
        keep[flat] = n @ way > 0
    if keep.all():
        return T, of
    mixed = (s > 0).any(1) & (s < 0).any(1)
    parts, whose, a, b = [], [of[keep]], [], []
    touching = keep & ~flat  # with a side in the plane
    for k in range(3):
        side = T[touching & (s[:, k] == 0) & (s[:, (k + 1) % 3] == 0)]
        a.append(side[:, k]), b.append(side[:, (k + 1) % 3])
    cut, s, whose_cut = T[mixed], s[mixed], of[mixed]

    def between(p, q, sp, sq):  # the same from both triangles of the side: from the one that comes first in space
        turn = np.zeros(len(p), bool)
        open_ = np.ones(len(p), bool)
        for c in range(3):
            turn |= open_ & (p[:, c] > q[:, c])
            open_ &= p[:, c] == q[:, c]
        p, q = np.where(turn[:, None], q, p), np.where(turn[:, None], p, q)
        sp, sq = np.where(turn, sq, sp), np.where(turn, sp, sq)
        return p + (q - p) * (sp / (sp - sq))[:, None]

    for k in range(3):  # turned so that its first corner is the one that is alone on its side
        r = lambda x: np.roll(x, -k, 1)  # noqa: E731, B023
        t, v = r(cut), r(s)
        # one inside, two not; and one inside, one in the plane, one outside
        one = (v[:, 0] < 0) & (v[:, 1] >= 0) & (v[:, 2] >= 0)
        if one.any():
            q, w = t[one], v[one]
            m1 = np.where((w[:, 1] == 0)[:, None], q[:, 1], between(q[:, 0], q[:, 1], w[:, 0], np.where(w[:, 1] == 0, 1., w[:, 1])))
            m2 = np.where((w[:, 2] == 0)[:, None], q[:, 2], between(q[:, 0], q[:, 2], w[:, 0], np.where(w[:, 2] == 0, 1., w[:, 2])))
            parts.append(np.stack([q[:, 0], m1, m2], 1)), whose.append(whose_cut[one]), a.append(m1), b.append(m2)
        # one outside, two not both in the plane
        two = (v[:, 0] > 0) & (v[:, 1] < 0) & (v[:, 2] < 0)
        if two.any():
            q, w = t[two], v[two]
            m1, m2 = between(q[:, 0], q[:, 1], w[:, 0], w[:, 1]), between(q[:, 0], q[:, 2], w[:, 0], w[:, 2])
            parts += [np.stack([m1, q[:, 1], q[:, 2]], 1), np.stack([m1, q[:, 2], m2], 1)]
            whose += [whose_cut[two], whose_cut[two]]
            a.append(m2), b.append(m1)
    a, b = np.concatenate(a), np.concatenate(b)
    if len(a):
        lid = _lid(a, b, way, here, (here + there) / 2, i < j, fine, bend, T.all.shape[2])
        parts.append(lid), whose.append(np.full(len(lid), j))
    return T.but(keep, parts), np.concatenate(whose)


def _lid(a, b, way, here, middle, first, fine, bend, wide):
    """The break that closes the piece again: the sides a to b go round it as the skin has them, and the lid's own go the other way."""
    x = np.cross(way, np.eye(3)[np.abs(way).argmin()]) * (1 if first else -1)  # the same two axes, up to a turn of the second, from both sides
    x /= np.linalg.norm(x)
    y = np.cross(way, x)
    names, at = {}, []

    def name(p):
        k = p[:3].tobytes()
        if k not in names:
            names[k] = len(at)
            at.append(p)
        return names[k]

    sides = {}
    for p, q in zip(a + 0., b + 0., strict=True):  # no zero below nothing
        u, v = name(p), name(q)
        if u == v:
            continue
        if sides.get((u, v), 0) > 0:
            sides[u, v] -= 1
        else:
            sides[v, u] = sides.get((v, u), 0) + 1  # the lid's way
    edges = [e for e, n in sides.items() for _ in range(n)]
    if not edges:
        return np.zeros((0, 3, wide))
    at = np.array(at)
    flat = np.stack([(at[:, :3] - middle) @ x, (at[:, :3] - middle) @ y], 1)
    loops = _loops(edges, flat)
    inner = _within(loops, flat, fine)
    if len(inner):  # where another seed is nearer the lid is cut away again
        there = middle + inner @ np.stack([x, y])
        inner = inner[np.sqrt(((there - here) ** 2).sum(1)) < bend.nearest.query(there)[0] + 2.5 * fine]
    F = _filled(flat, inner, edges)
    if F is None:
        inner, F = np.zeros((0, 2)), np.concatenate([np.array(f, int).reshape(-1, 3) for f in _eared(loops, flat)] or [np.zeros((0, 3), int)])
    if len(inner):
        new = np.zeros((len(inner), wide))
        new[:, :3] = middle + inner @ np.stack([x, y])
        new[:, 3:6] = bend.back(new[:, :3])
        at = np.concatenate([at, new])
    return at[F]


def _loops(edges, flat):
    after = {}
    for u, v in edges:
        after.setdefault(u, []).append(v)
    out = []
    for u, _ in edges:
        while after.get(u):
            loop, v = [u], after[u].pop()
            while v != u:
                loop.append(v)
                if not after.get(v):
                    break  # a skin that isn't closed
                to = after[v]
                if len(to) > 1:  # two loops meet in a point: the one that turns most to the left
                    d = flat[v] - flat[loop[-2]]
                    turns = [math.atan2(d[0] * (e := flat[w] - flat[v])[1] - d[1] * e[0], d @ e) for w in to]
                    v = to.pop(int(np.argmax(turns)))
                else:
                    v = to.pop()
            if len(loop) > 2:
                out.append(loop)
    return out


def _inside(p, loops, flat):
    """Of places, how often the loops go round each, by where a line to the right meets them."""
    n = np.zeros(len(p), int)
    if not loops or not len(p):
        return n
    a, b = (np.concatenate([np.roll(flat[loop], -k, 0) for loop in loops]) for k in (0, 1))
    slant = a[:, 1] != b[:, 1]
    a, b = a[slant], b[slant]
    order = np.argsort(p[:, 1], kind="stable")
    y = p[order, 1]
    low, high = np.minimum(a[:, 1], b[:, 1]), np.maximum(a[:, 1], b[:, 1])
    first, last = np.searchsorted(y, low), np.searchsorted(y, high)  # low <= y < high
    many = last - first
    side = np.repeat(np.arange(len(a)), many)
    at = order[np.arange(len(side)) - np.repeat(np.cumsum(many) - many, many) + np.repeat(first, many)]
    u, v = a[side], b[side]
    right = u[:, 0] + (p[at, 1] - u[:, 1]) * (v[:, 0] - u[:, 0]) / (v[:, 1] - u[:, 1]) > p[at, 0]
    np.add.at(n, at[right], np.where(v[right, 1] > u[right, 1], 1, -1))
    return n


def _within(loops, flat, fine):
    """Places inside of a break, some way from its rim, the same from both of its sides."""
    from scipy.spatial import cKDTree

    if not loops:
        return np.zeros((0, 2))
    used = flat[np.unique(np.concatenate([np.array(q) for q in loops]))]
    low, high = used.min(0), used.max(0)
    step = max(fine, float((high - low).max()) / 60)
    nx, ny = (np.arange(math.floor(low[k] / step) - 1, math.ceil(high[k] / step) + 2) for k in (0, 1))
    g = np.stack(np.meshgrid(nx, ny, indexing="ij"), -1).reshape(-1, 2)
    g = g * step + np.stack([.31 * step * np.sin(12.9 * g[:, 0] + 7.7 * np.abs(g[:, 1])), .31 * step * np.sign(g[:, 1]) * np.sin(9.3 * np.abs(g[:, 1]) + 4.1 * g[:, 0])], 1)
    far = cKDTree(used).query(g)[0]
    g = g[far > .55 * step]
    return g[_inside(g, loops, flat) > 0]


def _filled(flat, inner, edges):
    """Triangles over both, if every side of the rim is one of theirs."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import Delaunay, QhullError

    edges = np.array(edges)
    used = np.unique(edges)
    p = np.concatenate([flat[used], inner])
    if len(p) < 3:
        return None
    try:
        net = Delaunay(p)
    except QhullError:
        return None
    n = len(flat) + len(inner)
    G = np.concatenate([used, len(flat) + np.arange(len(inner))])[net.simplices]
    rim = np.unique(edges[:, 0] * n + edges[:, 1])
    if np.isin(edges[:, 1] * n + edges[:, 0], rim).any():
        return None
    # What is in is told from outside inward by the sides of the rim that are passed on the way, and which way a triangle turns by theirs: never
    # by its own numbers alone, as many are so thin that these say nothing.
    u, v, beyond = G[:, [1, 2, 0]], G[:, [2, 0, 1]], net.neighbors
    wall = np.isin(u * n + v, rim) | np.isin(v * n + u, rim)
    t, k = np.nonzero((beyond >= 0) & ~wall)
    many, of = connected_components(coo_matrix((np.ones(len(t)), (t, beyond[t, k])), (len(G), len(G))), directed=False)
    t, k = np.nonzero(beyond < 0)
    is_in = np.full(many, -1)
    is_in[of[t]] = wall[t, k]
    if (is_in[of[t]] != wall[t, k]).any():
        return None  # a side of the rim is none of theirs
    t, k = np.nonzero((beyond >= 0) & wall)
    a, b = of[t], of[beyond[t, k]]
    while (is_in < 0).any():
        next_ = (is_in[a] >= 0) & (is_in[b] < 0)
        if not next_.any():
            return None
        is_in[b[next_]] = 1 - is_in[a[next_]]
    if (is_in[a] == is_in[b]).any() or wall[is_in[of] == 1].sum() != len(rim):
        return None
    inside = is_in[of] == 1
    F, u, v = G[inside], u[inside], v[inside]
    q = np.concatenate([flat, inner])[F]
    back = (q[:, 1, 0] - q[:, 0, 0]) * (q[:, 2, 1] - q[:, 0, 1]) - (q[:, 1, 1] - q[:, 0, 1]) * (q[:, 2, 0] - q[:, 0, 0]) < 0
    F[back] = F[back][:, [0, 2, 1]]
    if _agree(F, rim, n):
        return F
    # Turned by each other, from the rim on.
    F, beyond = G[inside], np.where(beyond >= 0, np.cumsum(inside)[beyond] - 1, -1)[inside]
    side = [[(int(f[(k + 1) % 3]), int(f[(k + 2) % 3])) for k in range(3)] for f in F]
    wall, sides, turned = wall[inside], set(rim.tolist()), {}
    stack = [(int(t), side[t][k][0] * n + side[t][k][1] not in sides) for t, k in zip(*np.nonzero(wall), strict=True)]
    while stack:
        t, other = stack.pop()
        if t in turned:
            if turned[t] != other:
                return None
            continue
        turned[t] = other
        stack += [(int(beyond[t, k]), other if side[t][k][::-1] in side[beyond[t, k]] else not other) for k in range(3) if not wall[t, k]]
    if len(turned) != len(F):
        return None
    return np.array([F[t][[0, 2, 1]] if other else F[t] for t, other in sorted(turned.items())])


def _agree(F, rim, n):
    """Whether triangles pass each side between them once each way, and those of the rim as it goes."""
    there = np.sort(np.concatenate([F[:, k] * n + F[:, (k + 1) % 3] for k in range(3)]))
    if (there[1:] == there[:-1]).any():
        return False
    back = np.concatenate([F[:, (k + 1) % 3] * n + F[:, k] for k in range(3)])
    alone = np.sort((back % n * n + back // n)[~np.isin(back, there)])  # passed one way alone
    return len(alone) == len(rim) and (alone == rim).all()


def _eared(loops, flat):
    """Triangles of each loop with its holes, with no place added."""
    area = [_area2(flat[q]) for q in loops]
    outer = [k for k, a in enumerate(area) if a > 0]
    holes = {k: [] for k in outer}
    for k, a in enumerate(area):
        if a < 0:
            round_ = [o for o in outer if _inside(flat[loops[k][:1]], [loops[o]], flat)[0] > 0]
            if round_:
                holes[min(round_, key=lambda o: area[o])].append(k)
    out = []
    for o in outer:
        ring = list(loops[o])
        for h in sorted(holes[o], key=lambda k: -flat[loops[k]][:, 0].max()):
            ring = _bridged(ring, loops[h], flat)
        out.append(_ears(ring, flat))
    return out


def _area2(p):
    q = np.roll(p, -1, 0)
    return float((p[:, 0] * q[:, 1] - p[:, 1] * q[:, 0]).sum())


def _cross(o, a, b):
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])


def _bridged(ring, hole, flat):
    """The hole is joined to the ring by a cut to a corner that it can see."""
    k = int(np.argmax(flat[hole][:, 0]))
    m = flat[hole[k]]
    p = flat[ring]
    q = np.roll(p, -1, 0)

    def seen(i):
        c = p[i]
        d = c - m
        for a, b in ((p, q), (flat[hole], np.roll(flat[hole], -1, 0))):
            e = b - a
            den = d[0] * e[:, 1] - d[1] * e[:, 0]
            with np.errstate(divide="ignore", invalid="ignore"):
                t = ((a[:, 0] - m[0]) * e[:, 1] - (a[:, 1] - m[1]) * e[:, 0]) / den
                u = ((a[:, 0] - m[0]) * d[1] - (a[:, 1] - m[1]) * d[0]) / den
            if ((t > 1e-9) & (t < 1 - 1e-9) & (u > -1e-9) & (u < 1 + 1e-9)).any():
                return False
        return True

    order = np.argsort(((p - m) ** 2).sum(1), kind="stable")
    i = next((int(i) for i in order if seen(int(i))), int(order[0]))
    return [*ring[: i + 1], *hole[k:], *hole[: k + 1], *ring[i:]]


def _ears(ring, flat):
    out, ring, stuck = [], list(ring), 0
    i = 0
    while len(ring) > 3 and stuck <= 2 * len(ring):
        n = len(ring)
        a, b, c = ring[i - 1], ring[i % n], ring[(i + 1) % n]
        pa, pb, pc = flat[a], flat[b], flat[c]
        turn = _cross(pa, pb, pc)
        fits = turn > 0 or stuck > n  # and rather a wrong one than none
        if turn > 0 and stuck <= n:
            others = flat[[v for v in ring if v not in (a, b, c)]] if n > 3 else np.zeros((0, 2))
            if len(others):
                fits = not ((_crosses(pa, pb, others) >= 0) & (_crosses(pb, pc, others) >= 0) & (_crosses(pc, pa, others) >= 0)).any()
        if fits:
            if turn != 0:
                out.append((a, b, c))
            ring.pop(i % n)
            stuck = 0
            i = (i % n) % len(ring) if len(ring) else 0
        else:
            i, stuck = (i + 1) % n, stuck + 1
    if len(ring) == 3 and _cross(*(flat[v] for v in ring)) > 0:
        out.append(tuple(ring))
    return out


def _crosses(o, a, p):
    return (a[0] - o[0]) * (p[:, 1] - o[1]) - (a[1] - o[1]) * (p[:, 0] - o[0])


def _volume(t):
    o = t.reshape(-1, 3).mean(0)
    return float(np.einsum("ij,ij->i", t[:, 0] - o, np.cross(t[:, 1] - o, t[:, 2] - o)).sum() / 6)


def _apart(T):
    """The triangles of each lot that hang together by their corners."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    p = (T[..., :3] + 0.).reshape(-1, 3)
    _, name = np.unique(p, axis=0, return_inverse=True)
    f = name.reshape(-1, 3)
    n = int(name.max()) + 1
    lots = connected_components(coo_matrix((np.ones(2 * len(f)), (np.concatenate([f[:, 0], f[:, 1]]), np.concatenate([f[:, 1], f[:, 2]]))), (n, n)), directed=False)[1][f[:, 0]]
    if lots.max() == 0:
        return [np.arange(len(T))]
    # A hollow's inside is no piece of its own: it goes with the lot that is round it.
    out = {k: np.flatnonzero(lots == k) for k in range(int(lots.max()) + 1)}
    hollow = [k for k, q in out.items() if _volume(T[q][..., :3]) < 0]
    solid = [k for k in out if k not in hollow]
    if not solid:
        return []
    for k in hollow:
        mid = T[out[k]][..., :3].reshape(-1, 3)
        box = [o for o in solid if (T[out[o]][..., :3].reshape(-1, 3).min(0) <= mid.min(0)).all() and (T[out[o]][..., :3].reshape(-1, 3).max(0) >= mid.max(0)).all()] or solid
        o = min(box, key=lambda o: _volume(T[out[o]][..., :3]))
        out[o] = np.concatenate([out[o], out[k]])
    return [np.sort(out[k]) for k in solid]


def _meet(all_: list[Shard]) -> None:
    """Who breaks from whom: of two pieces, where the breaks between their seeds lie on each other."""
    from scipy.spatial import cKDTree

    by: dict[int, list[int]] = {}
    for k, s in enumerate(all_):
        by.setdefault(s.seed, []).append(k)
    for k, s in enumerate(all_):
        for j in np.unique(s.of[s.of != _SKIN]):
            t = s.points[s.of == j]
            mid = t.mean(1)
            area = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) / 2
            near, who = np.full(len(t), np.inf), np.full(len(t), -1)
            for o in by.get(int(j), []):
                q = all_[o]
                if o <= k or not (q.of == s.seed).any():
                    continue
                far = cKDTree(q.points[q.of == s.seed].reshape(-1, 3)).query(mid)[0]
                closer = far < near
                near[closer], who[closer] = far[closer], o
            size = float(np.sqrt(area.max()))
            for o in np.unique(who[(who >= 0) & (near < 2 * size)]):
                mine = (who == o) & (near < 2 * size)
                s.beside.append((int(o), _spread(mid[mine], area[mine]), float(area[mine].sum())))


def _spread(p, area):
    """Up to four of the places, as far from each other as they lie."""
    pick = [int(((p - np.average(p, axis=0, weights=np.maximum(area, 1e-300))) ** 2).sum(1).argmax())]
    far = ((p - p[pick[0]]) ** 2).sum(1)
    while len(pick) < 4 and far.max() > 0:
        pick.append(int(far.argmax()))
        far = np.minimum(far, ((p - p[pick[-1]]) ** 2).sum(1))
    return p[pick]
