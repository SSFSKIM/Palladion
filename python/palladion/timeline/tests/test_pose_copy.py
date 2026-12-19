"""An ordinary Python copy of a played handle must not silently take the base pose."""

import copy

import numpy as np
import pytest

from palladion import Circle, Dot, FadeIn, InWorld, RIGHT, Scene, Square, UP, VGroup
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
