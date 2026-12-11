"""`Transform(a, b)` (C3 AD15; V5): a source that stands for its result. Each refusal
that reads the morph beside the form it names, applied as worded and building
(`test_transform_refusals.py`'s form); the chain's frames against Manim are
`test_transform_chain.py`'s. What waits for V3's lens (what a handle stands for after the
play, what reads or writes a result) is a strict expected failure naming the seam
(`transform_lens.pending`)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential

from . import golden
from .transform_lens import pending


def _scene(*items, adds=()) -> Scene:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene


class _Built:
    """Builds and evaluates a scene of the items given (`golden.Evaluated`)."""

    def __init__(self, pld_ir: str, tmp_path):
        self.pld_ir, self.tmp, self.n = pld_ir, tmp_path, 0

    def __call__(self, *items, adds=()):
        self.n += 1
        ev = golden.Evaluated(self.pld_ir, _scene(*items, adds=adds), self.tmp, name=f"scene{self.n}")
        assert ev.frames, "nothing evaluated"
        return ev


@pytest.fixture
def built(pld_ir, tmp_path):
    return _Built(pld_ir, tmp_path)


# -- a family that holds one drawable twice ----------------------------------------------

def test_a_family_holding_one_drawable_twice_is_refused_and_a_copy_in_the_second_place_builds(built) -> None:
    """Manim's family counts `x` once, so its zip of the aligned families raises
    (`zip() argument 3 is longer than arguments 1-2`); expanded twice here, `x` would morph
    twice, drawn by two pairs. The message names the copy as the form to write."""
    from palladion import Circle, RegularPolygon, ReplacementTransform, Square, Star, Triangle, VGroup

    x, c = Square(), Circle()
    twice = VGroup(x, VGroup(x, c))
    rt = ReplacementTransform(twice, VGroup(Triangle(), Star(), RegularPolygon(5)))
    with pytest.raises(ValueError, match=r"twice .*put a copy of it in the second place \(`\.copy\(\)`\)"):
        _scene(rt, adds=[twice]).to_wire()

    x, c = Square(), Circle()
    once = VGroup(x, VGroup(x.copy(), c))
    ev = built(ReplacementTransform(once, VGroup(Triangle(), Star(), RegularPolygon(5)), key="m"), adds=[once])
    assert "m.morph.0" in ev.ids


def test_a_group_of_one_drawable_given_twice_is_one_member_and_builds(built) -> None:
    """`VGroup(x, x)` holds `x` once, as Manim's does (`add` skips a member it has), so
    its family is one drawable and morphs as one."""
    from palladion import ReplacementTransform, Square, Triangle, VGroup

    x = Square()
    g = VGroup(x, x)
    assert len(g) == 1
    ev = built(ReplacementTransform(g, Triangle(), key="m"), adds=[g])
    assert "m.morph" in ev.ids


# -- the class's own keywords --------------------------------------------------------------

def test_replace_mobject_with_target_in_scene_is_a_replacement_transform() -> None:
    """Manim's `Transform(..., replace_mobject_with_target_in_scene=True)` is its
    `ReplacementTransform`: the same animation, and the same wire."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.morph import Transform

    def wire(cls, **kw):
        a, b = Square(), Circle()
        a.node.key, b.node.key = "a", "b"
        return _scene(cls(a, b, key="m", **kw), adds=[a]).to_wire()

    made = Transform(Square(), Circle(), replace_mobject_with_target_in_scene=True)
    assert type(made) is ReplacementTransform
    assert wire(Transform, replace_mobject_with_target_in_scene=True) == wire(ReplacementTransform)


def test_a_remover_builds_and_its_source_still_stands_for_the_results(built) -> None:
    """`remover=True` takes the results off at the end (`test_transform_chain.py` compares
    its frames with Manim's); the source still stands for them, so a later item on it waits
    for the lens like any other (`test_a_later_transform_of_a_removed_source_hands_over`)."""
    from palladion import Square, Triangle
    from palladion.morph import Transform

    a = Square()
    ev = built(Transform(a, Triangle(), remover=True, key="t"), adds=[a])
    assert not ev.visible("t.morph", ev.spans["t"][1])


@pending("stands_for", "visibility is apart from identity: the later play hands over from results off screen")
def test_a_later_transform_of_a_removed_source_hands_over(built) -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    built(Transform(a, Triangle(), remover=True), Transform(a, Circle()), adds=[a])


# -- an item that names the source after the transform -------------------------------------

def _later_items():
    """(name, the item on `x`, given the source or its target, and what to add beside it)."""
    from palladion import RIGHT, Circle, FadeOut, ReplacementTransform, Square, VGroup, Wiggle
    from palladion.morph import Transform

    c = Circle(radius=0.3).shift(2 * RIGHT)
    return [
        ("Wiggle", lambda x: Wiggle(x), ()),
        ("a FadeOut that moves it", lambda x: FadeOut(x, shift=RIGHT), ()),
        (".animate", lambda x: x.animate.shift(RIGHT), ()),
        ("a FadeOut of a group holding it", lambda x: FadeOut(VGroup(x, c)), (c,)),
        ("a ReplacementTransform of it", lambda x: ReplacementTransform(x, Square(0.5)), ()),
        ("a Transform into it", lambda x: Transform(c, x), (c,)),
    ]


@pytest.mark.parametrize("index", [pytest.param(i, id=n, marks=pending("stands_for" if n.startswith("a Transform")
                                                                       else "reads"))
                                   for i, (n, _, _) in enumerate(_later_items())])
def test_an_item_naming_the_source_after_a_transform_builds(index, built) -> None:
    """What such an item reads of the source is the transform's results, which the lens
    resolves."""
    from palladion import Circle, Square
    from palladion.morph import Transform

    name, item, beside = _later_items()[index]
    a = Square()
    built(Transform(a, Circle()), item(a), adds=[a, *beside])


@pending("stands_for", "the alignment kept two members two, so the member stands for its one result")
def test_a_transform_of_a_member_of_the_source_after_it_builds(built) -> None:
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.morph import Transform

    x, y = Square(), Circle()
    g = VGroup(x, y)
    built(Transform(g, VGroup(Triangle(), Square(0.5))), Transform(x, Circle(0.2)), adds=[g])


def _refused(scene, match: str) -> None:
    """`scene` is refused by name, matching `match`; a seam waiting for the lens passes
    through (the test's expected failure)."""
    import re

    from palladion.morph.lens import WaitsForLens

    try:
        scene.to_wire()
    except WaitsForLens:
        raise
    except NotImplementedError as e:
        assert re.search(match, str(e), re.S), str(e)
    else:
        raise AssertionError("built")


UNORDERED = r"Indicate at .* Transform at .*Sequential"


def test_an_item_on_the_source_before_the_transform_builds(built) -> None:
    from palladion import Circle, Indicate, Square
    from palladion.morph import Transform

    a = Square()
    built(Indicate(a), Transform(a, Circle()), adds=[a])


@pending("unordered", "the refusal names both and the Sequential that orders them (V3's, on the table)")
def test_an_item_on_the_source_the_timeline_does_not_order_is_refused_by_name(built) -> None:
    from palladion import Circle, Indicate, Square
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a = Square()
    _refused(_scene(Parallel(Transform(a, Circle()), Indicate(a)), adds=[a]), UNORDERED)


@pending("reads")
def test_an_item_on_the_target_after_a_transform_builds(built) -> None:
    """The target is never the source's: an item on it after the transform reads the
    target as authored, and builds."""
    from palladion import Circle, FadeIn, Square
    from palladion.morph import Transform

    a, b = Square(), Circle()
    ev = built(Transform(a, b, key="t"), FadeIn(b), adds=[a])
    assert "t.morph" in ev.ids


# -- writes on a result's node ---------------------------------------------------------------

def test_a_write_on_a_result_by_its_drawn_handle_or_node_is_refused_and_animating_a_replacements_target_builds(
        built) -> None:
    """A result is written by its morph and, once the lens lands, by what reads it through
    the source; through the drawn handle `t.morph`, or a pair's own node, a write is refused
    (READ_ONLY_HANDLE), naming the form to write."""
    from palladion import RED, Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.morph import Transform
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import Mobject

    a = Square()
    t = Transform(a, Circle())
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE.*results of Transform.*Write "
                                              r"ReplacementTransform\(a, b\) and animate b, its target\."):
        _scene(t, t.morph.animate.set_color(RED), adds=[a]).to_wire()
    a = Square()
    t = Transform(a, VGroup(Triangle(), Circle()))
    scene = _scene(t, adds=[a])
    scene.to_wire()  # the pairs' nodes are made at the hand-over, and kept
    leaf = Mobject(t.morph.node.children[1])
    scene.timeline = Sequential(t, leaf.animate.set_fill(RED))
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE: \w+'s clip on fill_color writes .*results of "
                                              r"Transform.*Write ReplacementTransform\(a, b\) and animate b"):
        scene.to_wire()
    a, b = Square(), Circle()
    built(ReplacementTransform(a, b), b.animate.set_color(RED), adds=[a])


@pending("reads", "paint on a result after its morph shows (V2's paint head, schema 21)")
def test_paint_on_the_source_after_a_transform_builds(built) -> None:
    from palladion import RED, Circle, Square
    from palladion.morph import Transform

    a = Square()
    built(Transform(a, Circle()), a.animate.set_color(RED), adds=[a])


@pytest.mark.parametrize("cls", ["ReplacementTransform", "Transform"])
def test_a_clip_on_a_pairs_own_node_is_refused_and_one_on_the_target_builds(cls, built) -> None:
    """The drawn group's node and each pair's node are the morph's to write: a clip that
    reaches a pair's node by the node itself is refused, as one through `morph` is (a
    `Transform`'s results are written by it and by what reads them through its source,
    the lens's)."""
    import palladion.morph as A
    from palladion import FadeOut, Square, Triangle, VGroup
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import Mobject

    a, b = Square(), VGroup(Triangle(), Square(0.5))
    m = getattr(A, cls)(a, b)
    scene = _scene(m, adds=[a])
    scene.to_wire()
    leaf = Mobject(m.morph.node.children[0])
    scene.timeline = Sequential(m, FadeOut(leaf))
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE: FadeOut's clip on .* writes"):
        scene.to_wire()
    a, b = Square(), VGroup(Triangle(), Square(0.5))
    built(A.ReplacementTransform(a, b), FadeOut(b), adds=[a])


# -- the chain ------------------------------------------------------------------------------

@pending("stands_for", "two links the tree does not order are refused by name, naming the Sequential")
def test_two_transforms_of_one_source_the_timeline_does_not_order_are_refused_by_name() -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a = Square()
    _refused(_scene(Parallel(Transform(a, Circle()), Transform(a, Triangle())), adds=[a]),
             r"Transform at .* Transform at .*Sequential")


@pending("stands_for")
def test_two_transforms_of_one_source_in_a_sequential_build(built) -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    built(Transform(a, Circle()), Transform(a, Triangle()), adds=[a])


def test_a_transforms_drawn_handle_as_a_morphs_end_is_refused_by_name() -> None:
    """`t.morph` draws the results and is not one: the results are reached through the
    source, which stands for them (a ReplacementTransform's `rt.morph` stays refused as an
    end too, `test_transform_follow.py`: its results are its target). The form it names,
    `Transform(a, c)`, is a chain: `test_two_transforms_of_one_source_in_a_sequential_build`."""
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    t = Transform(a, Circle())
    with pytest.raises(NotImplementedError, match=r"draws a morph.*MORPH_ENDPOINT\): morph its source, which "
                                                  r"stands for its results after the play \(Transform\(a, c\)\)$"):
        _scene(t, ReplacementTransform(t.morph, Triangle()), adds=[a]).to_wire()


def test_a_padded_result_ends_transparent_by_paint_at_node_opacity_one(built) -> None:
    """Manim repeats a target's member as `copy().fade(1)` where the source has more: the
    repeat's fill and stroke opacity are 0, so the source's member morphed into it ends
    transparent by paint. The result holds that paint and node opacity 1, so what acts on
    it later (a chain's next link, a fade) meets Manim's object."""
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.morph import Transform

    a = VGroup(Square(), Circle(), Triangle())
    ev = built(Transform(a, Square(0.5), key="t"), adds=[a])
    end = ev.spans["t"][1]
    for i in range(3):
        node = ev.node(f"t.morph.{i}", end)
        assert float.fromhex(node["opacity"]) == 1.0, i
        fill, stroke = (ev.prop(f"t.morph.{i}", p, end)[0] for p in ("fill_opacity", "stroke_opacity"))
        assert ev.visible(f"t.morph.{i}", end)
        if i == 0:  # the square's own pair: its paint
            assert stroke == 1.0, (fill, stroke)
        else:  # the two pairs into its faded copies
            assert (fill, stroke) == (0.0, 0.0), (i, fill, stroke)


def test_a_target_of_a_faded_copy_drawn_by_glyphs_is_refused_and_as_many_members_build() -> None:
    """The faded copy is a path of the morph's own, copied from the member's points, and a
    glyph's outline is the typesetter's, not the SDK's to copy."""
    from palladion import Circle, MathTex, Square, Triangle, VGroup
    from palladion.morph import Transform
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        a, b = VGroup(Square(), Circle(), Triangle()), MathTex("c")
        with pytest.raises(NotImplementedError, match=r"faded copy.*Glyph node.*give the target as many members "
                                                      r"as the source"):
            _scene(Transform(a, b), adds=[a]).to_wire()
        a, b = VGroup(Square(), Circle(), Triangle()), MathTex("a", "b", "c")
        t = Transform(a, b)
        _scene(t, adds=[a]).to_wire()
        assert len(t._ready()) == 3


@pending("stands_for")
def test_the_target_shown_and_moved_after_the_chain_leaves_its_results_alone(built) -> None:
    """The target is the author's: shown after the transforms and moved, it is drawn where
    the author puts it, and the results, read from it where each morph ends, stay where
    Manim leaves its source."""
    from palladion import RIGHT, Circle, FadeIn, Square, Triangle
    from palladion.morph import Transform
    from palladion.timeline import Wait

    a, b, c = Circle(), Triangle(), Square()
    b.node.key = "b"
    alone = built(Transform(a, b, key="t0"), Transform(a, c, key="t1"), Wait(1 / 30), adds=[a])
    a, b, c = Circle(), Triangle(), Square()
    b.node.key = "b"
    shown = built(Transform(a, b, key="t0"), Transform(a, c, key="t1"), FadeIn(b), b.animate.shift(2 * RIGHT),
                  Wait(1 / 30), adds=[a])
    end = alone.spans["t1"][1]
    assert shown.spans["t1"][1] == end
    for f in range(end + 1):
        for key in ("t0.morph", "t1.morph"):
            assert alone.visible(key, f) == shown.visible(key, f), (key, f)
            np.testing.assert_array_equal(alone.points(key, f), shown.points(key, f), err_msg=f"{key}, frame {f}")
    last = len(shown.frames) - 1
    assert shown.visible("b", last) and not any(alone.visible("b", f) for f in range(end + 1))
    np.testing.assert_allclose(shown.points("b", last), shown.points("b", end) + [2.0, 0.0, 0.0], rtol=0, atol=1e-12)
    np.testing.assert_array_equal(alone.points("t1.morph", end), shown.points("t1.morph", last))


# -- the target holds still; the source is the scene's and follows nothing ------------------

def _movers():
    """Ways to change the target, or what draws it, while the play runs."""
    from palladion import RED, RIGHT, FadeIn, Indicate, Rotate, VGroup
    from palladion.mobject import Owner
    from palladion.core import Group as CoreGroup

    def owned(b):
        owner = Owner(CoreGroup(), b)
        return [owner], owner.animate.shift(RIGHT)

    return {
        "a move": lambda b: ([], b.animate.shift(RIGHT)),
        "a paint": lambda b: ([], b.animate.set_fill(RED, opacity=1.0)),
        "a fade": lambda b: ([], FadeIn(b)),
        "a turn": lambda b: ([], Rotate(b)),
        "an Indicate of a group holding it": lambda b: ([], Indicate(VGroup(b))),
        "a move of its owner": owned,
    }


HELD = (r"changes .* while Transform at .* plays, and that is its target .*which Manim copies when the play "
        r"begins\. Change it before the Transform, in a Sequential\.$")


@pytest.mark.parametrize("name", sorted(_movers()))
def test_a_target_changed_while_the_play_runs_is_refused_and_before_it_builds(name, built) -> None:
    from palladion import Circle, Square
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a, b = Square(), Circle()
    adds, mover = _movers()[name](b)
    with pytest.raises(NotImplementedError, match=HELD):
        _scene(Parallel(Transform(a, b), mover), adds=[a, *adds]).to_wire()
    a, b = Square(), Circle()
    adds, mover = _movers()[name](b)
    built(mover, Transform(a, b), adds=[a, *adds])


def test_a_glyph_of_a_typeset_target_moved_while_the_play_runs_is_refused_and_before_it_builds() -> None:
    """The morph pairs the target's glyphs, and each glyph holds still: a move of a part of
    the equation is read on the glyphs' own nodes, under the equation's node."""
    from palladion import RIGHT, MathTex, Square, VGroup
    from palladion.morph import Transform
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.timeline import Parallel

    with using_measure_provider(FakeStructures()):
        a, b = VGroup(Square(), Square(0.5)), MathTex("a", "b")
        with pytest.raises(NotImplementedError, match=HELD):
            _scene(Parallel(Transform(a, b), b[0].animate.shift(RIGHT)), adds=[a]).to_wire()
        a, b = VGroup(Square(), Square(0.5)), MathTex("a", "b")
        _scene(b[0].animate.shift(RIGHT), Transform(a, b), adds=[a]).to_wire()


RAW = (r"a clip written on .* directly \(translation, at .*\), which no animation of the timeline records, so the "
       r"timeline cannot order it against the play, changes its target .*\. Write that change as an animation the "
       r"Sequential plays before the Transform\.$")


def test_a_clip_written_on_the_target_directly_is_refused_and_as_an_animation_before_it_builds(built) -> None:
    """The compile orders what an item writes; a clip the author wrote on the target's
    node directly (the core's own tween) is in no item's record, so it may run while the
    play does, and it is refused."""
    from palladion import RIGHT, Circle, Square
    from palladion.morph import Transform

    a, b = Square(), Circle()
    scene = _scene(Transform(a, b), adds=[a])
    b.node.tween("translation", to=(1.0, 0.0, 0.0), during=scene.core.beat(1.0))
    with pytest.raises(NotImplementedError, match=RAW):
        scene.to_wire()
    a, b = Square(), Circle()
    built(b.animate.shift(RIGHT), Transform(a, b), adds=[a])


def test_a_clip_written_on_a_result_directly_is_refused_and_animating_a_replacements_target_builds(built) -> None:
    from palladion import RIGHT, Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.morph import Transform

    for target in (Triangle, lambda: VGroup(Triangle(), Circle())):
        a = Square()
        t = Transform(a, target())
        scene = _scene(t, adds=[a])
        scene.to_wire()  # the results' nodes are made at the hand-over, and kept
        t._nodes[-1].tween("translation", to=(1.0, 0.0, 0.0), during=scene.core.beat(1.0))
        with pytest.raises(NotImplementedError, match=r"a clip written on .* directly \(translation\), which no "
                                                      r"animation of the timeline records, changes a result of it, "
                                                      r"which the morph writes\. Write ReplacementTransform\(a, b\) "
                                                      r"and animate b, its target\.$"):
            scene.to_wire()
    a, b = Square(), Triangle()
    built(ReplacementTransform(a, b), b.animate.shift(RIGHT), adds=[a])


def test_a_target_that_follows_something_is_refused_and_placed_once_builds(built) -> None:
    from palladion import UP, Circle, Dot, Square
    from palladion.morph import Transform

    a, b, dot = Square(), Circle(), Dot()
    b.always.next_to(dot, UP)
    with pytest.raises(NotImplementedError, match=r"its target .* follows something .*Place the target once, with "
                                                  r"next_to before the timeline\.$"):
        _scene(Transform(a, b), adds=[a, dot]).to_wire()
    a, b, dot = Square(), Circle(), Dot()
    b.next_to(dot, UP)
    built(Transform(a, b), adds=[a, dot])


def test_a_source_drawn_inside_an_owner_with_a_node_is_refused_and_a_replacement_builds(built) -> None:
    """A part of an owner (here a rigid owner's member, as a part of an equation is) is
    drawn by its owner's node, which would not parent the results, so a later move of the
    owner would leave them behind. A member of a plain group is the scene's, and builds."""
    from palladion import RIGHT, Circle, ReplacementTransform, Square, VGroup
    from palladion.morph import Transform

    from .golden import Owned

    p, q = Square(), Circle(0.3)
    owner = Owned(p, q)
    with pytest.raises(NotImplementedError, match=r"of its source .* is drawn inside .*an owner with a node of its "
                                                  r"own .*Write ReplacementTransform\(a, b\)\.$"):
        _scene(Transform(p, Circle()), owner.animate.shift(RIGHT), adds=[owner]).to_wire()
    p, q = Square(), Circle(0.3)
    owner = Owned(p, q)
    built(ReplacementTransform(p, Circle()), adds=[owner])
    p, q = Square(), Circle(0.3)
    group = VGroup(p, q)
    built(Transform(p, Circle()), adds=[group])


FOLLOWS = (r"of its source .* follows something .*Write ReplacementTransform\(a, b\) and put the binding on "
           r"b\.$")


def test_a_source_that_follows_something_is_refused_and_the_binding_on_a_replacements_target_builds(built) -> None:
    from palladion import UP, Circle, Dot, ReplacementTransform, Square
    from palladion.morph import Transform

    a, dot = Square(), Dot()
    a.always.next_to(dot, UP)
    with pytest.raises(NotImplementedError, match=FOLLOWS):
        _scene(Transform(a, Circle()), adds=[a, dot]).to_wire()
    a, b, dot = Square(), Circle(), Dot()
    a.always.next_to(dot, UP)
    b.always.next_to(dot, UP)
    built(ReplacementTransform(a, b), adds=[a, dot])


def test_a_glyph_of_a_typeset_source_that_follows_something_is_refused_and_the_binding_on_b_builds() -> None:
    """The morph pairs the source's glyphs: a glyph that follows something is read on its
    own node, under the equation's."""
    from palladion import UP, Dot, MathTex, ReplacementTransform, Square, VGroup
    from palladion.morph import Transform
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        a, dot = MathTex("a", "b"), Dot()
        a[0].always.next_to(dot, UP)
        with pytest.raises(NotImplementedError, match=FOLLOWS):
            _scene(Transform(a, VGroup(Square(), Square(0.5))), adds=[a, dot]).to_wire()
        a, b, dot = MathTex("a", "b"), VGroup(Square(), Square(0.5)), Dot()
        a[0].always.next_to(dot, UP)
        b[0].always.next_to(dot, UP)
        _scene(ReplacementTransform(a, b), adds=[a, dot]).to_wire()


def test_a_speed_changed_transform_builds(built) -> None:
    """A Transform played through a wrapper: its stand-in is what the compile plays, and it
    asks the lens as itself."""
    from palladion import ChangeSpeed, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    ev = built(ChangeSpeed(Transform(a, Triangle(), key="t0"), {0.0: 1.0, 1.0: 2.0}), adds=[a])
    assert "t0.morph" in ev.ids


@pending("stands_for")
def test_a_speed_changed_transform_then_a_later_link_builds(built) -> None:
    """The first link played through a wrapper (its stand-in is what the compile plays):
    the later link finds it in the tree."""
    from palladion import ChangeSpeed, Circle, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    ev = built(ChangeSpeed(Transform(a, Triangle(), key="t0"), {0.0: 1.0, 1.0: 2.0}), Transform(a, Circle(), key="t1"),
               adds=[a])
    assert "t1.morph" in ev.ids


def test_a_target_group_one_member_of_which_is_shown_later_builds(built) -> None:
    """Whether the target is kept off screen for the bake is decided per drawn member: one
    shown later (by itself, or with an owner shown later) is the scene's, the rest is
    kept hidden for the bake, never drawn."""
    from palladion import Circle, FadeIn, Square, Triangle, VGroup
    from palladion.morph import Transform

    from .golden import Owned

    a, b, c = VGroup(Square(), Circle()), Triangle(), Square(0.5)
    b.node.key, c.node.key = "b", "c"
    ev = built(FadeIn(b), Transform(a, VGroup(b, c)), adds=[a])
    last = len(ev.frames) - 1
    assert ev.visible("b", last) and not any(ev.visible("c", f) for f in range(last + 1))
    a, b, c = VGroup(Square(), Circle()), Triangle(), Square(0.5)
    owner = Owned(b, key="owner")
    c.node.key = "c"
    ev = built(FadeIn(owner), Transform(a, VGroup(b, c)), adds=[a])
    assert ev.visible("owner", len(ev.frames) - 1) and not ev.visible("c", len(ev.frames) - 1)


def test_a_base_edit_of_a_result_through_a_handle_on_its_node_is_refused() -> None:
    """A base edit reads the node's mark too (`handle._guard_edit`, V3's on trunk)."""
    from palladion import RIGHT, Circle, Square, Triangle, VGroup
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import Mobject
    from palladion.morph import Transform

    for target in (Triangle(), VGroup(Triangle(), Circle())):
        a = Square()
        t = Transform(a, target)
        _scene(t, adds=[a]).to_wire()
        for node in t._nodes:
            with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE.*results of Transform"):
                Mobject(node).shift(RIGHT)


def _painted_chain(before):
    """A chain whose first target is authored unfilled and filled by `before(b)`."""
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform

    a, b, c = Circle(), Triangle(fill_opacity=0.0), Square(fill_opacity=1.0)
    c.node.opacity = 0.5
    return _scene(before(b), Transform(a, b), Transform(a, c), adds=[a])


@pending("stands_for")
def test_a_first_targets_paint_written_after_the_later_link_read_it_is_refused_and_a_plain_animation_builds(
        built) -> None:
    from palladion import Succession
    from palladion.rate import smooth
    from palladion.timeline import Wait

    _refused(_painted_chain(lambda b: Succession(b.animate.set_fill(opacity=1.0), Wait(0.1), rate_func=smooth)),
             r"is written after this morph read it .*\. Change the target's paint with a plain animation of the "
             r"Sequential, before the first Transform\.$")
    _painted_chain(lambda b: b.animate.set_fill(opacity=1.0)).to_wire()


@pending("stands_for")
def test_a_first_targets_paint_the_compile_cannot_prove_is_refused_and_a_plain_animation_builds() -> None:
    from palladion import ValueTracker

    tracker = ValueTracker(1.0)
    _refused(_painted_chain(lambda b: b.animate.set_fill(opacity=tracker.live.get_value())),
             r"to a value the compile cannot prove where the morph samples it.*\. Change it with a plain animation "
             r"the Sequential plays before the Transform\.$")
    _painted_chain(lambda b: b.animate.set_fill(opacity=1.0)).to_wire()


PADDED = (r"faded copy .*changes what it draws, which the copy would not carry\. Give the target as many members as "
          r"the source\.$")


def test_a_padded_target_member_whose_geometry_an_animation_changed_is_refused_and_as_many_members_build(
        built) -> None:
    """The faded copy of a repeated target member is the member's authored outline under
    its evaluated placement; a warp or a reveal of the member before the play changes its
    geometry, which the copy would not carry, so that padding is refused."""
    from palladion import ApplyPointwiseFunction, Circle, Create, Square, Triangle, VGroup
    from palladion.morph import Transform

    for before in (lambda b: ApplyPointwiseFunction(lambda p: 1.5 * p, b), lambda b: Create(b)):
        a, b = VGroup(Square(), Circle(), Triangle()), Square()
        with pytest.raises(NotImplementedError, match=PADDED):
            _scene(before(b), Transform(a, b), adds=[a]).to_wire()
        a, b = VGroup(Square(), Circle(), Triangle()), VGroup(Square(), Square(0.5), Square(0.3))
        built(before(b), Transform(a, b), adds=[a])


@pytest.mark.parametrize("edit", ["trim_end", "dash"])
def test_a_padded_target_member_with_authored_geometry_is_refused_and_as_many_members_build(edit, built) -> None:
    """Manim's padding copy is a copy of the target member as it stands (half a circle,
    where its trim ends at one half); the faded copy here carries the member's outline,
    which does not hold the trim or the dash, so that padding is refused."""
    from palladion import Circle, Square, Triangle, VGroup
    from palladion.core.nodes import Dash
    from palladion.morph import Transform

    def edited(b):
        if edit == "trim_end":
            b.node.trim_end = 0.5
        else:
            b.node.dash = Dash(count=10)
        return b

    a, b = VGroup(Square(), Triangle()), edited(Circle())
    with pytest.raises(NotImplementedError, match=r"its authored " + edit + " " + PADDED[len("faded copy .*"):]):
        _scene(Transform(a, b), adds=[a]).to_wire()
    a, b = VGroup(Square(), Triangle()), VGroup(edited(Circle()), Square(0.5))
    built(Transform(a, b), adds=[a])
