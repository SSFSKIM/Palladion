"""Manim's `ReplacementTransform` of single paths against evaluation of the built package
(`golden.py`; V5's morph pilot): the morph node draws the source while the play runs,
in its paint slot, and the target is on screen in that slot after it."""

from __future__ import annotations

import numpy as np
import pytest

from . import golden

CASES = golden.load("v5_transform_morph")
COMPOSED = {c["name"]: c for c in golden.load("v5_transform_morph_compose")}

@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


def _drawn(ev, dump: dict, frame: int) -> list:
    """The keys of the scene's top-level nodes on screen at `frame`, in paint order."""
    nodes = dump["composition"]["nodes"]
    fr = ev.frames[frame]
    top = [n for n in nodes if n["parent"] == 0 and fr[str(n["id"])]["visible"]]
    top.sort(key=lambda n: golden.paint_key(fr[str(n["id"])]))
    return [n.get("key") for n in top]


def test_the_morph_draws_in_the_sources_paint_slot_and_leaves_it_to_the_target(pld_ir, tmp_path) -> None:
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Scene, Sequential, Wait

    under, a, over, b = Square(), Square(1.0), Triangle(), Circle()
    for h, k in ((under, "under"), (a, "a"), (over, "over"), (b, "b")):
        h.node.key = k
    scene = Scene(fps=30)
    scene.add(under, a, over)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    assert _drawn(ev, dump, 0) == ["under", "a", "over"]
    for k in (1, 15, 30):
        assert _drawn(ev, dump, k) == ["under", "m.morph", "over"], k
    assert _drawn(ev, dump, 31) == ["under", "b", "over"]


def test_a_source_moved_earlier_is_morphed_from_where_it_then_stands(pld_ir, tmp_path) -> None:
    """The bake samples the source at the morph's start: a square moved there on the
    timeline morphs as Manim's square moved before the play."""
    from palladion import ReplacementTransform
    from palladion.timeline import Scene, Sequential, Wait

    case = next(c for c in CASES if c["name"] == "into a target elsewhere with another fill and stroke")
    steps = [s for s in case["steps"] if s[:3] != ["do", "a", "shift"]]
    assert len(steps) == len(case["steps"]) - 1
    objs = golden.PROGRAMS.run(steps, golden.Namespace(), golden.Color, lambda step, v: None)
    a, b = objs["a"], objs["b"]
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(a.animate(run_time=10 / 30).shift((-1.5, 0.5, 0.0)),
                                ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    expected = golden.decode(case["points"][0])
    for k in range(case["frames"]):
        np.testing.assert_allclose(ev.points("m.morph", 10 + k), expected[k], rtol=0, atol=golden.TOL,
                                   err_msg=f"frame {k}")


def test_an_arc_about_in_is_the_arc_about_out_reversed(pld_ir, tmp_path) -> None:
    import copy

    case = copy.deepcopy(next(c for c in CASES if c["name"] == "along an arc clockwise, of more than half a turn"))
    *_, kwargs = case["steps"][-1]
    assert kwargs == {"path_arc": -2.5}
    kwargs.update(path_arc=2.5, path_arc_axis=[0.0, 0.0, -1.0])
    golden.compare(case, pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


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


def test_a_chain_of_two_plays_leaves_the_last_target_alone(pld_ir, tmp_path) -> None:
    """`ReplacementTransform(a, b)` then `ReplacementTransform(b, c)` as two plays: each
    play's frames are Manim's play of it, and only `c` is on screen after both."""
    from palladion import ReplacementTransform
    from palladion.timeline import Sequential, Wait

    first, second = (COMPOSED[f"a chain, {w} play: {s}"] for w, s in
                     (("first", "a square into a circle"), ("second", "the circle into a triangle")))
    objs = _program(first)
    objs.update({k: v for k, v in _program(second).items() if k == "c"})
    a, b, c = objs["a"], objs["b"], objs["c"]
    _keyed(objs, "a", "b", "c")
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, run_time=0.5, key="r1"),
                                ReplacementTransform(b, c, run_time=0.5, key="r2"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "r1.morph", 1, first)
    _same_points(ev, "r2.morph", 16, second)
    on = {k: [ev.visible(k, f) for f in (0, 1, 15, 16, 30, 31)] for k in ("a", "b", "c", "r1.morph", "r2.morph")}
    assert on == {"a": [True, False, False, False, False, False],
                  "b": [False, False, False, False, False, False],
                  "c": [False, False, False, False, False, True],
                  "r1.morph": [False, True, True, False, False, False],
                  "r2.morph": [False, False, False, True, True, False]}


def test_a_chain_as_a_succession_is_refused_naming_the_sequential(pld_ir, tmp_path) -> None:
    """Manim's `Succession` cleans its members up at its end, and its play shows the group
    of its members' subjects from its start: `b` stands still while `a` morphs onto it,
    and `a`'s result stays while `b` morphs (the golden's record). The second morph's
    source is put on screen only at the group's end, after the morph took it off, so the
    chain is refused, naming the form that plays as two plays do (the test above)."""
    from palladion import ReplacementTransform, Succession
    from palladion.timeline import Sequential

    case = COMPOSED["a chain as a Succession"]
    assert case["present"]["during"] == [[0, [True, True, False]]]  # Manim: b on screen from the start
    objs = _program(case)
    scene = _scene(objs["a"])
    scene.timeline = Sequential(Succession(ReplacementTransform(objs["a"], objs["b"], run_time=0.5),
                                           ReplacementTransform(objs["b"], objs["c"], run_time=0.5)))
    with pytest.raises(NotImplementedError) as refused:
        scene.to_wire()
    assert refused.match(r"only when the Succession .* ends.*write the two in a Sequential")


def test_two_morphs_in_one_animation_group_equal_manim(pld_ir, tmp_path) -> None:
    """A morph is a lagged group's member: its morph node spans the member's own interval."""
    golden.compare(COMPOSED["two morphs in one AnimationGroup"], pld_ir, tmp_path, keys={"r1": "r1", "r2": "r2"},
                   drawn_during={"a": ["r1.morph"], "c": ["r2.morph"]})


def test_two_morphs_side_by_side_in_a_parallel_equal_manims_group(pld_ir, tmp_path) -> None:
    """What a group of two morphs plays as today: the same frames, in a `Parallel`."""
    from palladion import ReplacementTransform
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["two morphs in one AnimationGroup"]
    objs = _program(case, drop=[case["steps"][-1]])
    _keyed(objs, "a", "b", "c", "d")
    scene = _scene(objs["a"], objs["c"])
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(objs["a"], objs["b"], **_HALF, key="r1"),
                                                       ReplacementTransform(objs["c"], objs["d"], **_HALF, key="r2")),
                                Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "r1.morph", 1, case, 0)
    _same_points(ev, "r2.morph", 1, case, 2)
    after = 1 + case["frames"]
    assert [ev.visible(k, after) for k in ("a", "b", "c", "d", "r1.morph", "r2.morph")] == \
        [False, True, False, True, False, False]


_HALF = {"run_time": 0.5}


def test_a_source_at_half_its_paint_opacity_equals_manim(pld_ir, tmp_path) -> None:
    golden.compare(COMPOSED["a source at half opacity"], pld_ir, tmp_path, drawn_during={"a": ["play.morph"]})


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
    morph = ReplacementTransform(a, b, run_time=0.5, key="m")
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
def test_a_source_at_half_its_node_opacity_equals_manim(how, pld_ir, tmp_path) -> None:
    """The bake holds the endpoints' fill and stroke paint, not a node's own opacity: the
    morph node's opacity runs from the source's at the start to the target's."""
    case = COMPOSED["a source at half opacity"]
    scene, first = _faded_source_scene(case, how)
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    _same_points(ev, "m.morph", first, case)
    assert _same_opacity(ev, "m.morph", first, case) <= golden.TOL


@pytest.mark.parametrize("how", ["cut short", "base"])
def test_node_and_paint_opacity_both_changing_without_one_ratio_is_refused(how) -> None:
    """A source at node opacity 0.5 (paint 1) into a target at fill 0.5 (stroke 1). Manim
    interpolates one alpha per channel, (1 - a) 0.5 + a 0.5 = 0.5 for the fill; the morph
    node's one opacity times the baked paint can be Manim's for the fill or for the
    stroke, not both (fill 1 to 0.5, stroke 1 to 1 keep no one ratio), where the product of
    two interpolations drew up to 0.0625 off: refused, naming the pair."""
    case = COMPOSED["a source at half opacity into a target at half fill"]
    scene, _ = _faded_source_scene(case, how)
    with pytest.raises(NotImplementedError, match=r"test_transform_morph.py:\d+: .*keep no one ratio .*fill 1.0 to "
                                                  r"0.5, stroke 1.0 to 1.0"):
        scene.to_wire()


def _opacity_scene(source_opacity: float, source_paint, target_paint, before=None, after=None):
    """A square at node opacity `source_opacity` with `source_paint` (fill, stroke
    opacity, stroke width) morphing over 0.5 s into a circle with `target_paint`;
    `before(a)`, the animations played on the square first (by default a frame's wait),
    `after(a)` those played on it after the morph."""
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
    last = [] if after is None else after(a)
    scene.timeline = Sequential(*first, ReplacementTransform(a, b, run_time=0.5, key="m"), Wait(1 / 30), *last)
    return scene


@pytest.mark.parametrize("source_opacity, source_paint, target_paint", [
    (0.0, (1.0, 1.0, 0.0), (0.0, 1.0, 0.0)),  # M1's review: the product drew 0.25 halfway, Manim 0
    (0.5, (1.0, 1.0, 4.0), (0.5, 0.5, 4.0)),  # fill and stroke in one ratio: Manim's 0.5 throughout
    (0.25, (0.8, 0.4, 4.0), (0.2, 0.1, 4.0)),
], ids=["a fill at the source only, no stroke", "one ratio", "one ratio, other values"])
def test_node_and_paint_opacity_both_changing_draw_manims_one_interpolation(source_opacity, source_paint,
                                                                            target_paint, pld_ir, tmp_path) -> None:
    """Manim draws each channel's alpha as one interpolation of the two ends' (paint times
    what a fade left): `(1 - a)·o_s·X_s + a·o_t·X_t`. The morph node's opacity is the
    factor that makes its product with the baked paint that, where the fill and the
    stroke keep one ratio between the ends."""
    from palladion.rate import smooth

    ev = golden.Evaluated(pld_ir, _opacity_scene(source_opacity, source_paint, target_paint), tmp_path)
    for k in range(15):
        a = float(smooth(k / 15))
        got = ev.style("m.morph", 1 + k)
        for channel, at in ((0, 3), (1, 7)):
            if channel == 1 and source_paint[2] == target_paint[2] == 0:
                continue  # a stroke of no width draws nothing
            want = (1 - a) * source_opacity * source_paint[channel] + a * target_paint[channel]
            assert abs(got[at] - want) <= golden.TOL, (k, channel, got[at], want)


def _widths(*widths):
    def before(a):
        return [a.animate(run_time=1 / 30).set_stroke(width=w) for w in widths]

    return before


def test_a_stroke_given_a_width_before_the_morph_is_refused_where_the_factor_leaves_it_out_and_one_set_back_builds(
        pld_ir, tmp_path) -> None:
    """The factor leaves out a stroke of no width at both ends as authored; the bake reads
    the width where it samples the ends, so an animation before the morph that gives the
    stroke a width is refused unless the timeline proves it back to 0 at the start. The
    refusal's remedy, the animation after the morph, builds (one member each: no count of
    members would)."""
    paint = ((1.0, 1.0, 0.0), (0.0, 1.0, 0.0))
    with pytest.raises(NotImplementedError, match=r"test_transform_morph.py:\d+: the stroke of .* has no width as "
                                                  r"authored, and the `\.animate` chain at test_transform_morph\.py:"
                                                  r"\d+ gives it a width the build cannot prove back to 0.*: play the "
                                                  r"`\.animate` chain at test_transform_morph\.py:\d+ after the morph$"):
        _opacity_scene(0.0, *paint, before=_widths(4.0)).to_wire()
    assert _opacity_scene(0.0, *paint, after=_widths(4.0)).to_wire()
    ev = golden.Evaluated(pld_ir, _opacity_scene(0.0, *paint, before=_widths(4.0, 0.0)), tmp_path)
    for k in range(15):  # Manim's fill alpha (1 - a)·0·1 + a·1·0 throughout, and no stroke
        got = ev.style("m.morph", 2 + k)
        assert abs(got[3]) <= golden.TOL and got[8] == 0.0, (k, got)



def test_every_animation_that_widens_the_stroke_before_the_morph_is_named_and_moving_them_draws_manims_morph(
        pld_ir, tmp_path) -> None:
    """Two animations give the stroke a width before the morph (2, then 4): moving the last
    alone would leave the first's 2, so the refusal names both, and the edit it words (both
    after the morph) builds and draws Manim's morph of the stroke of no width: the fill alpha
    (1 - a)·0·1 + a·1·0 and no stroke, the widths coming on after it."""
    paint = ((1.0, 1.0, 0.0), (0.0, 1.0, 0.0))
    with pytest.raises(NotImplementedError, match=r"and the 2 `\.animate` chains at test_transform_morph\.py:\d+ give "
                                                  r"it a width .*: play the 2 `\.animate` chains at "
                                                  r"test_transform_morph\.py:\d+ after the morph$"):
        _opacity_scene(0.0, *paint, before=_widths(2.0, 4.0)).to_wire()
    ev = golden.Evaluated(pld_ir, _opacity_scene(0.0, *paint, after=_widths(2.0, 4.0)), tmp_path)
    for k in range(15):
        got = ev.style("m.morph", 1 + k)
        assert abs(got[3]) <= golden.TOL and got[8] == 0.0, (k, got)


def test_equal_constant_node_opacities_with_different_fills_draw_manims_opacity(pld_ir, tmp_path) -> None:
    """Both ends at node opacity 0.5, fills 1 and 0.5. One constant node opacity times
    the bake's interpolation is Manim's interpolation of the drawn alphas,
    (1 - a) 0.5 + a 0.25, and a target whose opacity is a constant builds (the control
    of the tracker's refusal below)."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.rate import smooth
    from palladion.timeline import Sequential, Wait

    a, b = Square(fill_opacity=1.0), Circle(fill_opacity=0.5)
    a.node.opacity, b.node.opacity = 0.5, 0.5
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    for k in range(30):
        alpha = float(smooth(k / 30))
        assert abs(ev.style("m.morph", 1 + k)[3] - ((1 - alpha) * 0.5 + alpha * 0.25)) <= golden.TOL, k


def test_a_target_whose_opacity_follows_a_tracker_is_refused() -> None:
    """The morph reads the target's opacity at each instant; one that follows an
    expression has no writer the check could see while the tracker moves under it."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.mobject import ValueTracker
    from palladion.timeline import Parallel, Sequential

    a, b = Square(), Circle()
    t = ValueTracker(1.0)
    b.node.opacity = t.value
    scene = _scene(a)
    scene.timeline = Sequential(Parallel(ReplacementTransform(a, b), t.animate.set_value(0.2)))
    with pytest.raises(NotImplementedError, match="the node opacity of its target .* follows an expression"):
        scene.to_wire()

def test_the_target_is_read_where_it_stands_at_the_morphs_end(pld_ir, tmp_path) -> None:
    """A named difference: a morph played beside a move of its target. Manim copies the
    target when the play begins, so its in-betweens head for where the target stood and
    the target pops to where it is at the end; here the morph heads for where the target
    ends. The in-betweens differ by alpha times the move, the end is the same. Manim's play
    also shows the target moving beside the morph (it adds what an animation moves), and so
    does the scene-list model's arm (C3 AD17 stage C; the record's presence during the play)."""
    from palladion import RIGHT, ReplacementTransform
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential, Wait

    case = COMPOSED["the target moved beside the morph"]
    objs = _program(case, drop=[case["steps"][-1]])
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    scene.timeline = Sequential(Wait(1 / 30), Parallel(ReplacementTransform(a, b, run_time=0.5, key="m"),
                                                       b.animate(run_time=0.5).shift(RIGHT)), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    manim_a, manim_b = (golden.decode(p) for p in case["points"])
    worst = 0.0
    for k in range(case["frames"]):
        alpha = float(smooth(k / case["frames"]))
        diff = ev.points("m.morph", 1 + k) - manim_a[k]
        np.testing.assert_allclose(diff, np.tile(alpha * RIGHT, (len(diff), 1)), rtol=0, atol=golden.TOL)
        worst = max(worst, float(np.abs(diff).max()))
    assert abs(worst - float(smooth(14 / 15))) <= golden.TOL  # the last in-between: 0.9970 of the move
    np.testing.assert_allclose(ev.points("b", 1 + case["frames"]), manim_b[-1], rtol=0, atol=golden.TOL)
    assert ev.visible("b", 1 + case["frames"]) and not ev.visible("m.morph", 1 + case["frames"])
    assert case["present"]["during"] == [[0, [True, True]]] and all(ev.visible("b", 1 + k) for k in range(15))


def test_the_morph_paints_in_its_sources_z_index_band(pld_ir, tmp_path) -> None:
    import json
    import subprocess

    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.timeline import Sequential, Wait

    a, low, high, b = Square(1.0).set_z_index(1), Square(), Triangle().set_z_index(2), Circle()
    for h, k in ((a, "a"), (low, "low"), (high, "high"), (b, "b")):
        h.node.key = k
    scene = _scene(a, low, high)
    scene.timeline = Sequential(Wait(1 / 30), ReplacementTransform(a, b, key="m"), Wait(1 / 30))
    first = scene.to_wire()
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert scene.to_wire() == first  # a second hand-over reads the same band
    dump = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)
    assert _drawn(ev, dump, 0) == ["low", "a", "high"]
    for k in (1, 15, 30):
        assert _drawn(ev, dump, k) == ["low", "m.morph", "high"], k
    assert _drawn(ev, dump, 31) == ["b", "low", "high"]  # the target in its own band: 0, in a's place


def test_a_copy_owns_its_morph_node(pld_ir, tmp_path) -> None:
    """A copy made after a hand-over makes its own morph node: both play, each Manim's."""
    from palladion import ReplacementTransform
    from palladion.timeline import Sequential, Wait

    case = next(c for c in CASES if c["name"] == "a square into a circle by the defaults")
    objs = _program(case)
    a, b = objs["a"], objs["b"]
    _keyed(objs, "a", "b")
    scene = _scene(a)
    first = ReplacementTransform(a, b, key="m")
    scene.timeline = Sequential(Wait(1 / 30), first, Wait(1 / 30))
    scene.to_wire()
    again = first.copy()
    again.key = "m2"
    scene.timeline = Sequential(Wait(1 / 30), first, again, Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    assert again.morph is not first.morph
    _same_points(ev, "m.morph", 1, case)
    _same_points(ev, "m2.morph", 31, case)


@pytest.mark.parametrize("drawn, refused", [
    ({"a": ["play.morph"], "b": ["play.morph"]}, "a stand-in draws one member"),
    ({"a": ["watched1"]}, "a stand-in is not a watched member"),
])
def test_the_harness_refuses_a_stand_in_drawing_twice_or_watched(drawn, refused, tmp_path) -> None:
    with pytest.raises(AssertionError, match=refused):
        golden.compare(CASES[0], "pld-ir is not reached", tmp_path, drawn_during=drawn)


@pytest.mark.parametrize("fade_first", [True, False], ids=["fade listed first", "fade listed second"])
def test_a_fade_of_the_target_beside_the_morph_is_refused(fade_first, pld_ir, tmp_path) -> None:
    """The ruled value is the target's opacity at the morph's end, which needs every
    writer over the morph's span: a fade of the target (ending at 0.5) beside the morph is
    refused in either sibling order, naming what to write instead."""
    from palladion import Circle, FadeIn, ReplacementTransform, Square
    from palladion.rate import smooth
    from palladion.timeline import Parallel, Sequential

    def half_smooth(t):
        return 0.5 * smooth(t)

    a, b = Square(), Circle()
    morph, fade = ReplacementTransform(a, b), FadeIn(b, rate_func=half_smooth)
    scene = _scene(a)
    scene.timeline = Sequential(Parallel(*((fade, morph) if fade_first else (morph, fade))))
    with pytest.raises(NotImplementedError) as refused:
        scene.to_wire()
    assert refused.match(r"changes its target's opacity while it plays.*Fade before the morph, or fade the result "
                         r"after it")


def test_the_check_refuses_only_a_writer_beside_the_morph() -> None:
    """`_check` against the compile's answers (a stand-in compiler): a fade of the target
    ordered before or after the morph passes; one beside it is refused."""
    from palladion import Circle, FadeIn, ReplacementTransform, Square

    a, b = Square(), Circle()
    morph = ReplacementTransform(a, b)
    morph._prepare()
    before, after, beside = FadeIn(b), FadeIn(b), FadeIn(b)

    class Compiler:
        def __init__(self, fade):
            self.fade = fade

        def writers(self, node, prop):
            return [self.fade] if node is b.node and prop == "opacity" else []

        def before(self, x, y):
            return (x, y) in ((before, morph), (morph, after))

        def held(self, node, prop, *, at):  # both ends whole: the opacity check passes
            return (1.0,)

    morph._check(Compiler(before))
    morph._check(Compiler(after))
    with pytest.raises(NotImplementedError, match="changes its target's opacity while it plays"):
        morph._check(Compiler(beside))
    morph._read = {id(b.node): 1.0}  # its changes read the target at 1: a fade ordered before, written after

    class Faded(Compiler):
        def held(self, node, prop, *, at):  # the fade leaves the target at 0.5
            return (0.5,)

    with pytest.raises(NotImplementedError, match="before it and is written after it on the timeline"):
        morph._check(Faded(before))
    morph._check(Compiler(before))  # held back at its authored 1: what the morph read


def test_the_check_admits_a_paint_writer_before_a_faded_copy_where_the_timeline_proves_its_value() -> None:
    """`_check` against the compile's answers (a stand-in compiler) where the morph's opacity
    reads the ends' paint (a faded copy): a `Write` of the source ordered before the morph
    passes where the timeline holds the fill opacity the morph read (a `Write` ends at the
    authored value), and one after it passes; one beside it, or one before it whose value
    the timeline does not prove, is refused, each naming the remedy the other cases build:
    the animation after the morph. `_read` is what the morph's changes read of the source's
    paint (fill 0.5, stroke 1)."""
    from palladion import Circle, ReplacementTransform, Square, VGroup, Write

    s = Square(fill_opacity=0.5)
    morph = ReplacementTransform(VGroup(s), VGroup(Circle(fill_opacity=0.5), Circle(fill_opacity=0.5)))
    morph._prepare()
    before, after, beside = Write(s), Write(s), Write(s)
    morph._read = {(id(s.node), "fill_opacity"): 0.5, (id(s.node), "stroke_opacity"): 1.0}

    class Compiler:
        def __init__(self, w, fill=(0.5,)):
            self.w, self.fill = w, fill

        def writers(self, node, prop):
            return [self.w] if node is s.node and prop == "fill_opacity" else []

        def before(self, x, y):
            return (x, y) in ((before, morph), (morph, after))

        def held(self, node, prop, *, at):
            return self.fill if prop == "fill_opacity" else (1.0,)

        def clock(self, item):  # the morph's 30 frames, where its rate is checked
            from palladion.timeline.compile import Clock

            return Clock(None, frames=30)

    morph._check(Compiler(before))  # the Write ends at the authored 0.5, which the morph read
    morph._check(Compiler(after))  # the remedy of the refusals below
    with pytest.raises(NotImplementedError, match=r"Write changes the fill opacity of .* while the morph plays.*: "
                                                  r"play the Write after the morph$"):
        morph._check(Compiler(beside))
    with pytest.raises(NotImplementedError, match=r"Write changes the fill opacity of .* before the morph, to a value "
                                                  r"the build cannot read as a number .*: play the Write after the "
                                                  r"morph$"):
        morph._check(Compiler(before, fill=None))
    # its changes read 0.5; the timeline holds another number (a writer written after the morph's changes)

    with pytest.raises(NotImplementedError, match=r"is written after it on the timeline, so the morph took the fill "
                                                  r"opacity to be 0\.5 where the timeline holds 0\.25.*: play the "
                                                  r"Write after the morph$"):
        morph._check(Compiler(before, fill=(0.25,)))
