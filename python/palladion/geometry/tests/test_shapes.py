"""Shapes made of others."""

from __future__ import annotations

import os
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.glyphs.structure import TypesetToolProvider
from palladion.mobject import set_measure_provider

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture(autouse=True)
def tool():
    tool = next((p for p in (ROOT / "build" / d / "bin" / "pld-measure" for d in ("release", "debug")) if p.exists()), None)
    if tool is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL"):
            pytest.fail("pld-measure is not built")
        pytest.skip("pld-measure is not built")
    previous = set_measure_provider(TypesetToolProvider(tool))
    yield
    set_measure_provider(previous)


def area(m) -> float:
    total = 0.0
    for part in m.get_subpaths():
        t = np.linspace(0, 1, 65)[:, None]
        c = np.asarray(part, float).reshape(-1, 4, 3)
        p = np.concatenate([(1 - t)**3 * a + 3 * (1 - t)**2 * t * b + 3 * (1 - t) * t * t * d + t**3 * e for a, b, d, e in c])
        total += float(np.sum(p[:-1, 0] * p[1:, 1] - p[1:, 0] * p[:-1, 1]) + p[-1, 0] * p[0, 1] - p[0, 0] * p[-1, 1]) / 2
    return abs(total)


def test_the_four_have_the_areas_they_should() -> None:
    a, b = P.Square(2), P.Square(2).shift(P.RIGHT)
    assert [round(area(s), 6) for s in (P.Union(a, b), P.Difference(a, b), P.Intersection(a, b), P.Exclusion(a, b))] == [6, 2, 2, 4]
    ring = P.Difference(P.Circle(1), P.Circle(.5), color=P.RED, fill_opacity=1)
    assert len(ring.get_subpaths()) == 2 and abs(area(ring) - .75 * np.pi) < 1e-3 and ring.get_fill_color() == P.RED
    assert not len(P.Difference(a, P.Square(4)).points)


def test_operands_are_as_they_stand_and_a_group_is_all_it_holds() -> None:
    turned = P.Layer(P.Square(1).shift(P.RIGHT)).scale(2).shift(P.UP)
    assert np.allclose(P.Union(turned).get_center(), turned.get_center())
    pair = P.VGroup(P.Square(1), P.Square(1).shift(.5 * P.RIGHT))
    assert round(area(P.Difference(P.Square(4), pair)), 6) == 14.5


def test_offsets_and_corners() -> None:
    square = P.Square(2)
    assert round(area(P.Outset(square, .5, "miter")), 6) == 9 and round(area(P.Outset(square, -.5)), 6) == 1
    assert abs(area(P.Outset(square, .5)) - (4 + 4 + np.pi / 4)) < 1e-3
    cross = P.Union(P.Rectangle(width=3, height=1), P.Rectangle(width=1, height=3), inner_radius=.3)
    assert abs(area(cross) - (5 + 4 * (1 - np.pi / 4) * .09)) < 1e-3 and abs(cross.width - 3) < 1e-6
    art = P.Layer(P.Union(P.Circle(1), P.Square(2).shift(P.UP))).scale(2)
    before = art.get_center()
    art[0].round_corners(.2)
    assert np.allclose(art.get_center(), before, atol=1e-3)


def test_what_cannot_be_is_named() -> None:
    t = P.ValueTracker(1)
    with pytest.raises(NotImplementedError, match="follows a value"):
        P.Difference(P.Square(2), P.Circle(1).move_to((t.value, 0, 0)))
    with pytest.raises(ValueError, match="is open"):
        P.VMobject().set_points_as_corners([(0, 0, 0), (1, 0, 0), (1, 1, 0)]).round_corners(.1)
    with pytest.raises(ValueError, match="joints"):
        P.Outset(P.Square(1), 1, "sharp")


@pytest.mark.parametrize("cls", ["Dot", "Dot3D", "Sphere", "Halo"])
def test_a_number_where_the_middle_of_a_round_thing_belongs_is_its_size(cls) -> None:
    """`P.Sphere(.16)`: the first is where it stands."""
    make = getattr(P, cls)
    with pytest.raises(TypeError, match=rf"P\.{cls}\(0\.16\): the first is where its middle is, a point.*radius=0\.16"):
        make(.16)
    with pytest.raises(TypeError, match=r"radius=\.\.\."):
        make(P.ValueTracker(.16).value)
    np.testing.assert_allclose(make((1, 2, 0), radius=.16).get_center(), (1, 2, 0), atol=1e-12)
