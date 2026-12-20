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


@pytest.mark.parametrize("form", ["disjoint", "instant"])
@pytest.mark.parametrize("duration, end", [(1.06, 10), (1.04, 11)])
def test_a_pinned_group_uses_its_solved_duration_not_a_rounded_sequence(pld_ir, tmp_path, duration, end, form):
    a = P.Square(key="a")
    s = P.Scene(fps=10)
    s.add(a)
    first = a.animate(run_time=0 if form == "instant" else .5, rate_func=P.linear).shift(P.RIGHT)
    second = a.animate(run_time=duration if form == "instant" else .5, rate_func=P.linear).shift(P.UP)
    group = P.AnimationGroup(first, second, lag_ratio=1 if form == "disjoint" else 0, run_time=duration, key="moves")
    s.timeline = P.Sequential(group.until(end / 10), P.Wait(.2))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["moves"] == (0, end)
    for f in range(end + 2):
        p = min(f / end, 1.)
        xy = [min(2*p, 1.), max(2*p - 1, 0.)] if form == "disjoint" else [1., p]
        assert _centre(ev, "a", f) == pytest.approx(xy), f


@pytest.mark.parametrize("instant", [False, True])
def test_a_group_does_not_gain_a_tail_hold_at_its_end_pin(pld_ir, instant):
    from palladion.timeline import solve

    a = P.Square()
    s = P.Scene(fps=10)
    s.add(a)
    first = a.animate(run_time=0 if instant else .5).shift(P.RIGHT)
    second = a.animate(run_time=1 if instant else .5).shift(P.UP)
    s.timeline = P.AnimationGroup(first, second, lag_ratio=0 if instant else 1).until(2)
    try:
        result = pld_ir.build(s)
    except solve.SolveRefused as e:
        assert e.code == "TIMING_CONFLICT"
    else:
        assert result.returncode and "TIMING_CONFLICT" in result.stderr


@pytest.mark.parametrize("lag", [.5, 1])
def test_a_mapped_group_still_names_the_collection_after_a_replacement(lag):
    from palladion.timeline.owners import OwnerRefused

    a, b, c = P.Square(), P.Circle(), P.Triangle()
    g = P.VGroup(a, c)
    s = P.Scene(fps=10)
    s.add(g)
    s.timeline = P.Sequential(P.ReplacementTransform(a, b),
                              P.LaggedStartMap(P.FadeOut, g, arg_creator=lambda m: (m,), lag_ratio=lag))
    with pytest.raises(OwnerRefused) as exc:
        s.to_wire()
    assert exc.value.owner is g


def test_an_internal_gap_is_not_an_authored_wait(pld_ir):
    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    s.timeline = P.LaggedStart(a.animate.shift(P.RIGHT), a.animate.shift(P.UP), lag_ratio=1.5, key="moves")
    P.Wait.set_default(run_time=.2)
    try:
        built = pld_ir.build(s)
        assert built.returncode == 0, built.stderr
        assert ("moves", 0, 25) in pld_ir.spans()
    finally:
        P.Wait.set_default()


def test_a_staggered_presence_edit_is_not_applied_at_the_groups_start():
    from palladion.ir.diagnostics import DiagnosticError

    s = P.Scene(fps=10)
    s.timeline = P.LaggedStart(P.Wait(1), P.Add(P.Square()), lag_ratio=.5)
    with pytest.raises(DiagnosticError, match="GROUP_INSTANT_JOIN"):
        s.to_wire()
    s.timeline = P.LaggedStart(P.Wait(1), P.Wait(0), lag_ratio=.5)
    s.to_wire()


@pytest.mark.parametrize("form", ["tree", "play"])
def test_retiming_the_group_preserves_the_initial_step_and_the_end_anchor(pld_ir, tmp_path, form):
    a, b = P.Square(key="a"), P.Square(key="b").shift(3 * P.RIGHT)
    s = P.Scene(fps=10)
    s.add(a, b)
    args = (a.animate(run_time=0).shift(P.RIGHT), a.animate(rate_func=P.linear).shift(P.UP))
    if form == "play":
        group = P.AnimationGroup(*args, key="moves")
        s.play(group, run_time=2)
        s.play(b.animate(key="after").move_to(a).at(group.end))
    else:
        group = P.AnimationGroup(*args, key="moves", run_time=2)
        s.timeline = P.Sequential(group, b.animate(key="after").move_to(a).at(group.end))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["moves"] == (0, 20) and ev.spans["after"] == (20, 30)
    for f in range(21):
        assert _centre(ev, "a", f) == pytest.approx([1, f / 20])
    assert _centre(ev, "b", 30) == pytest.approx([1, 1])
    assert s.to_wire() == (tmp_path / "scene.wire").read_bytes()
