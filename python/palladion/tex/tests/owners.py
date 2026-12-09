"""Placements under which a collection's accessors must agree with the same call on an
unowned copy mapped by the placement's transform (C3 Z4; V6 M3 fix wave 1): a shifted
`InWorld`, a scaled one lifted off the picture plane, and a moved `VGroup`. Loaded by
file from the tests of `tex/` and `table/`."""

from __future__ import annotations

import numpy as np

from palladion.mobject import InWorld, VGroup
from palladion.mobject.membership import scene_affine
from palladion.theme.constants import OUT, RIGHT

MOVE = np.array([1.0, -2.0, 0.0])


def _owner_affine(probe):
    A, b = scene_affine(probe)
    return np.asarray(A, dtype=float), np.asarray(b, dtype=float)


def shifted_inworld(m, probe):
    InWorld(m).shift(3 * RIGHT)
    return _owner_affine(probe)


def scaled_inworld(m, probe):
    InWorld(m).scale(2).shift(2 * OUT)
    return _owner_affine(probe)


def small_inworld(m, probe):
    InWorld(m).scale(1e-5).shift(RIGHT)
    return _owner_affine(probe)


def moved_vgroup(m, probe):
    VGroup(m).shift(MOVE)
    return np.identity(3), MOVE


PLACEMENTS = {"shifted InWorld": shifted_inworld, "scaled InWorld": scaled_inworld, "moved VGroup": moved_vgroup}


def mapped(points, affine) -> np.ndarray:
    A, b = affine
    return np.asarray(points, dtype=float) @ A.T + b


def assert_mapped(got, reference, affine, where: str = "") -> None:
    """`got`'s points are `reference`'s mapped by `affine` (scene points, within 1e-9)."""
    np.testing.assert_allclose(np.asarray(got.get_all_points(), dtype=float),
                               mapped(reference.get_all_points(), affine), rtol=0, atol=1e-9, err_msg=where)


def box(m) -> np.ndarray:
    return np.array([m.get_critical_point(d) for d in ((-1, -1, 0), (1, 1, 0), (0, 0, 0))], dtype=float)
