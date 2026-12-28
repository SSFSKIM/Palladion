"""What lies under another thing stays under it: skin under hair and cloth, a tunic under a cape. How high the thing above lies is felt along the normals,
and the surface beneath goes in where it must, all of it together as a plate bends, so that it gets no step, no fold and no hole."""
from __future__ import annotations

import numpy as np
from scipy.sparse import diags, identity
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import relief
import seen as S
from headed import neighbours

ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


def spread_over(P, T, step):
    """Places spread evenly over triangles, `step` apart or nearer, and the triangle of each."""
    a, b, c = (P[T[:, k]] for k in range(3))
    n = np.maximum(np.ceil(np.max([np.linalg.norm(u - v, axis=1) for u, v in ((a, b), (b, c), (c, a))], 0) / step).astype(int), 1)
    at, of = [], []
    for k in np.unique(n):
        on = np.nonzero(n == k)[0]
        i, j = np.meshgrid(np.arange(k), np.arange(k), indexing="ij")
        i, j = i[i + j < k], j[i + j < k]
        w = np.stack([i + 1 / 3, j + 1 / 3], 1) / k
        at.append((a[on][:, None] * (1 - w.sum(1))[:, None] + b[on][:, None] * w[:, :1] + c[on][:, None] * w[:, 1:]).reshape(-1, 3)), of.append(np.repeat(on, len(w)))
    return np.concatenate(at), np.concatenate(of)


def height(P, T, X, N, up, down, step, least=.15):
    """How high over each place, along its normal, the outermost of a surface lies that looks the same way; -inf where there is none so near."""
    at, of = spread_over(P, T, step)
    near = cKDTree(X).query(at, distance_upper_bound=max(up, down) + step, workers=8)[0]
    at, of = at[np.isfinite(near)], of[np.isfinite(near)]
    out = np.full(len(X), -np.inf)
    if not len(at):
        return out
    n = relief.unit(np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]))[of]
    tree = cKDTree(at)
    some = np.nonzero(np.isfinite(tree.query(X, distance_upper_bound=max(up, down) + step, workers=8)[0]))[0]
    for t in np.arange(-down, up + step, 1.2 * step):
        d, i = tree.query(X[some] + N[some] * t, 6, distance_upper_bound=1.2 * step, workers=8)
        i = np.minimum(i, len(at) - 1)
        h = np.einsum("nkj,nj->nk", at[i] - X[some][:, None], N[some])
        ok = np.isfinite(d) & (np.einsum("nkj,nj->nk", n[i], N[some]) > least)
        out[some] = np.maximum(out[some], np.where(ok, h, -np.inf).max(1))
    return out


def pressed(need, free, still, A, rounds=14):
    """How far each point goes in: at least as far as it needs, never out, and as smoothly as a plate bends. `free`: those that may; `still`: how much each
    is held where it is (1e-3: the dent of a need fades over some ten points)."""
    q = np.nonzero(free)[0]
    out = np.zeros(len(need))
    if not len(q) or not (need[q] > 0).any():
        return out
    K = (identity(len(need)) - A).tocsr()[:, q]
    K, low = (K.T @ K + diags(still[q] + 1e-7)).tocsc(), np.maximum(need[q], 0)
    on = low > 0
    for _ in range(rounds):
        u = splu(K + diags(20.0 * on).tocsc(), permc_spec="MMD_AT_PLUS_A", diag_pivot_thresh=0, options=dict(SymmetricMode=True)).solve(20.0 * on * low)
        now = u < low - 1e-9
        if (now == on).all():
            break
        on = now
    out[q] = np.maximum(u, 0)
    return out


def put_under(X, F, free, still, covers, room, up, down, step, A=None, calm=2):
    """The points of a mesh so that it lies `room` (a number for each) under all of `covers`, `(P, T)`. How many weren't so before, and how far they went.
    What lies deeper than `down` (one number, or one for each point) isn't taken for a cover: it is the far side of something. `calm`: over how many
    points round each the surface is smoothed for its normal."""
    A = neighbours(F, len(X)) if A is None else A
    T = np.concatenate([F[:, :3], F[:, [0, 2, 3]]])
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])]
    Y = X
    for _ in range(calm):  # which way is in, told by the surface without its small shape: in a fold a point's own normal looks anywhere
        Y = A @ Y
    N = relief.unit(S.normals(Y, T))
    q, need = np.nonzero(free)[0], np.zeros(len(X))
    for P, U in covers:
        if len(U):
            h = height(P, U, X[q], N[q], up, float(np.max(down)), step)
            need[q] = np.maximum(need[q], np.where(h > -np.broadcast_to(down, len(X))[q], room[q] - np.maximum(h, -1), 0))
    u = pressed(need, free, still, A)
    return X - N * u[:, None], int((need > 1e-6).sum()), float(u.max())
