"""Lips that meet. MakeHuman's lie some tenths of a millimetre apart as soon as they are drawn smooth, and laid on a generated face, which has a painted line
there, they are pressed to edges that cross: a gap that shows teeth, and a hole at each corner.

Here the skin next to the line where they meet, its edge and its inner side are made anew: with the round shape of our own lips, bent to the face round
them, and each point that lies on the other lip in our own face held to it, out to the corners. The shapes of a shut mouth move both alike."""
from __future__ import annotations

import functools

import numpy as np
from scipy.sparse import coo_matrix, diags, hstack, identity, kron, vstack
from scipy.sparse.linalg import splu
from scipy.spatial import cKDTree

import body as B
import seen as S
import wrap as W
from body import OURS
from headed import finer, neighbours, our_part

LOW, UP = [78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308], [78, 191, 80, 81, 82, 13, 312, 311, 310, 415, 308]
#: The shapes in which the lips stay on each other.
SHUT = ("mouthSmile", "mouthFrown", "mouthDimple", "mouthStretch", "mouthPress", "mouthLeft", "mouthRight", "mouthPucker", "mouthNarrow", "mouthRollOut", "cheek", "nose", "eye", "brow")


ALIKE, SLIDE = -.6, .5  # how squarely two places face each other that shall touch; how firmly they are kept from sliding


def _from(X, line):
    a, b = line[:-1], line[1:]
    v = b - a
    t = np.clip(((X[:, None] - a) * v).sum(2) / np.maximum((v * v).sum(1), 1e-12), 0, 1)
    return np.linalg.norm(X[:, None] - (a + t[..., None] * v), axis=2).min(1)


@functools.lru_cache(None)
def _marks():
    P = OURS(B.base()[0])
    c, s = W.our_landmarks()
    return (P[c] * s[..., None]).sum(1)


def met(plain, T, inner):
    """In our own face: how far each point is from the line of the lips, in widths of the mouth, and the pairs `(points, corners, shares)` of those that
    lie on the other lip with the places they lie on."""
    L = _marks()
    wide = np.linalg.norm(L[61] - L[291])
    far = _from(plain, (L[LOW] + L[UP]) / 2) / wide
    N = S.normals(plain, T)
    near = far < .13
    sheets = [T[near[T].all(1) & ((N[T, 2] * sign).mean(1) > .25)] for sign in (-1, 1)]  # what looks down, the upper lip; what looks up, the lower one
    pairs = []
    for mine, other in (sheets, sheets[::-1]):
        i = np.unique(mine)
        c, s = W.nearest(plain, other, plain[i])
        there = (plain[c] * s[..., None]).sum(1)
        v = there - plain[i]
        d = np.linalg.norm(v, axis=1)
        ok = (d < .034 * wide) & (((N[c] * s[..., None]).sum(1) * N[i]).sum(1) < ALIKE) & (np.einsum("ni,ni->n", v, N[i]) > .6 * d)
        pairs.append((i[ok], c[ok], s[ok]))
    return far, tuple(np.concatenate(x) for x in zip(*pairs))


def anew(Q, keys, plain, T, A, inner, log=print):
    """The points `Q` of a face and its shapes with lips that meet. `plain`: the same points in our own face; `inner`: which lie behind the lips."""
    far, (i, c, s) = met(plain, T, inner)
    n, wide = len(Q), np.linalg.norm(_marks()[61] - _marks()[291])
    L = _marks()
    corner = np.minimum(*(np.linalg.norm(plain - L[i], axis=1) for i in (61, 291))) / wide
    free = (far < .10 + .06 * np.clip(1 - corner / .25, 0, 1)) | inner & (far < .45)
    free &= np.asarray(A @ free.astype(float)) > .5
    # How our own lips go over into this face's, from the skin round them.
    ring = ~inner & (far > .08) & (far < .30)
    a, b = plain[ring], Q[ring]
    ca, cb = a.mean(0), b.mean(0)
    size = np.sqrt(((b - cb) ** 2).sum() / ((a - ca) ** 2).sum())
    r = .05 * np.trace((a - ca).T @ (a - ca))
    M = np.linalg.solve((a - ca).T @ (a - ca) + r * np.eye(3), (a - ca).T @ (b - cb) + r * size * np.eye(3))
    laid = (plain - ca) @ M + cb
    q, slot = np.nonzero(free)[0], np.full(n, -1)
    slot[q] = np.arange(len(q))
    K = (identity(n) - A).tocsr()
    row = np.asarray(abs(K) @ free.astype(float)) > 0
    K = K[row]
    on = free[i] | free[c].any(1)
    i, c, s = i[on], c[on], s[on]
    # What lies on the other lip is held to it across, and may slide along it, but not far: a lip that slides past its corner turns over there.
    k, N = np.arange(len(i)), S.normals(laid, T)
    N = N[i] - (N[c] * s[..., None]).sum(1)
    N /= np.linalg.norm(N, axis=1, keepdims=True)
    C = coo_matrix((np.r_[np.ones(len(i)), -s.ravel()], (np.r_[k, np.repeat(k, 3)], np.r_[i, c.ravel()])), (len(i), n)).tocsr()
    over = -.0025 * wide * size  # so far each goes into the other: two that only touch let a thin line of light through
    weight = 4.0
    H = vstack([kron(K, identity(3)), weight * hstack([diags(N[:, j]) @ C for j in range(3)]).tocsr()[:, np.arange(3 * n).reshape(3, n).T.ravel()], SLIDE * kron(C, identity(3))]).tocsr()
    q3 = (3 * q[:, None] + np.arange(3)).ravel()
    lu = splu((H[:, q3].T @ H[:, q3]).tocsc())

    def solved(D, want):
        D = D.copy()
        D[q] = 0
        r = np.r_[np.zeros(3 * K.shape[0]), weight * want, np.zeros(3 * len(i))] - H @ D.ravel()
        D[q] = lu.solve(np.asarray(H[:, q3].T @ r)).reshape(-1, 3)
        return D
    gap = lambda X: -np.einsum("ni,ni->n", C @ X, N)  # noqa: E731
    was = gap(Q)
    X = laid + solved(Q - laid, -over + gap(laid))
    log(f"the lips lay {np.median(was) * 1000:.2f} mm from each other, {was.max() * 1000:.1f} at most; now {np.median(gap(X)) * 1000:.2f} and {gap(X).max() * 1000:.2f}")
    out = {}
    for k_, d in keys.items():
        out[k_] = solved(d, np.zeros(len(i))) if k_.startswith(SHUT) and np.abs(d[q]).max() > 1e-5 else d
    return X, out


def shut(m, log=print):
    """The face of a figure (`Headed.face`) with lips that meet."""
    keep, _ = our_part()
    used, G = np.unique(W.skin_faces()[keep], return_inverse=True)
    G, M, uv = G.reshape(-1, 4), identity(len(used)).tocsr(), np.zeros((keep.sum(), 4, 2))
    for _ in range(2):
        s, G, uv = finer(G, uv)
        M = s @ M
    assert M.shape[0] == len(m.P)
    T = np.concatenate([G[:, :3], G[:, [0, 2, 3]]])
    m.P, m.keys = anew(m.P, m.keys, M @ OURS(B.base()[0])[used], T, neighbours(G, len(m.P)), np.asarray(M @ W._inside()[used].astype(float)) > .6, log)
    return m
