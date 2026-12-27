"""Catmull and Clark's division of a mesh, to the surface it goes to, as tables of weights: what moves is only ever the cage.

`Division(sizes, corners, levels)` is of a topology alone. `division(points)` takes moments x points x k, or points x k."""
import numpy as np


class Table:
    """Rows of weights over the points of the level before."""

    def __init__(self, rows, at, w, n):
        order = np.argsort(rows, kind="stable")
        self.rows, self.at, self.w, self.n = rows[order], at[order], w[order], n

    def __call__(self, P):
        out = np.empty((*P.shape[:-2], self.n, P.shape[-1]))
        flat, to = P.reshape(-1, *P.shape[-2:]), out.reshape(-1, *out.shape[-2:])
        for t in range(len(flat)):
            for c in range(P.shape[-1]):
                to[t, :, c] = np.bincount(self.rows, flat[t][self.at, c] * self.w, self.n)
        return out


class Division:
    """`sharp`: pairs of points and how sharp the edge between them is, in levels for which it stays an edge (a border always is).
    `corners_stay`: a point where one face alone lies keeps its place."""

    def __init__(self, sizes, corners, levels, sharp=None, corners_stay=False, n=None):
        sizes, corners = np.asarray(sizes, int), np.asarray(corners, int)
        n = int(corners.max()) + 1 if n is None else n
        self._made, self._levels = (sizes, corners, sharp, corners_stay, n), levels
        pairs, how = (np.zeros((0, 2), int), np.zeros(0)) if sharp is None else (np.asarray(sharp[0], int), np.asarray(sharp[1], float))
        how = np.where(how > 6, np.inf, how)
        pinned = np.bincount(corners, minlength=n) == 1 if corners_stay else np.zeros(n, bool)
        self.tables, level = [], 0
        while level < levels or (np.isfinite(how) & (how > 0)).any():  # what is still half sharp is divided on, and only its first points are kept
            table, z, c, pairs, how, pinned = _once(sizes, corners, n, pairs, how, pinned)
            self.tables.append(table)
            n, level = table.n, level + 1
            if level <= levels:
                self.sizes, self.corners, self.n = z, c, n
            sizes, corners = z, c
        self.tables.append(_limit(sizes, corners, n, pairs, how, pinned))

    def but(self, levels):
        """The same surface with its points of so many levels alone, the limit still found through all: for fewer triangles."""
        return Division(*self._made[:2], levels, *self._made[2:]) if levels != self._levels else self

    def __call__(self, P):
        for t in self.tables:
            P = t(P)
        return P[..., :self.n, :]


def _edges(sizes, corners, n, pairs, how):
    start = np.repeat(np.cumsum(sizes) - sizes, sizes)
    size, i = np.repeat(sizes, sizes), np.arange(len(corners))
    after = start + (i - start + 1) % size
    before = start + (i - start - 1) % size
    a, b = corners, corners[after]
    key = np.minimum(a, b) * n + np.maximum(a, b)
    keys, of = np.unique(key, return_inverse=True)
    S = np.where(np.bincount(of, minlength=len(keys)) != 2, np.inf, 0.)
    if len(pairs):
        k = pairs.min(1) * n + pairs.max(1)
        at = np.minimum(np.searchsorted(keys, k), len(keys) - 1)
        there = keys[at] == k
        S[at[there]] = np.maximum(S[at[there]], how[there])
    return np.stack([keys // n, keys % n], 1), of, S, before, after


def _kinds(E, hard, n, pinned):
    """How many hard edges meet at each point decides its rule: under 2 it is smooth (0), 2 a crease (1), more a corner (2)."""
    return np.where(pinned, 2, np.clip(np.bincount(E[hard].ravel(), minlength=n) - 1, 0, 2))


def _once(sizes, corners, n, pairs, how, pinned):
    E, of, S, before, _ = _edges(sizes, corners, n, pairs, how)
    m, k, face = len(E), len(sizes), np.repeat(np.arange(len(sizes)), sizes)
    each = 1.0 / np.repeat(sizes, sizes)
    h = np.clip(S, 0, 1)
    left = np.maximum(S - 1, 0)
    now, then = _kinds(E, S > 0, n, pinned), _kinds(E, left > 0, n, pinned)
    # A point whose rule changes with this level lies between both, by how sharp the edges were that end here.
    ends = (S > 0) & (left == 0)
    count = np.bincount(E[ends].ravel(), minlength=n)
    share = np.where(now == then, 1., np.minimum(np.bincount(E[ends].ravel(), np.repeat(S[ends], 2), n) / np.maximum(count, 1), 1))
    R, A, W = [], [], []

    def add(r, a, w):
        R.append(r), A.append(a), W.append(np.broadcast_to(w, r.shape).astype(float))

    # Points first, then edges, then faces. A sum over a face's corners is said by pairs of corners of one face.
    start = np.cumsum(sizes) - sizes
    pairs_ = [(c, start[face[c]] + j) for j in range(int(sizes.max())) for c in [np.nonzero(sizes[face] > j)[0]]]
    c1, c2 = (np.concatenate(x) for x in zip(*pairs_))
    soft = h[of[c1]] < 1
    add(n + of[c1[soft]], corners[c2[soft]], (1 - h[of[c1[soft]]]) * each[c2[soft]] / 4)  # the two faces beside an edge
    for j in (0, 1):
        add(n + np.arange(m), E[:, j], .25 + .25 * h)
    add(n + m + face, corners, each)
    val = np.maximum(np.bincount(E.ravel(), minlength=n), 1).astype(float)
    faces = np.maximum(np.bincount(corners, minlength=n), 1).astype(float)
    p = np.arange(n)
    for kind, by, hard in ((now, share, S > 0), (then, 1 - share, left > 0)):
        if not by.any():
            continue
        smooth, crease, corner = (kind == q for q in range(3))
        on = smooth[corners[c1]]
        v = corners[c1[on]]
        add(v, corners[c2[on]], by[v] * each[c2[on]] / (faces[v] * val[v]))
        for j in (0, 1):
            v, o = E[:, j], E[:, 1 - j]
            s = smooth[v]
            add(v[s], v[s], by[v[s]] / val[v[s]] ** 2), add(v[s], o[s], by[v[s]] / val[v[s]] ** 2)
            s = crease[v] & hard
            add(v[s], o[s], by[v[s]] * .125)
        add(p[smooth], p[smooth], by[smooth] * (val[smooth] - 3) / val[smooth])
        add(p[crease], p[crease], by[crease] * .75), add(p[corner], p[corner], by[corner])
    quads = np.stack([corners, n + of, n + m + face, n + of[before]], 1)
    on = np.nonzero(left > 0)[0]
    N = n + m + k
    W = np.concatenate(W)
    keep = W != 0
    return (Table(np.concatenate(R)[keep], np.concatenate(A)[keep], W[keep], N), np.full(len(quads), 4), quads.ravel(), np.concatenate([np.stack([E[on, j], n + on], 1) for j in (0, 1)]),
            np.tile(left[on], 2), np.r_[pinned, np.zeros(m + k, bool)])


def _limit(sizes, corners, n, pairs, how, pinned):
    if not (sizes == 4).all():
        raise ValueError("the surface is found from a mesh divided once at least")
    E, of, S, _, after = _edges(sizes, corners, n, pairs, how)
    hard = S > 0
    smooth, crease, corner = (_kinds(E, hard, n, pinned) == q for q in range(3))
    val = np.bincount(E.ravel(), minlength=n).astype(float)
    R, A, W = [], [], []

    def add(r, a, w):
        R.append(r), A.append(a), W.append(np.broadcast_to(w, r.shape).astype(float))

    v = np.arange(n)
    add(v[smooth], v[smooth], val[smooth] / (val[smooth] + 5)), add(v[crease], v[crease], 2 / 3), add(v[corner], v[corner], 1.)
    for j in (0, 1):
        a, b = E[:, j], E[:, 1 - j]
        s = smooth[a]
        add(a[s], b[s], 4 / (val[a[s]] * (val[a[s]] + 5)))
        s = crease[a] & hard
        add(a[s], b[s], 1 / 6)
    s = smooth[corners]
    add(corners[s], corners[after[after]][s], 1 / (val[corners[s]] * (val[corners[s]] + 5)))
    return Table(np.concatenate(R), np.concatenate(A), np.concatenate(W), n)
