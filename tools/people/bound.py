"""Which bone each point of a generated figure goes with: that of our body next to it, but told through the figure's inside, not through the air: a
sleeve that hangs beside the chest is the arm's, the flank of a thick suit the trunk's. Braids get bones of their own that swing."""
from __future__ import annotations

import re

import numpy as np
from scipy.sparse import coo_matrix, diags
from scipy.ndimage import label
from scipy.optimize import linear_sum_assignment
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import seen as S


def part_of(bone):
    """The part of a body that a bone is of: two of them that come near each other are told apart by the surface between."""
    side = bone[-1] if bone.endswith((".L", ".R")) else ""
    stem = bone[:-2] if side else bone
    if stem.startswith(("finger",)):
        return re.match(r"finger\d", stem)[0] + side
    if stem.startswith(("upperarm", "lowerarm", "wrist")):
        return "arm" + side
    if stem.startswith(("upperleg", "lowerleg", "foot", "toes")):
        return "leg" + side
    return "head" if stem in ("head", "eye") else "trunk"


class Inside:
    """The room that a closed mesh fills, as small cubes, `tall` over 300 wide: how far it is from one place of it to another without leaving it."""

    def __init__(self, m, tall):
        self.a = a = tall / 300
        T = S.triangles(m)[0]
        self.low = m.P.min(0) - 3 * a
        n = np.ceil((m.P.max(0) + 3 * a - self.low) / a).astype(int)
        A, B, C = (m.P[T[:, i]] for i in range(3))
        k = np.ceil(np.maximum(np.linalg.norm(B - A, axis=1), np.linalg.norm(C - A, axis=1)) / (.5 * a)).astype(int) + 1
        wall = np.zeros(n, bool)
        for q in np.unique(k):
            i = np.nonzero(k == q)[0]
            u, v = (x.ravel() for x in np.meshgrid(np.arange(q + 1) / q, np.arange(q + 1) / q))
            u, v = u[u + v <= 1 + 1e-9], v[u + v <= 1 + 1e-9]
            for j in np.array_split(i, max(1, len(i) * len(u) // 4_000_000)):
                X = A[j][:, None] + (B - A)[j][:, None] * u[:, None] + (C - A)[j][:, None] * v[:, None]
                wall[tuple(((X.reshape(-1, 3) - self.low) / a).astype(int).T)] = True
        of, _ = label(~wall)
        room = (of != of[0, 0, 0]) & ~wall
        at = np.full(n, -1)
        self.at = np.argwhere(room)
        at[room] = np.arange(len(self.at))
        self.tree = cKDTree(self.low + (self.at + .5) * a)
        i, j, w = [], [], []
        for d in ((x, y, z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (-1, 0, 1) if (x, y, z) > (0, 0, 0)):
            q = at[tuple((self.at + d).T)]
            i.append(np.nonzero(q >= 0)[0]), j.append(q[q >= 0]), w.append(np.full((q >= 0).sum(), a * np.linalg.norm(d)))
        self.ways = tuple(np.concatenate(x) for x in (i, j, w))

    def far(self, X, groups, most):
        """How far each place of `X` is from each of `groups` of places, through the inside; infinite where nothing leads there within `most`."""
        n, (i, j, w) = len(self.at), self.ways
        I, J, D = [i, j], [j, i], [w, w]
        for k, Y in enumerate(groups):
            d, q = self.tree.query(Y)
            ok = d < .05 * 300 * self.a
            least = np.full(n, np.inf)
            np.minimum.at(least, q[ok], d[ok])
            q = np.nonzero(np.isfinite(least))[0]
            I.append(np.full(len(q), n + k)), J.append(q), D.append(least[q] + 1e-6)
        G = coo_matrix((np.concatenate(D), (np.concatenate(I), np.concatenate(J))), (n + len(groups),) * 2).tocsr()
        d, q = self.tree.query(X)
        out = np.stack([dijkstra(G, indices=n + k, limit=most)[q] + d for k in range(len(groups))], 1)
        out[d > 4 * self.a] = np.inf
        return out


def by_surface(m, P, T, W0, names, inside=None, told=None, ask=False):
    """The bones of a mesh's points from our body `(P, T)` with weights `W0`. `told`: for each point 1 where it is an arm's for sure, -1 where it is
    surely none's; `ask`: only which part each point lies nearest to, and the names of the parts."""
    parts = sorted({part_of(n) for n in names})
    of = np.array([parts.index(part_of(n)) for n in names])
    share = np.stack([W0[:, of == i].sum(1) for i in range(len(parts))], 1)
    main = share.argmax(1)
    used = np.unique(T)
    N, Tm = S.normals(P, T), S.triangles(m)[0]
    n = S.normals(m.P, Tm)
    near, by = np.full((len(m.P), len(parts)), np.inf), np.zeros((len(m.P), len(parts), W0.shape[1]), np.float32)
    lots = [used[main[used] == i] for i in range(len(parts))]
    for i, q in enumerate(lots):
        d, j = cKDTree(P[q]).query(m.P, 6)
        turned = np.einsum("nkj,nj->nk", N[q[j]], n) < 0
        d = d * np.where(turned, 1.6, 1.0) + 1e-6  # what faces the other way is the other side of something
        near[:, i] = d.min(1)
        w = 1 / d ** 2
        by[:, i] = (W0[q[j]] * w[..., None]).sum(1) / w.sum(1)[:, None]
    if inside is not None:
        far = inside.far(m.P, [P[q] for q in lots], 90 * inside.a)
        led = np.isfinite(far).any(1)
        near[led] = far[led]
    # A limb is thin: what lies further from it than a thick sleeve does (a pack beside the shoulder, a coat's skirt) is the trunk's.
    limb = np.array([not q.startswith(("trunk", "head")) for q in parts])
    x = np.clip((near / np.ptp(P[used, 2]) - .048) / .04, 0, 1)
    near = near * (1 + 2.5 * limb * x)
    if ask:
        return near, parts
    if told is not None:
        arms = np.array([q.startswith(("arm", "finger")) for q in parts])
        near = np.where((told == 1)[:, None] & ~arms | (told == -1)[:, None] & arms, 9.0, near)
    X = by[np.arange(len(m.P)), near.argmin(1)].astype(float)
    two = np.sort(near, 1)[:, :2]
    sure = np.clip(1.25 - 1.5 * two[:, 0] / two[:, 1], 0, 1)
    E = np.unique(np.sort(np.concatenate([Tm[:, [0, 1]], Tm[:, [1, 2]], Tm[:, [2, 0]]]), 1), axis=0)
    E = E[E[:, 0] != E[:, 1]]
    w = 1 / np.maximum(np.linalg.norm(m.P[E[:, 0]] - m.P[E[:, 1]], axis=1), 1e-5)
    A = coo_matrix((np.r_[w, w], (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (len(m.P),) * 2).tocsr()
    A = diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1e-9)) @ A
    # A piece of the mesh on which nothing is sure (a button) goes by what lies next to it.
    _, piece = connected_components(A, directed=False)
    best = np.zeros(piece.max() + 1)
    np.maximum.at(best, piece, sure)
    hold = np.where(best[piece] < .15, .5, .25 * sure ** 1.5 + 1e-5)
    G = (diags(np.ones(len(m.P)) + hold) - A).tocsc()
    X = splu(G).solve(hold[:, None] * X)
    X[X < .012] = 0
    return X / np.maximum(X.sum(1, keepdims=True), 1e-9)


def large(m, on, least):
    """Of the points that are `on` those that hang together with no fewer than so many."""
    from scipy.sparse.csgraph import connected_components

    A = S.joined(m)
    A = diags(on.astype(float)) @ A @ diags(on.astype(float))
    A.eliminate_zeros()
    _, of = connected_components(A, directed=False)
    return on & (np.bincount(of)[of] >= least)


def _joined(m):
    """Each point's neighbours along the faces, and their mean as a matrix."""
    A = S.joined(m)
    return A, diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A


class Arm:
    """An arm that hangs on the flank as one piece with it, as generators melt a thick sleeve and a coat together. `on`: its points; `seam`: the faces
    below the armpit that lie half on it, or None where it hangs free."""


    def __init__(self, m, near, parts, joints, side):
        self.a, self.b = joints[f"upperarm01.{side}"], joints[f"lowerarm01.{side}"]
        v = self.b - self.a
        # Of the upper arm's length: what lies nearer to the shoulder is the armpit, and stays; more of it where the arm stands well away from the flank.
        self.FREE = .38 if np.degrees(np.arccos(-v[2] / np.linalg.norm(v))) < 30 else .75
        arm = [i for i, q in enumerate(parts) if q.endswith(side) and q.startswith(("arm", "finger"))]
        rest = [i for i in range(len(parts)) if i not in arm]
        _, mean = _joined(m)
        x = (near[:, arm].min(1) < near[:, rest].min(1)).astype(float)
        for _ in range(12):
            x = .5 * x + .5 * (mean @ x)
        self.on = x > .5
        k = self.on[m.F[:, :3]].sum(1)
        self.seam = (k > 0) & (k < 3) & (self.along(m.P)[m.F[:, :3]] > self.FREE).all(1)
        self.grown = self.seam.sum() > 24

    def along(self, P):
        v = self.b - self.a
        return (P - self.a) @ v / (v @ v)

    def told(self, P, on, tall):
        """1 for what is this arm's for sure, -1 for what is next to it and isn't."""
        u = self.along(P)
        far = np.linalg.norm(P - self.a - np.maximum(u, 0)[:, None] * (self.b - self.a), axis=1)
        return np.where(u < self.FREE + .06, 0, np.where(on, 1, np.where(far < .12 * tall, -1, 0)))


class Braid:
    """Hair that hangs at a side in one strand from the ear's height: its line, and what of a mesh is of it. Its points go with the head and with its
    own three bones by their place along it alone, so two meshes that share it share its weights."""

    def __init__(self, side, line, wide):
        self.side, self.line, self.wide = side, line, wide
        self.tree = cKDTree(line)
        self.at = line[[0, len(line) // 3, 2 * len(line) // 3, -1]]
        self.names = [f"lock.{side}.{i}" for i in (1, 2, 3)]

    def along(self, X):
        d, i = self.tree.query(X)
        return i / (len(self.line) - 1) * 3, d

    def weights(self, X):
        """For the head and the three bones."""
        u, _ = self.along(X)
        step = lambda a, b: (t := np.clip((u - a) / (b - a), 0, 1)) * t * (3 - 2 * t)  # noqa: E731
        s = [np.ones(len(X)), step(.05, .6), step(.6, 1.4), step(1.6, 2.4), np.zeros(len(X))]
        return np.stack([s[i] - s[i + 1] for i in range(4)], 1)

    def of(self, m, hair):
        """Which points of a mesh are of it: hair near its line, with what lies in it (a tie), without specks."""
        A, mean = _joined(m)
        near = (self.along(m.P)[1] < 1.7 * self.wide) & (m.P[:, 2] < self.line[0, 2] + .5 * self.wide)
        x = hair.copy()
        for _ in range(4):
            x = .5 * x + .5 * (mean @ x)
        on = near & (x > .4)
        for this, least in ((True, 150), (False, 250)):
            k = np.nonzero((on == this) & near)[0]
            _, of = connected_components(A[k][:, k], directed=False)
            n = np.bincount(of)
            edge = np.zeros(len(n), bool)  # what goes on beyond the line's neighbourhood isn't an island in it
            if not this:
                edge[of[np.asarray(A[k][:, np.nonzero(~near)[0]].sum(1)).ravel() > 0]] = True
            on[k[(n[of] < least) & ~edge[of]]] = not this
        return on


def braids(meshes, hair, chin, ear, tall, log=print):
    """The braids and long tails that hang at the sides of a head, from two meshes that share them. `hair`: how much each point is of hair."""
    out = []
    for side, x in (("L", 1), ("R", -1)):
        Y = []
        for m, h in zip(meshes, hair):
            on = np.nonzero((h > .35) & (m.P[:, 0] * x > .012 * tall) & (m.P[:, 2] < ear[2]))[0]
            _, of = connected_components(_joined(m)[0][on][:, on], directed=False)
            n = np.bincount(of)
            high = np.full(len(n), -np.inf)
            np.maximum.at(high, of, m.P[on, 2])  # it comes down from the head: a brown shoe is no hair
            Y.append(m.P[on[(n[of] > 80) & (high[of] > chin[2] - .09 * tall)]])
        Y = np.concatenate(Y)
        if len(Y) < 250 or (low := np.percentile(Y[:, 2], .5)) > chin[2] - .08 * tall or low < chin[2] - .5 * tall:
            continue
        z = np.linspace(ear[2], low, 13)
        half, line, wide = .6 * (z[0] - z[1]), [], []
        for q in z:
            k = Y[np.abs(Y[:, 2] - q) < half]
            if q > chin[2]:  # above it other hair is beside it: what hangs straight above its middle part
                k = k[np.linalg.norm(k[:, :2] - np.median(Y[np.abs(Y[:, 2] - chin[2]) < 2 * half][:, :2], 0), axis=1) < .03 * tall]
            if len(k) < 8:
                k = np.array([line[-1]]) if line else Y[np.abs(Y[:, 2] - q).argsort()[:40]]
            a, b = np.percentile(k[:, :2], (6, 94), axis=0)
            line.append(np.r_[(a + b) / 2, q]), wide.append(np.linalg.norm(b - a) / 2 / 2 ** .5)
        line, wide = np.array(line), float(np.median(wide[3:]))
        for _ in range(2):
            line[1:-1, :2] = .5 * line[1:-1, :2] + .25 * (line[:-2, :2] + line[2:, :2])
        t = np.linspace(0, 12, 241)
        out.append(Braid(side, np.stack([np.interp(t, np.arange(13), line[:, i]) for i in range(3)], 1), wide))
        log(f"a braid hangs at the {'left' if side == 'L' else 'right'}, {z[0] - low:.2f} m long and {2 * wide * 100:.0f} cm wide: three bones of its own")
    return out


def _rings(F, at, P=None):
    """The closed rings that the edges `at` (face, corner) make, each a list of (point, face, corner). With the points `P` lines that don't close are
    rings too, as those of a seam that ends at an armpit: each end is led on to the beginning that keeps all the ways between them shortest."""
    a, b = F[at[:, 0], at[:, 1]], F[at[:, 0], (at[:, 1] + 1) % 3]
    out, lines, left = [], [], {}
    for i, p in enumerate(a):
        left.setdefault(int(p), []).append(i)
    begins = [int(p) for p in np.setdiff1d(a, b)]
    while left:
        way, seen = [], {}
        while begins and begins[-1] not in left:
            begins.pop()
        p = begins.pop() if begins else next(iter(left))
        while p in left:
            i = left[p].pop()
            if not left[p]:
                del left[p]
            seen[p] = len(way)
            way.append(i)
            p = int(b[i])
            if p in seen:  # a ring is closed; what led to it goes on
                k = seen[p]
                if len(way) - k > 2:
                    out.append(way[k:])
                for q in way[k:]:
                    seen.pop(int(a[q]), None)
                way = way[:k]
        if way:
            lines.append(way)
    if P is not None and lines:
        far = np.linalg.norm(P[[b[w[-1]] for w in lines]][:, None] - P[[a[w[0]] for w in lines]][None], axis=2)
        to, todo = dict(zip(*linear_sum_assignment(far))), set(range(len(lines)))
        while todo:
            i = first = min(todo)
            ring = []
            while i in todo:
                todo.remove(i)
                ring += lines[i]
                i = to[i]
            if len(ring) > 5 and i == first:
                out.append(ring)
    return [at[r] for r in out]


def _sheet(X):
    """Triangles of the least area over a ring of points."""
    n = len(X)
    best, cut = np.zeros((n, n)), np.zeros((n, n), int)
    for s in range(2, n):
        i = np.arange(n - s)
        j = i + s
        k = i[:, None] + np.arange(1, s)
        area = np.linalg.norm(np.cross(X[k] - X[i][:, None], X[j][:, None] - X[i][:, None]), axis=2)
        c = best[i[:, None], k] + best[k, j[:, None]] + area
        q = c.argmin(1)
        best[i, j], cut[i, j] = c[i, q], k[i, q]
    out, todo = [], [(0, n - 1)]
    while todo:
        i, j = todo.pop()
        if j - i > 1:
            k = cut[i, j]
            out.append((i, k, j))
            todo += [(i, k), (k, j)]
    return np.array(out)


def _finer(X, t, rounds=3):
    """A sheet over a ring of points `X` with points of its own in it, drawn smooth from the ring: its points, its triangles, and the ring's shares in
    each point."""
    n, w = len(X), np.eye(len(X))
    ring = {(i, (i + 1) % n) for i in range(n)} | {((i + 1) % n, i) for i in range(n)}
    step = 1.5 * np.median(np.linalg.norm(X - np.roll(X, 1, 0), axis=1))
    for _ in range(rounds):
        E, back = np.unique(np.sort(t[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2), 1), axis=0, return_inverse=True)
        Q = w @ X
        split = np.array([(int(a), int(b)) not in ring for a, b in E]) & (np.linalg.norm(Q[E[:, 0]] - Q[E[:, 1]], axis=1) > step)
        if not split.any() or len(t) > 6000:
            break
        at = np.where(split, len(w) + np.cumsum(split) - 1, -1)
        w = np.concatenate([w, w[E[split]].mean(1)])
        out = []
        for (a, b, c), (x, y, z) in zip(t, at[back.reshape(-1, 3)]):
            for _ in range(3):  # turned until the first side is split and, of two, the last isn't
                if x >= 0 and not (y < 0 <= z):
                    break
                a, b, c, x, y, z = b, c, a, y, z, x
            k = int(x >= 0) + int(y >= 0) + int(z >= 0)
            out += [(a, b, c)] if k == 0 else [(a, x, c), (x, b, c)] if k == 1 else [(a, x, c), (x, y, c), (x, b, y)] if k == 2 else [(a, x, z), (x, b, y), (z, y, c), (x, y, z)]
        t = np.array(out)
    if len(w) > n:
        E = np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
        A = coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (len(w),) * 2).tocsr()[n:]
        s = np.asarray(A.sum(1)).ravel()
        w[n:] = splu((diags(s) - A[:, n:]).tocsc()).solve(A[:, :n].toarray())
    return w @ X, t, w


def _stamp(P, F, uv, clean):
    """Colours a sheet as a piece of cloth of its size beside it is coloured, the whole pattern of it taken over: `(points, triangles) -> their places in
    the picture`."""
    G = np.nonzero(clean[F].all(1))[0]
    mids = P[F[G]].mean(1)
    tree = cKDTree(mids)

    def look(q, t):
        X = q[t].mean(1)
        c = X.mean(0)
        wide = max(np.percentile(np.linalg.norm(X - c, axis=1), 95), 1e-3)
        _, _, V = np.linalg.svd(X - c, full_matrices=False) if len(X) > 2 else (0, 0, np.eye(3))
        best = None
        for a in np.arange(16) / 16 * 2 * np.pi:
            for far in (1.3, 1.8, 2.4, 3.2):
                by = (np.cos(a) * V[0] + np.sin(a) * V[1]) * far * wide
                d, i = tree.query(X + by)
                cost = np.percentile(d, 90) / wide + .12 * far
                if best is None or cost < best[0]:
                    best = cost, i, by
        _, i, by = best
        A, B, C = (P[F[G[i], k]] for k in range(3))
        ua, ub, uc = (uv[G[i], k] for k in range(3))
        out = np.zeros((len(t), 3, 2))
        e, f = B - A, C - A
        ee, ef, ff = (e * e).sum(1), (e * f).sum(1), (f * f).sum(1)
        det = np.maximum(ee * ff - ef * ef, 1e-18)
        for k in range(3):
            v = q[t[:, k]] + by - A
            x, y = (v * e).sum(1), (v * f).sum(1)
            r, s = np.clip((ff * x - ef * y) / det, -.4, 1.4), np.clip((ee * y - ef * x) / det, -.4, 1.4)
            out[:, k] = ua + r[:, None] * (ub - ua) + s[:, None] * (uc - ua)
        return out
    return look


def cut_loose(m, on, braid, hair, number, top=(), seam=None):
    """Takes a braid off the cloth that a generated mesh melts it into: each gets the faces between them, the cloth is closed where the braid lay on
    it, and the braid at its back. `m.W` holds arrays by point, "#bones" and "#on"; `top`: which bones are the head's and the neck's. An
    arm comes off a flank in the same way: `braid` is None then, and `seam` says at which faces."""
    from people import Mesh

    F, uv = m.F[:, :3], m.uv[:, :3]
    if braid is not None:
        on = on & (braid.weights(m.P)[:, 0] < .85)  # near its root it goes with the head as the hair beside it does
    mine = on[F]
    k = mine.sum(1)
    mixed = (k > 0) & (k < 3) if seam is None else seam
    _, mean = _joined(m)
    P, W, faces, uvs, n = [m.P], {k: [v] for k, v in m.W.items()}, [F[~mixed]], [uv[~mixed]], len(m.P)
    holes = 0
    # What a sheet under a braid is coloured as: cloth so far from the braid that nothing of the hair's colour has run into it.
    by = on.astype(float)
    for _ in range(4):
        by = np.maximum(by, (mean @ by > 0) * 1.0)
    clean = ~on & (by == 0) & (hair < .15) & (m.W["#skin"] < .4)
    cloth = _stamp(m.P, F, uv, clean) if clean.sum() > 200 else None
    plain = []
    for own, sign in ((on, 1), (~on, -1)):
        if braid is None:  # an arm's sheet is coloured as its sleeve is a little way off the seam, a flank's as the flank there
            by = (~own).astype(float)
            for _ in range(5):
                by = np.maximum(by, (mean @ by > 0) * 1.0)
            good, worn = own & (by == 0), m.W["#skin"] < .5
            if (good & worn).any():  # not of a bare arm's colour where a sleeve is near; but a cream shirt is like skin too
                good &= worn | (cKDTree(m.P[good & worn]).query(m.P)[0] > .035 * np.ptp(m.P[:, 2]))
            good = np.nonzero(good)[0]
            one = np.full(len(m.P), -1)
            one[F.ravel()] = np.arange(F.size)
            good = good[one[good] >= 0]
            plain.append((cKDTree(m.P[good]), uv.reshape(-1, 2)[one[good]]) if len(good) > 50 else None)
        # This side's faces up to the last that has a point of it; the points beyond are its own again, drawn in half way and coloured as it is.
        f, u = F[mixed], uv[mixed]
        kk = own[f]
        ids = np.unique(f[~kk])
        A = mean[ids].multiply(own[None].astype(float)).tocsr()
        w = np.maximum(np.asarray(A.sum(1)).ravel(), 1e-9)[:, None]
        P.append(.5 * m.P[ids] + .5 * (A @ m.P) / w)
        W["#hair"].append((A @ m.W["#hair"][:, None])[:, 0] / w[:, 0])
        W["#bones"].append((A @ m.W["#bones"]) / w)
        W["#skin"].append(np.asarray(A @ m.W["#skin"][:, None])[:, 0] / w[:, 0])
        W["#on"].append(np.full(len(ids), number if sign > 0 else -1))
        if "#cloth" in W:
            W["#cloth"].append(np.asarray(A @ m.W["#cloth"][:, None])[:, 0] / w[:, 0])
        back = np.full(len(m.P), -1)
        back[ids] = n + np.arange(len(ids))
        n += len(ids)
        g = np.where(kk, f, back[f])
        c = np.where(kk[..., None], u, u[np.arange(len(f)), kk.argmax(1)][:, None])
        faces.append(g), uvs.append(c)
        # And a sheet over each hole.
        E = g[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2)
        new = (E >= len(m.P)).all(1)
        key = {(int(a), int(b)) for a, b in E[new]}
        at = np.argwhere(np.array([(int(b), int(a)) not in key for a, b in E]).reshape(-1, 3) & new.reshape(-1, 3))
        soft = np.concatenate(W["#hair"]) < .5
        X = np.concatenate(P)
        for r in _rings(g, at, X if braid is None else None):
            if not 3 <= len(r) <= 900:
                continue
            if braid is not None and sign < 0:  # what hair is in the ring is stepped over: the cloth goes on under it
                r = r[soft[g[r[:, 0], r[:, 1]]]]
                if len(r) < 3:
                    continue
            p = g[r[:, 0], r[:, 1]]
            t, tone = _sheet(X[p])[:, ::-1], c[r[:, 0], r[:, 1]]
            bones = np.concatenate(W["#bones"])[p]
            if braid is not None and sign < 0:  # no web from the hair to the cloth, none from the head to a shoulder
                far = np.ptp(bones[:, top].sum(1)[t], axis=1)
                t = t[far < .35]
                if not len(t):
                    continue
            q, t, w = _finer(X[p], t)
            P.append(q[len(p):]), W["#bones"].append((w @ bones)[len(p):])
            new = len(q) - len(p)
            W["#hair"].append(np.full(new, float(sign > 0 and braid is not None))), W["#on"].append(np.full(new, number if sign > 0 else -1)), W["#skin"].append(np.zeros(new))
            if "#cloth" in W:
                W["#cloth"].append(np.full(new, float(sign < 0 or braid is None)))
            if braid is None and plain[-1] is not None:
                look = np.repeat(plain[-1][1][plain[-1][0].query(q[t].mean(1))[1]][:, None], 3, 1)
            else:
                look = np.repeat(tone[cKDTree(X[p]).query(q[t].mean(1))[1]][:, None], 3, 1) if sign > 0 or cloth is None else cloth(q, t)
            faces.append(np.r_[p, n + np.arange(new)][t]), uvs.append(look)
            n += new
            holes += 1
    if braid is None:  # in the armpit, where the seam ends, both sheets hang on one line: what is left open between them
        g, c, X = np.concatenate(faces), np.concatenate(uvs), np.concatenate(P)
        E = g[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2)
        key, was = ({(int(a), int(b)) for a, b in e} for e in (E, F[:, [[0, 1], [1, 2], [2, 0]]].reshape(-1, 2)))
        at = np.argwhere(np.array([(int(b), int(a)) not in key and ((int(a), int(b)) not in was or (int(b), int(a)) in was) for a, b in E]).reshape(-1, 3))
        for r in _rings(g, at):
            if len(r) < 60:
                p = g[r[:, 0], r[:, 1]]
                t = _sheet(X[p])[:, ::-1]
                tone = c[r[:, 0], r[:, 1]] if plain[-1] is None else plain[-1][1][plain[-1][0].query(X[p])[1]]
                faces.append(p[t]), uvs.append(np.repeat(tone[t[:, :1]], 3, 1))
    F, uv = np.concatenate(faces), np.concatenate(uvs)
    out = Mesh(np.concatenate(P), np.c_[F, F[:, 2]], np.concatenate([uv, uv[:, 2:]], 1), {k: np.concatenate(v) for k, v in W.items()}, {}, m.look, m.pictures, m.divide)
    return out, int(mixed.sum()), holes
