"""Manim's `TransformFromCopy`, `ClockwiseTransform` and `CounterclockwiseTransform`
against evaluation of the built package (`morph_golden.py`; V5 M3), and morphs as
members of a lagged group (`golden.py`).

The target draws each morph, from its first frame on: in the source's place, or beside
it for `TransformFromCopy`. A group whose members overlap begins every member at its
start, as Manim's does, and is compared with Manim's frames whole. A plain group with a lag of at least one is a
Succession on the native timeline: each member starts from what the one before left and
hands its subject over at its own end. Manim's group defers that hand-over to its own
end and begins every member at its start, so those cases are compared with Manim's
geometry where the two agree and with the native form where they differ."""

from __future__ import annotations

import pytest

from . import golden, morph_golden

KIN = golden.load("v5_transform_kin")
WITNESS = "a source moved by an earlier member of the group before its morph begins"
IN_TURN = "two morphs in a LaggedStart, one along an arc, the other lagging its own"
LAGGED = [c for c in golden.load("v5_transform_lagged") if c["name"] not in (WITNESS, IN_TURN)]


@pytest.mark.parametrize("case", KIN, ids=[c["name"] for c in KIN])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    if case["name"].startswith("TransformFromCopy"):
        # the source stays where it is
        morph_golden.compare(case, pld_ir, tmp_path, stays=["a"])
    else:  # Manim's `Transform` leaves the source in the target's shape; here the target takes its place
        morph_golden.compare(case, pld_ir, tmp_path, gone=["a"], after=["b"])


@pytest.mark.parametrize("case", LAGGED, ids=[c["name"] for c in LAGGED])
def test_morphs_in_a_lagged_group_equal_manim(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": "b", "c": "d"})


def _lagged(name: str, extra=None) -> tuple:
    """The golden's case `name` played after a wait of one frame and before another: the
    case, its program's objects, the scene, and Manim's points of each watched member per
    frame."""
    from palladion.timeline import Scene, Sequential, Wait

    case = next(c for c in golden.load("v5_transform_lagged") if c["name"] == name)
    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(**(extra or {})), golden.Color, lambda step, v: None)
    for n in case["watch"]:
        objs[n].node.key = n
    scene = Scene(fps=case["fps"])
    scene.add(*[objs[n] for n in case["add"]])
    scene.timeline = Sequential(Wait(1 / case["fps"]), objs[case["play"]], Wait(1 / case["fps"]))
    manim = [[golden.decode(f) for f in p] if isinstance(p, list) else golden.decode(p) for p in case["points"]]
    return case, objs, scene, manim


def _same_drawing(got, want) -> bool:
    """The same curves, whatever their count (Manim's source is aligned to its target)."""
    return golden.drawn_apart(got.reshape(-1, 4, 3), want.reshape(-1, 4, 3), golden.TOL) <= golden.TOL


def test_morphs_in_a_lag_one_group_play_in_turn_each_handing_over_at_its_own_end(pld_ir, tmp_path) -> None:
    """Lag one: the morph along an arc plays its own half, then the second one begins from its
    untouched source. Each morph's points and opacity are Manim's at every frame, and the
    second source stands as it was until its morph begins."""
    import numpy as np

    case, objs, scene, manim = _lagged(IN_TURN)
    assert case["lag_ratio"] == 1.0
    objs["r1"].key, objs["r2"].key = "r1", "r2"
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    o, n, join = 1, case["frames"], case["frames"] // 2
    assert ev.spans["r1"] == (o, o + join) and ev.spans["r2"] == (o + join, o + n), ev.spans
    style = golden.decode(case["style"])
    assert ev.drawn(o - 1) == ["a", "c"]
    for k in range(n):
        f = o + k
        first, second = "b", "c" if k < join else "d"
        assert ev.drawn(f) == [first, second], (k, ev.drawn(f))
        np.testing.assert_allclose(ev.points(first, f), manim[0][k], rtol=0, atol=golden.TOL, err_msg=str(k))
        np.testing.assert_allclose(ev.style(first, f)[[3, 7]], style[k, 0][[3, 7]], rtol=0, atol=golden.TOL)
        if k < join:
            assert _same_drawing(ev.points("c", f), manim[2][k]), k
        else:
            np.testing.assert_allclose(ev.points("d", f), manim[2][k], rtol=0, atol=golden.TOL, err_msg=str(k))
            np.testing.assert_allclose(ev.style("d", f)[[3, 7]], style[k, 2][[3, 7]], rtol=0, atol=golden.TOL)
    # the arc is drawn, not a straight line: halfway, the morph's centre leaves the chord
    chord = (manim[0][0].mean(axis=0) + manim[1][n].mean(axis=0)) / 2
    assert np.abs(manim[0][join // 2].mean(axis=0) - chord)[:2].max() > 0.1
    assert ev.drawn(o + n) == ["b", "d"]
    for i, key in ((1, "b"), (3, "d")):
        np.testing.assert_allclose(ev.points(key, o + n), manim[i][n], rtol=0, atol=golden.TOL)


def mover(a):
    from palladion import RIGHT

    return a.animate(run_time=0.5).shift(RIGHT)


def test_a_morph_after_a_move_in_a_lag_one_group_starts_where_the_move_left_its_source(pld_ir, tmp_path) -> None:
    """Lag one: the move plays its half (Manim's frames: the source moving), then the morph
    copies the source where the move left it, one unit right of where it stood at the
    group's start. Manim's group began the morph at its start and so copied the source
    before the move: from the morph's start its straight-line frames are Manim's plus what
    is left of that unit, `(1 - smooth(progress)) · RIGHT`, meeting Manim's at the target."""
    import numpy as np

    from palladion.rate import smooth

    case, objs, scene, manim = _lagged(WITNESS, {"mover": mover})
    objs["r1"].key = "r1"
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_b = manim[:2]
    o, n, join = 1, case["frames"], case["frames"] // 2
    assert ev.spans["r1"] == (o + join, o + n), ev.spans
    assert np.abs(manim_a[join - 1] - manim_a[0]).max() > 0.9  # Manim's square moves first
    right = np.array([1.0, 0.0, 0.0])
    for k in range(n):
        f = o + k
        if k < join:  # the move, drawn by the source itself
            assert ev.drawn(f) == ["a"], (k, ev.drawn(f))
            assert _same_drawing(ev.points("a", f), manim_a[k]), k
        else:
            assert ev.drawn(f) == ["b"], (k, ev.drawn(f))
            left = 1.0 - float(smooth((k - join) / (n - join)))
            np.testing.assert_allclose(ev.points("b", f), manim_a[k] + left * right, rtol=0,
                                       atol=golden.TOL, err_msg=str(k))
    # the boundary: the morph's first frame is the source as the move left it, a unit right
    # of where it stood
    assert _same_drawing(ev.points("b", o + join), manim_a[0] + right)
    assert ev.drawn(o + n) == ["b"]
    np.testing.assert_allclose(ev.points("b", o + n), manim_b[n], rtol=0, atol=golden.TOL)


def test_a_target_that_comes_on_before_the_morph_stays_while_the_source_goes_there(pld_ir, tmp_path) -> None:
    """The target is in sight when the morph begins, whether its fade is over by then or still under way: it goes on
    as it is, and the source goes there, untouched by the fade, and leaves."""
    from palladion import RIGHT, Circle, FadeIn, LaggedStart, ReplacementTransform, Square, Triangle
    from palladion.rate import smooth
    from palladion.timeline import Scene, Sequential, Wait

    def scene(*fade, before=()):
        a, b, other = Square(fill_opacity=1.0), Circle(fill_opacity=0.5), Triangle()
        a.node.key, b.node.key, other.node.key = "a", "b", "o"
        s = Scene(fps=30)
        s.add(a, other)
        group = LaggedStart(other.animate.shift(RIGHT), *(f(b) for f in fade), ReplacementTransform(a, b),
                            lag_ratio=0.5)
        s.timeline = Sequential(*(f(b, run_time=1 / 30) for f in before), group, Wait(1 / 30))
        return s

    ev = golden.Evaluated(pld_ir, scene(before=(FadeIn,)), tmp_path)
    for k in range(30):  # the group from frame 1, the morph from 16
        r = float(smooth(k / 30))
        assert ev.style("a", 16 + k)[[3, 7]] == pytest.approx([1 - r + r * 0.5, 1.0], abs=golden.TOL), k
        assert ev.style("b", 16 + k)[[3, 7]] == pytest.approx([0.5, 1.0], abs=golden.TOL), k
    assert [ev.drawn(f) for f in (0, 16, 45, 46)] == [["a", "o", "b"]] * 3 + [["b", "o"]]
    ev = golden.Evaluated(pld_ir, scene(FadeIn), tmp_path, name="beside")
    for k in range(31):  # the fade from frame 15, the morph from 30: each in its own interval
        seen = float(smooth(min((k + 15) / 30, 1.0)))
        assert ev.style("b", 30 + k)[[3, 7]] == pytest.approx([seen * 0.5, seen], abs=golden.TOL), k
        assert ev.visible("a", 30 + k) == (k < 30), k


def _owned_source(opacity: float, fade: str | None = None):
    """`TransformFromCopy` of a square drawn inside an owner at node opacity `opacity`
    into a circle; the owner faded by a clip `fade` ("before", "beside" or "after") it."""
    from palladion import Circle, FadeIn, FadeOut, Square, TransformFromCopy, Triangle
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    from .golden import Owned

    m = Square()
    owner = Owned(m, Triangle().shift([3.0, 0.0, 0.0]))
    owner.node.opacity = opacity
    b = Circle()
    b.node.key = "b"
    scene = Scene(fps=30)
    scene.add(owner)
    play = TransformFromCopy(m, b)
    steps = {None: [Wait(1 / 30), play], "before": [FadeIn(owner, run_time=1 / 30), play],
             "beside": [Wait(1 / 30), Parallel(play, FadeOut(owner))], "after": [Wait(1 / 30), play, FadeOut(owner)]}
    scene.timeline = Sequential(*steps[fade], Wait(1 / 30))
    return scene


@pytest.mark.parametrize("opacity, fade", [(0.25, None), (1.0, None), (0.25, "before"), (0.25, "beside"), (0.25, "after")])
def test_a_morph_from_inside_an_owner_starts_at_the_owners_opacity(opacity, fade, pld_ir, tmp_path) -> None:
    """The copy is drawn at the top: Manim's copy of a member of a group at 0.25 is drawn at 0.25 (its
    stroke alpha), and runs to the target's 1, whatever happens to the owner once it is taken."""
    from palladion.rate import smooth

    ev = golden.Evaluated(pld_ir, _owned_source(opacity, fade), tmp_path)
    for k in range(1, 31):
        a = float(smooth((k - 1) / 30))
        assert abs(ev.style("b", k)[7] - ((1 - a) * opacity + a)) <= golden.TOL, (k, ev.style("b", k))


def _following(cls):
    """A square that follows a tracker the timeline moves, copied (`TransformFromCopy`) or
    replaced into a circle while the tracker moves."""
    from palladion import Circle, Square
    from palladion.mobject import ValueTracker
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    t = ValueTracker(0.0)
    a = Square()
    a.node.key = "a"
    a.always.set_x(t.value)
    b = Circle().shift([0.0, 2.0, 0.0])
    scene = Scene(fps=30)
    scene.add(a)
    play = cls(a, b, key="m")
    scene.timeline = Sequential(Parallel(play, t.animate.set_value(3.0)), Wait(1 / 30))
    return scene, a, play


def test_the_source_of_a_transform_from_copy_keeps_following_and_a_replacements_target_is_suspended(
        pld_ir, tmp_path) -> None:
    """Manim's `TransformFromCopy` is `Transform(target, source)`: its subject, whose
    updaters it suspends, is the target; the source is only copied and keeps following
    the tracker while the play runs. The control: `ReplacementTransform`'s subject is its
    source, which it suspends (it is off screen, still: Manim's updater does not run)."""
    from palladion import ReplacementTransform, TransformFromCopy
    from palladion.mobject.handle import family_nodes
    from palladion.rate import smooth

    scene, a, play = _following(TransformFromCopy)
    assert play._suspends_nodes() == family_nodes([play.target_mobject], "t") and a.node not in play._suspends_nodes()
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in (10, 20):
        assert abs(ev.prop("a", "translation", k)[0] - 3.0 * float(smooth(k / 30))) <= golden.TOL, k
    scene, a, play = _following(ReplacementTransform)
    scene.to_wire()
    assert a.node in play._suspends_nodes()


def test_a_group_suspends_a_transform_from_copys_target_not_its_source() -> None:
    """Manim's group gathers each member's `mobject`, a `TransformFromCopy`'s target."""
    from palladion import AnimationGroup, Circle, Square, TransformFromCopy

    a, b = Square(), Circle()
    nodes = AnimationGroup(TransformFromCopy(a, b))._suspends_nodes()
    assert b.node in nodes and a.node not in nodes


def test_a_group_suspends_a_replacements_source() -> None:
    """The control: a `ReplacementTransform`'s subject is its source, which the group
    gathers and suspends."""
    from palladion import AnimationGroup, Circle, ReplacementTransform, Square

    a, b = Square(), Circle()
    assert a.node in AnimationGroup(ReplacementTransform(a, b))._suspends_nodes()
