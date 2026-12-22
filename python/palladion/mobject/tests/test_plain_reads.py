"""A plain geometry read the timeline may have moved is named at its line (`plain_reads`,
`PLAIN_READ_IS_BASE`): the read builds, `.live` and `.base` state what is meant and are never
named, and a read nothing the script made before it moves is not named."""

from __future__ import annotations

import sys
import warnings

import numpy as np

import palladion as P
from palladion import timeline as TL
from palladion.mobject.plain_reads import CODE, PlainReadWarning


def named(scene) -> list[PlainReadWarning]:
    """The warnings the scene's build gives at plain reads; the build itself succeeds."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        scene.to_wire()
    return [w for w in got if issubclass(w.category, PlainReadWarning)]


def _scene(*mobjects):
    s = TL.Scene(fps=10)
    s.add(*mobjects)
    return s


def _line_at(x):
    return P.Line(x, x + P.UP)


def test_a_read_after_a_chain_played_first_is_named_at_its_line_with_where_the_chain_moves_it() -> None:
    """Case 1: Manim plays the move, then reads where the dot stands; the SDK answers the base,
    so the read is named: its value, the chain, where it moves the read, and both remedies."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    here = sys._getframe().f_lineno; x = d.get_left()  # noqa: E702 - the read and its line, on one line
    s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
    [w] = named(s)
    text = str(w.message)
    assert w.message.code == CODE and (w.filename, w.lineno) == (__file__, here)
    assert f"{d!r}.get_left() reads (-0.08, 0, 0)" in text
    assert "the `.animate` chain at test_plain_reads.py:" in text and "moves it to (1.92, 0, 0)" in text
    assert f"Write {d!r}.live.get_left() for where it is as the timeline plays, or {d!r}.base.get_left() for " \
           "where it is before the timeline" in text


def test_a_read_beside_the_chain_in_one_play_builds_and_is_named_too() -> None:
    """Case 2: Manim evaluates the play's arguments before it, so the read is the base there and
    the SDK's answer is right; no rule here tells it from case 1, so it is named, and builds."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    s.timeline = TL.Parallel(move, P.Create(_line_at(d.get_left())))
    [w] = named(s)
    assert "moves it to (1.92, 0, 0)" in str(w.message)


def test_each_remedy_builds_and_is_not_named() -> None:
    for remedy in ("live", "base"):
        d = P.Dot()
        s = _scene(d)
        move = d.animate.shift(2 * P.RIGHT)
        x = getattr(d, remedy).get_left()
        s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
        assert named(s) == [], remedy
    d = P.Dot()
    assert np.allclose(d.base.get_left(), d.get_left()) and d.base.width == d.width


def test_a_colour_chain_a_read_before_the_chain_and_a_chain_never_played_name_nothing() -> None:
    d = P.Dot()
    s = _scene(d)
    paint = d.animate.set_color(P.RED)
    s.timeline = TL.Sequential(paint, P.Create(_line_at(d.get_left())))
    assert named(s) == []

    d = P.Dot()
    s = _scene(d)
    x = d.get_left()
    s.timeline = TL.Sequential(d.animate.shift(2 * P.RIGHT), P.Create(_line_at(x)))
    assert named(s) == []

    d = P.Dot()
    s = _scene(d)
    d.animate.shift(2 * P.RIGHT)  # made, never played
    s.timeline = TL.Sequential(P.Create(_line_at(d.get_left())))
    assert named(s) == []


def test_a_move_within_the_tolerance_is_not_named() -> None:
    """Root I1's tolerance: 1 px at 1080p (1/135 of a unit)."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(0.005 * P.RIGHT)
    s.timeline = TL.Sequential(move, P.Create(_line_at(d.get_left())))
    assert named(s) == []


def test_a_member_read_after_its_group_moves_is_named_where_the_chain_leaves_it() -> None:
    """The finding's shape: `preds.animate.scale(0.85).move_to(...)`, then `preds[1][0].get_left()`."""
    rows = [P.VGroup(P.Square(0.5), P.Square(0.5)).arrange(P.RIGHT) for _ in range(3)]
    preds = P.VGroup(*rows).arrange(P.DOWN)
    s = _scene(preds)
    move = preds.animate.scale(0.85).move_to(2 * P.UP)
    x = preds[1][0].get_left()
    s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
    [w] = named(s)
    text = str(w.message)
    assert f"{preds[1][0]!r}.get_left()" in text and "the `.animate` chain" in text
    want = (x - preds.get_center()) * 0.85 + 2 * P.UP  # the chain scales about the centre, then moves it
    assert f"moves it to ({want[0]:.3g}, {want[1]:.3g}, {want[2]:.3g})" in text


def test_placing_next_to_a_moved_handle_is_named_as_its_read() -> None:
    d = P.Dot()
    label = P.Square(0.2)
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    label.next_to(d, P.UP)
    s.timeline = TL.Sequential(move, P.FadeIn(label))
    [w] = named(s)
    assert f"{d!r}.get_critical_point(" in str(w.message) and "moves it to" in str(w.message)


def test_another_animation_that_moves_it_is_named_as_may_move() -> None:
    sq = P.Square().shift(2 * P.RIGHT)
    s = _scene(sq)
    turn = P.Rotate(sq, about_point=P.ORIGIN)
    x = sq.get_left()
    s.timeline = TL.Sequential(turn, P.Create(_line_at(x)))
    [w] = named(s)
    assert "Rotate at test_plain_reads.py:" in str(w.message) and "may move it" in str(w.message)


def test_a_handle_no_clip_moves_is_not_named() -> None:
    d, e = P.Dot(), P.Dot(P.LEFT)
    s = _scene(d, e)
    move = d.animate.shift(2 * P.RIGHT)
    s.timeline = TL.Sequential(move, P.Create(_line_at(e.get_left())))
    assert named(s) == []


def test_a_read_given_a_direction_of_any_shape_is_named_with_its_numbers() -> None:
    """A direction `get_critical_point` takes as a row (`[[1, 0, 0]]`) is written as its numbers,
    and the scene builds (a message that cannot write its call must not stop the build)."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    x = d.get_critical_point(np.array([[1.0, 0.0, 0.0]]))
    s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
    [w] = named(s)
    assert f"{d!r}.get_critical_point((1, 0, 0)) reads (0.08, 0, 0)" in str(w.message)
    assert "moves it to (2.08, 0, 0)" in str(w.message)


def test_a_read_is_kept_as_it_returned_whatever_the_author_does_to_the_arrays() -> None:
    """The point a read returns and a direction it was given are the author's arrays: changed in
    place after the read, the read is still named with what it read and where the chain moves it."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    p = d.get_left()
    p += 2 * P.RIGHT  # now where the chain leaves the read: kept as read, the move is still named
    direction = np.array([1.0, 0.0, 0.0])
    q = d.get_critical_point(direction)
    direction[:] = (-1.0, 0.0, 0.0)
    s.timeline = TL.Sequential(move, P.Create(_line_at(p)), P.Create(_line_at(q)))
    texts = sorted(str(w.message) for w in named(s))
    assert len(texts) == 2, texts
    assert any("get_left() reads (-0.08, 0, 0)" in t and "moves it to (1.92, 0, 0)" in t for t in texts), texts
    assert any("get_critical_point((1, 0, 0)) reads (0.08, 0, 0)" in t and "moves it to (2.08, 0, 0)" in t
               for t in texts), texts


def test_a_chain_made_before_the_read_and_grouped_after_it_is_named() -> None:
    """The clip is written over the group, made after the read; its author, the chain, was made
    before it, and is what orders against the read and answers where it moves it."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate.shift(2 * P.RIGHT)
    here = sys._getframe().f_lineno; x = d.get_left()  # noqa: E702
    s.timeline = TL.Sequential(TL.AnimationGroup(move), P.Create(_line_at(x)))
    [w] = named(s)
    assert (w.filename, w.lineno) == (__file__, here)
    assert "the `.animate` chain at test_plain_reads.py:" in str(w.message)
    assert "moves it to (1.92, 0, 0)" in str(w.message)


def test_a_chain_that_read_an_operand_an_earlier_play_moved_states_no_number() -> None:
    """`d.animate.move_to(target)` captured the target where an earlier chain left it, not at its
    base: the number is not proved, so the read is named as one the chain may move."""
    d, target = P.Dot(), P.Square().shift(P.UP)
    s = _scene(d, target)
    first = target.animate.shift(2 * P.RIGHT)
    second = d.animate.move_to(target)
    x = d.get_left()
    s.timeline = TL.Sequential(first, second, P.Create(_line_at(x)))
    [w] = named(s)
    assert "may move it" in str(w.message) and "moves it to" not in str(w.message), str(w.message)


def test_a_chain_whose_rate_does_not_end_at_one_states_no_number() -> None:
    """The view is the change requested; a rate that ends elsewhere (there and back, half way)
    leaves the object elsewhere, so no number is stated, and a subpixel end is never a wrong one."""
    for rate in (P.there_and_back, lambda t: t / 2):
        d = P.Dot()
        s = _scene(d)
        move = d.animate(rate_func=rate).shift(2 * P.RIGHT)
        x = d.get_left()
        s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
        texts = [str(w.message) for w in named(s)]
        assert all("moves it to" not in t for t in texts), texts


def test_a_partial_move_proved_within_a_pixel_is_not_named() -> None:
    """The chain is the one author of a numeric translation from the base that ends 0.004 units
    away (its rate ends at 0.002): within root I1's 1 px, so the read is not named at all."""
    d = P.Dot()
    s = _scene(d)
    move = d.animate(rate_func=lambda t: t * 0.002).shift(2 * P.RIGHT)
    x = d.get_left()
    s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
    assert named(s) == []


def test_a_staggered_chain_states_no_number() -> None:
    """With a lag_ratio a member's progress under its rate is not the view's end (a rate that
    does not clamp takes it past 1): the read is named as one the chain may move."""
    a, b = P.Dot(), P.Dot().shift(P.RIGHT)
    g = P.VGroup(a, b)
    s = _scene(g)
    move = g.animate(lag_ratio=0.5, rate_func=lambda t: t).shift(P.RIGHT)
    x = b.get_left()
    s.timeline = TL.Sequential(move, P.Create(_line_at(x)))
    texts = [str(w.message) for w in named(s)]
    assert texts and all("moves it to" not in t and "may move it" in t for t in texts), texts


def test_a_lagged_pair_with_a_handoff_knows_the_first_chains_endpoint() -> None:
    """Two disjoint moves have separate clips: the first really does finish at this point."""
    d = P.Dot()
    s = _scene(d)
    both = TL.LaggedStart(d.animate.shift(P.RIGHT), d.animate.shift(P.UP), lag_ratio=1)
    x = d.get_left()
    s.timeline = TL.Sequential(both, P.Create(_line_at(x)))
    texts = [str(w.message) for w in named(s)]
    assert any("moves it to (0.92, 0, 0)" in t for t in texts), texts
