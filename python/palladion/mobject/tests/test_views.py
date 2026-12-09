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
