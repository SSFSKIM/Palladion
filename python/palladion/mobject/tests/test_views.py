"""Views of a handle (C3 AD6, AD7): `is_view` tells a view from a real handle, and
`at_start(h)` is `h` as it stands when the animation starts, read captured."""

from __future__ import annotations

import pytest

from palladion import mobject as M
from palladion.ir.schema_fb import ExprOp
from palladion.mobject import ValueTracker, VMobject, at_start
from palladion.mobject.handle import is_view
from palladion.theme import UP


def square() -> VMobject:
    return VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0], [0, 1, 0], [0, 0, 0]])


def _reads(exprs) -> list:
    out, stack = [], [x for x in exprs if hasattr(x, "op")]
    while stack:
        e = stack.pop()
        if e.op == ExprOp.Read:
            out.append(e.owner)
        stack.extend(e.args)
    return out


def test_is_view_tells_every_view_from_a_real_handle() -> None:
    s, t = square(), ValueTracker(1)
    seen = []

    class Probe(VMobject):
        def probe(self):
            seen.append(is_view(self))
            return self

    p = Probe().set_points_as_corners([[0, 0, 0], [1, 0, 0]])
    p.animate.probe()
    assert seen == [True]  # a method of a `.animate` chain runs on a view
    assert not is_view(s) and not is_view(t) and not is_view(M.VGroup(s))
    assert is_view(s.live) and is_view(t.live) and is_view(at_start(s))
    assert is_view(s.animate._views.view(s))


def test_at_start_reads_are_captured_and_its_edits_refused() -> None:
    s = square()
    reads = _reads(at_start(s).get_center())
    assert reads and all(r.captured for r in reads)
    assert not any(r.captured for r in _reads(s.live.get_center()))
    assert at_start(s)._real is s and "at_start" in repr(at_start(s))
    with pytest.raises(TypeError, match="at_start"):
        at_start(s).shift(UP)
    t = ValueTracker(2)
    assert all(r.captured for r in _reads([at_start(t).get_value()]))
    with pytest.raises(TypeError, match="at_start"):
        at_start(t).set_value(3)


def test_at_start_reads_visible_and_z_index_captured() -> None:
    s = square()
    s.z_index = 2
    vis, z = at_start(s).visible, at_start(s).z_index
    for e in (vis, z):
        reads = _reads([e])
        assert reads and all(r.captured for r in reads)


@pytest.mark.parametrize("edit", [
    lambda v: v.fade_to("#FF0000", 0.5), lambda v: v.scale(2), lambda v: v.stretch(2, 0), lambda v: v.flip(),
    lambda v: v.set_fill("#FF0000"), lambda v: v.set_stroke(width=8), lambda v: v.set_color("#FF0000"),
    lambda v: v.set_opacity(0.5), lambda v: v.move_to([1, 0, 0]), lambda v: v.rotate(1.0),
    lambda v: v.set_background_stroke(color="#FF0000"), lambda v: v.set_stroke("#FF0000", background=True)],
    ids=["fade_to", "scale", "stretch", "flip", "set_fill", "set_stroke", "set_color", "set_opacity", "move_to",
         "rotate", "set_background_stroke", "set_stroke background"])
@pytest.mark.parametrize("view", [at_start, lambda h: h.live], ids=["at_start", "live"])
def test_every_edit_of_a_read_only_view_is_refused(view, edit) -> None:
    with pytest.raises(TypeError, match="read of the engine's state"):
        edit(view(square()))


def test_a_group_of_live_views_reads_its_members_boxes_as_the_live_group_does() -> None:
    """Manim's group box is its members': `VGroup(a.live, b.live)` reads the box
    `VGroup(a, b).live` reads, each member's box read live and combined."""
    a, b = square(), square().shift((3, 1, 0))
    plain, live = M.VGroup(a.live, b.live), M.VGroup(a, b).live
    for read in (lambda g: g.get_center(), lambda g: g.get_corner((1, -1, 0)), lambda g: g.get_top(),
                 lambda g: [g.get_extremum_along_dim(dim=0, key=1)], lambda g: [g.width, g.height]):
        assert [str(x) for x in read(plain)] == [str(x) for x in read(live)]
    assert _reads(plain.get_center())  # read through the engine, never numbers
    # beside a real member: its box is its base points'
    c = square().shift((-2, 0, 0))
    got = M.VGroup(a.live, c).get_left()
    assert "Min" in str(got[0]) and "-2" in str(got[0])
    with pytest.raises(NotImplementedError, match="points"):  # a read of points stays refused
        M.VGroup(a.live, b.live).get_all_points()


def test_always_gives_back_the_object_where_it_is_made() -> None:
    import palladion as P

    k = P.ValueTracker(0)
    ball = P.Dot((k.value, 0, 0))
    made = P.Square(.4)
    assert made.always.next_to(ball, P.UP) is made
    made.shift(P.UP)  # a plain edit, as in `P.Square(.4).always.next_to(ball, P.UP).shift(P.UP)`
    chained = P.Square(.4).always.next_to(ball, P.UP).shift(P.UP)
    assert str(chained.node.base("translation")) == str(made.node.base("translation"))
    assert "read(" in str(made.node.base("translation")[0])
    s = P.Scene(fps=30)
    s.add(ball)
    s.play(P.FadeIn(P.Square(.4).always.next_to(ball, P.UP)), k.animate.set_value(2))
    s.to_wire()


def test_a_views_private_attributes_hold_views_of_its_family_alone() -> None:
    """What a view copies of its handle: a handle anywhere but in a private attribute as its view, there only one of the
    family (a private attribute may keep another's handle); a later value again, one unchanged not."""
    part, other, icon = square(), square(), square()
    whole = M.VGroup(part)
    whole.name, whole.icon, whole._first, whole._other, whole._pair = "w", icon, part, other, [part, other]
    views = whole.animate._views
    v = views.view(whole)
    assert v.name == "w" and v.icon is views.view(icon) and v._first is views.view(part) and v._other is other
    assert v._pair == [views.view(part), other] and v._made_from["_pair"] is whole._pair
    made = v._made_from
    v.__dict__.update(name="own", icon=None)
    whole._other, whole.size, whole.late = part, 3, icon
    views._bind(v, whole, dict(whole.__dict__), made)
    assert (v.name, v.icon) == ("own", None) and v._other is views.view(part) and v.size == 3 and v.late is views.view(icon)
