"""Plain reads between plays agree with the package at the same cut."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.client import Client, Roots
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import membership, plain_reads, using_measure_provider
from palladion.runner.measure import DaemonMeasure
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401 (fixture)
from palladion.timeline.order import Order

from .pose_matrix import evaluated
from .read_programs import program, search


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _middle(ev, key):
    points = ev.points(key, -1)
    return (points.min(0) + points.max(0)) / 2


def _refused(read) -> str:
    with pytest.raises(DiagnosticError) as e:
        read()
    assert e.value.code == "PLAY_READ_UNKNOWN"
    return str(e.value)


def test_a_group_held_open_does_not_end_at_its_members_ends(pld_ir):
    """What waits for a group's end can hold it past its run time where a member has an interval
    of its own, so the edit after it is not known to come first."""
    s = P.Scene(fps=10)
    a = P.Dot(key="a")
    s.add(a)
    group = P.LaggedStart(P.Succession(P.Wait(1)), P.Wait(.8), lag_ratio=.5)
    s.play(group, P.Wait(3).until(group.end), a.animate(run_time=.2).shift(P.UP).at(group.end),
           a.animate(run_time=.2).move_to(P.RIGHT).at(2))
    assert "nothing says that one is over before the other starts" in _refused(a.get_center)
    s.wait(.1)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp), "a"), (1, 1, 0), atol=1e-9)


def test_a_step_comes_before_the_edits_that_start_with_it(pld_ir):
    s = P.Scene(fps=10)
    a = P.Dot(key="a")
    s.add(a)
    s.play(a.animate(run_time=0).shift(P.RIGHT), a.animate.move_to(P.UP), a.animate.set_fill(P.RED))
    got = a.get_center()
    s.wait(.1)
    np.testing.assert_allclose(got, (0, 1, 0), atol=1e-9)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp), "a"), got, atol=1e-9)


@pytest.mark.parametrize("first, second", [
    (lambda a, b: a.animate(run_time=0).move_to(b), lambda a, b: b.animate(run_time=0).shift(P.UP)),
    (lambda a, b: a.animate(run_time=0).next_to(P.ORIGIN, P.UP), lambda a, b: a.animate(run_time=.01).move_to(b)),
    (lambda a, b: P.VGroup(a, b).animate(run_time=0).move_to(P.UP), lambda a, b: a.animate(run_time=0).scale(2)),
], ids=["what it reads", "itself", "a member"])
@pytest.mark.parametrize("live", [False, True])
def test_steps_of_one_frame_each_find_what_the_one_before_left(pld_ir, first, second, live):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    a, b = P.Square(1, key="a").shift(P.LEFT), P.Square(1, key="b").shift((t.value if live else 1, 0, 0))
    s.add(a, b, t)
    s.play(P.Sequential(first(a, b), second(a, b)))
    got = {"a": a.get_center(), "b": b.get_center()}
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for key, center in got.items():
        np.testing.assert_allclose(center, _middle(ev, key), atol=1e-9, err_msg=key)


def test_a_step_reads_its_operand_before_the_next_step_moves_it(pld_ir):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    a, b = P.Dot(key="a"), P.Dot((t.value, 0, 0), key="b")
    s.add(a, b, t)
    s.play(P.Sequential(a.animate(run_time=0).move_to(b), b.animate(run_time=0).shift(P.UP)))
    np.testing.assert_allclose([a.get_center(), b.get_center()], [(1, 0, 0), (1, 1, 0)], atol=1e-9)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose([_middle(ev, "a"), _middle(ev, "b")], [(1, 0, 0), (1, 1, 0)], atol=1e-9)


def test_two_edits_that_may_share_a_frame_leave_the_reader_unknown():
    """0.06 s at 10 frames a second is no frame or one, as the solve needs."""
    s = P.Scene(fps=10)
    a, b = P.Dot(), P.Dot(P.RIGHT)
    s.add(a, b)
    s.play(P.Sequential(a.animate(run_time=.06).move_to(b), b.animate(run_time=0).shift(P.UP)))
    np.testing.assert_allclose(b.get_center(), (1, 1, 0), atol=1e-9)
    assert "P.Wait of a frame between" in _refused(a.get_center)


@pytest.mark.parametrize("rate", [P.linear, P.smooth, P.rush_from], ids=lambda r: r.__name__)
@pytest.mark.parametrize("long", [.2, .5, .7, 1.1, 1.3, 2, 2.9])
def test_a_succession_at_a_pace_of_its_own_leaves_each_member_what_the_one_before_left(pld_ir, long, rate):
    """Where each is on for some frames; the others are not known, or are as the package has them."""
    s = P.Scene(fps=10)
    a, b = P.Square(1, key="a").shift(P.LEFT), P.Dot(key="b")
    s.add(a, b)
    moves = a.animate(run_time=.4).shift(P.UP).scale(2), b.animate.move_to(a), a.animate(run_time=.6).move_to(b).shift(P.RIGHT)
    s.play(P.Succession(*moves, run_time=long, rate_func=rate))
    try:
        got = {"a": a.get_center(), "b": b.get_center()}
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN" and long < (2 if rate is P.linear else 2.9)
        return
    assert long > .5 or long == .5 and rate is P.rush_from  # its last member has most of the time
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for key, center in got.items():
        np.testing.assert_allclose(_middle(ev, key), center, atol=1e-9, err_msg=key)


def test_half_a_frame_is_no_frame(pld_ir):
    s = P.Scene(fps=10)
    a, b = P.Square(1, key="a").shift(P.RIGHT), P.Dot(key="b")
    s.add(a, b)
    s.play(P.Sequential(a.animate(run_time=.05).scale(2), b.animate(run_time=.05).move_to(a),
                        a.animate(run_time=0).shift(P.UP)))
    got = {"a": a.get_center(), "b": b.get_center()}
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for key, center in got.items():
        np.testing.assert_allclose(_middle(ev, key), center, atol=1e-9, err_msg=key)


def test_steps_beside_a_later_move_that_can_share_their_frame():
    s = P.Scene(fps=10)
    a, b = P.Dot(), P.Dot(P.RIGHT)
    s.add(a, b)
    s.play(P.Sequential(b.animate(run_time=0).move_to(a), a.animate(run_time=0).set_fill(P.RED)),
           a.animate(run_time=.04).shift(P.UP))
    _refused(b.get_center)


def test_an_instant_scale_of_a_new_shape_keeps_its_place(pld_ir):
    s = P.Scene(fps=10)
    a, new = P.Dot(key="a"), P.Square(1, key="new").shift(P.RIGHT)
    s.add(a)
    s.play(P.ReplacementTransform(a, new))
    s.play(new.animate(run_time=0).scale(2))
    assert new.width == pytest.approx(2)
    s.wait(.1)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp), "new"), (1, 0, 0), atol=1e-9)


def test_words_that_slip_keep_two_steps_on_two_frames(pld_ir):
    """The first waits for what is before it, and the second comes at its own moment: the read finds the frames that the film has, and has nothing wait."""
    from palladion_materializer.blobstore.local import BlobStore

    s = P.Scene(fps=10)
    s.rehearse, s.blob_store = True, BlobStore(pld_ir.tmp / "blobs")
    voice = s.narrate("voice", "one two three four five")
    a, b = P.Dot(key="a"), P.Dot(P.RIGHT, key="b")
    s.add(a, b)
    word = voice.cue("one")
    s.play(voice, P.Sequential(P.Wait(.5), a.animate(run_time=0).move_to(b).at(word)),
           b.animate(run_time=0).shift(P.UP).at(word + .2))
    got = a.get_center()
    np.testing.assert_allclose(got, (1, 1, 0), atol=1e-9)
    s.wait(.1)
    with pytest.warns(UserWarning, match="one"):
        ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(_middle(ev, "a"), got, atol=1e-9)


def test_a_step_that_a_cue_leaves_no_frame_turns_in_place(pld_ir):
    from palladion_materializer.blobstore.local import BlobStore

    s = P.Scene(fps=24)
    s.rehearse, s.blob_store = True, BlobStore(pld_ir.tmp / "blobs")
    voice = s.narrate("voice", "one two three four")
    a, b = P.Square(1, key="a").shift(P.LEFT), P.Square(1, key="b").shift(P.RIGHT)
    s.add(a, b)
    s.play(voice, P.Sequential(b.animate(run_time=.04).rotate(.3), a.animate(run_time=0).rotate(.3).at(voice.cue("one"))))
    got = b.get_center()
    np.testing.assert_allclose(got, (1, 0, 0), atol=1e-9)
    s.wait(1 / 24)
    np.testing.assert_allclose(_middle(Evaluated(pld_ir.exe, s, pld_ir.tmp), "b"), got, atol=1e-9)


@pytest.mark.parametrize("more", [False, True])
def test_a_group_edited_as_its_member_is_replaced_moves_what_came(more, pld_ir):
    s = P.Scene(fps=10)
    a, b, new = P.Dot(key="a"), P.Dot(P.RIGHT, key="b"), P.Square(key="new").shift(P.UP)
    group = P.VGroup(a, b)
    s.add(group)
    paint = [group.animate(run_time=.4).set_fill(P.RED)] if more else []
    s.play(group.animate(run_time=.2).move_to(P.DOWN), P.ReplacementTransform(a, new, run_time=0), *paint)
    _reads_what_is_drawn(s, pld_ir, a, b=b, new=new)


def _reads_what_is_drawn(s, pld_ir, a, **its):
    got = {k: h.get_center() for k, h in its.items()}
    np.testing.assert_array_equal(a.get_center(), got["new"])
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    for k, center in got.items():
        np.testing.assert_allclose(_middle(ev, k), center, atol=1e-7, err_msg=k)


def test_steps_of_a_succession_on_one_frame_do_not_lose_a_live_move():
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    a = P.Dot((t.value, 0, 0))
    s.add(a, t)
    s.play(P.Succession(*(a.animate(run_time=0).shift(P.UP) for _ in range(2))))
    with pytest.raises(NotImplementedError, match="Write them in a Sequential"):
        s.to_wire()


@pytest.mark.parametrize("more", [False, True])
def test_a_group_read_as_its_member_is_replaced_is_read_with_what_came(more, pld_ir):
    s = P.Scene(fps=10)
    a, b, new = P.Dot(key="a"), P.Dot(P.RIGHT, key="b"), P.Square(key="new").shift(P.UP)
    group = P.VGroup(a, b)
    s.add(group)
    swap = P.ReplacementTransform(a, new, run_time=0)
    s.play(P.Sequential(swap, a.animate(run_time=0).shift(P.UP)) if more else swap, b.animate.move_to(group))
    _reads_what_is_drawn(s, pld_ir, a, b=b, new=new)


@pytest.mark.parametrize("held", ["the group", "a sibling", "a sibling in a sequence", "a step"])
def test_a_hold_beside_a_move_gives_the_live_place_back(pld_ir, held):
    s = P.Scene(fps=10)
    t = P.ValueTracker(1)
    a = P.Dot((0, t.value, 0), key="a")
    s.add(a, t)
    move = a.animate.shift(P.UP)
    fill = a.animate(run_time=0 if held == "a step" else 1, suspend_mobject_updating=True).set_fill(P.RED)
    if held == "the group":
        s.play(P.AnimationGroup(move, suspend_mobject_updating=True))
    elif held == "a sibling in a sequence":
        s.play(P.Sequential(move, fill))
    else:
        s.play(move, fill)
    got = a.get_y()
    assert got == pytest.approx(1 if held in ("the group", "a sibling") else 2)
    s.wait(.1)
    assert _middle(Evaluated(pld_ir.exe, s, pld_ir.tmp), "a")[1] == pytest.approx(got)


@needs_daemon
def test_a_row_moved_after_an_item_is_replaced_takes_all_its_items(pld_ir, runtime):  # noqa: F811
    with (Client(roots=Roots.for_project(pld_ir.tmp)) as client,
          using_measure_provider(DaemonMeasure(client.connect))):
        s = P.Scene(fps=10)
        a, b, new = P.Dot(key="a"), P.Dot(key="b"), P.Square(1, key="new").shift(3 * P.LEFT)
        row = P.Flex(a, b, gap=.5)
        s.add(row)
        s.play(P.ReplacementTransform(a, new))
        s.play(row.animate.shift(P.UP))
        got = {"b": b.get_center(), "new": new.get_center()}
        whole = row.get_center()
        assert "layout" in _refused(row.copy)
        s.wait(.1)
        ev = evaluated(pld_ir.exe, s, pld_ir.tmp, True)
    assert got["b"][1] == pytest.approx(1)
    for key, center in got.items():
        np.testing.assert_allclose(_middle(ev, key), center, atol=1e-7)
    points = np.vstack([ev.points(k, -1) for k in got])
    np.testing.assert_allclose((points.min(0) + points.max(0)) / 2, whole, atol=1e-7)


@needs_daemon
def test_a_row_placed_beside_its_own_item_then_moved_in_no_time(pld_ir, runtime):  # noqa: F811
    with (Client(roots=Roots.for_project(pld_ir.tmp)) as client,
          using_measure_provider(DaemonMeasure(client.connect))):
        s = P.Scene(fps=10)
        a, b, new = P.Square(1, key="a"), P.Square(1, key="b"), P.Square(1, key="new").shift(3 * P.LEFT)
        row = P.Flex(a, b, gap=.5)
        s.add(row)
        s.play(row.animate(run_time=0).next_to(a, P.UP))
        s.play(P.ReplacementTransform(a, new))
        s.play(row.animate(run_time=0).move_to(P.ORIGIN))
        got = {"b": b.get_center(), "new": new.get_center()}
        s.wait(.1)
        ev = evaluated(pld_ir.exe, s, pld_ir.tmp, True)
    np.testing.assert_allclose(got["b"], -got["new"], atol=1e-7)
    for key, center in got.items():
        np.testing.assert_allclose(_middle(ev, key), center, atol=1e-7)


@needs_daemon
@pytest.mark.parametrize("then", ["to a place", "beside the other", "by a shift"])
@pytest.mark.parametrize("first", ["turn", "scale"])
def test_moves_that_overlap_on_an_item_of_a_row_end_where_they_would_one_after_another(pld_ir, runtime, first, then):  # noqa: F811
    """The row has moved its item as it laid it out, which is no move of the item's own."""
    ends = []
    for overlap in (True, False):
        plain_reads.HOOK[0] = None
        with (Client(roots=Roots.for_project(pld_ir.tmp)) as client,
              using_measure_provider(DaemonMeasure(client.connect))):
            s = P.Scene(fps=10)
            a = P.Rectangle(width=.6, height=.3, key="a").shift(P.LEFT * .7)
            b = P.Rectangle(width=.4, height=.5, key="b").shift(P.RIGHT * .7)
            s.add(P.Flex(a, b, gap=.4))
            one, two = b.animate(run_time=.6), b.animate(run_time=.6)
            one = one.rotate(.3) if first == "turn" else one.scale(1.5)
            two = {"to a place": lambda: two.move_to((-1, -.5, 0)), "beside the other": lambda: two.next_to(a, P.UP),
                   "by a shift": lambda: two.shift((-1, .5, 0))}[then]()
            if overlap:
                s.play(one, two.delay(.2))
            else:
                s.play(one)
                s.play(two)
            read = b.get_center()
            s.wait(.1)
            middle = _middle(evaluated(pld_ir.exe, s, pld_ir.tmp, True), "b")
        np.testing.assert_allclose(read, middle, atol=1e-6)
        ends.append(middle)
    np.testing.assert_allclose(*ends, atol=1e-6)


@needs_daemon
def test_random_plays_read_what_the_package_draws(pld_ir, runtime):  # noqa: F811
    """For a longer search: python3 -m palladion.timeline.tests.read_programs --count 20000."""
    counts, failures = search(0, 120, pld_ir.exe)
    assert not failures, failures[:3]
    assert counts["built"] > 40 and counts["answered"] > 3 * counts["refused"], counts


def test_a_program_is_its_seed():
    assert program(7) == program(7)


@pytest.fixture(params=[False, True], ids=["", "where hands hold things"])
def held(request):
    """Whether a hand of this process has ever had something, which it stays for all the scenes after it."""
    was, membership.HELD[0] = membership.HELD[0], request.param
    yield
    membership.HELD[0] = was


@pytest.mark.parametrize("how", ["listed", "at the end of the one before", "beside a long one"])
def test_a_long_play_is_ordered_without_comparing_every_pair(monkeypatch, how, held):
    calls = 0
    before = Order.before

    def count(self, a, b):
        nonlocal calls
        calls += 1
        return before(self, a, b)

    monkeypatch.setattr(Order, "before", count)
    n = 200
    a = P.Dot()
    s = P.Scene()
    s.add(a)
    moves = [a.animate(run_time=1 / 60).shift((.01, 0, 0)) for _ in range(n)]
    if how == "at the end of the one before":
        for one, other in zip(moves, moves[1:]):
            other.at(one.end)
        s.play(*moves)
    else:
        s.play(P.Sequential(*moves), *([a.animate(run_time=9).set_fill(P.RED)] if how == "beside a long one" else []))
    if how != "beside a long one":
        assert a.get_x() == pytest.approx(.01 * n)
    assert calls < 5 * n


def test_a_read_given_a_value_that_changes_follows_the_object_too_where_the_play_left_it():
    """The author's `x` made the answer change, so nobody holds a number of it: were `k` and the range
    then kept as the play left them, the point would leave the curve as soon as either moved again,
    which no one asked for. Read of a number, the same read is of the play's end, in numbers. (Before,
    what the axes and the curve follow was held in both.)"""
    s, x, k, view = P.Scene(fps=10), P.ValueTracker(0), P.ValueTracker(1), P.LiveRange((0, 4), (1, 3))
    ax = P.Axes(x_range=view, y_range=(0, 4), x_length=8, y_length=4)
    curve = ax.plot(lambda v: k.value * v, x_range=(0, 4))
    s.add(x, k, ax, curve)
    s.play(view.to(1), k.animate.set_value(2), P.VGroup(ax, curve).animate.shift(P.UP))

    def at(point, value, slope, low, high):
        """`point` where `x` is `value`, the slope `slope` and the range `low` to `high`."""
        now = {(x.node, 0): value, (k.node, 0): slope, (view._bounds, 0): low, (view._bounds, 1): high}
        return [float(c) for c in X.replace_leaves(tuple(point), lambda e: now[e.owner.node, e.owner.component]
                                                   if e.op == X.Op.Read else None)]

    for low, high in ((1, 3), (0, 4)):
        def across(v):
            return 8 * (v - low) / (high - low) - 4

        for slope in (2, 1):
            np.testing.assert_allclose(at(ax.c2p(x.value, 1), 2.5, slope, low, high), (across(2.5), 0, 0), atol=1e-9)
            np.testing.assert_allclose(at(ax.i2gp(x.value + 1, curve), .5, slope, low, high),
                                       (across(1.5), 1.5 * slope - 1, 0), atol=1e-9)
    np.testing.assert_allclose(np.asarray(ax.i2gp(1.5, curve), dtype=float), (-2, 2, 0), atol=1e-9)
    np.testing.assert_allclose(np.asarray(ax.c2p(2, 3), dtype=float), (0, 2, 0), atol=1e-9)
