"""Which bone each point of a generated figure goes with: that of our body next to it, but told along its surface, not through the air: a sleeve that
hangs beside the chest is the arm's. Braids and long locks get bones of their own that swing."""
from __future__ import annotations

import re

import numpy as np
from scipy.sparse import coo_matrix, diags
from scipy.sparse.csgraph import connected_components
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


def by_surface(m, P, T, W0, names, other=None):
    """The bones of a mesh's points from our body `(P, T)` with weights `W0`. `other`: points that bones of their own have, how much of each."""
    parts = sorted({part_of(n) for n in names})
    of = np.array([parts.index(part_of(n)) for n in names])
    share = np.stack([W0[:, of == i].sum(1) for i in range(len(parts))], 1)
    main = share.argmax(1)
    used = np.unique(T)
    N, Tm = S.normals(P, T), S.triangles(m)[0]
    n = S.normals(m.P, Tm)
    near = np.full((len(m.P), len(parts)), np.inf)
    X = np.zeros((len(m.P), W0.shape[1]))
    for i in range(len(parts)):
        q = used[main[used] == i]
        if len(q) < 8:
            continue
        d, j = cKDTree(P[q]).query(m.P, 6)
        turned = np.einsum("nkj,nj->nk", N[q[j]], n) < 0
        d = d * np.where(turned, 1.6, 1.0) + 1e-6  # what faces the other way is the other side of something
        near[:, i] = d.min(1)
        w = 1 / d ** 2
        mine = ((W0[q[j]] * w[..., None]).sum(1) / w.sum(1)[:, None])
        first = near[:, i] <= near[:, :i + 1].min(1)
        X[first] = mine[first]
    two = np.sort(near, 1)[:, :2]
    sure = np.clip(1.25 - 1.5 * two[:, 0] / two[:, 1], 0, 1)
    if other is not None:
        sure = sure * (1 - np.clip(other * 2, 0, 1))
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


def braids(meshes, hair, chin, ear, tall, log=print):
    """Hair that hangs below the chin at a side: `(bones, weights)`, three bones a lock from the ear's height down. `meshes` with `hair`, how much of
    hair each point is."""
    bones, out = [], [np.zeros((len(m.P), 0)) for m in meshes]
    for side, x in (("L", 1), ("R", -1)):
        mine = []
        for m, h in zip(meshes, hair):
            T = S.triangles(m)[0]
            on = (h > .35) & (m.P[:, 0] * x > .012 * tall) & (m.P[:, 2] < ear[2])
            k = on[T].all(1)
            _, of = connected_components(coo_matrix((np.ones(2 * k.sum()), (np.r_[T[k, 0], T[k, 1]], np.r_[T[k, 1], T[k, 2]])), (len(m.P),) * 2), directed=False)
            n = np.bincount(of[on], minlength=of.max() + 1)
            high = np.full(of.max() + 1, -np.inf)
            np.maximum.at(high, of[on], m.P[on, 2])  # it comes down from the head: a brown shoe is no hair
            mine.append(on & (n[of] > 80) & (high[of] > chin[2] - .09 * tall) & (m.P[:, 2] < chin[2] + .3 * (ear[2] - chin[2])))
        Y = np.concatenate([m.P[k] for m, k in zip(meshes, mine)])
        if len(Y) < 250 or (low := np.percentile(Y[:, 2], 1)) > chin[2] - .08 * tall or low < chin[2] - .5 * tall:
            continue
        top = Y[:, 2].max()
        at = [np.median(Y[np.abs(Y[:, 2] - z) < .12 * (top - low)], 0) for z in np.linspace(top, low, 4)]
        first = len(bones)
        for i in range(3):
            bones.append((f"lock.{side}.{i + 1}", "head" if i == 0 else f"lock.{side}.{i}", at[i]))
        bones_end = at[3]
        for q, (m, h) in enumerate(zip(meshes, hair)):
            u = (top - m.P[:, 2]) / (top - low) * 3
            share = np.stack([np.clip(1 - np.abs(np.clip(u, .5, 2.5) - (i + .5)), 0, 1) for i in range(3)], 1)
            on = np.clip(mine[q] * 1.0, 0, 1)
            T = S.triangles(m)[0]
            E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
            A = coo_matrix((np.ones(2 * len(E)), (np.r_[E[:, 0], E[:, 1]], np.r_[E[:, 1], E[:, 0]])), (len(m.P),) * 2).tocsr()
            A = diags(1 / np.maximum(np.asarray(A.sum(1)).ravel(), 1)) @ A
            for _ in range(3):  # what a face of the lock hangs on goes along, and a tie round it
                on = np.maximum(on, np.where(A @ on > .55, 1.0, 0))
            fade = np.clip(u / .5, 0, 1)
            out[q] = np.concatenate([out[q], share * (on * fade)[:, None]], 1)
        bones[-1] = (*bones[-1], bones_end)
        log(f"a lock hangs at the {'left' if side == 'L' else 'right'}, {top - low:.2f} m: three bones of its own")
        assert len(bones) == first + 3
    return bones, out
