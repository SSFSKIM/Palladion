"""Each refusal of V5 M3's morphs beside the nearest form that must still build (C3 V5
M3): the refused form raises, naming what to write, and its legitimate neighbour builds
and its package evaluates.
Refusals tested with a golden or a scene elsewhere are listed in the milestone's report
with their files."""

from __future__ import annotations

import pytest

from palladion.timeline import Scene, Sequential

from . import golden

# The overshoot refusal's remedy, as worded after its rate's words: the rates that build
# (`LIBRARY_RATES`, each built below) and ends of one opacity (built below).
_REMEDY = (r", as the library's linear, smooth, .*, ease_in_out_bounce do, or ends of one opacity, under which any "
           r"rate function builds \(families of the same number of members, at one node opacity when it plays\)$")


def _wire(*items, adds=()) -> bytes:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene.to_wire()


class _Built:
    """Builds and evaluates a scene of the items given (`golden.Evaluated`)."""

    def __init__(self, pld_ir: str, tmp_path):
        self.pld_ir, self.tmp, self.n = pld_ir, tmp_path, 0

    def __call__(self, *items, adds=()):
        scene = Scene(fps=30)
        scene.add(*adds)
        scene.timeline = Sequential(*items)
        self.n += 1
        ev = golden.Evaluated(self.pld_ir, scene, self.tmp, name=f"scene{self.n}")
        assert ev.frames, "nothing evaluated"
        return ev


@pytest.fixture
def built(pld_ir, tmp_path):
    return _Built(pld_ir, tmp_path)


def test_an_axis_that_is_not_three_numbers_is_refused_and_a_straight_path_takes_any_axis(built) -> None:
    """Manim's `path_along_arc` takes the straight path below its threshold (0.01) before it
    reads the axis, so a zero arc about an axis out of the plane is a straight morph."""
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(ValueError, match="path_arc_axis is a vector of 3 numbers"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=[1.0, 0.0])
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=0.01, path_arc_axis=RIGHT)
    for arc in (0.0, 0.005, -0.009):
        a = Square()
        straight = ReplacementTransform(a, Square(), path_arc=arc, path_arc_axis=RIGHT)
        assert straight._path_arc() == 0.0
        built(straight, adds=[a])


def test_path_arc_centers_is_refused_and_path_arc_builds(built) -> None:
    from palladion import ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc_centers"):
        ReplacementTransform(Square(), Square(), path_arc_centers=[[0.0, 0.0, 0.0]])
    a = Square()
    built(ReplacementTransform(a, Square(), path_arc=1.0), adds=[a])


def test_a_target_whose_node_opacity_follows_an_expression_is_refused_and_a_number_builds(built) -> None:
    """The bake samples the target where the morph ends; a node opacity that follows an
    expression would be read at every frame."""
    from palladion import Circle, ReplacementTransform, Square, ValueTracker

    a, b = Square(), Circle()
    b.node.opacity = ValueTracker(0.5).live.get_value()
    with pytest.raises(NotImplementedError, match="node opacity of its target .* follows an expression"):
        _wire(ReplacementTransform(a, b), adds=[a])
    a, b = Square(), Circle()
    b.node.opacity = 0.5
    built(ReplacementTransform(a, b), adds=[a])


def test_a_paint_opacity_changed_while_a_faded_copy_morphs_is_refused_and_after_it_builds(built) -> None:
    """Across ends of different opacity (Manim's faded copy of a repeated member) the morph's
    opacity reads each end's paint when it starts: a change of it beside the morph is
    refused, naming the one remedy that builds whatever the edit: the same edit of the same
    subject after the morph. (Before the morph, a fill of 0.5 on a square with a full stroke
    keeps no one ratio with the circles' paint: the morph refuses that by its own name.)"""
    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.timeline import Parallel

    def scene(after: bool, make):
        s = Square()
        a, b = VGroup(s), VGroup(Circle(), Circle())
        edit, morph = s.animate.set_fill(opacity=0.5), ReplacementTransform(a, b)
        return make(*((morph, edit) if after else (Parallel(edit, morph),)), adds=[a])

    with pytest.raises(NotImplementedError, match=r"the `\.animate` chain changes the fill opacity of .* while "
                                                  r"the morph plays.*: play the `\.animate` chain after the morph$"):
        scene(False, _wire)
    scene(True, built)


def test_a_rate_past_its_end_across_a_faded_copy_is_refused_and_one_within_builds(built) -> None:
    """Under `ease_out_back` the morph's progress passes 1 (1.0994 at frame 18 of 30), where
    the faded copy's drawn alpha is Manim's interpolation past its end (0.5497 for a stroke of
    0.8 into 0.5) and the morph node's opacity would have to scale the interpolated paint by
    more than 1, which the renderer clamps (0.4702 drawn): refused, naming the rate. Its
    remedy, a rate within 0 and 1, builds and draws Manim's alpha at every frame, clamped as
    drawn."""
    import numpy as np

    from palladion import Circle, ReplacementTransform, Square, VGroup
    from palladion.rate import ease_out_back, smooth
    from palladion.timeline import Wait

    def scene(rate, make):
        s = Square()
        a = VGroup(s)
        b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
        return make(s.animate.set_stroke(opacity=0.8), ReplacementTransform(a, b, rate_func=rate, key="m"),
                    Wait(1 / 30), adds=[a])

    with pytest.raises(NotImplementedError, match=r"rate function .*: give the morph a rate function that stays "
                                                  r"between 0 and 1" + _REMEDY):
        scene(ease_out_back, _wire)
    ev = scene(smooth, built)
    for k in range(30):
        a = float(smooth(k / 30))
        drawn = []
        for key in ("m.morph.0", "m.morph.1"):
            n = ev.node(key, 30 + k)
            opacity = min(max(float.fromhex(n["opacity"]), 0.0), 1.0)
            drawn.append(opacity * float.fromhex(n["properties"]["stroke_opacity"][0]))
        want = sorted([a * 0.5, (1 - a) * 0.8 + a * 0.5])  # the faded copy from 0; the square from 0.8
        np.testing.assert_allclose(sorted(drawn), want, rtol=0, atol=1e-9, err_msg=f"frame {k}")


def _faded_copy_scene(rate, clock=None, run_time=1.0, members: int = 1):
    """A square at stroke 0.8 into two circles at stroke 0.5 over 30 frames (at 30 fps):
    the faded copy's morph opacity reads both ends' paint, under `rate`; with `members`=2,
    two squares, ends of one opacity (no faded copy). `rate` may take the scene first
    (`rate(scene)` gives the rate: one reading the scene's own input)."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    s = [Square() for _ in range(members)]
    a = VGroup(*s)
    b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
    sc = Scene(fps=30) if clock is None else Scene(fps=30, frame_clock=clock)
    sc.add(a)
    if getattr(rate, "of_scene", False):
        rate = rate(sc)
    sc.timeline = Sequential(*(m.animate.set_stroke(opacity=0.8) for m in s),
                             ReplacementTransform(a, b, rate_func=rate, run_time=run_time))
    return sc


@pytest.mark.parametrize("clock, run_time", [(None, 1.0), ("manim", 1.0), (None, 1.01)],
                         ids=["default clock", "Manim's clock", "a length the solve places"])
@pytest.mark.parametrize("window", [(0.34, 0.356), (0.34, 0.345)],
                         ids=["past 1 at a frame's second shutter step", "past 1 at no frame start or half step"])
def test_a_rate_past_its_end_inside_a_frame_only_is_refused_and_one_within_builds(
        window, clock, run_time, pld_ir) -> None:
    """A renderer samples anywhere inside a frame (a preset's shutter steps), so the check
    holds over each frame's whole span. `ease_out_back` squished into 0.34..0.356 of a
    30-frame morph is 0 or 1 at every frame start and passes 1 at frame 10's second step of
    two (progress 0.35: 1.10); squished into 0.34..0.345 it is 0 or 1 at every frame start
    and every half step, and passes 1 inside frame 10 (0.344: 1.05). Both are refused,
    naming that frame; `smooth` squished into the same window builds. A run time of 1.01 s is
    30 frames as the solve places it (no whole count of its own)."""
    from palladion.rate import ease_out_back, smooth, squish_rate_func

    with pytest.raises(NotImplementedError, match=r"outside 0 to 1 inside its frame 10 of 30 .*: give the morph a "
                                                  r"rate function that stays between 0 and 1" + _REMEDY):
        _faded_copy_scene(squish_rate_func(ease_out_back, *window), clock, run_time).to_wire()
    assert _faded_copy_scene(squish_rate_func(smooth, *window), clock, run_time).to_wire()


def _library_rates():
    from palladion import rate as R
    from palladion.morph.morphing import LIBRARY_RATES

    rates = {name: getattr(R, name) for name in LIBRARY_RATES}
    rates.update({"not_quite_there(smooth)": R.not_quite_there(R.smooth),
                  "squish_rate_func(smooth, 0.2, 0.7)": R.squish_rate_func(R.smooth, 0.2, 0.7)})
    return rates


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("name", list(_library_rates()))
def test_every_library_rate_the_remedy_names_builds(name, clock, pld_ir) -> None:
    """The bound over each frame is an interval enclosure, wider than the values where a
    condition or a repeated variable is involved; it is split until it proves the rate in
    0..1, so each rate the refusal names as building does."""
    assert _faded_copy_scene(_library_rates()[name], clock).to_wire()


def _of_scene(make):
    make.of_scene = True
    return make


def _refused_rates():
    """Rates the overshoot check refuses, each with what its refusal says: past 1
    (`ease_out_back`); a power whose exponent a `where` switches and a condition on a square
    root of a negative value, past 1 where the renderer computes them within 0.005 of 0.35
    (1.21 and 1.2: the bound refuses each by name, `test_enclose`, and the refusal says
    where it is past 1); a remainder, a time, a runtime input and a read of the scene (a
    tracker), by name: none crashes."""
    from palladion import ValueTracker
    from palladion import expr as X
    from palladion.rate import ease_out_back

    def switched_power(p):
        c = abs(p - 0.35) < 0.005
        return X.where(c, -1.1, p) ** X.where(c, 2.0, 3.0)
    tracker = ValueTracker(1.0)
    return {
        "past 1": (ease_out_back, r"outside 0 to 1 inside its frame \d+ of 30"),
        "a switched exponent": (switched_power, r"outside 0 to 1 inside its frame 10 of 30 \(counted from 0\) "
                                                r"\(to 1\.21 "),
        "a root of a negative value": (lambda p: X.where(X.sqrt(abs(p - 0.35) - 0.005) >= 0, p, 1.2),
                                       r"outside 0 to 1 inside its frame 10 of 30 \(counted from 0\) \(to 1\.2 "),
        "a remainder": (lambda p: X.mod(p, 1.0), r"takes a remainder \(mod\), so the build cannot bound"),
        "the time": (lambda p: p + 0 * X.time(), r"reads the scene's time"),
        "a runtime input": (_of_scene(lambda sc: (lambda p, k=sc.core.runtime_input("k", 1.0): p * k)),
                            r"reads a runtime input"),
        "a tracker": (lambda p: p * tracker.live.get_value(), r"reads a value of the scene"),
    }


@pytest.mark.parametrize("name", list(_refused_rates()))
def test_a_rate_the_bound_refuses_is_refused_by_name_and_ends_of_one_opacity_build_under_it(name, pld_ir) -> None:
    """The refusal says what the rate does, then the remedy; its alternative as worded,
    ends of one opacity (two squares into two circles: no faded copy), builds under the
    same rate, which the morph then reads unbounded."""
    rate, words = _refused_rates()[name]
    with pytest.raises(NotImplementedError, match=words + r".*: give the morph a rate function that stays between 0 "
                                                          r"and 1.*" + _REMEDY):
        _faded_copy_scene(rate).to_wire()
    assert _faded_copy_scene(rate, members=2).to_wire()


def test_a_rate_through_the_factors_pole_is_refused_by_name(pld_ir) -> None:
    """A square at stroke 1 into two circles at 0.5: the faded copy's factor
    `0.5a / ((1 - a) + 0.5a)` has a pole at a = 2, which `p + 6p(1 - p)` reaches (at frame
    15 of 30 exactly); refused, naming the rate, as past its end (no division by zero)."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    a = VGroup(Square())
    b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
    with pytest.raises(NotImplementedError, match=r"outside 0 to 1 inside its frame \d+ of 30 .*: give the morph a "
                                                  r"rate function that stays between 0 and 1" + _REMEDY):
        _wire(ReplacementTransform(a, b, rate_func=lambda p: p + 6 * p * (1 - p)), adds=[a])


def test_a_rate_the_build_cannot_bound_is_refused_naming_what_it_does_and_one_without_it_builds(pld_ir) -> None:
    """`mod(p, 1)` stays in 0..1, but a remainder is not bounded over an interval, so the
    morph's progress inside a frame cannot be proved inside 0..1: refused conservatively,
    saying what the rate does; the same rate without it (`p`) builds."""
    from palladion import expr as X

    with pytest.raises(NotImplementedError, match=r"its rate function takes a remainder \(mod\), so the build cannot "
                                                  r"bound .* \(a conservative refusal\) .*: give the morph a rate "
                                                  r"function that stays between 0 and 1 and takes no remainder" + _REMEDY):
        _faded_copy_scene(lambda p: X.mod(p, 1.0)).to_wire()
    assert _faded_copy_scene(lambda p: p).to_wire()


def test_a_wire_written_for_a_build_with_no_solver_is_refused_and_inspection_still_compiles(
        monkeypatch, tmp_path) -> None:
    """`write_wire` writes what `pld-ir build` renders, so it compiles as a build: with no
    solver here, a scene whose order needs the solve (a `Parallel` of two plays of different
    lengths) and whose morph's opacity reads both ends' paint is refused, not written
    unchecked; `to_wire()`, the inspection path, still answers from the tree."""
    from palladion import Circle, Dot, FadeIn, ReplacementTransform, Square, VGroup
    from palladion.timeline import Parallel, solve

    monkeypatch.setattr(solve, "tool", lambda: None)
    s = Square()
    a = VGroup(s)
    b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
    sc = Scene(fps=30)
    sc.add(a)
    sc.timeline = Sequential(Parallel(FadeIn(Dot(), run_time=0.2), FadeIn(Dot(), run_time=0.3)),
                             s.animate.set_stroke(opacity=0.8), ReplacementTransform(a, b))
    out = tmp_path / "scene.wire"
    with pytest.raises(solve.NoSolverAnswered):
        sc.write_wire(out)
    assert not out.exists()
    assert sc.to_wire()


def test_two_families_without_points_are_refused_and_an_empty_one_facing_members_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup

    with pytest.raises(ValueError, match="neither family has a member with points"):
        _wire(ReplacementTransform(VGroup(), VGroup()))
    a = VGroup()
    built(ReplacementTransform(a, VGroup(Square(), Circle())), adds=[a])


def test_fade_transforms_fixed_keywords_are_refused_and_its_defaults_build(built) -> None:
    from palladion import Circle, FadeTransform, Square

    with pytest.raises(NotImplementedError, match="path_func moves the points"):
        FadeTransform(Square(), Circle(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="path_arc_centers moves the points"):
        FadeTransform(Square(), Circle(), path_arc_centers=[[0.0, 0.0, 0.0]])
    with pytest.raises(TypeError, match="remover and introducer are fixed"):
        FadeTransform(Square(), Circle(), remover=True)
    a = Square()
    built(FadeTransform(a, Circle(), path_arc_axis=[1.0, 0.0, 0.0]), adds=[a])


def test_a_lag_over_a_node_that_carries_its_members_is_refused_and_over_a_group_builds(built) -> None:
    from palladion import Circle, FadeTransform, Square, VGroup

    from .golden import Owned

    a = Owned(Square(), Circle())
    with pytest.raises(NotImplementedError, match="stagger"):
        _wire(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])
    a = VGroup(Square(), Circle())
    built(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])


def test_pieces_of_an_object_with_no_members_facing_members_are_refused_and_leaves_or_arrows_build(built) -> None:
    """Manim gives a member-less side points at its centre to ghost the other's members
    onto, which is refused; two leaves (each its family's root) and two arrows (a shaft
    with a tip) ghost member by member, the roots included."""
    from palladion import Arrow, Circle, FadeTransformPieces, Square, VGroup

    a = Square()
    with pytest.raises(NotImplementedError, match="has no members, which Manim gives points"):
        _wire(FadeTransformPieces(a, VGroup(Circle())), adds=[a])
    a = Square()
    built(FadeTransformPieces(a, Circle()), adds=[a])
    a = VGroup(Arrow())
    built(FadeTransformPieces(a, VGroup(Arrow())), adds=[a])


def test_matching_shapes_fixed_and_unknown_keywords_are_refused_and_its_members_keywords_build(built) -> None:
    from palladion import Circle, Square, TransformMatchingShapes, VGroup

    with pytest.raises(TypeError, match="remover is the group's clean-up"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), remover=True)
    with pytest.raises(TypeError, match="unexpected keyword argument"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), stretch=False)
    a = VGroup(Square())
    t = TransformMatchingShapes(a, VGroup(Circle()), run_time=0.5, lag_ratio=0.2, path_arc=0.0)
    built(t, adds=[a])


# -- a family that holds one drawable twice ------------------------------------------------

def _twice(cls: str, side: str, remedy: bool):
    """A `cls` morph whose `side` ("source" or "target") holds a square at the top and in
    a member (`VGroup(x, VGroup(x, c))`), or with `remedy`, a copy of it in the second
    place; the other side three shapes. The morph and the source, which the scene adds."""
    import palladion.morph as A
    from palladion import Circle, RegularPolygon, Square, Star, Triangle, VGroup

    x = Square()
    held = VGroup(x, VGroup(x.copy() if remedy else x, Circle()))
    other = VGroup(Triangle(), Star(), RegularPolygon(5))
    source, target = (held, other) if side == "source" else (other, held)
    return getattr(A, cls)(source, target, key="m"), source


@pytest.mark.parametrize("side", ["source", "target"])
@pytest.mark.parametrize("cls", ["ReplacementTransform", "TransformFromCopy"])
def test_a_family_holding_one_drawable_twice_is_refused_and_a_copy_in_the_second_place_builds(
        cls, side, built) -> None:
    """Manim's family counts `x` once, so the pinned release's zip of the aligned families
    raises at `begin` (`zip() argument 3 is longer than arguments 1-2`); expanded twice, `x`
    would morph twice, drawn by two pairs. The message names the copy as the form to write."""
    m, source = _twice(cls, side, remedy=False)
    with pytest.raises(ValueError, match=rf"{cls}: .* is in the family of .* twice \(as its member \[0\] and as "
                                         r"\[1\]\[0\]\).*put a copy of it in the second place \(`\.copy\(\)`\)"):
        _wire(m, adds=[source])
    m, source = _twice(cls, side, remedy=True)
    ev = built(m, adds=[source])
    assert "m.morph.0" in ev.ids


def test_one_drawable_in_two_members_on_both_sides_is_refused_and_a_copy_in_each_second_place_builds(built) -> None:
    """`VGroup(VGroup(x), VGroup(x))` into `VGroup(VGroup(y), VGroup(y))`: the pinned release
    gives one pair (its family counts each drawable once on both sides, so the zip does not
    raise), and here it is refused as any twice-held drawable is. The remedy as the message
    words it, a copy in the second place, applied to each drawable it names in turn, builds."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    def scene(copy_x: bool, copy_y: bool):
        x, y = Square(), Circle()
        a = VGroup(VGroup(x), VGroup(x.copy() if copy_x else x))
        b = VGroup(VGroup(y), VGroup(y.copy() if copy_y else y))
        return ReplacementTransform(a, b, key="m"), a

    m, a = scene(False, False)
    with pytest.raises(ValueError, match=r"ReplacementTransform: <Square> is in the family of .* twice \(as its member "
                                         r"\[0\]\[0\] and as \[1\]\[0\]\).*put a copy of it in the second place"):
        _wire(m, adds=[a])
    m, a = scene(True, False)
    with pytest.raises(ValueError, match=r"ReplacementTransform: <Circle> is in the family of .* twice \(as its member "
                                         r"\[0\]\[0\] and as \[1\]\[0\]\).*put a copy of it in the second place"):
        _wire(m, adds=[a])
    m, a = scene(True, True)
    ev = built(m, adds=[a])
    assert "m.morph.0" in ev.ids


def test_a_group_given_one_drawable_twice_holds_it_once_and_builds(built) -> None:
    """`VGroup(x, x)` holds `x` once, as Manim's does (`add` skips a member it has), so its
    family is one drawable and morphs as one."""
    from palladion import ReplacementTransform, Square, Triangle, VGroup

    x = Square()
    g = VGroup(x, x)
    assert len(g) == 1
    ev = built(ReplacementTransform(g, Triangle(), key="m"), adds=[g])
    assert "m.morph" in ev.ids


# -- a pair's node, reached by the node itself ---------------------------------------------

def _pairs(kind: str):
    """A morph of several pairs, its source (which the scene adds), its target, and the
    handle that draws its pairs: a ReplacementTransform's `morph`, or the morph a
    TransformMatchingShapes plays inside itself."""
    from palladion import LEFT, RIGHT, Circle, ReplacementTransform, Square, Star, Triangle, TransformMatchingShapes
    from palladion import VGroup

    a = VGroup(Square(), Circle())
    if kind == "ReplacementTransform":
        b = VGroup(Triangle(), Star())
        m = ReplacementTransform(a, b, key="m")
        return m, a, b, lambda: m.morph
    b = VGroup(Square().shift(2 * RIGHT), Circle().shift(LEFT))  # each shape keyed to its partner
    m = TransformMatchingShapes(a, b, key="m")
    return m, a, b, lambda: m._morph.morph


def _nudge(handle):
    """A clip written on `handle`'s node itself, not through `.animate`."""
    from palladion.timeline.animation import Animation, Change

    class Nudge(Animation):
        def changes(self):
            return [Change(self.mobjects[0].node, "translation", lambda p, cur: (cur[0], cur[1] + p, cur[2]))]

    return Nudge(handle)


@pytest.mark.parametrize("clip", ["animate", "change"])
@pytest.mark.parametrize("kind", ["ReplacementTransform", "TransformMatchingShapes"])
def test_a_clip_on_a_pairs_own_node_is_refused_and_one_on_the_target_after_or_the_source_before_builds(
        kind, clip, built) -> None:
    """Each pair's node is the morph's to write, as the drawn group's is (`morph`): a clip
    that reaches one by the node itself, not through the group, is refused, naming the
    item that writes it and what to animate instead."""
    from palladion import RED, UP
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import Mobject

    m, a, b, drawn = _pairs(kind)
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(m)
    scene.to_wire()  # the pairs' nodes are made at the hand-over, and kept
    leaf = Mobject(drawn().node.children[1])
    scene.timeline = Sequential(m, leaf.animate.set_fill(RED) if clip == "animate" else _nudge(leaf))
    with pytest.raises(DiagnosticError, match=rf"READ_ONLY_HANDLE: .* writes .*, which {kind} 'm' at .* owns and "
                                              r"others only read: it draws a morph, which the animation that owns it "
                                              r"writes: animate the target after the play, or the source before it"):
        scene.to_wire()
    m, a, b, _ = _pairs(kind)
    built(m, b.animate.shift(UP), adds=[a])
    m, a, b, _ = _pairs(kind)
    built(a.animate.shift(UP), m, adds=[a])


def _unclipped(case: str) -> bytes:
    """The wire of a morph no other item writes on: one pair, several, several inside an
    AnimationGroup, and a TransformMatchingShapes."""
    from palladion import AnimationGroup, Circle, FadeIn, ReplacementTransform, Square, Triangle, VGroup

    if case == "one pair":
        a = Square()
        return _wire(ReplacementTransform(a, Circle(), key="m"), adds=[a])
    if case == "an AnimationGroup":
        a, d = VGroup(Square(), Circle()), Triangle()
        return _wire(AnimationGroup(ReplacementTransform(a, VGroup(Triangle(), Square(0.5)), key="m"), FadeIn(d),
                                    lag_ratio=0.3), adds=[a])
    m, a, _, _ = _pairs("TransformMatchingShapes" if case == "TransformMatchingShapes" else "ReplacementTransform")
    return _wire(m, adds=[a])


@pytest.mark.parametrize("case", ["one pair", "several pairs", "an AnimationGroup", "TransformMatchingShapes"])
def test_marking_the_pairs_nodes_leaves_the_wire_of_a_scene_without_such_a_clip_as_it_was(case, monkeypatch) -> None:
    """The marks are Python's: a scene that writes no pair's node builds the bytes it built
    before them (the commit before them, d80b5ff9, and this one without them agree)."""
    from palladion.morph.morphing import Morphing

    marked = _unclipped(case)
    monkeypatch.setattr(Morphing, "_mark_read_only", lambda self: None)
    assert _unclipped(case) == marked


def test_the_handle_one_pair_draws_through_is_read_only() -> None:
    """A one-pair morph nobody read draws through its own handle (`replaces` hands it on):
    a member added to it or a base edit of it is refused, naming the transform, as an edit
    of `morph` is (V3's read of #215)."""
    from palladion import RIGHT, Circle, Dot, ReplacementTransform, Square
    from palladion.ir.diagnostics import DiagnosticError

    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(rt)
    scene.to_wire()
    drawn = rt.replaces()[0][0]
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE: .*ReplacementTransform 'm'"):
        drawn.add(Dot())
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE: .*ReplacementTransform 'm'"):
        drawn.shift(RIGHT)
    scene.to_wire()  # the scene as it was still builds
