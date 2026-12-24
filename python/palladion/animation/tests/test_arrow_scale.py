"""An arrow edited by its own `scale` (C3 V5, task 19; `_arrow.py`): GrowFromCenter,
GrowFromEdge, GrowFromPoint and Indicate of an Arrow and a DoubleArrow against Manim's
frames (`v5_arrow_scale`), the turn where a part's map passes through 0, and what stays
refused."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import RED, UP, Arrow, GrowArrow, GrowFromCenter, GrowFromEdge, Indicate, Square, Wiggle
from palladion import rate as R
from palladion.geometry import DoubleArrow, Line
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup
from palladion.timeline import AnimationGroup, Scene, Sequential, Wait

from . import golden

CASES = golden.load("v5_arrow_scale")
FPS = 30


# The animation each case "... before it" plays before the recorded one on this side; Manim's
# program makes its end state in its steps instead.
BEFORE = {
    "Indicate of an arrow moved up before it": (("ar", "shift"),
                                                lambda o: [o["ar"].animate.shift((0.0, 1.0, 0.0))]),
    "GrowFromCenter of an arrow turned before it": (("ar", "rotate"), lambda o: [o["ar"].animate.rotate(0.7)]),
    "GrowFromEdge of an arrow turned and moved before it, linear": (
        ("ar", "rotate", "shift"), lambda o: [o["ar"].animate.rotate(-0.4).shift((0.5, -0.5, 0.0))]),
    "Indicate of a short arrow its group scaled before it": (("g", "scale"), lambda o: [o["g"].animate.scale(1.2)]),
    "Indicate of an arrow its stroke narrowed before it": (
        ("ar", "set_stroke"), lambda o: [o["ar"].animate.set_stroke(width=2, family=False)]),
    "Indicate of a curved arrow turned before it": (("ar", "rotate"), lambda o: [o["ar"].animate.rotate(0.7)]),
    "Indicate by 0 of an arrow turned before it": (("ar", "rotate"), lambda o: [o["ar"].animate.rotate(0.7)]),
    "Indicate by 0 of a curved arrow turned before it": (("ar", "rotate"), lambda o: [o["ar"].animate.rotate(0.7)]),
    "Indicate by 1 of an arrow its stroke narrowed before it": (
        ("ar", "set_stroke"), lambda o: [o["ar"].animate.set_stroke(width=2, family=False)]),
}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    """Manim's frames in evaluation of the built package, within `golden.TOL`. A case moved
    before the animation plays the move here as an animation before it (`BEFORE`)."""
    steps = before = None
    if case["name"] in BEFORE:
        (name, *methods), before = BEFORE[case["name"]]
        steps = [st for st in case["steps"] if not (st[0] == "do" and st[1] == name and st[2] in methods)]
    golden.compare(case, pld_ir, tmp_path, steps=steps, before=before)


def _grown(pld_ir, tmp_path, arrow) -> tuple:
    """A linear GrowFromCenter of `arrow` over 30 frames (frame 15 is progress 0.5),
    evaluated: the evaluation and the play's first frame."""
    arrow.node.key, arrow.tip.node.key = "line", "tip"
    s = Scene(fps=FPS)
    s.timeline = Sequential(Wait(1 / FPS), GrowFromCenter(arrow, rate_func=R.linear, key="play"), Wait(1 / FPS))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    return ev, ev.spans["play"][0]


def test_a_grower_starts_the_line_unturned_at_scale_zero(pld_ir, tmp_path) -> None:
    """At the start the line's map is `z -> 0 z + c`: its turn is atan2(0, 0) = 0 there,
    at scale 0 in the plane, and every point of it at c, Manim's start (the line scaled
    to its centre, the copy moved to the arrow's centre)."""
    arrow = Arrow((-1.0, -1.0, 0.0), (2.0, 1.0, 0.0))
    start = arrow._scaled_copy(0)
    start.move_to(arrow.get_center())
    ev, o = _grown(pld_ir, tmp_path, arrow)
    assert abs(ev.prop("line", "angle", o)[0]) == 0.0
    assert list(ev.prop("line", "scale", o)) == [0.0, 0.0, 1.0]
    got = ev.points("line", o)
    np.testing.assert_allclose(got, np.repeat(np.asarray(start.points[:1], dtype=float), len(got), axis=0),
                               rtol=0, atol=golden.TOL)


def test_a_tip_turned_a_half_turn_passes_through_a_point_mid_way(pld_ir, tmp_path) -> None:
    """An arrow pointing right: the grower's start turns its tip to point at angle π, a
    half turn from the arrow's, so at progress 0.5 the blend of the two has scale 0
    (`|A|` within rounding of 0, whatever its turn), every point of the tip at Manim's
    point there, the mean of the two ends' (one point); its turn is ±π before and 0
    after."""
    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    start = arrow._scaled_copy(0)
    start.move_to(arrow.get_center())
    mid = 0.5 * (np.asarray(start.tip.points, dtype=float) + np.asarray(arrow.tip.points, dtype=float))
    np.testing.assert_allclose(mid, np.repeat(mid[:1], len(mid), axis=0), atol=1e-12)  # Manim's: one point
    ev, o = _grown(pld_ir, tmp_path, arrow)
    assert abs(abs(ev.prop("tip", "angle", o)[0]) - np.pi) < 1e-9
    assert abs(ev.prop("tip", "scale", o + 15)[0]) < 1e-12
    np.testing.assert_allclose(ev.points("tip", o + 15), mid, rtol=0, atol=golden.TOL)
    assert abs(ev.prop("tip", "angle", o + 16)[0]) < 1e-9 and abs(ev.prop("tip", "angle", o + 30)[0]) < 1e-12


@pytest.mark.parametrize("make", [GrowFromCenter, lambda a: GrowFromEdge(a, (0.0, -1.0, 0.0))],
                         ids=["GrowFromCenter", "GrowFromEdge"])
def test_a_grower_of_a_double_arrow_is_refused_naming_why_and_growarrow_builds(make) -> None:
    """Manim's start is the double arrow scaled by 0, where its second tip pulls the point
    the line became out to its base, or not, by a rounding that differs between machines.
    The refusal names GrowArrow, which builds."""
    from palladion import FadeIn

    s = Scene(fps=FPS)
    s.timeline = Sequential(grower := make(DoubleArrow((-1.0, 0.0, 0.0), (1.0, 1.0, 0.0))))
    with pytest.raises(DiagnosticError, match=r"MANIM_FORM_UNSUPPORTED: Grow\w+ of <DoubleArrow.*differs between "
                                              r"machines.*Write `GrowArrow\(arrow\)` in place of.*`FadeIn\(arrow\)`") \
            as info:
        s.to_wire()
    assert isinstance(info.value, NotImplementedError) and (info.value.file, info.value.line) == grower.site
    for remedy in (GrowArrow, FadeIn):  # as worded
        s = Scene(fps=FPS)
        s.timeline = Sequential(remedy(DoubleArrow((-1.0, 0.0, 0.0), (1.0, 1.0, 0.0))))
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


def _played(*make, add=True):
    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    other = Square()
    s = Scene(fps=FPS)
    if add:
        s.add(arrow, other)
    s.timeline = Sequential(*[m(arrow, other) for m in make])
    return s


@pytest.mark.parametrize("how", [
    "shifted when authored, then GrowFromCenter", "shifted when authored, then Indicate",
    "coloured when authored, then Indicate", "Indicate beside another object's animation",
    "animate.set_color, then Indicate", "animate.set_stroke, then Indicate", "Indicate, then Indicate",
    "animate.rotate, then GrowFromEdge", "a group's animate.scale, then Indicate"])
def test_a_plain_scene_builds(how) -> None:
    """What the arrow starts from is known in each: an edit when authored, an animation
    of another object beside it, or a finished move or restyle before it."""
    def authored(edit):
        def make(a, o):
            edit(a)
            return Wait(1 / FPS)
        return make

    plays = {
        "shifted when authored, then GrowFromCenter": [authored(lambda a: a.shift(UP)),
                                                       lambda a, o: GrowFromCenter(a)],
        "shifted when authored, then Indicate": [authored(lambda a: a.shift(UP)), lambda a, o: Indicate(a)],
        "coloured when authored, then Indicate": [authored(lambda a: a.set_color(RED)), lambda a, o: Indicate(a)],
        "Indicate beside another object's animation": [
            lambda a, o: AnimationGroup(Indicate(a), o.animate.shift(UP).set_color(RED))],
        "animate.set_color, then Indicate": [lambda a, o: a.animate.set_color(RED), lambda a, o: Indicate(a)],
        "animate.set_stroke, then Indicate": [lambda a, o: a.animate.set_stroke(width=10),
                                               lambda a, o: Indicate(a)],
        "Indicate, then Indicate": [lambda a, o: Indicate(a), lambda a, o: Indicate(a)],
        "animate.rotate, then GrowFromEdge": [lambda a, o: a.animate.rotate(0.5),
                                              lambda a, o: GrowFromEdge(a, (0.0, -1.0, 0.0))],
        "a group's animate.scale, then Indicate": [lambda a, o: VGroup(a, o).animate.scale(1.5),
                                                   lambda a, o: Indicate(a)],
    }
    _played(*plays[how]).to_wire()


PREFIX = r"^Indicate at .* of <Arrow>: Manim's Indicate blends the arrow as it stands when it starts with a copy " \
         r"edited by its own `scale` \(the line scaled, the tips kept at their size\), and "


def test_the_same_arrow_animated_twice_in_one_play_is_refused() -> None:
    """The arrow's pose varies while the Indicate plays: Manim's copy has no one pose."""
    s = _played(lambda a, o: AnimationGroup(Indicate(a), a.animate.shift(UP)))
    with pytest.raises(NotImplementedError, match=PREFIX + r"AnimationBuilder changes the translation of its Arrow "
                                                          r"while it plays, so that arrow is not one pose\. Play the "
                                                          r"two one after the other \(in a Sequential\)$"):
        s.to_wire()


def test_parts_left_apart_are_refused() -> None:
    """An Indicate that ends on its scaled copy (a linear one) leaves the line and the tips
    in different poses: the arrow then is no similarity of the authored one."""
    s = _played(lambda a, o: Indicate(a, rate_func=R.linear), lambda a, o: Indicate(a))
    with pytest.raises(NotImplementedError, match=PREFIX + r"an animation before it left its parts in different "
                                                          r"poses"):
        s.to_wire()


def test_a_grower_from_a_mobjects_place_is_refused_for_an_arrow() -> None:
    from palladion import Dot, GrowFromPoint

    s = Scene(fps=FPS)
    s.timeline = Sequential(GrowFromPoint(Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0)), Dot((2.0, 0.0, 0.0))))
    with pytest.raises(NotImplementedError, match="give the point as numbers"):
        s.to_wire()


def test_an_earlier_change_of_the_geometry_is_refused() -> None:
    """`ApplyMatrix` writes the node's geometry, not its transform: the parts' maps are the
    authored arrow's, and Manim's copy of the changed arrow (its stroke set from the new
    length) is not known here."""
    from palladion import ApplyMatrix

    arrow = Arrow((0.0, 0.0, 0.0), (0.5, 0.0, 0.0), buff=0)
    s = Scene(fps=FPS)
    s.add(arrow)
    s.timeline = Sequential(ApplyMatrix([[2.0, 0.0], [0.0, 2.0]], arrow), Indicate(arrow, scale_factor=1.5))
    with pytest.raises(NotImplementedError, match=PREFIX + r"ApplyMatrix changes the geometry of its Arrow before it"):
        s.to_wire()


@pytest.mark.parametrize("make", [GrowFromCenter, Indicate], ids=["GrowFromCenter", "Indicate"])
def test_a_member_beside_the_line_and_tips_is_refused_naming_it(make) -> None:
    """Manim moves every member of the family; the maps reach the line and the tips."""
    from palladion import Triangle

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    arrow.tip.add(Triangle().scale(0.1))
    s = Scene(fps=FPS)
    s.add(arrow)
    s.timeline = Sequential(make(arrow))
    with pytest.raises(NotImplementedError, match=r"it holds <Triangle.*beside its line and tips"):
        s.to_wire()


def test_two_indicates_of_an_arrow_in_a_placed_owner_build() -> None:
    from .golden import Owned

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    owner = Owned(arrow)
    owner.shift((1.0, 0.5, 0.0))
    s = Scene(fps=FPS)
    s.add(owner)
    s.timeline = Sequential(Indicate(arrow), Indicate(arrow))
    s.to_wire()


@pytest.mark.parametrize("zero", [0.0, np.float32(0), np.int64(0), "const"], ids=["float", "float32", "int64", "const"])
def test_indicate_of_a_double_arrow_by_zero_is_refused_however_zero_is_given(zero) -> None:
    from palladion import expr as X

    factor = X.const(0.0) if zero == "const" else zero
    arrow = DoubleArrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    s = Scene(fps=FPS)
    s.add(arrow)
    refused = Indicate(arrow, scale_factor=factor)
    s.timeline = Sequential(refused)
    with pytest.raises(NotImplementedError, match=r"MANIM_FORM_UNSUPPORTED: Indicate of <DoubleArrow>: Manim's Indicate "
                                                  r"goes to a copy of the double arrow scaled by 0.*Indicate it by a "
                                                  r"factor other than 0, as Manim's default: `Indicate\(arrow\)`") as info:
        s.to_wire()
    assert isinstance(info.value, DiagnosticError) and (info.value.file, info.value.line) == tuple(refused.site[:2])
    arrow = DoubleArrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))  # the remedy as worded, on its own scene
    s = Scene(fps=FPS)
    s.add(arrow)
    s.timeline = Sequential(Indicate(arrow))
    s.to_wire()


@pytest.mark.parametrize("make", [GrowFromCenter, Indicate], ids=["GrowFromCenter", "Indicate"])
@pytest.mark.parametrize("prop", ["translation", "angle"])
def test_a_pose_that_follows_an_expression_is_refused_by_name(make, prop) -> None:
    """Named before the copy is made: an arrow moved or turned by time."""
    from palladion import expr as X

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    if prop == "translation":
        arrow.shift((X.time(), 0.0, 0.0))
    else:
        arrow.node.angle = X.time()
    s = Scene(fps=FPS)
    s.add(arrow)
    s.timeline = Sequential(make(arrow))
    with pytest.raises(NotImplementedError, match=rf"the {prop} of its Arrow follows an expression, so the arrow it "
                                                  r"starts from is not known when the scene is written"):
        s.to_wire()


def test_an_arrow_stretched_before_is_refused() -> None:
    """A stretch leaves the arrow no similarity of the authored one: Manim's own `scale`
    of it is not a map of the authored arrow's."""
    s = _played(lambda a, o: a.animate.stretch(2, 0), lambda a, o: Indicate(a))
    with pytest.raises(NotImplementedError, match=PREFIX + r"when it starts the node of its Arrow is not a turn about "
                                                          r"OUT and an even scale"):
        s.to_wire()


def test_an_owner_moved_while_it_plays_is_refused() -> None:
    from .golden import Owned

    arrow = Arrow((-1.0, 0.0, 0.0), (1.0, 0.0, 0.0))
    owner = Owned(arrow)
    s = Scene(fps=FPS)
    s.add(owner)
    s.timeline = Sequential(AnimationGroup(Indicate(arrow), owner.animate.shift(UP)))
    with pytest.raises(NotImplementedError, match=PREFIX + r"AnimationBuilder changes the place of Owned, which it is "
                                                          r"drawn inside, while it plays"):
        s.to_wire()


def test_recorded_refusals_stand() -> None:
    """Two named refusals kept for this head: an Indicate of the tip alone before one of
    the arrow (the check compares which animations moved each part, not where they left
    it, so a tip that comes back is refused), and a numeric GrowFromPoint of an arrow
    whose line is a point (its length is twice its buff), whose parts' fit fails."""
    from palladion import ORIGIN, RIGHT, GrowFromPoint

    s = _played(lambda a, o: Indicate(a.tip), lambda a, o: Indicate(a))
    with pytest.raises(NotImplementedError, match=PREFIX + r"an animation before it left its parts in different poses"):
        s.to_wire()
    s = Scene(fps=FPS)
    s.timeline = Sequential(GrowFromPoint(Arrow(ORIGIN, RIGHT / 2), (1.0, 1.0, 0.0)))
    with pytest.raises(NotImplementedError, match=r"^<Arrow>: its points are no turn, scale and move of its "
                                                  r"node's own"):
        s.to_wire()


@pytest.mark.parametrize("held", ["", "by itself", "by its group"])
@pytest.mark.parametrize("kind", ["Arrow", "Vector", "CurvedArrow", "DoubleArrow"])
def test_an_arrow_that_follows_a_value_grows_from_its_start_to_wherever_its_end_is(kind, held, pld_ir, tmp_path) -> None:
    """At each frame it is the arrow of that frame's value, scaled about its start by the progress; of the value it
    started with, while its updating is suspended."""
    import palladion as P

    from .test_fading import _extents

    def ends(u):
        return (P.ORIGIN if kind == "Vector" else P.LEFT + u * P.UP), 2 * P.RIGHT + u * (P.UP - .5 * P.RIGHT)

    def arrow(u, **kw):
        a, b = ends(u)
        return P.Vector(b, key="a", **kw) if kind == "Vector" else getattr(P, kind)(a, b, key="a", **kw)

    v = P.ValueTracker(0)
    film = P.Scene(fps=30)
    grow = P.GrowArrow(arrow(v.value), run_time=1, rate_func=P.linear,
                       **({"suspend_mobject_updating": True} if held == "by itself" else {}))
    if held == "by its group":
        grow = P.AnimationGroup(grow, rate_func=P.linear, suspend_mobject_updating=True)
    film.play(grow, v.animate(run_time=1, rate_func=P.linear).set_value(1))
    film.wait(.2)
    frames = (6, 15, 24, 33)
    for k, got in zip(frames, _extents(pld_ir, film, tmp_path, "film", frames), strict=True):
        a = min(k / 30, 1)
        still = arrow(0 if held and k < 30 else a)
        x, y = np.asarray(still.get_start(), dtype=float)[:2]
        parts = [np.asarray(m.points, dtype=float)[:, :2] for m in still.family_members_with_points()]
        want = sorted((x + a * (l - x), x + a * (r - x), y + a * (b - y), y + a * (t - y))
                      for (l, b), (r, t) in ((q.min(axis=0), q.max(axis=0)) for q in parts))
        assert np.allclose(sorted(got.values()), want, atol=1e-5), (k, got, want)


@pytest.mark.parametrize("place", ["shifted", "always", "in a group"])
def test_an_arrow_whose_place_alone_follows_a_value_grows_in_a_lagged_group(place, pld_ir, tmp_path) -> None:
    """Refused as a member that reads live state. It grows from its start, wherever that is at each frame."""
    import palladion as P

    from .test_fading import _extents

    v, d = P.ValueTracker(0), P.Dot(3 * P.LEFT + P.DOWN, key="d")
    arrow, by = P.Arrow(P.LEFT, P.RIGHT, buff=0, key="a"), (lambda u: u * P.UP)
    if place == "shifted":
        arrow.shift((0, v.value, 0))
    elif place == "in a group":
        P.VGroup(arrow, P.Dot()).shift((0, v.value, 0))
    else:
        d.shift((0, v.value, 0))
        arrow.always.next_to(d, P.UP)
    film = P.Scene(fps=30)
    film.add(d)
    film.play(P.LaggedStart(P.GrowArrow(arrow, rate_func=P.linear), P.FadeIn(P.Dot(3 * P.DOWN, key="other")), lag_ratio=.5),
              v.animate(run_time=1.5, rate_func=P.linear).set_value(1))
    film.wait(.2)
    still = P.Arrow(P.LEFT, P.RIGHT, buff=0)
    if place == "always":
        still.next_to(P.Dot(3 * P.LEFT + P.DOWN), P.UP)
    x, y = np.asarray(still.get_start(), dtype=float)[:2]
    parts = [np.asarray(m.points, dtype=float)[:, :2] + np.asarray(still.get_start() - still.points[0])[:2]
             for m in still.family_members_with_points()]
    frames = (6, 15, 24, 33, 47)
    for k, got in zip(frames, _extents(pld_ir, film, tmp_path, "film", frames), strict=True):
        a, up = min(k / 30, 1), min(k / 45, 1)
        want = sorted((x + a * (l - x), x + a * (r - x), up + y + a * (b - y), up + y + a * (t - y))
                      for (l, b), (r, t) in ((q.min(axis=0), q.max(axis=0)) for q in parts))
        boxes = sorted(box for box in got.values())
        assert all(min(np.abs(np.subtract(box, w)).max() for box in boxes) < 1e-5 for w in want), (k, boxes, want)
