"""Times that count from what they belong to: `.delay(s)`, what `play` and `wait` return, and anchors that wait for what
still runs."""

from __future__ import annotations

import random

import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads

FPS = 10


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _scene(*keys):
    s = P.Scene(fps=FPS)
    return s, *(P.Dot(P.RIGHT * i, key=k) for i, k in enumerate(keys))


def _on(x, length=.5, **kw):
    """A dot comes on, named as the dot is."""
    return P.FadeIn(x, run_time=length, key=x.node.key, **kw)


def _spans(pld_ir, s) -> dict:
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    return {label: (a, b) for label, a, b in pld_ir.spans() if len(label) == 1}


# -- .delay ----------------------------------------------------------------------------------------------------------
def test_a_delay_counts_from_the_start_of_a_play_and_from_what_comes_before_in_a_sequential(pld_ir):
    s, a, b, c, d, e = _scene(*"abcde")
    s.wait(1)
    s.play(_on(a), _on(b).delay(.3), P.Sequential(_on(c), _on(d).delay(.2), _on(e)).delay(.1))
    assert _spans(pld_ir, s) == {"a": (10, 15), "b": (13, 18), "c": (11, 16), "d": (18, 23), "e": (23, 28)}


def test_a_delay_below_zero_overlaps_what_comes_before_and_what_follows_waits_for_both(pld_ir):
    s, a, b, c, d = _scene(*"abcd")
    s.wait(1)
    s.play(P.Sequential(_on(a, .6), _on(b, .2), _on(c, .3).delay(-.4), _on(d)))
    assert _spans(pld_ir, s) == {"a": (10, 16), "b": (16, 18), "c": (14, 17), "d": (18, 23)}


def test_a_single_play_and_the_root_of_a_timeline_take_a_delay(pld_ir):
    s, a = _scene("a")
    s.play(_on(a).delay(.3))
    assert _spans(pld_ir, s) == {"a": (3, 8)}
    s, a = _scene("a")
    s.timeline = _on(a).delay(.3)
    assert _spans(pld_ir, s) == {"a": (3, 8)}


def test_a_delay_that_stretches_fills_the_time_to_an_end(pld_ir):
    s, a, b = _scene(*"ab")
    s.play(_on(a, 2), _on(b).delay((0, None)).until(1.4))
    assert _spans(pld_ir, s)["b"] == (9, 14)


def test_a_timeline_given_delays_stays_as_written_and_can_grow(pld_ir):
    s, a, b, c = _scene(*"abc")
    score = P.Sequential(_on(a), _on(b).delay(-.2))
    s.timeline = score
    first = s.to_wire()
    assert s.to_wire() == first and [type(x) for x in score.items] == [P.FadeIn, P.FadeIn]
    score.add(_on(c).delay(.1))
    assert _spans(pld_ir, s) == {"a": (0, 5), "b": (3, 8), "c": (9, 14)}


def test_what_was_played_with_a_delay_plays_again_with_it(pld_ir):
    s, a, b = _scene(*"ab")
    both, one = P.Sequential(_on(a), _on(b).delay(-.2)), P.Indicate(a, run_time=.5, key="i")
    s.play(both, one.delay(1))
    s.play(P.FadeOut(a, b, run_time=.1))
    s.play(both)
    s.play(one)
    built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    assert [x for x in pld_ir.spans() if len(x[0]) == 1] == [
        ("a", 0, 5), ("b", 3, 8), ("i", 10, 15), ("a", 16, 21), ("b", 19, 24), ("i", 34, 39)]


@pytest.mark.parametrize("play, said", [
    (lambda x: x.delay(-.5), r"FadeIn\(\.\.\.\).delay\(-0.5\) would start before the play it is in"),
    (lambda x: P.Sequential(P.Wait(1), P.Parallel(x.delay(-.5))), "before the Parallel it is in"),
    (lambda x: P.Sequential(P.Wait(1), P.Sequential(x.delay(-.5))), "before the Sequential it is in, whose first action"),
    (lambda x: P.Sequential(P.Wait(.2), x.delay(-.5)), r"0.3 s before the Sequential .* lasts 0.2 s.*\.delay\(-0.2\) or more")])
def test_a_delay_to_before_the_start_is_refused_by_name(play, said):
    s, a = _scene("a")
    with pytest.raises(DiagnosticError, match=said):
        s.play(play(_on(a)))


def test_a_delay_and_an_anchor_are_not_taken_together():
    s, a = _scene("a")
    for both in (lambda: _on(a).at(3).delay(.5), lambda: _on(a).delay(.5).at(3)):
        with pytest.raises(ValueError, match=r"\.at\(x \+ s\)"):
            both()
    walk = _on(a)
    with pytest.raises(TypeError, match=r"seconds, not a moment: `\.at\(FadeIn\.end\)`"):
        _on(a).delay(walk.end)


def test_a_member_whose_start_its_group_gives_takes_no_delay():
    s, a, b = _scene(*"ab")
    with pytest.raises(ValueError, match="a member of a LaggedStart starts where the group's lag_ratio puts it"):
        s.play(P.LaggedStart(_on(a), _on(b).delay(.2)))
    with pytest.raises(ValueError, match=r"a ChangeSpeed plays what it holds.*ChangeSpeed\(\.\.\.\)\.delay"):
        s.play(P.ChangeSpeed(a.animate(rate_func=P.linear).shift(P.UP).delay(.2), {0: 1}))


# -- what a play gives back ------------------------------------------------------------------------------------------
def test_a_play_and_a_wait_give_back_what_later_times_count_from(pld_ir):
    s, a, b, c, d = _scene(*"abcd")
    s.wait(.7)
    intro = s.play(_on(a, 1), _on(b))
    pause = s.wait(1)
    s.play(P.Parallel(_on(c).at(pause.end + .3), _on(d).at(intro.start + 2.5)))
    assert _spans(pld_ir, s) == {"a": (7, 17), "b": (7, 12), "c": (30, 35), "d": (32, 37)}


def test_an_object_moved_with_a_delay_reads_as_the_film_leaves_it(pld_ir, tmp_path):
    s, a, b = _scene(*"ab")
    s.add(a, b)
    s.play(a.animate.shift(P.UP), b.animate(run_time=.5).shift(P.UP * 2).delay(.4))
    assert tuple(b.get_center()) == (1, 2, 0) and tuple(a.get_center()) == (0, 1, 0)


# -- a block moves by itself -----------------------------------------------------------------------------------------
def _block(s, rng, dots, voice=None):
    """A random stretch of a film whose times all count from what they belong to."""
    first = s.play(*[_on(d, rng.choice([.3, .5])).delay(rng.choice([0, .2, .4])) for d in dots])
    s.play(P.Sequential(*[d.animate(run_time=rng.choice([.3, .5]), key=f"{d.node.key}2").shift(P.UP).delay(
        0 if i == 0 else rng.choice([-.2, 0, .3])) for i, d in enumerate(dots)]), P.Wait(.1))
    s.wait(rng.choice([.2, .4]))
    s.play(P.Indicate(dots[0], run_time=.3).at(first.start + rng.choice([4, 4.5])))


@pytest.mark.parametrize("seed", range(6))
def test_a_wait_put_in_before_a_block_moves_the_block_and_nothing_else(pld_ir, tmp_path, seed):
    from palladion.animation.tests.golden import Evaluated

    films = []
    for before in (0, .7):
        s, z, *dots = _scene(*"zabc")
        s.add(z)
        s.play(z.animate(run_time=.5).shift(P.DOWN))
        if before:
            s.wait(before)
        _block(s, random.Random(seed), dots)
        films.append(Evaluated(pld_ir.exe, s, tmp_path, f"film{before}").frames)
    a, b = films
    assert len(b) == len(a) + 7 and a[:5] == b[:5] and a[5:] == b[12:]
