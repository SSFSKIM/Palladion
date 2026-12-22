"""An ordinary Python copy of a played handle must not silently take the base pose."""

import copy

import numpy as np
import pytest

from palladion import Circle, Dot, FadeIn, InWorld, MathTex, RIGHT, Scene, Square, UP, VGroup
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads


@pytest.fixture(autouse=True)
def reset_reads():
    yield
    plain_reads.HOOK[0] = None


@pytest.mark.parametrize("clone", [copy.deepcopy, copy.copy, lambda a: a.copy(), lambda a: a.deepcopy()])
def test_an_independent_copy_is_taken_at_the_played_pose(pld_ir, clone):
    original = Square()
    scene = Scene(fps=10)
    scene.add(original)
    scene.play(original.animate.shift(2 * RIGHT))
    other = clone(original)
    assert other.node is not original.node
    np.testing.assert_allclose(other.get_center(), 2 * RIGHT)
    other.shift(UP)
    scene.play(FadeIn(other))
    scene.play(original.animate.shift(RIGHT))
    np.testing.assert_allclose(other.get_center(), 2 * RIGHT + UP)
    np.testing.assert_allclose(original.get_center(), 3 * RIGHT)
    built = pld_ir.build(scene)
    assert built.returncode == 0, built.stderr


@pytest.mark.parametrize("first", ["member", "group"])
@pytest.mark.parametrize("selection", [True, False])
def test_deepcopy_preserves_aliases_across_the_placed_family(first, selection):
    a, b = Square(), Circle().shift(UP)
    g = VGroup(a, b)
    scene = Scene(fps=10)
    scene.play(g.animate.shift(RIGHT))
    if selection:
        g = VGroup(a, b)  # new, but both selected members have played
    if first == "member":
        item, group, again = copy.deepcopy([a, g, a])
    else:
        group, item, again = copy.deepcopy([g, a, a])
    assert item is group[0] is again
    np.testing.assert_allclose(item.get_center(), RIGHT)
    np.testing.assert_allclose(group[1].get_center(), RIGHT + UP)


def test_deepcopy_does_not_turn_an_unknown_pose_into_a_fixed_base():
    d = Dot()
    d.add_updater(lambda m, dt: m.shift(dt * RIGHT))
    scene = Scene(fps=10)
    scene.add(d)
    scene.wait(1.)
    with pytest.raises(DiagnosticError) as e:
        copy.deepcopy(d)
    assert e.value.code == "PLAY_READ_UNKNOWN"


@pytest.mark.parametrize("member_first", [False, True])
def test_copying_an_owner_keeps_the_member_placed_exactly_once(member_first):
    a = Square()
    owner = InWorld(a)
    scene = Scene(fps=10)
    scene.add(owner)
    scene.play(owner.animate.shift(2 * RIGHT))
    if member_first:
        member, group = copy.deepcopy([a, owner])
    else:
        group, member = copy.deepcopy([owner, a])
    assert member is group.submobjects[0] and member.node.parent is group.node
    np.testing.assert_allclose(member.get_center(), 2 * RIGHT)


@pytest.fixture
def structures():
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        yield


@pytest.mark.parametrize("selection_first", [False, True])
@pytest.mark.parametrize("declare", ["before", "after", "read_part", "lazy"])
def test_selection_and_played_equation_share_one_placed_glyph(selection_first, declare, structures):
    eq = MathTex("abc")
    if declare == "before":
        eq.declare_glyphs()
    scene = Scene(fps=10)
    scene.play(eq.animate.shift(2 * RIGHT))
    sel = eq.select_tex("b")
    if declare == "after":
        eq.declare_glyphs()
    if declare == "read_part":
        np.testing.assert_allclose(eq[0].get_center(), 2 * RIGHT, atol=1e-10)
    if selection_first:
        part, equation = copy.deepcopy([sel, eq])
    else:
        equation, part = copy.deepcopy([eq, sel])
    np.testing.assert_allclose(equation.get_center(), 2 * RIGHT, atol=1e-10)
    glyph = part[0]
    assert glyph is equation.declare_glyphs()[1] and glyph is not sel[0]
    assert glyph.node.parent is equation.node
    center = glyph.get_center()
    np.testing.assert_allclose(sel.get_center(), center, atol=1e-10)
    np.testing.assert_allclose(sel[0].get_center(), center, atol=1e-10)
    equation.shift(UP)
    np.testing.assert_allclose(part.get_center(), center + UP)
    np.testing.assert_allclose(eq.get_center(), 2 * RIGHT, atol=1e-10)


@pytest.mark.parametrize("order", ["owner", "member", "shallow"])
def test_member_played_in_a_collection_rejoins_its_copied_owner_once(order):
    a = Square()
    owner = InWorld(a).shift(3 * RIGHT)
    scene = Scene(fps=10)
    scene.add(owner)
    scene.play(VGroup(a).animate.shift(2 * RIGHT))
    detached = copy.copy(a)
    assert detached.node.parent is None
    np.testing.assert_allclose(detached.get_center(), 5 * RIGHT)
    if order == "member":
        member, group = copy.deepcopy([a, owner])
    elif order == "owner":
        group, member, other = copy.deepcopy([owner, a, VGroup(a)])
        assert other[0] is member
    else:
        group = copy.copy(owner)
        member = group.submobjects[0]
    assert member is group.submobjects[0] and member.node.parent is group.node
    np.testing.assert_allclose(member.get_center(), 5 * RIGHT)
    group.shift(UP)
    np.testing.assert_allclose(member.get_center(), 5 * RIGHT + UP)
    np.testing.assert_allclose(a.get_center(), 5 * RIGHT)


def test_copy_of_new_collection_preserves_sharing_across_played_groups():
    a, b, c = Square(), Square(), Square()
    g1, g2 = VGroup(a, b), VGroup(a, c)
    scene = Scene(fps=10)
    scene.play(g1.animate.shift(RIGHT))
    scene.play(g2.animate.shift(UP))
    left, right = copy.copy(VGroup(g1, g2))
    assert left[0] is right[0] and left[0] is not a
    np.testing.assert_allclose(left[0].get_center(), RIGHT + UP)
    np.testing.assert_allclose(left[1].get_center(), RIGHT)
    np.testing.assert_allclose(right[1].get_center(), UP)


@pytest.mark.parametrize("clone", [copy.copy, copy.deepcopy])
@pytest.mark.parametrize("collection", [False, True])
def test_updating_owner_makes_a_copy_unknown_even_through_a_new_collection(clone, collection):
    a = Square()
    owner = InWorld(a)
    owner.add_updater(lambda m, dt: m.shift(dt * RIGHT))
    scene = Scene(fps=10)
    scene.add(owner)
    scene.wait(1.)
    with pytest.raises(DiagnosticError) as e:
        clone(VGroup(a) if collection else a)
    assert e.value.code == "PLAY_READ_UNKNOWN"
    assert e.value.file == __file__


@pytest.mark.parametrize("node_first", [False, True])
def test_played_owner_and_raw_node_share_one_copy(node_first):
    owner = InWorld(Square())
    scene = Scene(fps=10)
    scene.add(owner)
    scene.play(owner.animate.shift(2 * RIGHT))
    if node_first:
        node, group = copy.deepcopy([owner.node, owner])
    else:
        group, node = copy.deepcopy([owner, owner.node])
    assert group.node is node and node is not owner.node
    assert group.submobjects[0].node.parent is node
    np.testing.assert_allclose(group.get_center(), 2 * RIGHT)


def test_a_second_play_on_a_late_selection_moves_the_equations_own_glyph(structures):
    eq = MathTex("abc")
    scene = Scene(fps=10)
    scene.play(eq.animate.shift(2 * RIGHT))
    selection = eq.select_tex("b")
    center = selection.get_center()
    scene.play(selection.animate.shift(UP))
    copied, part = copy.deepcopy([eq, selection])
    assert part[0] is copied.declare_glyphs()[1]
    np.testing.assert_allclose(part.get_center(), center + UP)


@pytest.mark.parametrize("order", ["group", "member-first"])
def test_a_copied_path_and_paint_take_their_reads_from_the_copy(pld_ir, order):
    from palladion import Add, Line
    from palladion.animation.tests.golden import Evaluated

    a = Dot(fill_opacity=.25)
    f = Line(UP, a.live.get_center(), expression_points=True).set_stroke(opacity=a.live.get_fill_opacity())
    g = VGroup(f, a)
    s = Scene(fps=10)
    s.add(g)
    s.play(a.animate.shift(RIGHT))
    if order == "group":
        other, leader = g.copy()
    else:
        other, leader = copy.deepcopy([f, a])
    other.node.key = "line"
    s.play(Add(other, leader))
    s.play(a.animate.shift(RIGHT).set_fill(opacity=.75))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(ev.points("line", -1)[-1], RIGHT, atol=1e-12)
    assert ev.prop("line", "stroke_opacity", -1) == [.25]


@pytest.mark.parametrize("played", ["none", "member", "group", "selection"])
def test_an_independent_copy_follows_its_own_leader(pld_ir, played):
    import palladion as P
    from palladion.animation.tests.golden import Evaluated

    def center(ev, key, frame):
        pts = ev.points(key, frame)
        return (pts.min(0) + pts.max(0)) / 2

    s = P.Scene(fps=10)
    a = P.Dot()
    role = P.Group(a) if played == "selection" else a
    g = P.VGroup(a, P.Dot().move_to(role.live.get_center()))
    s.add(g)
    if played != "none":
        s.play((g if played == "group" else a).animate.shift(P.UP))
    saved = g.copy()
    saved[0].node.key, saved[1].node.key = "leader", "copy"
    s.play(P.Add(saved))
    s.play(P.Transform(a, P.Square().shift(P.RIGHT)))
    s.play(saved[0].animate.shift(P.LEFT))
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for frame in (-16, -11, -6, -1):
        np.testing.assert_allclose(center(ev, "copy", frame), center(ev, "leader", frame), atol=1e-12)


def test_copying_a_live_typeset_preserves_its_automatic_centering_in_a_flex(structures):
    from palladion import Flex
    from palladion.ir.schema_fb import PropertyId

    from .wiremodel import Model

    leader = Dot()
    label = MathTex("abc").move_to(leader.live.get_center())
    dot, other = VGroup(leader, label).copy()
    other.node.key = "text"
    s = Scene(fps=10)
    s.add(dot, Flex(other))
    s.wait(.1)
    model = Model(s.to_wire())
    # A slot positions text by its ink. For the dot at the origin,
    # the copied text's offset from its slot should be exactly zero.
    offset = model.value(model.node("text"), PropertyId.Translation, 0, {}, reads=lambda *a, **k: 0.)
    np.testing.assert_allclose(offset, 0., atol=1e-10)
