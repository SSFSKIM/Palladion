"""An arrow edited by its own `scale` (C3 V5, task 19; `_arrow.py`): GrowFromCenter,
GrowFromEdge, GrowFromPoint and Indicate of an Arrow and a DoubleArrow against Manim's
frames (`v5_arrow_scale`), the turn where a part's map passes through 0, and what stays
refused."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import Arrow, GrowFromCenter, GrowFromEdge, Indicate, Wiggle
from palladion import rate as R
from palladion.geometry import DoubleArrow, Line
from palladion.timeline import Scene, Sequential

from . import golden

CASES = golden.load("v5_arrow_scale")
FPS = 30


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path)


def _changes_at(anim, p: float) -> dict:
    """Each node's (translation, angle, scale) at linear progress `p`, from its values
    when the animation starts (the arrow's own: identity transforms)."""
    start = {"translation": (0.0, 0.0, 0.0), "angle": (0.0,), "scale": (1.0, 1.0, 1.0)}
    out: dict = {}
    for c in anim.changes():
        if c.prop in start:
            out.setdefault(id(c.node), {})[c.prop] = tuple(float(v) for v in c.value(p, start[c.prop]))
    return out


def _grown(arrow, **kw):
    g = GrowFromCenter(arrow, rate_func=R.linear, **kw)
    s = Scene(fps=FPS)
    s.timeline = Sequential(g)
    s.to_wire()
    return g


def test_a_grower_starts_the_line_unturned_at_scale_zero() -> None:
    """At the start the line's map is `z -> 0 z + c`: its turn is atan2(0, 0) = 0 there, at
    scale 0, every point at c (Manim's start: the line scaled to its centre)."""
    arrow = Arrow((-1.0, -1.0, 0.0), (2.0, 1.0, 0.0))
    g = _grown(arrow)
    line = _changes_at(g, 0.0)[id(arrow.node)]
    assert line["angle"] == (0.0,)
    assert line["scale"][:2] == (0.0, 0.0) and line["scale"][2] == 1.0
    start = arrow._scaled_copy(0)
    start.move_to(arrow.get_center())
    np.testing.assert_allclose(line["translation"], start.points[0], atol=1e-12)


def test_a_tip_turned_a_half_turn_passes_through_a_point_mid_way() -> None:
    """An arrow pointing right: the grower's start turns its tip to point at angle π, a
    half turn from the arrow's, so at progress 0.5 the blend of the two is scale 0, every
    point of the tip at Manim's point there (the mean of the two ends' points), and the
    turn is 0 or π either side of it."""
    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    start = arrow._scaled_copy(0)
    start.move_to(arrow.get_center())
    g = _grown(arrow)
    tip = {p: _changes_at(g, p)[id(arrow.tip.node)] for p in (0.0, 0.5, 1.0)}
    assert abs(abs(tip[0.0]["angle"][0]) - np.pi) < 1e-9 and tip[0.0]["scale"][0] == pytest.approx(1.0)
    assert tip[0.5]["scale"][0] < 1e-12  # a point
    mid = 0.5 * (np.asarray(start.tip.points) + np.asarray(arrow.tip.points))
    np.testing.assert_allclose(mid, np.repeat(mid[:1], len(mid), axis=0), atol=1e-12)  # Manim's: one point
    np.testing.assert_allclose(tip[0.5]["translation"], mid[0], atol=1e-12)  # the node's origin goes there
    assert tip[1.0] == {"translation": (0.0, 0.0, 0.0), "angle": (0.0,), "scale": (1.0, 1.0, 1.0)}


@pytest.mark.parametrize("make", [GrowFromCenter, lambda a: GrowFromEdge(a, (0.0, -1.0, 0.0))],
                         ids=["GrowFromCenter", "GrowFromEdge"])
def test_a_grower_of_a_double_arrow_is_refused_naming_why(make) -> None:
    """Manim's start is the double arrow scaled by 0, where its second tip pulls the point
    the line became out to its base, or not, by a rounding that differs between machines."""
    s = Scene(fps=FPS)
    s.timeline = Sequential(make(DoubleArrow((-1.0, 0.0, 0.0), (1.0, 1.0, 0.0))))
    with pytest.raises(NotImplementedError, match=r"of <DoubleArrow.*differs between machines.*GrowArrow"):
        s.to_wire()


def test_wiggle_of_an_arrow_stays_refused_and_of_a_line_builds() -> None:
    """Manim's Wiggle scales each drawn member with its own `scale`: no form here draws an
    arrow's (its parts by their own maps, each turned about its own pivot)."""
    s = Scene(fps=FPS)
    s.add(arrow := Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)))
    s.timeline = Sequential(Wiggle(arrow))
    with pytest.raises(NotImplementedError, match=r"^Wiggle of <Arrow.*is not known to be plain"):
        s.to_wire()
    s = Scene(fps=FPS)
    s.add(line := Line((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)))
    s.timeline = Sequential(Wiggle(line))
    s.to_wire()


@pytest.mark.parametrize("first", ["shift", "Indicate beside"])
def test_an_arrow_moved_before_or_beside_is_refused(first) -> None:
    """The copy is the arrow as the scene holds it: an animation before that leaves it
    elsewhere, or one beside, is refused, naming it."""
    from palladion import UP
    from palladion.timeline import AnimationGroup

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    s = Scene(fps=FPS)
    s.add(arrow)
    if first == "shift":
        s.timeline = Sequential(arrow.animate.shift(UP), Indicate(arrow))
        why = "changes its translation before it"
    else:
        s.timeline = Sequential(AnimationGroup(Indicate(arrow), arrow.animate.shift(UP)))
        why = "changes its translation beside it"
    with pytest.raises(NotImplementedError, match=rf"^Indicate at .* of <Arrow.*{why}.*Play Indicate before"):
        s.to_wire()


def test_an_indicate_after_one_that_returns_builds() -> None:
    """The control: an Indicate there and back leaves the arrow as authored, so a second
    one after it builds."""
    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    s = Scene(fps=FPS)
    s.add(arrow)
    s.timeline = Sequential(Indicate(arrow), Indicate(arrow))
    s.to_wire()


def test_a_grower_from_a_mobjects_place_is_refused_for_an_arrow() -> None:
    from palladion import Dot, GrowFromPoint

    s = Scene(fps=FPS)
    s.timeline = Sequential(GrowFromPoint(Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)), Dot((2.0, 0.0, 0.0))))
    with pytest.raises(NotImplementedError, match="give the point as numbers"):
        s.to_wire()
