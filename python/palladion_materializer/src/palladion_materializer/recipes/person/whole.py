"""A head that was made by itself laid over the one that its body came with."""

from __future__ import annotations

import numpy as np

from .fit import similar
from .marks import Marks
from .plain import OVAL
from .surface import Near, Surface, View


def laid_over(h: Surface, marks: Marks, body: Surface, its: Marks, log=lambda *_: None):
    """The size, turn and shift that lay a head that was made by itself over the one that a body has."""
    use = np.r_[OVAL, 168, 6, 197, 195, 5, 4, 1, 2, 98, 327, 50, 280, 151, 9, 107, 336]
    k, r, t = first = similar(marks.at[use], its.at[use], marks.sure[use] * its.sure[use] + 1e-3)
    low = marks.at[152, 2] - .15 * marks.wide
    some = np.flatnonzero((h.points[:, 2] > low) & (np.linalg.norm(h.points - marks.at[1], axis=1) < 1.5 * marks.wide))
    p = h.points[np.random.default_rng(0).choice(some, min(7000, len(some)), replace=False)]
    around = np.linalg.norm(body.points - its.at[1], axis=1) < 1.8 * its.wide
    near = Near(body.points, body.faces[around[body.faces].all(1)])
    far = np.zeros(1)
    for _ in range(18):
        q = k * p @ r.T + t
        at = near.at(body.points, near(q, among=6))
        far = np.linalg.norm(at - q, axis=1)
        w = 1 / (1 + (far / (.03 * its.wide)) ** 2)
        k, r, t = similar(np.r_[p, marks.at[use]], np.r_[at, its.at[use]], np.r_[w, np.full(len(use), .12 * w.sum() / len(use))])
    if abs(np.log(k / first[0])) > .15:  # the two heads aren't one: the marks alone say it
        k, r, t = first
    log(f"the head lies over the body's own within {np.median(far) / its.wide * 160:.1f} mm (on a face 16 cm wide)")
    return k, r, t


__all__ = ["View", "laid_over"]
