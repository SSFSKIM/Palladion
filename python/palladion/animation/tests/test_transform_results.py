"""`Transform(a, b)` (C3 AD15; V5): a source that stands for its result. Each refusal
the first cut makes beside the form it names, applied as worded and building
(`test_transform_refusals.py`'s form); the chain's frames against Manim are
`test_transform_chain.py`'s."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.mobject import using_measure_provider
from palladion.timeline import Scene, Sequential

from . import golden
from .test_transform_routes import REFUSED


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


def test_remover_is_refused_and_its_remedy_builds(built) -> None:
    from palladion import FadeOut, ReplacementTransform, Square, Triangle
    from palladion.morph import Transform

    with pytest.raises(NotImplementedError, match=r"remover=True.*ReplacementTransform\(a, b\), FadeOut\(b\)"):
        Transform(Square(), Triangle(), remover=True)
    a, b = Square(), Triangle()
    built(ReplacementTransform(a, b), FadeOut(b), adds=[a])


# -- an item that names the source after the transform -------------------------------------

def _later_items():
    """(name, the item on `x`, given the source or its target, and what to add beside it)."""
    from palladion import RIGHT, Circle, FadeOut, Indicate, ReplacementTransform, Square, VGroup
    from palladion.morph import Transform

    c = Circle(radius=0.3).shift(2 * RIGHT)
    return [
        ("Indicate", lambda x: Indicate(x), ()),
        ("a FadeOut that moves it", lambda x: FadeOut(x, shift=RIGHT), ()),
        (".animate", lambda x: x.animate.shift(RIGHT), ()),
        ("a FadeOut of a group holding it", lambda x: FadeOut(VGroup(x, c)), (c,)),
        ("a ReplacementTransform of it", lambda x: ReplacementTransform(x, Square(0.5)), ()),
        ("a Transform into it", lambda x: Transform(c, x), (c,)),
    ]


@pytest.mark.parametrize("index", range(6), ids=[n for n, _, _ in _later_items()])
def test_an_item_naming_the_source_after_a_transform_is_refused_and_its_remedy_builds(index, built) -> None:
    """What such an item reads of the source is the transform's results, which the
    per-item lens (V3's) resolves; until it lands each is refused, naming the form to
    write: a ReplacementTransform for the morph, and the item on its target."""
    from palladion import Circle, ReplacementTransform, Square
    from palladion.morph import Transform

    name, item, beside = _later_items()[index]
    a = Square()
    refused = _scene(Transform(a, Circle()), item(a), adds=[a, *beside])
    with pytest.raises(NotImplementedError, match=REFUSED):
        refused.to_wire()
    name, item, beside = _later_items()[index]
    a, b = Square(), Circle()
    built(ReplacementTransform(a, b), item(b), adds=[a, *beside])


def test_a_transform_of_a_member_of_the_source_after_it_is_refused_and_its_remedy_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.morph import Transform

    x, y = Square(), Circle()
    g = VGroup(x, y)
    with pytest.raises(NotImplementedError, match=REFUSED):
        _scene(Transform(g, VGroup(Triangle(), Square(0.5))), Transform(x, Circle(0.2)), adds=[g]).to_wire()
    x, y = Square(), Circle()
    g, b = VGroup(x, y), VGroup(Triangle(), Square(0.5))
    built(ReplacementTransform(g, b), Transform(b[0], Circle(0.2)), adds=[g])


UNORDERED = (r"Indicate at .* and Transform at .* both name .* does not order them.*Write the two in a "
             r"Sequential: Sequential\(Indicate\(a\), Transform\(a, b\)\) for Indicate first, or "
             r"Sequential\(ReplacementTransform\(a, b\), Indicate\(b\)\) for it after the morph")


def test_an_item_on_the_source_the_timeline_does_not_order_is_refused_and_either_order_as_named_builds(
        built) -> None:
    """The refusal names the Sequential that builds for each order; applied to each scene
    in the order it was written, it builds."""
    from palladion import Circle, Indicate, ReplacementTransform, Square
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a = Square()
    with pytest.raises(NotImplementedError, match=UNORDERED):  # Indicate written second: meant after the morph
        _scene(Parallel(Transform(a, Circle()), Indicate(a)), adds=[a]).to_wire()
    a, b = Square(), Circle()
    built(ReplacementTransform(a, b), Indicate(b), adds=[a])
    a = Square()
    with pytest.raises(NotImplementedError, match=UNORDERED):  # written first: meant before it
        _scene(Parallel(Indicate(a), Transform(a, Circle())), adds=[a]).to_wire()
    a = Square()
    built(Indicate(a), Transform(a, Circle()), adds=[a])


def test_an_item_on_the_target_after_a_transform_builds(built) -> None:
    """The target is never the source's: an item on it after the transform reads the
    target as authored, and builds."""
    from palladion import Circle, FadeIn, Square
    from palladion.morph import Transform

    a, b = Square(), Circle()
    ev = built(Transform(a, b, key="t"), FadeIn(b), adds=[a])
    assert "t.morph" in ev.ids


# -- writes on a result's node ---------------------------------------------------------------

def test_paint_on_a_result_is_refused_on_every_path_and_painting_a_replacements_target_builds(built) -> None:
    """Paint written on a result after its morph would be dropped (the bake's paint
    overrides the node's at every progress, until V2's paint cure), so every way to it is
    refused by name: through the source (the per-item lens's refusal), through the drawn
    handle `t.morph`, and on a pair's own node (READ_ONLY_HANDLE, both)."""
    from palladion import RED, Circle, ReplacementTransform, Square, Triangle, VGroup
    from palladion.morph import Transform
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject import Mobject

    a = Square()
    with pytest.raises(NotImplementedError, match=REFUSED):
        _scene(Transform(a, Circle()), a.animate.set_color(RED), adds=[a]).to_wire()
    a = Square()
    t = Transform(a, Circle())
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE.*results of Transform.*Write "
                                              r"ReplacementTransform\(a, b\) and paint b"):
        _scene(t, t.morph.animate.set_color(RED), adds=[a]).to_wire()
    a = Square()
    t = Transform(a, VGroup(Triangle(), Circle()))
    scene = _scene(t, adds=[a])
    scene.to_wire()  # the pairs' nodes are made at the hand-over, and kept
    leaf = Mobject(t.morph.node.children[1])
    scene.timeline = Sequential(t, leaf.animate.set_fill(RED))
    with pytest.raises(DiagnosticError, match=r"READ_ONLY_HANDLE: \w+'s clip on fill_color writes .*results of "
                                              r"Transform.*Write ReplacementTransform\(a, b\) and paint b"):
        scene.to_wire()
    a, b = Square(), Circle()
    built(ReplacementTransform(a, b), b.animate.set_color(RED), adds=[a])


@pytest.mark.parametrize("cls", ["ReplacementTransform", "Transform"])
def test_a_clip_on_a_pairs_own_node_is_refused_and_one_on_the_target_builds(cls, built) -> None:
    """The drawn group's node and each pair's node are the morph's to write: a clip that
    reaches a pair's node by the node itself is refused, as one through `morph` is (a
    `Transform`'s results are written by it and by a `FadeOut` that reads them through its
    source)."""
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

def test_two_transforms_of_one_source_the_timeline_does_not_order_are_refused_and_in_a_sequential_build(
        built) -> None:
    from palladion import Circle, Square, Triangle
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a = Square()
    with pytest.raises(NotImplementedError, match=r"Transform at .* and Transform at .* both name .* does not "
                                                  r"order them.*Write the two in a Sequential, in the order meant "
                                                  r"\(either builds\): Sequential\(Transform\(a, b\), "
                                                  r"Transform\(a, c\)\)"):
        _scene(Parallel(Transform(a, Circle()), Transform(a, Triangle())), adds=[a]).to_wire()
    a = Square()
    built(Transform(a, Circle()), Transform(a, Triangle()), adds=[a])


def test_a_transforms_drawn_handle_as_a_morphs_end_is_refused_and_a_transform_of_its_source_builds(
        built) -> None:
    """`t.morph` draws the results and is not one: the results are reached through the
    source, which stands for them (a ReplacementTransform's `rt.morph` stays refused as an
    end too, `test_transform_follow.py`: its results are its target)."""
    from palladion import Circle, ReplacementTransform, Square, Triangle
    from palladion.morph import Transform

    a = Square()
    t = Transform(a, Circle())
    with pytest.raises(NotImplementedError, match=r"draws a morph.*MORPH_ENDPOINT.*after a Transform, morph its "
                                                  r"source, which stands for its results \(Transform\(a, c\)\)"):
        _scene(t, ReplacementTransform(t.morph, Triangle()), adds=[a]).to_wire()
    a = Square()
    built(Transform(a, Circle()), Transform(a, Triangle()), adds=[a])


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


@pytest.mark.parametrize("name", sorted(_movers()))
def test_a_target_changed_while_the_play_runs_is_refused_and_after_it_builds(name, built) -> None:
    from palladion import Circle, Square
    from palladion.morph import Transform
    from palladion.timeline import Parallel

    a, b = Square(), Circle()
    adds, mover = _movers()[name](b)
    with pytest.raises(NotImplementedError, match=r"changes .* while Transform at .* plays, and that is its target "
                                                  r".*hold the target still while it plays; change it before the "
                                                  r"Transform or after it, in a Sequential"):
        _scene(Parallel(Transform(a, b), mover), adds=[a, *adds]).to_wire()
    a, b = Square(), Circle()
    adds, mover = _movers()[name](b)
    built(Transform(a, b), mover, adds=[a, *adds])


def test_a_target_that_follows_something_is_refused_and_placed_once_builds(built) -> None:
    from palladion import UP, Circle, Dot, Square
    from palladion.morph import Transform

    a, b, dot = Square(), Circle(), Dot()
    b.always.next_to(dot, UP)
    with pytest.raises(NotImplementedError, match=r"its target .* follows something .*place the target once "
                                                  r"\(next_to before the timeline, not always\)"):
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
                                                  r"own .*Write ReplacementTransform\(a, b\)"):
        _scene(Transform(p, Circle()), owner.animate.shift(RIGHT), adds=[owner]).to_wire()
    p, q = Square(), Circle(0.3)
    owner = Owned(p, q)
    built(ReplacementTransform(p, Circle()), owner.animate.shift(RIGHT), adds=[owner])
    p, q = Square(), Circle(0.3)
    group = VGroup(p, q)
    built(Transform(p, Circle()), adds=[group])


def test_a_source_that_follows_something_is_refused_and_the_binding_on_a_replacements_target_builds(built) -> None:
    from palladion import UP, Circle, Dot, ReplacementTransform, Square
    from palladion.morph import Transform

    a, dot = Square(), Dot()
    a.always.next_to(dot, UP)
    with pytest.raises(NotImplementedError, match=r"of its source .* follows something .*Write "
                                                  r"ReplacementTransform\(a, b\) and put the binding on b"):
        _scene(Transform(a, Circle()), adds=[a, dot]).to_wire()
    a, b, dot = Square(), Circle(), Dot()
    a.always.next_to(dot, UP)
    b.always.next_to(dot, UP)
    built(ReplacementTransform(a, b), adds=[a, dot])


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
    ev = built(Transform(a, VGroup(b, c)), FadeIn(b), adds=[a])
    last = len(ev.frames) - 1
    assert ev.visible("b", last) and not any(ev.visible("c", f) for f in range(last + 1))
    a, b, c = VGroup(Square(), Circle()), Triangle(), Square(0.5)
    owner = Owned(b, key="owner")
    c.node.key = "c"
    ev = built(Transform(a, VGroup(b, c)), FadeIn(owner), adds=[a])
    assert ev.visible("owner", len(ev.frames) - 1) and not ev.visible("c", len(ev.frames) - 1)


def test_a_fade_of_the_source_writes_its_results_and_a_clip_on_them_by_another_item_is_refused(built) -> None:
    """The results' nodes are their transform's, read only, and the plain FadeOut that
    reads them through the source writes their opacity as well (the read-only owner for
    the compile is the item that holds both); any other item's clip on them is refused by
    the one text."""
    from palladion import RED, Circle, FadeOut, FadeToColor, Square, Triangle, VGroup
    from palladion.mobject import Mobject
    from palladion.morph import Transform

    a = Square()
    t = Transform(a, VGroup(Triangle(), Circle()))
    built(t, FadeOut(a), adds=[a])
    a = Square()
    t = Transform(a, VGroup(Triangle(), Circle()))
    scene = _scene(t, adds=[a])
    scene.to_wire()
    scene.timeline = Sequential(t, FadeOut(a), FadeToColor(Mobject(t._nodes[1]), RED))
    with pytest.raises(NotImplementedError, match=r"FadeToColor at .*, writing fill_color on a result, .*" + REFUSED):
        scene.to_wire()


@pytest.mark.xfail(strict=True, reason="a base edit is guarded by its handle's own mark (`handle._guard_edit`), and a "
                                       "new handle on a result's node has none: consulting the node's mark is "
                                       "handle.py's, V3's")
def test_a_base_edit_of_a_result_through_a_handle_on_its_node_is_refused() -> None:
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


def test_a_first_targets_paint_written_after_the_later_link_read_it_is_refused_and_a_plain_animation_builds(
        built) -> None:
    from palladion import Succession
    from palladion.rate import smooth
    from palladion.timeline import Wait

    with pytest.raises(NotImplementedError, match=r"is written after this morph read it .*change the target's paint "
                                                  r"with a plain animation of the Sequential, before the first "
                                                  r"Transform"):
        _painted_chain(lambda b: Succession(b.animate.set_fill(opacity=1.0), Wait(0.1), rate_func=smooth)).to_wire()
    _painted_chain(lambda b: b.animate.set_fill(opacity=1.0)).to_wire()


def test_a_first_targets_paint_the_compile_cannot_prove_is_refused_and_a_plain_animation_builds() -> None:
    from palladion import ValueTracker

    tracker = ValueTracker(1.0)
    with pytest.raises(NotImplementedError, match=r"to a value the compile cannot prove where the morph samples it.*"
                                                  r"change it with a plain animation the Sequential orders before "
                                                  r"the Transform"):
        _painted_chain(lambda b: b.animate.set_fill(opacity=tracker.live.get_value())).to_wire()
    _painted_chain(lambda b: b.animate.set_fill(opacity=1.0)).to_wire()


@pytest.mark.parametrize("where", ["between", "after"])
def test_a_third_item_writing_a_result_beside_its_fade_in_one_sequential_is_refused(where) -> None:
    """With a plain FadeOut of the source in the Sequential, the results' read-only owner
    for the compile is that Sequential (so the fade writes them); a third item in it that
    writes a result's node by the node itself is still refused, by name."""
    from palladion import RIGHT, Circle, FadeOut, Square
    from palladion.mobject import Mobject
    from palladion.morph import Transform

    a = Square()
    t = Transform(a, Circle())
    scene = _scene(t, adds=[a])
    scene.to_wire()
    third = Mobject(t._nodes[0]).animate.shift(RIGHT)
    items = [t, third, FadeOut(a)] if where == "between" else [t, FadeOut(a), third]
    scene.timeline = Sequential(*items)
    with pytest.raises(NotImplementedError, match=r"AnimationBuilder at .*, writing translation on a result, .*"
                                                  + REFUSED):
        scene.to_wire()


def test_a_padded_target_member_whose_geometry_an_animation_changed_is_refused_and_as_many_members_build(
        built) -> None:
    """The faded copy of a repeated target member is the member's authored outline under
    its evaluated placement; a warp or a reveal of the member before the play changes its
    geometry, which the copy would not carry, so that padding is refused."""
    from palladion import ApplyPointwiseFunction, Circle, Create, Square, Triangle, VGroup
    from palladion.morph import Transform

    for before in (lambda b: ApplyPointwiseFunction(lambda p: 1.5 * p, b), lambda b: Create(b)):
        a, b = VGroup(Square(), Circle(), Triangle()), Square()
        with pytest.raises(NotImplementedError, match=r"faded copy .*changes its geometry .*give the target as many "
                                                      r"members as the source"):
            _scene(before(b), Transform(a, b), adds=[a]).to_wire()
        a, b = VGroup(Square(), Circle(), Triangle()), VGroup(Square(), Square(0.5), Square(0.3))
        built(before(b), Transform(a, b), adds=[a])
