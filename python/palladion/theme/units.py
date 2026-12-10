"""Manim's `unit` module (`manim/utils/unit.py` of Manim CE 0.20.1; MIT, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file): `unit.Pixels`, `unit.Degrees`,
`unit.Munits`, `unit.Percent`. The frame's sizes are the current theme's, where Manim
reads its `config`."""

from __future__ import annotations

import types

import numpy as np

from .constants import PI, X_AXIS, Y_AXIS, Z_AXIS


def _theme():
    from .default import current_theme

    return current_theme()


class _PixelUnits:
    def __mul__(self, val: float) -> float:
        th = _theme()
        return val * th.frame_width / th.pixel_width

    def __rmul__(self, val: float) -> float:
        th = _theme()
        return val * th.frame_width / th.pixel_width

    def __repr__(self) -> str:
        return "unit.Pixels"


class Percent:
    def __init__(self, axis) -> None:
        th = _theme()
        if np.array_equal(axis, X_AXIS):
            self.length = th.frame_width
        if np.array_equal(axis, Y_AXIS):
            self.length = th.frame_height
        if np.array_equal(axis, Z_AXIS):
            raise NotImplementedError("length of Z axis is undefined")

    def __mul__(self, val: float) -> float:
        return val / 100 * self.length

    def __rmul__(self, val: float) -> float:
        return val / 100 * self.length


unit = types.ModuleType("unit", "Manim's `unit` helpers: `Pixels`, `Degrees`, `Munits`, `Percent`.")
unit.Pixels = _PixelUnits()
unit.Degrees = PI / 180
unit.Munits = 1
unit.Percent = Percent
unit.__all__ = ["Pixels", "Degrees", "Munits", "Percent"]

__all__ = ["unit"]
