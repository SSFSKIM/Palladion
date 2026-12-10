"""Manim's `unit` helpers and stroke enums (V3-helpers), with Manim CE 0.20.1's values
under its default frame (14.2 by 8 units over 1920 pixels)."""

from __future__ import annotations

import palladion
from palladion.theme import DEFAULT_THEME, X_AXIS, Y_AXIS, Z_AXIS, set_theme
from palladion.theme.default import current_theme

import pytest


def test_unit_values() -> None:
    unit = palladion.unit
    assert unit.Degrees == 0.017453292519943295
    assert unit.Munits == 1
    assert 3 * unit.Pixels == 0.02222222222222222
    assert unit.Pixels * 3 == 0.02222222222222222
    assert 10 * unit.Percent(X_AXIS) == 1.4222222222222223
    assert unit.Percent(Y_AXIS) * 10 == 0.8
    with pytest.raises(NotImplementedError):
        unit.Percent(Z_AXIS)


def test_pixels_read_the_current_frame() -> None:
    before = current_theme()
    import dataclasses

    try:
        set_theme(dataclasses.replace(DEFAULT_THEME, pixel_width=960, pixel_height=540))
        assert 3 * palladion.unit.Pixels == pytest.approx(3 * (8.0 * 960 / 540) / 960)
    finally:
        set_theme(before)


def test_stroke_enums() -> None:
    assert [(e.name, e.value) for e in palladion.LineJointType] == [("AUTO", 0), ("ROUND", 1), ("BEVEL", 2),
                                                                     ("MITER", 3)]
    assert [(e.name, e.value) for e in palladion.CapStyleType] == [("AUTO", 0), ("ROUND", 1), ("BUTT", 2),
                                                                    ("SQUARE", 3)]
