"""Native groups: the member start is a real cut, including the reads through a live box."""

import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


def _centre(ev, key, f):
    xy = ev.points(key, f)[:, :2]
    return (xy.min(axis=0) + xy.max(axis=0)) / 2


@pytest.mark.parametrize("lag", [1, 1.5])
@pytest.mark.parametrize("effect", ["relative", "capture", "reentry"])
def test_nonoverlapping_members_take_the_state_left_by_the_earlier_member(pld_ir, tmp_path, lag, effect):
    a = P.Square(key="a")
    b = P.Square(key="b").shift(3 * P.RIGHT)
    s = P.Scene(fps=10)
    s.add(a, b)
    if effect == "reentry":
        first, second = P.FadeOut(a), P.FadeIn(a)
    else:
        first = a.animate.shift(P.RIGHT)
        second = a.animate.shift(P.UP) if effect == "relative" else b.animate.move_to(a)
    g = P.LaggedStart(first, second, lag_ratio=lag, key="path")
    s.timeline = P.Sequential(g, P.Wait(.2))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    join = int(lag * 10)
    assert ev.spans["path"] == (0, join + 10)
    if effect == "reentry":
        if join > 10:
            assert not ev.visible("a", 11)
        assert ev.visible("a", join + 11)
    elif effect == "relative":
        for f, y in [(10, 0), (join, 0), (join + 5, .5), (join + 11, 1)]:
            assert _centre(ev, "a", f) == pytest.approx([1, y])
    else:
        assert _centre(ev, "b", join + 5) == pytest.approx([2, 0])
        assert _centre(ev, "b", join + 11) == pytest.approx([1, 0])


@pytest.mark.parametrize("group", [P.Parallel, P.AnimationGroup])
def test_an_instant_tracker_edit_precedes_the_read_of_a_box_it_drives(pld_ir, tmp_path, group):
    t = P.ValueTracker(0)
    a, b = P.Square(key="a"), P.Square(key="b").shift(3 * P.RIGHT)
    a.node.translation = (t.value, 0., 0.)
    s = P.Scene(fps=10)
    s.add(a, b)
    s.timeline = P.Sequential(group(t.animate(run_time=0).set_value(2), b.animate.move_to(a)), P.Wait(.2))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert _centre(ev, "a", 0) == pytest.approx([2, 0])
    assert _centre(ev, "b", 5) == pytest.approx([2.5, 0])
    assert _centre(ev, "b", 11) == pytest.approx([2, 0])


def test_a_whole_group_hold_is_not_silently_discarded_at_handoffs():
    dot = P.Dot()
    s = P.Scene(fps=10)
    s.add(dot)
    s.timeline = P.LaggedStart(P.Wait(1), dot.animate.shift(P.UP), lag_ratio=1, suspend_mobject_updating=True)
    with pytest.raises(NotImplementedError, match="hold.*each member"):
        s.to_wire()


def test_a_retimed_group_cannot_guess_a_capture_through_a_tracker():
    from palladion.ir.diagnostics import DiagnosticError

    t = P.ValueTracker(0)
    a, b = P.Square(), P.Square().shift(3 * P.RIGHT)
    a.node.translation = (t.value, 0., 0.)
    s = P.Scene(fps=10)
    s.add(a, b)
    s.timeline = P.AnimationGroup(t.animate(run_time=0).set_value(2), b.animate.move_to(a), rate_func=P.smooth)
    with pytest.raises(DiagnosticError, match="GROUP_INSTANT_JOIN.*Parallel"):
        s.to_wire()


def test_a_shared_lagged_clip_cannot_restart_a_later_move_from_before_the_first():
    from palladion.ir.diagnostics import DiagnosticError

    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    s.timeline = P.LaggedStart(a.animate.shift(P.RIGHT), P.Wait(1), a.animate.shift(P.UP), lag_ratio=.5)
    with pytest.raises(DiagnosticError, match="PROPERTY_CONFLICT.*Succession"):
        s.to_wire()
