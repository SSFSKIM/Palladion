"""`palladion.theme` holds Manim CE 0.20.1's constants and colours by value, and its
default frame (C3 AD1; golden `tests/parity/goldens/theme.json`)."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

import palladion.theme as T

GOLDEN = json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / "theme.json").read_text())


def decode(v) -> np.ndarray:
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


@pytest.mark.parametrize("case", [c for c in GOLDEN["cases"] if "constant" in c], ids=lambda c: c["constant"])
def test_constant(case) -> None:
    assert np.array_equal(np.asarray(getattr(T, case["constant"]), dtype=float).reshape(-1), decode(case["value"]))


def test_every_colour_constant() -> None:
    colours = {c["color"]: decode(c["rgb"]) for c in GOLDEN["cases"] if "color" in c}
    missing = sorted(n for n in colours if not hasattr(T, n))
    assert not missing, f"colours Manim defines that theme/ lacks: {missing}"
    for name, rgb in colours.items():
        assert np.allclose(getattr(T, name), rgb, rtol=0, atol=1e-15), name


def test_the_default_frame_is_manims() -> None:
    cfg = {c["config"]: float(decode(c["value"])[0]) for c in GOLDEN["cases"] if "config" in c}
    th = T.DEFAULT_THEME
    assert (th.frame_height, th.frame_width, th.frame_x_radius, th.frame_y_radius) == (
        cfg["frame_height"], cfg["frame_width"], cfg["frame_x_radius"], cfg["frame_y_radius"])


def test_placement_reads_the_current_theme() -> None:
    from palladion.mobject import VMobject

    sq = VMobject().set_points_as_corners([T.ORIGIN, T.RIGHT, T.UR, T.UP, T.ORIGIN])
    previous = T.set_theme(T.Theme(frame_height=4.0))
    try:
        sq.to_edge(T.UP, buff=0)
        assert sq.get_top()[1] == 2.0
    finally:
        T.set_theme(previous)
    sq.to_edge(T.UP, buff=0)
    assert sq.get_top()[1] == 4.0


def test_new_paths_collections_and_scenes_read_the_current_theme() -> None:
    from palladion.mobject import VGroup, VMobject
    from palladion.timeline import Scene

    previous = T.set_theme(T.Theme(frame_height=6.0, color=T.RED, stroke_width=2.0, background=T.WHITE))
    try:
        p, g, s = VMobject(), VGroup(), Scene()
        assert p.get_stroke_color() == T.RED and p.get_stroke_width() == 2.0 and g.get_stroke_width() == 2.0
        assert s.core.frame_size[1] == 6.0 and s.core.frame_size[0] == 6.0 * 16 / 9
        assert VMobject(color=T.BLUE, stroke_width=5).get_stroke_width() == 5  # what a path is told wins
    finally:
        T.set_theme(previous)
    assert VMobject().get_stroke_color() == T.WHITE and Scene().core.frame_size[1] == 8.0


def test_a_scene_renders_the_frame_placement_reads() -> None:
    import dataclasses
    from fractions import Fraction

    from palladion.timeline import Scene

    with pytest.raises(ValueError, match=r"set_theme\(dataclasses.replace\(current_theme\(\), frame_height=6"):
        Scene(frame_height=6.0)
    with pytest.raises(ValueError, match="pixel_width"):
        Scene(aspect=Fraction(4, 3))
    Scene(frame_height=8.0, aspect=16 / 9)  # the theme's own frame, given explicitly
    previous = T.set_theme(dataclasses.replace(T.current_theme(), frame_height=6.0, pixel_width=1440))
    try:
        s = Scene(frame_height=6.0, aspect=Fraction(4, 3))
        assert s.core.frame_size == (8.0, 6.0)
    finally:
        T.set_theme(previous)
