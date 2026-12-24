"""Manim's `ReplacementTransform` of single paths against evaluation of the built package
(`golden.py`; V5's morph pilot): the target stands in the source's place and paint slot from
the play's first frame on, and draws at every frame what Manim draws of the source."""

from __future__ import annotations

import numpy as np
import pytest

from . import golden

CASES = golden.load("v5_transform_morph")
COMPOSED = {c["name"]: c for c in golden.load("v5_transform_morph_compose")}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": "b"})


def test_the_morph_draws_in_the_sources_paint_slot_and_leaves_it_to_the_target(pld_ir, tmp_path) -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    under, a, over, b = Square(), Square(1.0), Triangle(), Circle()
    for h, k in ((under, "under"), (a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, a, over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert ev.drawn(0) == ["under", "a", "over"]
    for k in (1, 15, 30, 31):
        assert ev.drawn(k) == ["under", "b", "over"], k


def test_a_source_moved_earlier_is_morphed_from_where_it_then_stands(pld_ir, tmp_path) -> None:
    """The build takes the source at the morph's start: a square moved there on the
    timeline morphs as Manim's square moved before the play."""
    from palladion import ReplacementTransform
    from palladion.timeline import Sequential, Wait

    case = next(c for c in CASES if c["name"] == "into a target elsewhere with another fill and stroke")
    objs = _program(case, drop=[s for s in case["steps"] if s[:3] == ["do", "a", "shift"]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    scene.timeline = Sequential(a.animate(run_time=10 / 30).shift((-1.5, 0.5, 0.0)),
                                ReplacementTransform(a, b), Wait(1 / 30))
    _same_points(golden.Evaluated(pld_ir, scene, tmp_path), "b", 10, case)


def test_an_arc_about_in_is_the_arc_about_out_reversed(pld_ir, tmp_path) -> None:
    import copy

    case = copy.deepcopy(next(c for c in CASES if c["name"] == "along an arc clockwise, of more than half a turn"))
    *_, kwargs = case["steps"][-1]
    assert kwargs == {"path_arc": -2.5}
    kwargs.update(path_arc=2.5, path_arc_axis=[0.0, 0.0, -1.0])
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": "b"})


def test_a_path_func_an_arc_out_of_the_plane_or_a_remover_is_refused() -> None:
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc"):
        ReplacementTransform(Square(), Square(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=RIGHT)
    with pytest.raises(ValueError, match="remover"):
        ReplacementTransform(Square(), Square(), remover=True)


# -- composed, and what a morph reads (golden v5_transform_morph_compose) ------------------
def _scene(*adds, fps: int = 30):
    from palladion.timeline import Scene

    scene = Scene(fps=fps)
    scene.add(*adds)
    return scene


def _program(case: dict, drop=()) -> dict:
    steps = [s for s in case["steps"] if s not in drop]
    assert len(steps) == len(case["steps"]) - len(drop)
    return golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)


def _keyed(objs: dict, *names) -> None:
    for n in names:
        objs[n].node.key = n


def _same_points(ev, key: str, first: int, case: dict, member: int = 0) -> None:
    """`key`'s points from frame `first` on are Manim's of `case`'s member, play frame by frame."""
    expected = golden.decode(case["points"][member])
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points(key, first + k), expected[k], rtol=0, atol=golden.TOL,
                                   err_msg=f"{case['name']}: {key}, frame {k}")


def _same_opacity(ev, key: str, first: int, case: dict, member: int = 0) -> float:
    """The worst difference of `key`'s drawn fill and stroke opacity from Manim's."""
    style = golden.decode(case["style"])
    return max(float(np.abs(ev.style(key, first + k)[[3, 7]] - style[k, member][[3, 7]]).max())
               for k in range(case["frames"]))


@pytest.mark.parametrize("succession", [False, True])
def test_a_chain_of_two_plays_leaves_the_last_target_alone(pld_ir, tmp_path, succession) -> None:
    """At the join, b is already the next morph's source. No frame shows it beside c."""
    from palladion import ReplacementTransform, Succession
    from palladion.timeline import Sequential, Wait

    first, second = (COMPOSED[f"a chain, {w} play: {s}"] for w, s in
                     (("first", "a square into a circle"), ("second", "the circle into a triangle")))
    objs = _program(first)
    objs.update({k: v for k, v in _program(second).items() if k == "c"})
    a, b, c = objs["a"], objs["b"], objs["c"]
    _keyed(objs, "a", "b", "c")
    scene = _scene(a)
    steps = ReplacementTransform(a, b, run_time=0.5), ReplacementTransform(b, c, run_time=0.5)
    chain = Succession(*steps) if succession else Sequential(*steps)
    scene.timeline = Sequential(Wait(1 / 30), chain, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "b", 1, first)
    _same_points(ev, "c", 16, second)
    assert [ev.drawn(f) for f in (0, 1, 15, 16, 30, 31)] == [["a"], ["b"], ["b"], ["c"], ["c"], ["c"]]


def test_two_morphs_in_one_animation_group_equal_manim(pld_ir, tmp_path) -> None:
    """A morph is a lagged group's member: it runs over the member's own interval."""
    golden.compare(COMPOSED["two morphs in one AnimationGroup"], pld_ir, tmp_path, drawn_during={"a": "b", "c": "d"})


def test_two_morphs_side_by_side_in_a_parallel_equal_manims_group(pld_ir, tmp_path) -> None:
    """What a group of two morphs plays as today: the same frames, in a `Parallel`."""
    from palladion import ReplacementTransform
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["two morphs in one AnimationGroup"]
    objs = _program(case, drop=[case["steps"][-1]])
    _keyed(objs, "a", "b", "c", "d")
    scene = _scene(objs["a"], objs["c"])
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(objs["a"], objs["b"], run_time=0.5),
                                                       ReplacementTransform(objs["c"], objs["d"], run_time=0.5)),
                                Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "b", 1, case, 0)
    _same_points(ev, "d", 1, case, 2)
    assert ev.drawn(1 + case["frames"]) == ["b", "d"]


# -- the opacity: Manim interpolates what each end is drawn with, channel by channel ---------
def test_a_source_at_half_its_paint_opacity_equals_manim(pld_ir, tmp_path) -> None:
    golden.compare(COMPOSED["a source at half opacity"], pld_ir, tmp_path, drawn_during={"a": "b"})


def _faded_source_scene(case: dict, how: str):
    """`case`'s morph after the source's node opacity is brought to 0.5: by a `FadeIn` cut
    short (its rate function ends at 0.5), or as its authored base. Manim's fade is the
    paint's alpha, which the case's program sets with `set_opacity(0.5)` instead."""
    from palladion import FadeIn, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Sequential, Wait

    objs = _program(case, drop=[["do", "a", "set_opacity", [0.5]]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    morph = ReplacementTransform(a, b, run_time=0.5)
    if how == "cut short":
        def half_smooth(t):
            return 0.5 * smooth(t)

        scene = _scene()
        scene.timeline = Sequential(FadeIn(a, rate_func=half_smooth, run_time=0.5), morph, Wait(1 / 30))
        return scene, 15
    a.node.opacity = 0.5
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), morph, Wait(1 / 30))
    return scene, 1


@pytest.mark.parametrize("how", ["cut short", "base"])
@pytest.mark.parametrize("name", ["a source at half opacity", "a source at half opacity into a target at half fill"])
def test_a_source_at_half_its_node_opacity_equals_manim(name, how, pld_ir, tmp_path) -> None:
    """What a node's own opacity leaves of the source is where its paint starts from, for the fill
    and the stroke each: into the half fill, 0.5 throughout for the one and 0.5 to 1 for the other."""
    case = COMPOSED[name]
    scene, first = _faded_source_scene(case, how)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "b", first, case)
    assert _same_opacity(ev, "b", first, case) <= golden.TOL


def _opacity_scene(source_opacity: float, source_paint, target_paint, before=None, after=None):
    """A square at node opacity `source_opacity` with `source_paint` (fill, stroke
    opacity, stroke width) morphing over 0.5 s into a circle with `target_paint`;
    `before(a)`, the animations played on the square first (by default a frame's wait),
    `after(b)` those played on the circle after the morph."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.timeline import Sequential, Wait

    a, b = Square(), Circle()
    for h, (fill, stroke, width) in ((a, source_paint), (b, target_paint)):
        h.set_fill(opacity=fill)
        h.set_stroke(opacity=stroke, width=width)
    a.node.key, b.node.key = "a", "b"
    a.node.opacity = source_opacity
    scene = _scene(a)
    first = [Wait(1 / 30)] if before is None else before(a)
    last = [] if after is None else after(b)
    scene.timeline = Sequential(*first, ReplacementTransform(a, b, run_time=0.5), Wait(1 / 30), *last)
    return scene


@pytest.mark.parametrize("source_opacity, source_paint, target_paint", [
    (0.0, (1.0, 1.0, 0.0), (0.0, 1.0, 0.0)),  # the product of two interpolations drew 0.25 halfway, Manim 0
    (0.5, (1.0, 1.0, 4.0), (0.5, 0.5, 4.0)),
    (0.25, (0.8, 0.4, 4.0), (0.2, 0.1, 4.0)),
    (0.5, (1.0, 1.0, 4.0), (0.5, 1.0, 4.0)),
], ids=["a fill at the source only, no stroke", "one ratio", "one ratio, other values", "no one ratio"])
def test_node_and_paint_opacity_both_changing_draw_manims_one_interpolation(source_opacity, source_paint,
                                                                            target_paint, pld_ir, tmp_path) -> None:
    """Manim draws each channel's alpha as one interpolation of the two ends' (paint times
    what a fade left): `(1 - a)·o_s·X_s + a·o_t·X_t`."""
    from palladion.rate import smooth

    ev = golden.Evaluated(pld_ir, _opacity_scene(source_opacity, source_paint, target_paint), tmp_path)
    for k in range(15):
        a = float(smooth(k / 15))
        got = ev.style("b", 1 + k)
        for channel, at in ((0, 3), (1, 7)):
            if channel == 1 and source_paint[2] == target_paint[2] == 0:
                continue  # a stroke of no width draws nothing
            want = (1 - a) * source_opacity * source_paint[channel] + a * target_paint[channel]
            assert abs(got[at] - want) <= golden.TOL, (k, channel, got[at], want)


def _widths(*widths):
    def before(a):
        return [a.animate(run_time=1 / 30).set_stroke(width=w) for w in widths]

    return before


@pytest.mark.parametrize("before, after", [
    ((4.0,), ()), ((2.0, 4.0), ()), ((4.0, 0.0), ()), ((), (2.0, 4.0))],
    ids=["given a width before", "twice", "and set back", "after"])
def test_a_stroke_given_a_width_beside_the_morph_goes_from_it_to_the_targets(before, after, pld_ir, tmp_path) -> None:
    """The square's stroke has no width as made, and it stands at opacity 0; the fill's alpha is
    (1 - a)·0·1 + a·1·0 throughout, and the stroke's width goes from what the plays before left."""
    from palladion.rate import smooth

    ev = golden.Evaluated(pld_ir, _opacity_scene(0.0, (1.0, 1.0, 0.0), (0.0, 1.0, 0.0), _widths(*before) if before else None,
                                                 _widths(*after) if after else None), tmp_path)
    for k in range(16):
        a = float(smooth(k / 15))
        got = ev.style("b", max(len(before), 1) + k)
        want = 0.0, a, (1 - a) * (before[-1] if before else 0.0)
        assert max(abs(got[[3, 7, 8]] - want)) <= golden.TOL, (k, got)


def test_equal_constant_node_opacities_with_different_fills_draw_manims_opacity(pld_ir, tmp_path) -> None:
    """Both ends at node opacity 0.5, fills 1 and 0.5: Manim's interpolation of the drawn alphas,
    (1 - a) 0.5 + a 0.25."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.rate import smooth
    from palladion.timeline import Sequential, Wait

    a, b = Square(fill_opacity=1.0), Circle(fill_opacity=0.5)
    a.node.opacity, b.node.opacity = 0.5, 0.5
    b.node.key = "b"
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(30):
        alpha = float(smooth(k / 30))
        assert abs(ev.style("b", 1 + k)[3] - ((1 - alpha) * 0.5 + alpha * 0.25)) <= golden.TOL, k


def test_a_target_whose_opacity_follows_a_tracker_is_drawn_at_it(pld_ir, tmp_path) -> None:
    """The target is on the screen all along, at the opacity its tracker gives at each frame; its paint
    goes from the source's as it was drawn, so nothing jumps at the start."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.mobject import ValueTracker
    from palladion.rate import linear, smooth
    from palladion.timeline import Parallel, Sequential, Wait

    a, b = Square(fill_opacity=1.0), Circle(fill_opacity=0.5)
    b.node.key = "b"
    t = ValueTracker(0.8)
    b.node.opacity = t.value
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(a, b),
                                                       t.animate(rate_func=linear).set_value(0.2)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(31):
        r, o = float(smooth(k / 30)), 0.8 - 0.6 * k / 30
        got = ev.style("b", 1 + k)[[3, 7]]
        assert max(abs(got - np.array([o * ((1 - r) / 0.8 + r * 0.5), o * ((1 - r) / 0.8 + r)]))) <= golden.TOL, (k, got)


def test_a_target_moved_beside_the_morph_moves_as_it_changes(pld_ir, tmp_path) -> None:
    """The target's own move adds to its way from the source's place: Manim's frame, by as much of the
    move as is made (Manim, whose target is not seen until the play is over, jumps by all of it there)."""
    from palladion import RIGHT, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["the target moved beside the morph"]
    objs = _program(case, drop=[case["steps"][-1]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(a, b, run_time=0.5),
                                                       b.animate(run_time=0.5).shift(RIGHT)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_b = (golden.decode(p) for p in case["points"])
    for k in range(case["frames"]):
        want = manim_a[k] + float(smooth(k / case["frames"])) * np.asarray(RIGHT)
        np.testing.assert_allclose(ev.points("b", 1 + k), want, rtol=0, atol=golden.TOL)
        assert ev.drawn(1 + k) == ["b"]
    np.testing.assert_allclose(ev.points("b", 1 + case["frames"]), manim_b[-1], rtol=0, atol=golden.TOL)


def test_the_morph_paints_in_its_sources_z_index_band(pld_ir, tmp_path) -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Sequential, Wait

    a, low, high, b = Square(1.0).set_z_index(1), Square(), Triangle().set_z_index(2), Circle()
    for h, k in ((a, "a"), (low, "low"), (high, "high"), (b, "b")):
        h.node.key = k
    scene = _scene(a, low, high)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b), Wait(1 / 30))
    first = scene.to_wire()
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert scene.to_wire() == first  # a second hand-over reads the same band
    assert ev.drawn(0) == ["low", "a", "high"]
    for k in (1, 15, 30, 31):  # the target has said no band of its own: it has a's place
        assert ev.drawn(k) == ["low", "b", "high"], k


def test_a_copy_of_the_animation_plays_again(pld_ir, tmp_path) -> None:
    """A copy made after a hand-over is an animation of its own: both play, each Manim's, the circle taken off in
    between."""
    from palladion import ReplacementTransform
    from palladion.animation.remove import Remove
    from palladion.timeline import Sequential, Wait

    case = next(c for c in CASES if c["name"] == "a square into a circle by the defaults")
    objs = _program(case)
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    first = ReplacementTransform(a, b)
    scene.timeline = Sequential(Wait(1 / 30), first, Wait(1 / 30))
    scene.to_wire()
    scene.timeline = Sequential(Wait(1 / 30), first, Remove(b), first.copy(), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "b", 1, case)
    _same_points(ev, "b", 31, case)


@pytest.mark.parametrize("fade_first", [True, False], ids=["fade listed first", "fade listed second"])
def test_a_fade_of_the_target_beside_the_morph_fades_what_it_draws(fade_first, pld_ir, tmp_path) -> None:
    """The target is what is on the screen, so a fade of it is seen from the first frame, in either order."""
    from palladion import Circle, FadeIn, ReplacementTransform, Square
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential, Wait

    def half_smooth(t):
        return 0.5 * smooth(t)

    a, b = Square(fill_opacity=1.0), Circle(fill_opacity=0.5)
    b.node.key = "b"
    morph, fade = ReplacementTransform(a, b), FadeIn(b, rate_func=half_smooth)
    scene = _scene(a)
    scene.timeline = Sequential(Parallel(*((fade, morph) if fade_first else (morph, fade))), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(31):
        r = float(smooth(k / 30))
        want = 0.5 * r * np.array([1 - r + r * 0.5, 1.0])
        assert max(abs(ev.style("b", k)[[3, 7]] - want)) <= golden.TOL, (k, ev.style("b", k), want)
