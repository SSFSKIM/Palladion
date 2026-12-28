"""Values over a mesh: what its points have, led along its edges."""

from __future__ import annotations

import numpy as np

from .rays import across, unit


def normals(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    n, c, f = len(points), np.repeat(across(points, faces), 3, 0), faces.ravel()
    return unit(np.stack([np.bincount(f, c[:, k], n) for k in range(3)], 1))


def edges(faces: np.ndarray) -> np.ndarray:
    k = faces.shape[1]
    e = np.sort(np.concatenate([faces[:, [i, (i + 1) % k]] for i in range(k)]), 1)
    return np.unique(e[e[:, 0] != e[:, 1]], axis=0)


def mean_of(faces: np.ndarray, n: int, long: np.ndarray | None = None):
    """The matrix that gives each point the mean of its neighbours; ``long``: the points, whose near neighbours count more."""
    from scipy.sparse import coo_matrix, diags

    e = edges(faces)
    w = np.ones(len(e)) if long is None else 1 / np.maximum(np.linalg.norm(long[e[:, 0]] - long[e[:, 1]], axis=1), 1e-6)
    a = coo_matrix((np.r_[w, w], (np.r_[e[:, 0], e[:, 1]], np.r_[e[:, 1], e[:, 0]])), (n, n)).tocsr()
    return diags(1 / np.maximum(np.asarray(a.sum(1)).ravel(), 1e-12)) @ a


def smoothed(values: np.ndarray, mean, rounds: int) -> np.ndarray:
    for _ in range(rounds):
        values = .5 * values + .5 * (mean @ values)
    return values
