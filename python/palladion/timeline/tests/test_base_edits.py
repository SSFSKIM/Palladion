"""BASE_EDIT_AFTER_TIMELINE leaves the handle as it was (C3 AD2), and a scene with no
timeline still finds the trackers it reads (AD6)."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion import mobject as M
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C
from palladion.theme.colors import RED

from .test_animate import square


def taken(*handles) -> TL.Scene:
    s = TL.Scene(fps=30)
    s.add(*handles)
    s.timeline = TL.Sequential(*(h.animate.shift(C.UP) for h in handles))
    return s


@pytest.mark.parametrize("edit", [
    lambda a: a.shift(C.RIGHT),
    lambda a: a.scale(2),
    lambda a: a.rotate(1.0),
    lambda a: a.set_points_as_corners([[0, 0, 0], [2, 0, 0], [2, 2, 0]]),
    lambda a: a.add_line_to([5.0, 5.0, 0.0]),
    lambda a: a.reverse_points(),
    lambda a: a.make_smooth(),
], ids=["shift", "scale", "rotate", "set_points_as_corners", "add_line_to", "reverse_points", "make_smooth"])
def test_a_refused_base_edit_leaves_the_handle_as_it_was(edit) -> None:
    a = square()
    taken(a)
    before = np.array(a.points), tuple(a.node.translation), tuple(a.node.scale), a.node.angle
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        edit(a)
    after = np.array(a.points), tuple(a.node.translation), tuple(a.node.scale), a.node.angle
    np.testing.assert_array_equal(before[0], after[0])
    assert before[1:] == after[1:]


def test_visible_is_a_base_edit_refused_before_it_changes() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    taken(b)
    g = M.VGroup(a, b)
    base = a.node.visible
    for h in (b, g):
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
            h.visible = False
    assert (a.visible, b.visible, a.node.visible, b.node.visible) == (True, True, base, base)


def test_the_live_view_refuses_visible() -> None:
    a = square()
    taken(a)
    base = a.node.visible
    with pytest.raises(TypeError, match="live"):
        a.live.visible = False
    assert a.visible is True and a.node.visible == base


def test_an_edit_of_a_family_with_one_taken_member_changes_none_of_it() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    taken(b)
    g = M.VGroup(a, b)
    pa, pb = np.array(a.points), np.array(b.points)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        g.shift(C.RIGHT)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        g.set_color(RED)
    np.testing.assert_array_equal(a.points, pa)
    np.testing.assert_array_equal(b.points, pb)
    assert a.get_fill_color() != RED


def test_a_change_of_a_taken_collections_members_is_refused_before_it_changes() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    g = M.VGroup(a)
    s = TL.Scene(fps=30)
    s.add(g)
    s.timeline = TL.Sequential(g.animate.shift(C.UP))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        g.add(b)
    assert g.submobjects == [a]
    s.to_wire()  # the hand-over still settles membership


def test_a_scene_with_no_timeline_puts_the_trackers_it_reads_on_it() -> None:
    s = TL.Scene(fps=30)
    s.add(square().shift(C.RIGHT * M.ValueTracker(2).value))
    s.to_wire()


def test_an_edit_of_a_parent_alone_checks_only_the_parent() -> None:
    a, b = square(), square(at=(2.0, 0.0))
    taken(b)
    a.add(b)  # a's member b is the timeline's; a is not
    a.set_fill(RED, family=False)
    assert a.get_fill_color() == RED
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        a.set_fill(RED)


@pytest.mark.parametrize("edit", [
    lambda a, b: a.submobjects.append(b),
    lambda a, b: a.submobjects.__setitem__(slice(None), [b]),
    lambda a, b: setattr(a, "submobjects", [b]),
    lambda a, b: a.add(b),
], ids=["submobjects.append", "submobjects[:] =", "submobjects =", "add"])
def test_a_refused_change_of_members_names_the_membership_remedy(edit) -> None:
    a, b = square(), square(at=(2.0, 0.0))
    taken(a)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        edit(a, b)
    # `.animate` changes no members: the remedy is the membership one, not `mob.animate.append(...)`
    assert "FadeIn(x)" in str(e.value) and not re.search(r"mob\.animate\.[a-z_]+\(", str(e.value))
    assert a.submobjects == []
