"""The bust of a figure from the mesh that was generated near: collar, lapels, lace and shoulders have there the detail that a whole figure's mesh lacks.

Two meshes of one person agree in their faces, not in how the shoulders slope or where a collar lies. `bent` bends the near one below the chin until it
lies on the whole one, softly, so that its folds stay."""
import numpy as np
from scipy.spatial import cKDTree

import seen as S

ease = lambda x: (x := np.clip(x, 0, 1)) * x * (3 - 2 * x)  # noqa: E731


def field(X, R, w, Y, sigma):
    """What the arrows `R` at places `X` say at places `Y`, each by its weight and how near it is."""
    cell = np.floor(X / (.5 * sigma)).astype(int)
    _, of = np.unique(cell, axis=0, return_inverse=True)
    of = of.reshape(-1)
    n = of.max() + 1
    many = np.bincount(of, w, n)
    ok = many > 1e-6
    at, by = (np.stack([np.bincount(of, w * V[:, j], n) for j in range(3)], 1)[ok] / many[ok, None] for V in (X, R))
    many = many[ok] / np.bincount(of, minlength=n)[ok]
    d, i = cKDTree(at).query(Y, min(150, len(at)))
    k = np.exp(-(d / sigma) ** 2) * many[i] + 1e-12
    return (by[i] * k[..., None]).sum(1) / k.sum(1)[:, None]


def bent(H, M, free, colours, height, log=print):
    """The points of the near mesh `H` so moved that it lies on `M`. `free`: 0 for points that stay, 1 for those that go; `colours`: Lab of both."""
    TM, TH = S.triangles(M)[0], S.triangles(H)[0]
    NM, much = S.normals(M.P, TM), .0006 * height / 1.7
    near = np.nonzero(np.linalg.norm(M.P - H.P[free > .5].mean(0), axis=1) < .35 * height)[0]
    tree = cKDTree(np.c_[M.P[near], colours[1][near] * much])
    some = np.nonzero(free > .02)[0]
    if len(some) > 14000:
        some = np.random.default_rng(1).choice(some, 14000, replace=False)
    P, rounds = H.P.copy(), 16
    for r in range(rounds):
        sigma, far = height * (.045 * (.016 / .045) ** (r / (rounds - 1))), height * (.045 - .025 * r / rounds)
        N = S.normals(P, TH)[some]
        d, i = tree.query(np.c_[P[some], colours[0][some] * much], 24, workers=8)
        ok = np.einsum("nkj,nj->nk", NM[near[i]], N) > .5
        a = np.arange(len(some))
        k = near[i[a, ok.argmax(1)]]
        R = M.P[k] - P[some]
        w = ok.any(1) * np.exp(-(np.linalg.norm(R, axis=1) / far) ** 2) * free[some]
        off = np.median(np.linalg.norm(R[w > .05], axis=1))
        if r in (0, rounds - 1):
            log(f"the near bust lies {off * 1000:.1f} mm from the figure's")
        go = np.nonzero(free > 0)[0]
        P[go] += .8 * free[go, None] * field(P[some], R, w, P[go], sigma)
    return P
