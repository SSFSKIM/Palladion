"""Animations of a member drawn inside an owner (C3 V5): against Manim's goldens where
the member's geometry is Manim's own (`v5_owned`: an owner placed, scaled and turned
before the play), and on the arithmetic where it is not (a part of an equation, whose
outlines are the typesetter's: its box as the model evaluates it follows Manim's
formula for the animation)."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import (UP, Circumscribe, CyclicReplace, Flash, FocusOn, Indicate, Rotate, Rotating, SpinInFromNothing,
                       Swap, Wiggle)
from palladion.ir import schema_fb as fb
from palladion.rate import smooth, there_and_back, wiggle
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential

from . import golden

P_TRANSLATION = fb.PropertyId.Translation

CASES = golden.load("v5_owned")


def speedinfo(pairs) -> dict:  # the generator's `speedinfo`
    return {float(k): float(v) for k, v in pairs}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra={"speedinfo": speedinfo})


# -- a part of an equation: Manim's formula on the part's points, as the model evaluates them ----
FRAMES = range(0, 31)


@pytest.fixture
def fake():
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()) as p:
        yield p


def _equation():
    """An equation placed, scaled and turned before the timeline: its parts are drawn in
    its node's coordinates."""
    from palladion import MathTex

    return MathTex("x", "+", "y").scale(1.5).rotate(0.4).shift(C.LEFT + 0.5 * C.DOWN)


def _run(eq, *anims):
    from palladion.timeline.tests.test_animate_members import run

    return run([eq], [eq, *eq.declare_glyphs()], *anims)


def _rz(a) -> np.ndarray:
    return np.array([[math.cos(a), -math.sin(a), 0.0], [math.sin(a), math.cos(a), 0.0], [0.0, 0.0, 1.0]])


def _part(r, part, frame) -> np.ndarray:
    return np.concatenate([r.points(g, frame) for g in part.submobjects])


def _mid(p) -> np.ndarray:
    return (p.min(axis=0) + p.max(axis=0)) / 2


def _agrees(r, part, manim, whole: int = 0) -> None:
    """`part`'s points at each frame are `manim(S, c, t)` of its points `S` at frame
    `whole` (where it is drawn whole: the start, or an introducer's end) and their box's
    centre `c`."""
    S = _part(r, part, whole)
    c = _mid(S)
    for f in FRAMES:
        np.testing.assert_allclose(_part(r, part, f), manim(S, c, f / 30), rtol=0, atol=1e-9, err_msg=f"frame {f}")


def test_indicate_of_a_part_scales_it_about_its_centre(fake) -> None:
    eq = _equation()
    r = _run(eq, Indicate(eq[1]))
    _agrees(r, eq[1], lambda S, c, t: c + (1 + 0.2 * there_and_back(t)) * (S - c))


def test_rotate_of_a_part_turns_it_about_its_centre(fake) -> None:
    eq = _equation()
    r = _run(eq, Rotate(eq[1], 1.0))
    _agrees(r, eq[1], lambda S, c, t: c + (S - c) @ _rz(smooth(t) * 1.0).T)


def test_wiggle_of_a_part_scales_and_turns_it_about_its_centre(fake) -> None:
    eq = _equation()
    r = _run(eq, Wiggle(eq[1], scale_value=1.5, rotation_angle=0.3, n_wiggles=2, run_time=1))

    def manim(S, c, t):
        a = smooth(t)
        s = 1 + 0.5 * there_and_back(a)
        return c + s * (S - c) @ _rz(wiggle(a, 2) * 0.3).T

    _agrees(r, eq[1], manim)


def test_spin_in_from_nothing_of_a_part_spirals_it_from_its_centre(fake) -> None:
    eq = _equation()
    r = _run(eq, SpinInFromNothing(eq[1], angle=2.0))
    _agrees(r, eq[1], lambda S, c, t: c + smooth(t) * (S - c) @ _rz((smooth(t) - 1) * 2.0).T, whole=30)


def test_swap_of_two_parts_moves_each_along_the_arc(fake) -> None:
    eq = _equation()
    r = _run(eq, Swap(eq[0], eq[2]))
    starts = [_part(r, eq[i], 0) for i in (0, 2)]
    centres = [_mid(p) for p in starts]
    for j, (S, s, e) in enumerate(zip(starts, centres, centres[::-1], strict=True)):
        v = e - s  # Manim's path_along_arc, a quarter turn: w = v / 2 + (OUT x v / 2) / tan(arc / 2)
        w = v / 2 + np.cross(C.OUT, v / 2) / math.tan(math.pi / 4)
        for f in FRAMES:
            a = smooth(f / 30)
            want = S + (w - _rz(a * math.pi / 2) @ w)
            np.testing.assert_allclose(_part(r, eq[(0, 2)[j]], f), want, rtol=0, atol=1e-9, err_msg=f"frame {f}")


def test_cyclic_replace_of_a_part_and_a_shape_at_the_root(fake) -> None:
    """One subject drawn inside the equation, one at the scene's root: each moves in the
    coordinates it is drawn in, the same scene vector."""
    from palladion import Square

    eq = _equation()
    sq = Square(0.5).shift((2.0, 1.0, 0.0))
    s = Scene(fps=30)
    s.add(eq, sq)
    anim = CyclicReplace(eq[1], sq, path_arc=0.005)
    anim.key = "a0"
    s.timeline = Sequential(anim)
    from palladion.timeline.tests.test_animate_members import Run

    r = Run(s, [eq, *eq.declare_glyphs(), sq], ["a0"])
    S = _part(r, eq[1], 0)
    v = _mid(r.points(sq, 0)) - _mid(S)
    for f in FRAMES:
        np.testing.assert_allclose(_part(r, eq[1], f), S + smooth(f / 30) * v, rtol=0, atol=1e-9, err_msg=f"frame {f}")


def test_what_flash_and_focus_on_make_is_placed_at_the_part_s_centre(fake) -> None:
    eq = _equation()
    flash, focus = Flash(eq[1], num_lines=3, key="fl"), FocusOn(eq[1], run_time=1, key="fo")
    r = _run(eq, flash, focus)
    c = _mid(_part(r, eq[1], 0))
    for line in flash.lines:
        for f in (0, 15, 29):
            np.testing.assert_allclose(r.pl.prop(line, P_TRANSLATION, f), c, rtol=0, atol=1e-9)
    for f in range(30, 60, 5):  # the spotlight's translation goes from the origin to the focus
        np.testing.assert_allclose(r.pl.prop(focus.mobject, P_TRANSLATION, f), smooth((f - 30) / 30) * c, rtol=0,
                                   atol=1e-9)


def test_circumscribe_frames_a_part_by_its_box(fake) -> None:
    """Manim's `SurroundingRectangle(part, buff)`: the part's box, `buff` wider on each
    side. The frame is drawn at unit size and carried there by its translation and scale."""
    eq = _equation()
    frame = Circumscribe(eq[1], buff=0.2, key="c")
    frame.animations[0].key = "m0"
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(frame)
    from palladion.timeline.tests.test_animate_members import Run

    r = Run(s, [eq, *eq.declare_glyphs()], ["m0"])
    S = _part(r, eq[1], 0)
    for f in (0, 10, 29):
        np.testing.assert_allclose(r.pl.prop(frame.frame, P_TRANSLATION, f), _mid(S), rtol=0, atol=1e-9)
        np.testing.assert_allclose(r.pl.prop(frame.frame, fb.PropertyId.Scale, f),
                                   [*(S.max(axis=0) - S.min(axis=0) + 0.4)[:2], 1.0], rtol=0, atol=1e-9)


def test_a_reveal_of_a_part_stays_refused(fake) -> None:
    """The walk reaches the part's glyphs (`reveal.declared`), and a glyph answers no
    `_reveal` until V6's `TypesetGlyph._reveal` (and V1's glyph trim properties): the
    refusal is the glyph's. `test_typeset_reveals.py` holds the frames it will draw."""
    from palladion import Create

    eq = _equation()
    s = Scene(fps=30)
    s.add(eq)
    s.timeline = Sequential(Create(eq[1]))
    with pytest.raises(NotImplementedError, match="cannot be revealed by proportion: it is a Glyph node"):
        s.to_wire()



# -- where a member's map cannot be written in its owner's coordinates: refused ---------------
def _member_scene(make, *, owner=None, pose=None):
    """`make(a, b, box)` on the timeline, `a` and `b` members of an owner (`golden.Owned`
    unless `owner` makes another) placed, scaled and turned unless `pose` edits it."""
    from palladion import Square, Triangle

    a, b = Square(1.0).shift((1.0, 0.5, 0.0)), Triangle().shift((-1.5, -0.5, 0.0))
    a.node.key = "a"
    box = (owner or golden.Owned)(a, b)
    (pose or (lambda o: o.scale(1.5).rotate(0.4).shift(C.LEFT)))(box)
    s = Scene(fps=30)
    s.add(box)
    s.timeline = make(a, b, box)
    return s


@pytest.mark.parametrize("make", [lambda a, b, box: Rotate(a, 1.0, axis=UP),
                                  lambda a, b, box: Rotating(a, 1.0, axis=C.RIGHT)],
                         ids=["Rotate", "Rotating"])
def test_a_turn_of_a_member_out_of_the_plane_is_refused(make) -> None:
    with pytest.raises(NotImplementedError, match=r"turns <.*> out of the plane, drawn inside Owned: .*the compile "
                                                  r"does not weigh that for a turn out of the plane yet"):
        _member_scene(make).to_wire()


@pytest.mark.parametrize("make", [lambda a, b, box: Wiggle(a), lambda a, b, box: SpinInFromNothing(a)],
                         ids=["Wiggle", "SpinInFromNothing"])
def test_a_turn_or_scale_of_a_layout_item_is_refused_and_a_move_builds(make) -> None:
    from palladion.layout import Flex

    def flex(*items):
        return Flex(*items, gap=0.25)

    with pytest.raises(NotImplementedError, match=r"turns or sizes <.*>, an item of a layout container: only a move "
                                                  r"is available"):
        _member_scene(make, owner=flex, pose=lambda o: o).to_wire()
    _member_scene(lambda a, b, box: CyclicReplace(a, b), owner=flex, pose=lambda o: o).to_wire()


def test_a_turn_under_an_owner_stretched_unevenly_is_refused() -> None:
    with pytest.raises(NotImplementedError, match=r"Wiggle turns <.*>, drawn inside <Owned.*stretched unevenly or "
                                                  r"turned out of the plane"):
        _member_scene(lambda a, b, box: Wiggle(a), pose=lambda o: o.stretch(2.0, 0)).to_wire()


def test_a_member_turn_beside_its_owners_uneven_stretch_is_refused_at_the_compile() -> None:
    from palladion.timeline import Parallel

    with pytest.raises(NotImplementedError, match=r"Wiggle turns Square 'a', drawn inside Owned, and "
                                                  r"AnimationBuilder stretches Owned unevenly"):
        _member_scene(lambda a, b, box: Parallel(box.animate.stretch(2.0, 0), Wiggle(a)),
                      pose=lambda o: o.scale(1.5).shift(C.LEFT)).to_wire()


def test_a_member_on_an_in_world_card_is_refused() -> None:
    from palladion.mobject.embed import InWorld

    with pytest.raises(NotImplementedError, match=r"Wiggle moves <.*>, drawn on the in-world plane of InWorld: this "
                                                  r"form does not move a member of an in-world card, even about "
                                                  r"pivots given as numbers"):
        _member_scene(lambda a, b, box: Wiggle(a), owner=InWorld, pose=lambda o: o).to_wire()


def test_a_direct_turn_about_out_after_a_turn_out_of_the_plane_is_refused() -> None:
    """Wiggle's turn is about the scene's OUT, like `.animate.rotate`'s: once the node's
    rotation is turned out of the plane its angle would turn it about its own normal."""
    from palladion import Square

    sq = Square(1.0)
    sq.node.key = "sq"
    s = Scene(fps=30)
    s.add(sq)
    s.timeline = Sequential(Rotate(sq, 1.0, axis=UP), Wiggle(sq))
    with pytest.raises(NotImplementedError, match=r"Wiggle turns Square 'sq' about OUT, and Rotate writes its "
                                                  r"rotation"):
        s.to_wire()


@pytest.mark.parametrize("where", ["on the scene", "a member"])
@pytest.mark.parametrize("make", [lambda m: Wiggle(m), lambda m: SpinInFromNothing(m, angle=2.0)],
                         ids=["Wiggle", "SpinInFromNothing"])
def test_a_turn_about_out_of_a_node_tilted_by_its_own_rotation_is_refused(make, where) -> None:
    """The node's `angle` turns it about its own normal, which its own `rotation` has
    tilted away from the scene's OUT: the kernel refuses `.animate.rotate` there by the
    node's base (`lowering._node_changes`), and so do the direct forms. (Before this
    check both built a picture off Manim's by up to 0.14 in x and y.)"""
    from palladion import Square

    tilted = golden.Owned(Square(1.0).shift((0.5, 0.25, 0.0)))
    tilted.rotate(0.7, axis=C.RIGHT)
    s = Scene(fps=30)
    s.add(tilted if where == "on the scene" else golden.Owned(tilted))
    s.timeline = Sequential(make(tilted))
    with pytest.raises(NotImplementedError, match=r"turns <.*> about the scene's OUT, whose node is turned by its "
                                                  r"own `rotation`"):
        s.to_wire()


def _wiggled(S, t, c):
    a = smooth(t)
    return c + (1 + 0.5 * there_and_back(a)) * (S - c) @ _rz(wiggle(a, 2) * 0.3).T


def test_wiggle_of_a_declared_glyph(fake) -> None:
    from palladion.timeline.tests.test_animate_members import agrees, run

    eq = _equation()
    g = eq.declare_glyphs()[2]
    r = run([eq], [eq, g], Wiggle(g, scale_value=1.5, rotation_angle=0.3, n_wiggles=2, run_time=1))
    agrees(r, [g], _wiggled)


def test_wiggle_of_a_member_under_axes(fake) -> None:
    """Axes are a grouping owner: their node holds no transform, and their members'
    nodes are drawn in it."""
    from palladion.plot import Axes
    from palladion.timeline.tests.test_animate_members import agrees, run

    ax = Axes(x_range=(-2, 2, 1), y_range=(-1, 1, 1), x_length=4, y_length=2)
    ax.scale(1.5).rotate(0.4).shift(C.LEFT)
    tip = ax.x_axis.tip
    r = run([ax], [ax, tip], Wiggle(tip, scale_value=1.5, rotation_angle=0.3, n_wiggles=2, run_time=1))
    agrees(r, [tip], _wiggled)


@pytest.mark.parametrize("order", ["beside", "before", "after"])
def test_a_move_along_a_path_of_a_member_whose_owner_may_move_during_it_is_refused(order) -> None:
    """The follower moves in its owner's coordinates as they stand when the move starts:
    an owner that moves beside the move would carry it off the path, and is refused when
    the move is planned; moved before or after it, the move builds."""
    from palladion import Line, MoveAlongPath
    from palladion.timeline import Parallel

    def make(a, b, box):
        move, turn = MoveAlongPath(a, Line((-1.0, -1.5, 0.0), (2.0, 1.0, 0.0))), box.animate.rotate(0.5)
        return {"beside": Parallel(move, turn), "before": Sequential(turn, move),
                "after": Sequential(move, turn)}[order]

    scene = _member_scene(make)
    if order == "beside":
        with pytest.raises(NotImplementedError, match=r"MoveAlongPath at .* moves <.*>, drawn inside Owned, which may "
                                                      r"move while it plays.*Move the owner before or after the move, "
                                                      r"or take the follower out of the owner"):
            scene.to_wire()
    else:
        scene.to_wire()


def test_a_move_of_a_member_whose_owners_transform_follows_an_expression_is_refused() -> None:
    """No writer, but the owner's angle follows a tracker: it can turn during the move."""
    from palladion import Line, MoveAlongPath
    from palladion.mobject import ValueTracker

    t = ValueTracker(0.0)

    def make(a, b, box):
        box.node.angle = t.value
        return Sequential(MoveAlongPath(a, Line((-1.0, -1.5, 0.0), (2.0, 1.0, 0.0))))

    with pytest.raises(NotImplementedError, match=r"MoveAlongPath at .* drawn inside Owned, which may move while it "
                                                  r"plays \(its angle, which follows an expression\)"):
        _member_scene(make).to_wire()


def _beside_a_scale(direct, by: float, *, before: bool = False):
    """The kernel's scene for a member's `.animate` beside a clip on its owner's scale
    (the V3 patch's header), with a direct form in the member's place: the owner scales
    by `by` over 2 s, the direct form starts at 1 s; `before`, the owner collapses to 0
    and then the form plays, in a Sequential."""
    from palladion.rate import linear
    from palladion.timeline import Parallel, Wait

    forms = {"CyclicReplace": lambda a, b: CyclicReplace(a, b), "Wiggle": lambda a, b: Wiggle(a),
             "SpinInFromNothing": lambda a, b: SpinInFromNothing(a)}

    def make(a, b, box):
        if before:
            return Sequential(box.animate.scale(0.0), forms[direct](a, b))
        return Parallel(box.animate(run_time=2, rate_func=linear).scale(by), Sequential(Wait(1), forms[direct](a, b)))

    return _member_scene(make, pose=lambda o: o)


@pytest.mark.parametrize("direct", ["CyclicReplace", "Wiggle", "SpinInFromNothing"])
@pytest.mark.parametrize("by", [-1.0, 0.0])
def test_a_direct_form_beside_a_clip_that_may_collapse_its_owner_is_refused(direct, by) -> None:
    """A direct form writes the member's change in its owner's coordinates as they stand
    when it starts, as a member's `.animate` does, and shares its gap: beside a flip or a
    shrink to 0 of the owner, that map may be singular there."""
    with pytest.raises(NotImplementedError, match=rf"{direct} at .* moves .* inside Owned, and a clip beside it may "
                                                  r"collapse that owner to a scale of 0: AnimationBuilder takes its "
                                                  r"scale from"):
        _beside_a_scale(direct, by).to_wire()


def test_a_direct_form_after_a_collapse_of_its_owner_is_refused() -> None:
    with pytest.raises(NotImplementedError, match=r"Wiggle at .* moves .* inside Owned, collapsed to a scale of 0 "
                                                  r"before it"):
        _beside_a_scale("Wiggle", 1.0, before=True).to_wire()


@pytest.mark.parametrize("direct", ["CyclicReplace", "Wiggle", "SpinInFromNothing"])
@pytest.mark.parametrize("by", [2.0, 0.5])
def test_a_direct_form_beside_a_clip_that_keeps_its_owner_uncollapsed_builds(direct, by) -> None:
    """The control: a scale of the owner beside the form that stays away from 0."""
    _beside_a_scale(direct, by).to_wire()


def test_a_direct_form_after_a_scale_that_leaves_its_owner_uncollapsed_builds() -> None:
    def make(a, b, box):
        return Sequential(box.animate.scale(0.5), Wiggle(a))

    _member_scene(make, pose=lambda o: o).to_wire()
