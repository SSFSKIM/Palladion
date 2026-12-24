"""Native groups: the member start is a real cut, including the reads through a live box."""

from fractions import Fraction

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


def test_two_moves_of_a_shared_lagged_clip_add_up(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a = P.Square(key="a")
    s.add(a)
    s.timeline = P.LaggedStart(a.animate.shift(P.RIGHT), P.Wait(1), a.animate.shift(P.UP), lag_ratio=.5)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    for f in range(20):
        assert _centre(ev, "a", f) == pytest.approx([P.smooth(min(f / 10, 1)), P.smooth(max(f / 10 - 1, 0))], abs=1e-6), f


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


@pytest.mark.parametrize("beside", [False, True])
def test_a_nested_replacement_in_a_fractional_beat_hands_over_at_its_own_end(pld_ir, tmp_path, beside):
    a, b, c = P.Square(key="a"), P.Circle(key="b"), P.Triangle(key="c")
    g = P.VGroup(a, c)
    s = P.Scene(fps=10)
    s.add(g)
    change = P.Succession(P.ReplacementTransform(a, b), P.Wait(1))
    beat = P.LaggedStart(change, P.Wait(.14), lag_ratio=1, key="beat")
    s.timeline = P.Parallel(beat, g.animate.shift(P.UP).at(1)) if beside else beat
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["beat"] == (0, 21)
    assert not ev.visible("a", 10) and ev.visible("b", 10)
    assert _centre(ev, "b", 20) == pytest.approx([0, int(beside)])


@pytest.mark.parametrize("duration, end, join", [(.56, 10, 5), (.54, 11, 6)])
def test_a_branch_and_its_successor_share_the_instant_groups_solved_end(pld_ir, tmp_path, duration, end, join):
    a, b = P.Square(key="a"), P.Circle(key="b")
    s = P.Scene(fps=10)
    s.add(a)
    rise = a.animate(run_time=duration, key="rise").shift(P.UP)
    branch = P.Succession(P.Wait(.5), rise, key="branch")
    beat = P.AnimationGroup(P.Add(b), branch, key="beat").until(end / 10)
    s.timeline = P.Sequential(beat, a.animate(key="next").shift(P.RIGHT))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["beat"] == ev.spans["branch"] == (0, end)
    assert ev.spans["rise"] == (join, end)
    assert ev.spans["next"] == (end, end + 10)
    assert _centre(ev, "a", end) == pytest.approx([0, 1])


@pytest.mark.parametrize("reverse", [False, True])
@pytest.mark.parametrize("tail, pin, join, end", [(.14, False, 10, 11), (.16, False, 11, 12), (.14, True, 11, 12)])
def test_a_follower_can_pin_a_fractional_beats_member_boundary(pld_ir, tmp_path, tail, pin, join, end, reverse):
    a, b = P.Square(), P.Circle()
    s = P.Scene(fps=10)
    s.add(a, b)
    first = a.animate(key="first").shift(P.UP)
    beat = P.LaggedStart(first, P.Wait(tail), lag_ratio=1, key="beat")
    follower = b.animate(key="follower").shift(P.RIGHT).at(first.end)
    if pin:
        follower.until(2.1)  # The handoff must land at 11, forcing the beat to its longer legal length.
    s.timeline = P.Parallel(follower, beat) if reverse else P.Parallel(beat, follower)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["beat"] == (0, end)
    assert ev.spans["first"] == (0, join)
    assert ev.spans["follower"] == (join, join + 10)


@pytest.mark.parametrize("end", [0, 1])
def test_a_subframe_group_can_fold_or_release_at_the_same_named_cut(pld_ir, tmp_path, end):
    a, b = P.Square(key="a"), P.Circle(key="b")
    s = P.Scene(fps=10)
    s.add(a, b)
    first = a.animate(run_time=.03).shift(P.RIGHT)
    second = a.animate(run_time=.03, key="second").shift(P.UP)
    beat = P.LaggedStart(first, second, lag_ratio=1, key="beat").until(end / 10)
    s.timeline = P.Parallel(b.animate(key="read").move_to(a).at(second.start), beat)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["beat"] == (0, end)
    assert ev.spans["second"] == (end, end)
    assert ev.spans["read"] == (end, end + 10)
    assert _centre(ev, "b", end + 10) == pytest.approx([1, 1])


@pytest.mark.parametrize("nested", [False, True])
def test_an_instant_sibling_preserves_the_shorter_branch_clock(pld_ir, tmp_path, nested):
    def make(add):
        a = P.Square(key="a")
        scene = P.Scene(fps=10)
        scene.add(a)
        rise = a.animate(run_time=.5, key="rise").shift(P.UP)
        branch = P.Succession(P.Succession(rise) if nested else rise, P.Wait(.24), key="short")
        others = [P.Add(P.Circle())] if add else []
        scene.timeline = P.AnimationGroup(*others, branch, P.Wait(.76))
        return Evaluated(pld_ir.exe, scene, tmp_path, name=f"add_{add}")

    original, edited = make(False), make(True)
    for ev in (original, edited):
        assert ev.spans["short"] == (0, 7)
        assert ev.spans["rise"] == (0, 5)
    for f in range(9):
        assert _centre(edited, "a", f) == pytest.approx(_centre(original, "a", f))


@pytest.mark.parametrize("seconds, frames", [(.15, 2), (.35, 4), (Fraction(7, 20), 4)])
def test_an_independent_branch_rounds_half_frames_toward_the_later_frame(pld_ir, tmp_path, seconds, frames):
    a = P.Square()
    scene = P.Scene(fps=10)
    scene.add(a)
    rise = a.animate(run_time=seconds, key="rise").shift(P.UP)
    scene.timeline = P.AnimationGroup(P.Add(P.Circle()), P.Succession(rise), P.Wait(1))
    ev = Evaluated(pld_ir.exe, scene, tmp_path)
    assert ev.spans["rise"] == (0, frames)


def test_an_explicit_duration_does_not_stretch_instant_edits(pld_ir, tmp_path):
    a, b = P.Square(key="a"), P.Circle(key="b")
    scene = P.Scene(fps=10)
    add = P.Add(a)
    hold = P.AnimationGroup(add, P.Add(b), run_time=1, key="hold_edits")
    scene.timeline = P.Parallel(hold, a.animate(key="rise").shift(P.UP).at(add.end))
    ev = Evaluated(pld_ir.exe, scene, tmp_path)
    assert ev.spans["hold_edits"] == (0, 10)
    assert ev.spans["rise"] == (0, 10)
    assert _centre(ev, "a", 10) == pytest.approx([0, 1])
