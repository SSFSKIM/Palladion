"""A path's verbs and points for the wire, against the plain loop over its subpaths they are defined by."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.ir.schema_fb import PathVerb as V


def loop(path):
    """One subpath after another: a move to its start, then of each curve what follows its first point."""
    points, verbs, out = path._pts, [], []
    for i1, i2 in path._structure(points):
        verbs += [V.MoveTo] + [V.CubicTo] * ((i2 - i1) // 4)
        out.append(points[i1:i1 + 1, :2])
        out.append(points[i1:i2].reshape(-1, 4, 3)[:, 1:, :2].reshape(-1, 2))
    return verbs, np.concatenate(out).reshape(-1) if out else np.zeros(0)


def several(seed: int):
    rng = np.random.default_rng(seed)
    path = P.VMobject()
    points = []
    for _ in range(rng.integers(1, 6)):
        ends = rng.random((rng.integers(2, 7), 3))
        for a, b in zip(ends, ends[1:], strict=False):
            points += [a, *rng.random((2, 3)), b]
    return path._set_points(np.array(points))


@pytest.mark.parametrize("path", [
    *[pytest.param(lambda s=s: several(s), id=f"subpaths {s}") for s in range(12)],
    P.Circle, P.Square, P.Annulus, P.VMobject,
    lambda: P.VMobject()._set_points(np.ones((3, 3))),
    lambda: P.Line(P.ORIGIN, P.RIGHT * P.ValueTracker(2.).get_value()),
])
def test_a_path_is_lowered_subpath_by_subpath(path):
    path = path()
    verbs, points = path._lower()
    want_verbs, want = loop(path)
    assert verbs.dtype == np.uint8 and list(verbs) == want_verbs
    assert points.dtype == path._pts.dtype or not len(points)
    assert len(points) == len(want) and all(a is b or a == b for a, b in zip(points, want, strict=True))
