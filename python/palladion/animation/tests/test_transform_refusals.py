"""Each refusal of V5 M3's morphs beside the nearest form that must still build (C3 V5
M3): the refused form raises, naming what to write, and its legitimate neighbour builds
and its package evaluates.
Refusals tested with a golden or a scene elsewhere are listed in the milestone's report
with their files."""

from __future__ import annotations

import pytest

from palladion.timeline import Scene, Sequential

from . import golden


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


def test_a_paint_opacity_changed_before_a_faded_copy_is_refused_and_after_it_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup

    def scene(before: bool, make):
        s = Square()
        a, b = VGroup(s), VGroup(Circle(), Circle())
        edit = b[0].animate.set_fill(opacity=0.5) if not before else s.animate.set_fill(opacity=0.5)
        items = (edit, ReplacementTransform(a, b)) if before else (ReplacementTransform(a, b), edit)
        return make(*items, adds=[a])

    with pytest.raises(NotImplementedError, match="changes the fill_opacity of .*faded copy"):
        scene(True, _wire)
    scene(False, built)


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


# The refusal of a writer of the target (or of an owner it is drawn inside) not proved to
# start after the fade, up to the remedy it names: the writer played after the fade.
MOVED_FIRST = (r"FadeTransform at .*:\d+: {w} at .*:\d+ changes {prop} of {whose} {when}, and the play fades in a copy "
               r"of the target as authored \(Manim copies it as it stands\): play that {w} after the FadeTransform, "
               r"in a Sequential \(the copy then fades in where the target was authored\)")


def test_a_target_moved_before_the_fade_is_refused_and_the_move_played_after_it_as_worded_builds(pld_ir,
                                                                                               tmp_path) -> None:
    """The scene V3 met: a square moved up while off screen, then a circle faded into it.
    The remedy as the message words it, the move played after the fade, builds."""
    from palladion import RIGHT, UP, Circle, FadeTransform, Square

    a, b = Square().shift(RIGHT), Circle()
    s = Scene(fps=30)
    s.add(b)
    s.timeline = Sequential(a.animate.shift(UP), FadeTransform(b, a))
    with pytest.raises(NotImplementedError, match=MOVED_FIRST.format(w="AnimationBuilder", prop="translation",
                                                                     whose="the target", when="before it")):
        s.to_wire()
    a, b = Square().shift(RIGHT), Circle()
    s = Scene(fps=30)
    s.add(b)
    s.timeline = Sequential(FadeTransform(b, a), a.animate.shift(UP))
    assert golden.Evaluated(pld_ir, s, tmp_path).frames


def _moved_first(case: str, remedied: bool) -> Scene:
    """A fade into `a` with a writer the check refuses (`case`), before the fade or
    beside it; remedied, that writer played after the fade in a Sequential."""
    from palladion import RIGHT, AnimationGroup, ApplyMatrix, Circle, FadeTransform, Square, Triangle

    from .golden import Owned

    a, b = Square(), Circle()
    s = Scene(fps=30)
    s.add(b)
    if case == "an owner's translation":
        owner = Owned(a, Triangle())
        s.add(owner)
        writer = owner.animate.shift(RIGHT)
    elif case == "the target's geometry":
        writer = ApplyMatrix([[1, 1], [0, 1]], a)
    else:  # beside it
        writer = a.animate.set_fill(opacity=0.5)
    fade = FadeTransform(b, a)
    if remedied:
        s.timeline = Sequential(fade, writer)
    elif case == "a writer beside it":
        s.timeline = Sequential(AnimationGroup(fade, writer))
    else:
        s.timeline = Sequential(writer, fade)
    return s


@pytest.mark.parametrize("case, w, prop, whose, when", [
    ("an owner's translation", "AnimationBuilder", "translation", "an owner the target is drawn inside", "before it"),
    ("the target's geometry", "ApplyMatrix", "geometry", "the target", "before it"),
    ("a writer beside it", "AnimationBuilder", "fill_opacity", "the target", "beside it"),
])
def test_each_writer_the_copy_check_refuses_builds_played_after_the_fade(case, w, prop, whose, when, pld_ir,
                                                                          tmp_path) -> None:
    """The one remedy builds for every writer the check refuses: an owner's, a geometry
    writer (refused whatever it ends on: its value is not read), and one beside the fade."""
    with pytest.raises(NotImplementedError, match=MOVED_FIRST.format(w=w, prop=prop, whose=whose, when=when)):
        _moved_first(case, remedied=False).to_wire()
    assert golden.Evaluated(pld_ir, _moved_first(case, remedied=True), tmp_path).frames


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
