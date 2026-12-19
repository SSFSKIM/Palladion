"""Each refusal of V5 M3's morphs beside the nearest form that must still build (C3 V5
M3): the refused form raises, naming what to write, and its legitimate neighbour builds
and its package evaluates.
Refusals tested with a golden or a scene elsewhere are listed in the milestone's report
with their files."""

from __future__ import annotations

import pytest

from palladion.morph.morphing import EXACT_RATES, LIBRARY_RATES
from palladion.timeline import Scene, Sequential

from . import golden

# The overshoot refusals' remedy: ends of one opacity (built below), after the rates named.
_ENDS = (r", or ends of one opacity, under which any rate function builds \(families of the same number of members, at "
         r"one node opacity when it plays\)$")
_LIBRARY = (r"give the morph one of the library's rate functions the build proves within 0 and 1 exactly, linear, smooth, "
            r".*, ease_in_out_bounce" + _ENDS)
_NOT_LIBRARY = r"is not one of the library's rate functions the build proves within 0 to 1 for every pair"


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

    with pytest.raises(NotImplementedError, match=r"its rate function ease_out_back " + _NOT_LIBRARY + ".*" + _LIBRARY):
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


@pytest.mark.parametrize("clock", [None, "manim"])
@pytest.mark.parametrize("name", EXACT_RATES)
def test_every_rate_the_remedy_names_builds(name, clock, pld_ir) -> None:
    """Each rate the refusals name (`EXACT_RATES`: proved within 0 and 1 exactly in
    `morph/tests`) builds across the faded copy, whatever the clock."""
    from palladion import rate as R

    assert _faded_copy_scene(getattr(R, name), clock).to_wire()


_ROUNDED = [n for n in LIBRARY_RATES if n not in EXACT_RATES]


def _fade_scene(rate):
    """A square at node opacity 0.5 into a circle at 0.8: the factor, a weighted mean of
    the two, stays inside 0..1 a little past either end of the progress."""
    from palladion import Circle, ReplacementTransform, Square

    a, b = Square(), Circle()
    a.node.opacity, b.node.opacity = 0.5, 0.8
    sc = Scene(fps=30)
    sc.add(a)
    sc.timeline = Sequential(ReplacementTransform(a, b, rate_func=rate))
    return sc


@pytest.mark.parametrize("name", _ROUNDED)
def test_a_rate_proved_only_within_2_30_is_refused_where_the_factor_leaves_0_1_and_builds_where_it_stays(
        name, pld_ir) -> None:
    """Proved within 2^-30 of 0..1 (rounding past an end): across the faded copy, from node
    opacity 0, the factor goes below 0 just before the progress's 0, so the excursion is
    refused, naming the exact rates; between node opacities 0.5 and 0.8 it stays inside
    0..1 over the excursion and builds."""
    from palladion import rate as R

    assert len(_ROUNDED) == 7
    with pytest.raises(NotImplementedError, match=rf"its rate function {name} computes the progress .* outside 0 to "
                                                  r"1, .*" + _LIBRARY):
        _faded_copy_scene(getattr(R, name)).to_wire()
    assert _fade_scene(getattr(R, name)).to_wire()


def _lagged_scene(rate):
    """A lag of 1 over two pairs, the second Manim's faded copy: each pair's rate function
    takes an argument from -1 to 2 (`2p - i`), past 0..1 on either side of its play."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    s = Square()
    a = VGroup(s)
    b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
    sc = Scene(fps=30)
    sc.add(a)
    sc.timeline = Sequential(s.animate.set_stroke(opacity=0.8), ReplacementTransform(a, b, rate_func=rate,
                                                                                    lag_ratio=1.0))
    return sc


def test_a_lagged_faded_pair_refuses_a_rate_proved_within_2_30_and_builds_under_every_rate_its_remedy_names(
        pld_ir) -> None:
    """Following the refusal's advice: `smoothstep` is refused on the lagged faded pair, and
    each exact rate it names builds there (a library rate is 0 or 1 past 0..1 by its
    wrapper; `ease_in_out_circ`'s root of a negative value off its branch is never drawn)."""
    from palladion import rate as R

    with pytest.raises(NotImplementedError, match=r"its rate function smoothstep .*" + _LIBRARY):
        _lagged_scene(R.smoothstep).to_wire()
    for name in EXACT_RATES:
        assert _lagged_scene(getattr(R, name)).to_wire(), name


def _of_scene(make):
    make.of_scene = True
    return make


def _refused_rates():
    """Rates that are not the library's proved ones, each refused by name across the faded
    copy: past 1 (`ease_out_back`), the review's two forms whose computed values stray from
    the real function by a cancellation (to -1.98 and -0.5), a rate within 0..1 an author
    wrote, a squished library rate, a remainder, a time, a runtime input and a read of the
    scene (a tracker): none crashes."""
    from palladion import ValueTracker
    from palladion import expr as X
    from palladion.rate import ease_out_back, smooth, squish_rate_func

    tracker = ValueTracker(1.0)
    return {
        "past 1": ease_out_back,
        "a cancellation to -1.98": lambda p: p + 4 * (((2.0 ** 52 + 30 * p) - 2.0 ** 52) - 30 * p),
        "a cancellation to -0.5": lambda p: 0.5 + 4 * (((2.0 ** 51 + 30 * p) - 2.0 ** 51) - 30 * p),
        "an author's rate within 0..1": lambda p: p * p,
        "a squished library rate": squish_rate_func(smooth, 0.2, 0.7),
        "a remainder": lambda p: X.mod(p, 1.0),
        "the time": lambda p: p + 0 * X.time(),
        "a runtime input": _of_scene(lambda sc: (lambda p, k=sc.core.runtime_input("k", 1.0): p * k)),
        "a tracker": lambda p: p * tracker.live.get_value(),
    }


@pytest.mark.parametrize("name", list(_refused_rates()))
def test_a_rate_not_proved_is_refused_by_name_and_ends_of_one_opacity_build_under_it(name, pld_ir) -> None:
    """The refusal names the rate and the library's that build; its alternative as worded,
    ends of one opacity (two squares into two circles: no faded copy), builds under the
    same rate."""
    rate = _refused_rates()[name]
    with pytest.raises(NotImplementedError, match=_NOT_LIBRARY + ".*" + _LIBRARY):
        _faded_copy_scene(rate).to_wire()
    assert _faded_copy_scene(rate, members=2).to_wire()


def _pole_scene(rate, d: float):
    """A square at stroke 1 into two circles at stroke d / (1 + d): the faded copy's factor
    `a·X_t / ((1 - a) + a·X_t)` has a pole at a = 1 + d, where its denominator is 0."""
    from palladion import Circle, ReplacementTransform, Square, VGroup

    a = VGroup(Square())
    x = d / (1 + d)
    b = VGroup(Circle().set_stroke(opacity=x), Circle().set_stroke(opacity=x))
    sc = Scene(fps=30)
    sc.add(a)
    sc.timeline = Sequential(ReplacementTransform(a, b, rate_func=rate))
    return sc


def test_a_pole_within_a_rates_rounding_past_1_is_refused_and_every_rate_its_remedy_names_builds(pld_ir) -> None:
    """d = 2^-41: `smoothstep` is proved within 1 + 2^-30 as the renderer rounds it, an
    excursion holding the factor's pole at 1 + 2^-41, which no tolerance passes over: refused,
    naming the rates proved within 0 and 1 exactly; following that advice, each of them
    builds."""
    from palladion import rate as R

    with pytest.raises(NotImplementedError, match=r"its rate function smoothstep computes the progress .* from "
                                                  r"-9\.313225746154785e-10 to 1\.0000000009313226 as the renderer "
                                                  r"rounds it, and between 1\.0 and 1\.0000000009313226 the pole or "
                                                  r"the range of its opacity there takes .* outside 0 to 1, .*"
                                                  + _LIBRARY):
        _pole_scene(R.smoothstep, 2.0 ** -41).to_wire()
    for name in EXACT_RATES:
        assert _pole_scene(getattr(R, name), 2.0 ** -41).to_wire(), name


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
    with pytest.raises(ValueError, match=rf"MORPH_DUPLICATE_MEMBER: {cls}: .* is in the family of .* twice \(as its "
                                         r"member \[0\] and as \[1\]\[0\]\).*put a copy of it in the second place "
                                         r"\(`\.copy\(\)`\), building the group with `x\.copy\(\)` where it holds x as "
                                         r"\[1\]\[0\]") as info:
        _wire(m, adds=[source])
    from palladion.morph.family import DuplicateMember

    assert isinstance(info.value, DuplicateMember) and info.value.code == "MORPH_DUPLICATE_MEMBER"
    assert (info.value.file, info.value.line) == tuple(m.site[:2])  # the animation's own line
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
