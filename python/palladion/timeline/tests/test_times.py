"""Times that count from what they belong to: `.delay(s)`, what `play` and `wait` return, and anchors that wait for what
still runs."""

from __future__ import annotations

import random
import re
import warnings

import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads
from palladion.timeline.late_cues import LateCueWarning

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


def _some_group(rng, names, deep=0):
    """A random tree of groups and dots with delays among them, `(kind, items, delay)`; a dot is `(name, length, delay)`."""
    kind, items = rng.choice([P.Sequential, P.Sequential, P.Parallel]), []
    for i in range(rng.randint(2, 4)):
        delay = rng.choice([None, None, .1, .3, .6]) if kind is P.Parallel or not i else rng.choice([None, .2, .5, -.1, -.3, -.6, -.9])
        if deep < 2 and rng.random() < .35 and len(names) > 4:
            group, inner, _ = _some_group(rng, names, deep + 1)
            items.append((group, inner, delay))
        elif names:
            items.append((names.pop(), rng.choice([.1, .3, .5, .8]), delay))
    return kind, items, None


def _written(tree, dots):
    what, given, delay = tree
    item = _on(dots[what], given) if isinstance(what, str) else what(*(_written(x, dots) for x in given))
    return item if delay is None else item.delay(delay)


def _runs(tree, start, out) -> int:
    """When `tree` is over that starts on frame `start`: a delay counts from the start of a `Parallel`, and in a
    `Sequential` from the end of all that stands before it there."""
    what, given, _ = tree
    if isinstance(what, str):
        out[what] = start, start + round(given * FPS)
        return out[what][1]
    over = start
    for x in given:
        at = (start if what is P.Parallel else over) + round((x[2] or 0) * FPS)
        if at < start:
            raise ValueError("before its group")
        over = max(over, _runs(x, at, out))
    return over


@pytest.mark.parametrize("block", range(8))
def test_delays_count_from_what_they_belong_to_however_the_groups_are_nested(block, pld_ir):
    for seed in range(block * 12, block * 12 + 12):
        names = [chr(97 + i) for i in range(20)]
        tree, spans = _some_group(random.Random(seed), [*names]), {}
        s, *dots = _scene(*names)
        s.wait(.5)
        try:
            _runs(tree, 5, spans)
        except ValueError:
            with pytest.raises(DiagnosticError, match="would start .* before the Sequential it is in"):
                s.play(_written(tree, dict(zip(names, dots))))
            continue
        s.play(_written(tree, dict(zip(names, dots))))
        assert _spans(pld_ir, s) == spans, (seed, tree)


def test_a_delay_below_zero_counts_the_delays_within_what_stands_before_it(pld_ir):
    s, a, b, c, d, e = _scene(*"abcde")
    s.play(P.Sequential(_on(d, 1), P.Sequential(_on(a), _on(b).delay(-.3)), _on(c).delay(-.9), _on(e)))
    assert _spans(pld_ir, s) == {"d": (0, 10), "a": (10, 15), "b": (12, 17), "c": (8, 13), "e": (17, 22)}
    s, a, b, c = _scene(*"abc")
    s.play(P.Sequential(P.Parallel(_on(a), _on(b).delay(.5)), _on(c).delay(-.8)))
    assert _spans(pld_ir, s) == {"a": (0, 5), "b": (5, 10), "c": (2, 7)}


# -- what a play gives back ------------------------------------------------------------------------------------------
def test_a_play_and_a_wait_give_back_what_later_times_count_from(pld_ir):
    s, a, b, c, d = _scene(*"abcd")
    s.wait(.7)
    intro = s.play(_on(a, 1), _on(b))
    pause = s.wait(1)
    s.play(P.Parallel(_on(c).at(pause.end + .3), _on(d).at(intro.start + 2.5)))
    assert _spans(pld_ir, s) == {"a": (7, 17), "b": (7, 12), "c": (30, 35), "d": (32, 37)}


def test_a_play_gives_back_its_items_as_they_were_given_to_it(pld_ir):
    s, a, b, c, d = _scene(*"abcd")
    first, second, third = _on(a), _on(b).delay(.8), _on(c).delay(-.2)
    group = P.Sequential(second, third)
    p = s.play(first, group)
    assert list(p.items) == [first, group] and list(group.items) == [second, third]
    s.play(_on(d).at(p.items[1].items[1].start + 2))
    s.to_wire()
    assert list(p.items) == [first, group] and list(group.items) == [second, third]
    assert _spans(pld_ir, s) == {"a": (0, 5), "b": (8, 13), "c": (11, 16), "d": (31, 36)}


@pytest.mark.parametrize("form", ["play", "timeline"])
def test_one_early_frame_of_a_film_with_delays_is_the_films(pld_ir, tmp_path, form):
    from fractions import Fraction

    from palladion.animation.tests.golden import Evaluated
    from palladion.timeline.later import leave_out_later

    def film():
        s, a, b, c = _scene(*"abc")
        plays = [P.Parallel(_on(a), _on(b).delay(.3)), P.Sequential(_on(c), P.FadeOut(a, run_time=.5).delay(-.2)),
                 P.FadeOut(b, run_time=.5).delay(.4)]
        if form == "play":
            for x in plays:
                s.play(x)
        else:
            s.timeline = P.Sequential(*plays)
        return s

    whole, early = film(), film()
    assert leave_out_later(early, Fraction(1)) > 0
    whole, early = (Evaluated(pld_ir.exe, s, tmp_path, name) for s, name in ((whole, "whole"), (early, "early")))
    for k in "abc":
        assert [whole.node(k, f) for f in range(11)] == [early.node(k, f) for f in range(11)]


def test_an_object_moved_with_a_delay_reads_as_the_film_leaves_it(pld_ir, tmp_path):
    s, a, b = _scene(*"ab")
    s.add(a, b)
    s.play(a.animate.shift(P.UP), b.animate(run_time=.5).shift(P.UP * 2).delay(.4))
    assert tuple(b.get_center()) == (1, 2, 0) and tuple(a.get_center()) == (0, 1, 0)


# -- a moment that something still runs at -----------------------------------------------------------------------------
def _said(s, pld_ir) -> list:
    """What a build that succeeds says of actions that wait."""
    with warnings.catch_warnings(record=True) as said:
        warnings.simplefilter("always")
        built = pld_ir.build(s)
    assert built.returncode == 0, built.stderr
    return [str(m.message) for m in said if m.category is LateCueWarning]


def test_a_typed_time_and_an_edge_wait_for_what_still_runs(pld_ir):
    s, a, b, c, d = _scene(*"abcd")
    first = _on(a, .7)
    s.play(P.Sequential(first, _on(b).at(.5), _on(c)), P.Sequential(P.Wait(1), _on(d).at(first.end)))
    typed, edge = _said(s, pld_ir)
    line = first.site[1]
    assert re.search(rf"'b'\.at\(0\.5\) starts 0\.2 s late after FadeIn\(\.\.\.\) 'a' \(line {line}\), which runs until 0\.7 s\. .*"
                     r"\.at\(first\.end\)", typed), typed
    assert "'d'.at(FadeIn.end) starts 0.3 s late after Wait(...)" in edge and "\n" not in typed + edge
    assert {x: y for x, *y in pld_ir.spans() if len(x) == 1} == {"a": [0, 7], "b": [7, 12], "c": [12, 17], "d": [10, 15]}


@pytest.mark.parametrize("spoken", [False, True], ids=["typed", "spoken"])
@pytest.mark.parametrize("plays", [False, True], ids=["in a row", "in the next play"])
def test_a_typed_time_waits_as_a_word_does_wherever_the_one_before_ends(pld_ir, says, spoken, plays):
    s, a, b, c = _scene(*"abc")
    if spoken:
        voice = says(s, [.5, .6], 2)
    moments = [voice.cue("w0"), voice.cue("w1")] if spoken else [.5, .6]
    items = _on(a, .7), _on(b, .3).at(moments[0]), _on(c, .3).at(moments[1])
    beside = (voice,) if spoken else ()
    if plays and not spoken:
        for x in items:
            s.play(x)
    else:
        s.play(*beside, P.Sequential(*items))
    said = _said(s, pld_ir)
    assert ["starts 0.2 s late" in said[0], "starts 0.4 s late" in said[1]] == [True, True]
    assert {x: y for x, *y in pld_ir.spans() if len(x) == 1} == {"a": [0, 7], "b": [7, 10], "c": [10, 13]}


@pytest.mark.parametrize("play", [
    lambda a, b, late: [P.Sequential(P.Wait(1), P.Wait(.1), _on(a).at(.9, late=late))],
    lambda a, b, late: [_on(b, 1.1), _on(a).at(.9, late=late)]])
def test_a_typed_time_before_its_play_or_what_it_comes_after_waits_as_long_as_it_may(pld_ir, play):
    for late in (None, .2, .1):
        s, a, b = _scene(*"ab")
        for x in play(a, b, late):
            s.play(x)
        if late == .1:
            with pytest.raises(DiagnosticError, match=r"0\.2 s late after .* set late=0\.2 instead of 0\.1"):
                s.to_wire()
            continue
        assert len(_said(s, pld_ir)) == 1
        assert {x: y for x, *y in pld_ir.spans()}["a"] == [11, 16]


def test_what_waits_moves_nothing_that_it_is_held_to(pld_ir):
    """`b` comes to its moment on time; `c` and `d`, held to `b` and to `c`, are each late for a reason of their own."""
    s, a, b, c, d = _scene(*"abcd")
    b, c, d = _on(b).at(.5), _on(c), _on(d)
    s.play(P.Sequential(_on(a), b), P.Sequential(P.Wait(.7), c.at(b.start)), P.Sequential(P.Wait(1), d.at(c.start)))
    assert len(_said(s, pld_ir)) == 2
    assert {x: y for x, *y in pld_ir.spans() if len(x) == 1} == {"a": [0, 5], "b": [5, 10], "c": [7, 12], "d": [10, 15]}


@pytest.mark.parametrize("late, fits", [(None, True), (0, False), (.2, False), (.4, True)])
def test_late_says_how_long_any_moment_is_waited_for(late, fits, pld_ir):
    s, a, b = _scene(*"ab")
    s.play(P.Sequential(_on(a, .8), _on(b).at(.4, late=late)))
    if fits:
        assert len(_said(s, pld_ir)) == 1
        return
    with pytest.raises(DiagnosticError, match=rf"would start 0\.4 s late after .* set late=0\.4 instead of {late:g}\."):
        s.to_wire()


def _plays(*items):
    def play(s, a, b):
        for x in items:
            s.play(x(a, b))
    return play


@pytest.mark.parametrize("play, said", [
    (_plays(lambda a, b: P.Sequential(_on(a, 2), _on(b).at(.3))),
     r"'b'\.at\(0\.3\) would start 1\.7 s late after FadeIn.* 'a' \(line \d+\), which runs until 2 s\..*first\.end.*late=1\.7"),
    (_plays(lambda a, b: _on(a, 2), lambda a, b: _on(b).at(.3)),
     r"'b'\.at\(0\.3\) would start 1\.7 s late after FadeIn.* 'a' \(line \d+\), which runs until 2 s\..*\.delay\(s\) from that of "
     r"the play\. To allow this, set late=1\.7"),
    (_plays(lambda a, b: (x := _on(a), y := _on(b), P.Parallel(x.at(y.end), y.at(x.end)))[-1]), "wait for each other"),
    (_plays(lambda a, b: P.Sequential(P.LaggedStart(_on(a), P.Succession(_on(b)), lag_ratio=.4).until(.3, late=1),
                                      P.Wait(.1).delay(-.9))), r"delay\(-0\.9\) would start"),
    (_plays(lambda a, b: _on(a).until(3)), r"'a'\.until\(3\) ends 2\.5 s too early\..*run_time=\(0\.5, 3\).*Hold"),
    (_plays(lambda a, b: _on(a, (1, 2)).until(5)), r"'a'\.until\(5\) .*run_time=\(1, 5\)"),
    (_plays(lambda a, b: P.LaggedStart(_on(a), _on(b), lag_ratio=1).until(3)), r"run_time=\(1, 3\)"),
    (_plays(lambda a, b: _on(a).at(.5).until(4)), r"To keep both moments, give it a least and a most to last, run_time=\(0\.5, 3\.5\)")])
def test_a_moment_that_is_never_met_is_refused_in_a_line(play, said):
    s, a, b = _scene(*"ab")
    with pytest.raises(DiagnosticError, match=said) as e:
        play(s, a, b)
        s.to_wire()
    assert e.value.code == "TIMING_CONFLICT" and "\n" not in str(e.value)


def test_two_that_wait_keep_the_order_that_a_read_took_from_their_times(pld_ir, tmp_path):
    from palladion.animation.tests.golden import Evaluated

    s, a = _scene("a")
    s.add(a)
    s.play(P.Sequential(P.Wait(.6), a.animate(run_time=.3).shift(P.RIGHT).at(.2)),
           a.animate(run_time=.2).move_to(P.UP * 2).at(.5))
    assert tuple(a.get_center()) == (0, 2, 0)
    with pytest.warns(LateCueWarning):
        film = Evaluated(pld_ir.exe, s, tmp_path)
    assert tuple(film.points("a", -1).mean(0).round(6)) == (0, 2, 0)


# -- a block moves by itself -----------------------------------------------------------------------------------------
def _block(s, rng, dots):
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


def _on_words(voice, words, rng, dots):
    """A random stretch of actions on words, or a little after them; many meet on one dot."""
    def at():
        return voice.cue(rng.choice(words)) + rng.choice([0, 0, .2])

    for d in dots:
        yield _on(d).at(voice.cue(words[0]))
        for _ in range(rng.randint(2, 5)):
            act = rng.choice([
                lambda t: d.animate(run_time=t).shift(P.UP), lambda t: d.animate(run_time=t).move_to(P.LEFT),
                lambda t: d.animate(run_time=t).set_color(P.BLUE), lambda t: d.animate(run_time=t).set_opacity(.4),
                lambda t: P.Indicate(d, run_time=t), lambda t: P.FadeOut(d, shift=P.DOWN, run_time=t),
                lambda t: P.FadeIn(d, run_time=t)])(rng.choice([.3, .5, .8]))
            yield P.Sequential(act.at(at()), P.Circumscribe(d, run_time=.3).delay(.1)) if rng.random() < .2 else act.at(at())


@pytest.mark.parametrize("seed", range(12))
def test_a_pause_in_the_speech_before_a_block_moves_the_block_and_nothing_else(pld_ir, tmp_path, says, seed):
    from palladion.animation.tests.golden import Evaluated

    films = []
    for pause in (0, .7):
        rng = random.Random(seed)
        said, words = [.2, .6], [f"w{i}" for i in range(2, 7)]
        for _ in words:
            said.append(round(rng.choice([.1, .3, .6]) + (said[-1] if len(said) > 2 else 1.5), 1))
        length = said[-1] + 2
        s, z, *dots = _scene(*"zab")
        voice = says(s, [t + pause * (t >= 1.5) for t in said], length + pause)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            s.play(voice, _on(z).at(voice.cue("w0")), z.animate(run_time=.5).shift(P.DOWN).at(voice.cue("w1")),
                   *_on_words(voice, words, rng, dots))
            films.append(Evaluated(pld_ir.exe, s, tmp_path, f"film{pause}").frames)
    a, b = films
    assert len(b) == len(a) + 7 and a[:15] == b[:15] and a[15:] == b[22:]
