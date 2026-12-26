"""A layer's own time by the words an author has for it: what each frame shows, from a script to the engine."""

from __future__ import annotations

import json
import subprocess
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.core.tests.test_lights import package
from palladion.ir.diagnostics import DiagnosticError

FPS = 10


def runner(key="w", **words):
    """What goes right by one a second."""
    return P.Layer(P.Dot(key=key).shift(P.RIGHT * X.time()), **words)


def scene(*on) -> P.Scene:
    s = P.Scene(fps=FPS)
    s.add(*on)
    return s


def places(pld_ir, s, key="w") -> list:
    """Where that is at each frame, None where it isn't there."""
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    return [float(ev.points(key, f)[:, 0].mean()) if ev.visible(key, f) else None for f in range(len(ev.frames) - 1)]


def near(got, want) -> bool:
    return len(got) == len(want) and all(a is b is None or a is not None and b is not None and abs(a - b) < 1e-6
                                         for a, b in zip(got, want))


T = np.arange(20) / FPS


# -- each word -------------------------------------------------------------------------------------------------------------

@pytest.mark.parametrize("words, shown", [
    ({"delay": .4}, T - .4), ({"speed": .5}, T / 2), ({"speed": -1, "delay": 1}, 1 - T), ({"speed": 2, "delay": .25}, 2 * (T - .25)),
    ({"loop": .5}, np.arange(20) % 5 / 10), ({"loop": 1.2, "speed": 3}, np.arange(20) * 3 % 12 / 10),
    ({"loop": 1, "drawings": 5}, np.arange(20) % 10 // 2 / 5), ({"loop": .7, "drawings": 7}, np.arange(20) % 7 / 10),
    ({"time": lambda t: 2 - t}, 2 - T), ({"time": .3}, 0 * T + .3), ({"frames_held": 2}, np.arange(20) // 2 / 5),
    ({"frames_held": [1, 2, 2]}, np.array([k - (0, 0, 1, 0, 1)[k % 5] for k in range(20)]) / 10),
    ({"frames_held": 3, "delay": .1}, np.arange(20) // 3 * .3 - .1)])
def test_what_each_word_shows(pld_ir, words, shown) -> None:
    s = scene(runner(**words))
    s.wait(2)
    assert near(places(pld_ir, s), shown)


def test_a_value_that_changes_is_a_delay_and_a_time(pld_ir) -> None:
    for words, shown in (({"delay": lambda k: k.value}, T - np.minimum(T, 1)), ({"time": lambda k: lambda t: t + k.value}, T + np.minimum(T, 1))):
        k = P.ValueTracker(0)
        s = scene(runner(**{w: v(k) for w, v in words.items()}))
        s.play(k.animate(rate_func=P.linear).set_value(1))
        s.wait(1)
        assert near(places(pld_ir, s), shown)


# -- on the timeline -------------------------------------------------------------------------------------------------------

def test_a_new_speed_goes_on_from_where_it_is_and_a_new_delay_counts_at_once(pld_ir) -> None:
    s = scene(w := runner())
    s.wait(.5)
    w.set(speed=.5)
    s.wait(.5)
    s.play(P.Wait(1), P.Do(w.set, speed=-1).at(1.5) if hasattr(P.Do(w.set, speed=-1), "at") else P.Wait(1))
    w.set(delay=.3)
    s.wait(.5)
    got = places(pld_ir, s)
    assert near(got[:15], [*T[:5], *(.5 + (T[5:15] - .5) / 2)])
    assert near(got[15:20], 1 - (T[15:20] - 1.5)) and near(got[20:], .5 + .3 - np.arange(5) / 10)


@pytest.mark.parametrize("rate", [P.linear, P.smooth, P.rate_functions.ease_in_out_sine, lambda p: p * p * (3 - 2 * p)])
def test_a_speed_that_eases_adds_up(pld_ir, rate) -> None:
    s = scene(w := runner())
    s.wait(.5)
    s.play(w.animate(rate_func=rate).set(speed=0), run_time=1)
    s.wait(.5)
    s.play(w.animate(rate_func=P.linear).set(speed=2), run_time=.5)
    s.wait(.3)
    fine = np.linspace(0, 1, 20001)
    pace = np.array([1 - float(rate(p)) for p in fine])
    slowed = np.concatenate([[0], np.cumsum((pace[1:] + pace[:-1]) / 2) * (fine[1] - fine[0])])
    want = [*T[:5], *(.5 + slowed[np.arange(10) * 2000]), *[.5 + slowed[-1]] * 5, *(.5 + slowed[-1] + 2 * (np.arange(5) / 10) ** 2),
            *(.5 + slowed[-1] + .5 + 2 * np.arange(3) / 10)]
    assert np.abs(np.array(places(pld_ir, s)) - want).max() < 1e-6


def test_holds_are_counted_from_the_line_that_says_them(pld_ir) -> None:
    s = scene(w := runner())
    s.wait(.5)
    w.set(frames_held=3)
    s.wait(1)
    w.set(frames_held=1)
    s.wait(.5)
    assert near(places(pld_ir, s), [*T[:5], *(.5 + np.arange(10) // 3 * .3), *T[15:]])


def test_a_round_begins_and_ends_at_a_line(pld_ir) -> None:
    s = scene(w := runner())
    s.wait(1)
    w.set(loop=.4, drawings=2)
    s.wait(.5)
    w.set(loop=None, drawings=None)
    s.wait(.2)
    w.set(time=lambda t: 7)
    s.wait(.2)
    w.set(time=None, speed=2)
    s.wait(.2)
    got = places(pld_ir, s)
    assert near(got[:10], T[:10]) and near(got[10:15], [.2 * (k % 4 // 2) for k in range(10, 15)])
    assert near(got[15:], [1.5, 1.6, 7, 7, 1.9, 2.1])


F = np.arange(10)  # the frames of a play of a second, and what is shown in them of what was at .4 s at its start


@pytest.mark.parametrize("before, play, line, during, after", [
    ({}, {"frames_held": 2}, {"frames_held": 1}, .4 + F // 2 / 5, 1.4), ({"frames_held": 2}, {"frames_held": [1, 2]}, {"frames_held": 1},
     .4 + F // 3 * .3 + (F % 3 > 0) / 10, 1.4), ({}, {"loop": .4}, {"loop": None}, F % 4 / 10, 1.4),
    ({"loop": .4}, {"loop": .8}, {"loop": .3}, (F + 4) % 8 / 10, None), ({"loop": .4}, {"drawings": 2}, {"drawings": None}, F % 4 // 2 / 5, None),
    ({}, {"time": lambda t: 7}, {"time": None}, 7 + 0 * F, 1.4), ({}, {"time": lambda t: 7}, {"time": lambda t: 8 + t}, 7 + 0 * F, 9.4),
    ({}, {"speed": 0}, {"speed": 1}, .4 + F / 10 - F * F / 200, .9), ({}, {"delay": .5}, {"delay": 0}, .4 + F / 20, 1.4)])
def test_a_line_at_the_end_of_a_play_leaves_the_play_as_it_was(pld_ir, before, play, line, during, after) -> None:
    """The word of the play counts while it plays, though a line right after it says the same word anew."""
    s = scene(w := runner(**before))
    s.wait(.4)
    s.play(w.animate(rate_func=P.linear).set(**play).shift(P.UP), run_time=1)
    w.set(**line)
    s.wait(.4)
    got = places(pld_ir, s)
    assert near(got[4:14], during)
    if after is not None:
        assert near(got[14:], after + np.arange(4) / 10)
    elif "loop" in line:
        assert near(got[14:], np.arange(14, 18) % 3 / 10)
    else:
        assert near(got[14:], np.arange(14, 18) % 4 / 10)


def test_rows_and_fields_that_a_layer_shows_are_where_its_time_has_them(pld_ir) -> None:
    """Both stand beside the layer as a tracker does: what goes on with the film, and what a play moves."""
    moments = 10 * np.arange(4.)
    birds = P.Rows.from_samples(2, dict(place=moments[:, None, None] * np.ones((4, 2, 3))))
    gas = P.Field.from_samples(2, moments[:, None] * np.ones(3), x=(0, 1), time=0)
    s = scene(P.Layer(P.Dot(key="row").move_to(birds[1].place), P.Dot(key="field").move_to((gas.live(.3), 0, 0)), delay=.4),
              P.Dot(key="film").move_to((gas.live(.3), birds[1].place[1], 0)))
    s.play(gas.animate(rate_func=P.linear).set(time=1.5))
    s.wait(1)
    assert gas(.3) == 30  # which stands outside, at this line of the script
    late = np.maximum(T - .4, 0)
    assert near(places(pld_ir, s, "row"), 20 * np.minimum(late, 1.5)) and near(places(pld_ir, s, "field"), 30 * np.minimum(late, 1))
    assert near(places(pld_ir, s, "film"), 30 * np.minimum(T, 1))


def test_a_column_that_follows_a_part_of_a_layer_leaves_the_rows_at_the_films_time(pld_ir) -> None:
    """What a row is, is worked out where it is read. Rows whose time follows a part are the layer's."""
    def film(**how) -> P.Scene:
        body = P.Dot(key="body").shift(P.RIGHT * X.time())
        birds = P.Rows.from_samples(2, dict(place=10 * np.arange(4.)[:, None, None] * np.ones((4, 2, 3))),
                                    glow=lambda r: r.number + body.live.get_center()[0], **{k: v(body) for k, v in how.items()})
        s = scene(P.Layer(body, P.Dot(key="in").move_to(birds[1].place), P.Dot(key="glow").move_to((birds[1].glow, 0, 0)), delay=.4),
                  P.Dot(key="out").move_to(birds[1].place), P.Dot(key="seen").move_to((birds[1].glow, 0, 0)))
        s.wait(2)
        return s

    s = film()
    late = np.maximum(T - .4, 0)
    assert near(places(pld_ir, s, "out"), 20 * np.minimum(T, 1.5)) and near(places(pld_ir, s, "in"), 20 * np.minimum(late, 1.5))
    assert near(places(pld_ir, s, "glow"), 1 + T - .4) and near(places(pld_ir, s, "seen"), 1 + T - .4)
    s = film(time=lambda body: body.live.get_center()[0])
    assert near(places(pld_ir, s, "in"), 20 * np.minimum(late, 1.5)) and near(places(pld_ir, s, "out"), 20 * np.minimum(late, 1.5))


def test_a_layer_on_ones_in_one_on_twos(pld_ir) -> None:
    s = scene(P.Layer(runner("ones", frames_held=1), face := runner("later"), unsaid := runner("twos", frames_held=3), frames_held=2))
    unsaid.set(frames_held=None)
    s.wait(1)
    face.set(frames_held=1)
    s.wait(.5)
    face.set(frames_held=None)
    s.wait(.5)
    assert near(places(pld_ir, s, "ones"), T) and near(places(pld_ir, s, "twos"), twos := np.arange(20) // 2 / 5)
    assert near(places(pld_ir, s, "later"), [*twos[:10], *T[10:15], *twos[15:]])
    assert scene(runner(frames_held=1)).to_wire() == scene(runner()).to_wire()  # in no other, that is as ever


def test_the_layer_itself_goes_by_the_films_time(pld_ir) -> None:
    """A loop doesn't keep it from coming, going and walking on; and a part comes back every round."""
    dot = P.Dot(key="w")
    w = P.Layer(dot, loop=.5)
    s = scene()
    s.wait(1)
    s.play(P.FadeIn(w), run_time=.5)
    s.play(w.animate(rate_func=P.linear).shift(P.RIGHT), run_time=1)
    s.play(P.FadeOut(w), run_time=.5)
    s.wait(.5)
    assert near(places(pld_ir, s), [None] * 10 + [0] * 5 + list(np.arange(10) / 10) + [1] * 5 + [None] * 5)
    s = scene(w := P.Layer(dot := P.Dot(key="w"), loop=1.))
    s.play(dot.animate(rate_func=P.linear).shift(P.RIGHT))
    s.wait(1)
    assert near(places(pld_ir, s), np.arange(20) % 10 / 10)


def test_a_part_that_blinks_by_the_time_blinks_by_the_layers(pld_ir) -> None:
    dot = P.Dot(key="w")
    dot.visible = X.time() < .2
    s = scene()
    s.wait(1)
    s.add(P.Layer(dot, loop=.5))
    s.wait(1)
    assert near(places(pld_ir, s), [None] * 10 + ([0.] * 2 + [None] * 3) * 2)


def test_what_follows_it_from_outside_follows_what_is_drawn(pld_ir) -> None:
    s = scene(w := runner(speed=.5), follower := P.Dot(key="f"))
    follower.always.move_to(w[0].live.get_center())
    s.wait(1)
    assert near(places(pld_ir, s, "f"), T[:10] / 2)


# -- whatever is done with it ----------------------------------------------------------------------------------------------

def _fades(s, x):
    s.wait(.3)
    s.play(P.FadeIn(x, shift=P.UP), run_time=.5)
    s.play(P.FadeOut(x), run_time=.4)


def _walks(s, x):
    s.add(x)
    s.play(x.animate.shift(2 * P.RIGHT).rotate(.5), run_time=.4)
    s.play(x.animate.scale(2), run_time=.2)
    x.set_opacity(.5)
    s.play(P.Rotate(x, 1.), run_time=.5)


def _grows(s, x):
    s.wait(.2)
    s.play(P.GrowFromCenter(x), run_time=.5)
    s.play(P.ShrinkToCenter(x), run_time=.5)


def _grouped(s, x):
    g = P.VGroup(P.Square(key="q"), x).arrange()
    s.add(g)
    s.play(g.animate.scale(.5).shift(P.UP), run_time=.5)
    s.remove(g)
    s.wait(.2)
    s.play(P.FadeIn(g), run_time=.3)


def _layered(s, x):
    outer = P.Layer(P.Square(key="q"), x, clip=P.Circle(3.), opacity=.6)
    s.play(P.FadeIn(outer), run_time=.5)
    s.play(outer.animate.rotate(1.), run_time=.5)


def _casts(s, x):
    x.set_shadow().set_glow(P.RED)
    s.add(x)
    s.play(x.animate.set_shadow(blur=.5).shift(P.UP), run_time=.5)
    s.wait(.3)


def _becomes(s, x):
    s.add(x)
    s.wait(.3)
    s.play(P.FadeTransform(x, y := P.Square(1.5, key="q").shift(P.UP)), run_time=.5)
    s.play(P.FadeOut(y), run_time=.2)


def _came_from(s, x):
    s.add(q := P.Square(1.5, key="q").shift(P.UP))
    s.wait(.2)
    s.play(P.FadeTransform(q, x), run_time=.5)
    s.wait(.3)


def _updated(s, x):
    x.add_updater(lambda m, dt: m.shift(dt * P.UP))
    s.add(x)
    s.wait(.5)
    x.clear_updaters()
    s.wait(.3)


def _followed(s, x):
    s.add(x, words := P.Square(.2, key="q"))
    words.always.next_to(x, P.UP)
    s.play(x.animate.shift(P.LEFT), run_time=.8)


def _copied(s, x):
    s.add(x)
    s.play(x.animate.shift(P.UP), run_time=.4)
    s.play(P.FadeOut(x), run_time=.2)
    y = x.copy()
    y[0].node.key = "q"
    s.play(P.FadeIn(y), run_time=.4)


WORDS = {"slow": ({"speed": .5, "delay": .1}, lambda t: .5 * (t - .1)), "round": ({"loop": .4}, lambda t: X.mod(t + 1e-7, .4) - 1e-7),
         "form": ({"time": lambda t: 1 - t}, lambda t: 1 - t)}


@pytest.mark.parametrize("word", WORDS)
@pytest.mark.parametrize("life", [_fades, _walks, _grows, _grouped, _layered, _casts, _becomes, _came_from, _updated, _followed, _copied])
def test_it_lives_as_one_whose_parts_say_that_time_themselves(pld_ir, life, word) -> None:
    """The same script with the words, and with their formula written into what moves the part."""
    words, formula = WORDS[word]
    shown = []
    for name, (t, kw) in {"by words": (X.time(), words), "by hand": (formula(X.time()), {})}.items():
        s = scene()
        life(s, P.Layer(P.Dot(key="w").shift(P.RIGHT * t).rotate(t), **kw))
        ev = Evaluated(pld_ir.exe, s, pld_ir.tmp, name)
        shown.append([{k: (ev.points(k, f), ev.node(k, f)["opacity"]) if ev.visible(k, f) else None for k in ("w", "q") if k in ev.ids}
                      for f in range(len(ev.frames) - 1)])
    for f, (a, b) in enumerate(zip(*shown, strict=True)):
        assert a.keys() == b.keys() and {k for k in a if a[k] is None} == {k for k in b if b[k] is None}, f
        for k in a:
            if a[k] is not None:
                assert np.allclose(a[k][0], b[k][0], atol=1e-6) and a[k][1] == b[k][1], (f, k)


def test_a_line_reads_a_part_where_its_layer_draws_it(pld_ir) -> None:
    k = P.ValueTracker(.5)
    w = P.Layer(P.Dot(key="w").shift(P.RIGHT * (X.time() + k.value)), speed=.5)
    beside = P.Dot(key="q").next_to(w[0], P.UP)
    s = scene(w, beside, k)
    s.play(k.animate(rate_func=P.linear).set_value(1.5))
    w.set(speed=2)
    s.add(P.Dot(key="later").next_to(w[0], P.UP))
    s.wait(1)
    shown = np.array([*T[:10] / 2, *(.5 + 2 * T[:10])])
    want = shown + .5 + np.minimum(shown, 1)
    assert near(places(pld_ir, s), want) and near(places(pld_ir, s, "q"), want) and near(places(pld_ir, s, "later")[10:], want[10:])


HELD = {"held": {"frames_held": 3}, "held in turns": {"frames_held": [1, 3, 2]}, "held, late": {"frames_held": 3, "delay": .17},
        "round": {"loop": .4}, "slow": {"speed": .5, "delay": -.2}, "on ones": {"frames_held": 1}}
LAYERS = {
    "its part moves": lambda d, moves, k, w: P.Layer(d.shift(moves), **w),
    "it moves and turns": lambda d, moves, k, w: P.Layer(d.shift(P.LEFT), **w).shift(moves).rotate(X.time() * k),
    "in one that is late": lambda d, moves, k, w: P.Layer(P.Layer(d.shift(moves), **w).shift(moves), delay=.2, speed=2),
    "around one that is late": lambda d, moves, k, w: P.Layer(P.Layer(d.shift(moves), delay=.2, speed=2), **w),
    "around one on twos": lambda d, moves, k, w: P.Layer(P.Layer(d.shift(moves), frames_held=2).shift(moves), **w),
    "in one on twos": lambda d, moves, k, w: P.Layer(P.Layer(d.shift(moves), **w), frames_held=2).shift(moves),
    "sized about its middle": lambda d, moves, k, w: P.Layer(P.Dot().shift(3 * P.LEFT), d.shift(moves), **w).scale(2)}


@pytest.mark.parametrize("layer", LAYERS)
@pytest.mark.parametrize("words", HELD)
def test_a_line_reads_a_part_as_it_is_drawn_whatever_the_layers_say_of_their_time(pld_ir, words, layer) -> None:
    k = P.ValueTracker(.5)
    LAYERS[layer](d := P.Dot(key="w"), P.RIGHT * (X.time() + X.time() * k.value), k.value, HELD[words])
    top = d
    while top.node.parent is not None and (above := next((ref() for ref in top._parents.values()), None)) is not None:
        top = above
    s = scene(top, k, P.Dot(key="q").move_to(d.get_center()))
    s.play(k.animate(rate_func=P.linear).set_value(1.5))
    s.wait(.3)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    got, want = ([ev.points(key, f)[:, :2].min(0) + ev.points(key, f)[:, :2].max(0) for f in range(13)] for key in ("q", "w"))
    assert np.allclose(got, want, atol=1e-6) and np.ptp(want, axis=0).max() > .3


@pytest.mark.parametrize("words", [*HELD.values(), {"loop": .6, "drawings": 3}, {"time": lambda t: 1 - t}], ids=lambda words: "-".join(words))
def test_a_part_of_a_layer_that_is_not_in_the_film_is_read_as_it_would_be_drawn(pld_ir, words) -> None:
    s = scene(P.Dot(key="q").next_to((w := runner(key=None, **words))[0], P.UP), same := w.copy())
    same[0].node.key = "w"
    s.wait(1)
    assert near(places(pld_ir, s, "q"), places(pld_ir, s))


def test_a_layer_that_stands_still_at_the_start_is_read_there(pld_ir) -> None:
    for time in (0, 0.0, lambda t: 0 * t):
        w = P.Layer(P.Dot(key="w").shift(P.RIGHT * (X.time() + 2)), time=time)
        s = scene(w, P.Dot(key="q").next_to(w[0], P.UP))
        s.wait(.5)
        assert near(places(pld_ir, s), [2] * 5) and near(places(pld_ir, s, "q"), [2] * 5)


def test_a_part_of_a_layer_whose_delay_follows_a_value_is_read(pld_ir) -> None:
    k = P.ValueTracker(0)
    w = P.Layer(P.Dot(key="w").shift(P.RIGHT * X.time()), P.Dot(key="still").shift(P.LEFT), delay=k.value)
    beside = P.Dot(key="q").next_to(w[0], P.UP)
    assert np.allclose(w[1].get_center(), P.LEFT)
    s = scene(k, w, beside)
    w.move_to(w.get_center() + P.UP)
    s.play(k.animate(rate_func=P.linear).set_value(.5))
    s.wait(1)
    want = T - np.minimum(T, 1) / 2
    assert near(places(pld_ir, s), want) and near(places(pld_ir, s, "q"), want)
    for words in ({"delay": (k := P.ValueTracker(.1)).value}, {"time": 0}):  # each another time than the scene's
        s = scene(P.Layer(dot := P.Dot(key="w"), **words), *([k] if "delay" in words else []))
        s.play(dot.animate.shift(P.UP))
        with pytest.raises(DiagnosticError, match="keeps time of its own.*live"):
            dot.get_center()
        s.to_wire()


def test_what_a_part_is_put_by_in_its_own_layer_is_in_their_time(pld_ir) -> None:
    """A line that sizes a part about its middle, or puts another beside it, reads where it is as both of them see it."""
    for words, shown in (({"delay": .4}, T[:10] - .4), ({"loop": .5}, T[:10] % .5), ({"frames_held": 3}, np.arange(10) // 3 * .3),
                         ({"frames_held": 2, "speed": 2}, np.arange(10) // 2 * .4)):
        w = P.Layer(P.Dot(key="w").shift(P.RIGHT * X.time()), **words)
        w[0].scale(2)
        w.add(P.Dot(key="q").next_to(w[0], P.UP))
        s = scene(w)
        s.wait(1)
        assert near(places(pld_ir, s), shown) and near(places(pld_ir, s, "q"), shown)


def test_what_is_put_by_a_part_after_a_play_of_its_layer_or_copied_with_it_follows_it(pld_ir) -> None:
    lead = P.Dot().shift(P.RIGHT * X.time())
    w = P.Layer(lead, part := P.Dot(key="w").shift(P.RIGHT * lead.live.get_center()[0]))
    s = scene(w)
    s.play(w.animate.shift(P.UP), run_time=.5)
    w.set(speed=2, frames_held=3)
    s.add(P.Dot(key="q").next_to(part, P.UP))
    s.wait(1)
    got = places(pld_ir, s)
    assert near(got[5:], .5 + np.arange(10) // 3 * .6) and near(places(pld_ir, s, "q")[5:], got[5:])

    w = P.Layer(P.Dot(key="w").shift(P.RIGHT * X.time()), delay=.4)
    both = P.VGroup(w, P.Dot(key="q").next_to(w[0], P.UP))
    other = both.copy()
    other[0].set(delay=.1), setattr(other[0][0].node, "key", "w2"), setattr(other[1].node, "key", "q2")
    s = scene(both, other)
    s.wait(1)
    for a, b, late in (("w", "q", .4), ("w2", "q2", .1)):
        assert near(places(pld_ir, s, a), T[:10] - late) and near(places(pld_ir, s, b), T[:10] - late)


def test_a_line_after_a_play_of_a_part_does_not_say_where_it_is(pld_ir) -> None:
    s = scene(w := P.Layer(dot := P.Dot(key="w"), P.Square(.1), loop=.5), free := P.Layer(P.Dot()))
    s.play(dot.animate.shift(P.UP), free[0].animate.shift(P.UP), run_time=.4)
    for read in (dot.get_center, w.get_center, lambda: P.Dot().next_to(dot)):
        with pytest.raises(DiagnosticError, match="keeps time of its own.*live") as e:
            read()
        assert e.value.code == "PLAY_READ_UNKNOWN"
    assert np.allclose(w[1].get_center(), 0) and np.allclose(free[0].get_center(), P.UP) and w.copy()[0] is not dot
    s.play(w.animate.shift(P.UP), run_time=.1)
    s.add(other := P.Dot(key="q"))
    other.next_to(dot, P.UP, buff=0)
    s.wait(.1)
    s.to_wire()


# -- copies ----------------------------------------------------------------------------------------------------------------

def test_a_copy_goes_on_as_the_first_one_does(pld_ir) -> None:
    s = scene(w := runner(speed=2))
    s.wait(.5)
    w.set(speed=.5)
    s.wait(.5)
    s.play(w.animate(rate_func=P.linear).set(speed=1), run_time=.5)
    same, late, fast = w.copy(), w.copy().set(delay=.2), w.copy()
    for c, key in ((same, "same"), (late, "late"), (fast, "fast")):
        c[0].node.key = key
    s.add(same, late, fast)
    s.wait(.3)
    fast.set(speed=3)
    w.set(speed=0)
    s.wait(.2)
    first, there = np.array(places(pld_ir, s)), slice(15, 20)
    going = first[15] + np.arange(5) / 10
    assert near(first[there], [*going[:4], going[3]])
    assert near(places(pld_ir, s, "same")[there], going) and near(places(pld_ir, s, "late")[there], going - .2)
    assert near(places(pld_ir, s, "fast")[there], [*going[:4], going[3] + .3])
    s = scene(w := runner())  # where a line has said the word first
    s.wait(.5)
    w.set(speed=.5)
    s.wait(.5)
    s.add(same := w.copy())
    same[0].node.key = "same"
    s.wait(.5)
    assert near(places(pld_ir, s)[10:], .75 + np.arange(5) / 20) and near(places(pld_ir, s, "same")[10:], .75 + np.arange(5) / 20)
    w = P.Layer(P.Dot(), delay=.1)
    c = w.copy().set(speed=3)
    assert (w.delay, w.speed, c.delay, c.speed, c.loop, c.frames_held) == (.1, 1, .1, 3, None, 1)


@pytest.mark.parametrize("words", [{"frames_held": 3}, {"delay": .2}, {"speed": .5, "frames_held": 2}, {}], ids=lambda words: "-".join(words))
def test_a_copy_of_a_part_alone_is_drawn_as_that_part_is(pld_ir, words) -> None:
    """In a layer that turns, grows and moves by itself, in one that keeps the time said."""
    inner = P.Layer(P.Square(.5, key="part").shift(P.RIGHT), frames_held=2, loop=.5)
    inner.rotate(X.time()).shift(P.UP * X.time())
    w = P.Layer(inner, **words).rotate(X.time() / 2, about_point=P.ORIGIN)
    alone = inner[0].copy()
    alone.node.key = "alone"
    s = scene(w, alone)
    s.wait(1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    assert all(np.allclose(ev.points("alone", f), ev.points("part", f), atol=1e-6) for f in range(10))


# -- one frame, and a scene that says nothing of it ----------------------------------------------------------------------------

def keys(pld_ir, wire, *frames) -> list:
    (pld_ir.tmp / "s.wire").write_bytes(wire)
    subprocess.run([pld_ir.exe, "build", pld_ir.tmp / "s.wire", "-o", pld_ir.tmp / "s.pldn"], check=True, capture_output=True)
    out = subprocess.run([pld_ir.exe, "keys", pld_ir.tmp / "s.pldn", *frames], check=True, capture_output=True, text=True).stdout
    return [json.loads(line)["frame_key"] for line in out.splitlines()]


def test_one_frame_alone_is_the_films(pld_ir) -> None:
    k = P.ValueTracker(0)
    arm = P.Square(.5, key="arm").shift(P.RIGHT)
    hand = P.Dot().shift(P.UP * X.time())
    birds, gas = P.Rows.from_samples(2, dict(place=np.arange(9.)[:, None, None] * np.ones((9, 2, 3)))), P.Field.from_samples(2, np.eye(9), x=(0, 1), time=0)
    s = scene(w := P.Layer(hand, arm, P.Dot().move_to((gas.live(.3), birds[1].place[1], 0)), runner("in", frames_held=2), loop=1., drawings=5), k, late := runner("late", delay=k.value))
    s.add(P.Dot().shift(P.RIGHT * X.ago(hand.live.get_center()[1], .3)))
    s.play(arm.animate.rotate(1.), k.animate.set_value(.5), gas.animate.set(time=2))
    s.play(w.animate.shift(P.UP), late.animate.set(frames_held=3))
    w.set(speed=.5)
    s.wait(1)
    whole = keys(pld_ir, s.to_wire())
    assert len(whole) == 30
    for f in (0, 1, 7, 10, 13, 22, 29):
        assert keys(pld_ir, s.to_wire(at=Fraction(f, FPS)), "--frames", f"{f}:{f + 1}") == [whole[f]]
    assert s.to_wire() == s.to_wire()


def test_one_frame_alone_has_what_the_rows_of_copies_follow_at_the_copies_time(pld_ir) -> None:
    """Rows that go into a layer, since their time follows a part of it, and that copies outside of it are placed by: their formula
    is worked out at the film's time, where the tracker it reads is still on its way."""
    body, k = P.Dot().shift(P.RIGHT * X.time()), P.ValueTracker(0, key="k")
    birds = P.Rows.from_samples(2, dict(size=1 + np.arange(8.).reshape(4, 2)), place=lambda r: (r.number, k.value, 0), time=body.live.get_center()[0])
    s = scene(P.Layer(body, P.Dot().move_to((birds[1].size, 0, 0)), delay=.4), P.Copies(P.Cube(1), birds))
    s.wait(1)
    s.play(k.animate.set_value(3))

    def tracked(wire) -> list:
        """The tracker's number at each frame."""
        (pld_ir.tmp / "s.wire").write_bytes(wire)
        subprocess.run([pld_ir.exe, "build", pld_ir.tmp / "s.wire", "-o", pld_ir.tmp / "s.pldn"], check=True, capture_output=True)
        dump, frames = (subprocess.run([pld_ir.exe, say, pld_ir.tmp / "s.pldn"], check=True, capture_output=True, text=True).stdout
                        for say in ("dump", "evaluate"))
        it, = (str(n["id"]) for n in json.loads(dump)["composition"]["nodes"] if n.get("key") == "k")
        return [float.fromhex(json.loads(line)["nodes"][it]["properties"]["value"][0]) for line in frames.splitlines()]

    whole = tracked(s.to_wire())
    assert len(set(whole[10:20])) == 10
    for f in (3, 12, 13, 19):
        assert tracked(s.to_wire(at=Fraction(f, FPS)))[f] == whole[f]


def test_a_layer_that_says_nothing_of_it_is_written_as_ever(pld_ir) -> None:
    def film(**words):
        s = scene(P.Layer(P.Dot(), clip=P.Circle(1.), **words))
        s.wait(.5)
        return s

    plain = film().to_wire()
    assert film(delay=0, speed=1).to_wire() == plain != film(delay=1).to_wire()
    c = package(film(loop=1., frames_held=2)).Composition()
    nodes = [c.Nodes(i) for i in range(c.NodesLength())]
    layer = next(n for n in nodes if n.TypeName() == b"Layer")
    inner = next(n for n in nodes if n.TypeName() == b"OwnTime")
    assert layer.ShownFrame() is not None and layer.OwnTime() is None and inner.OwnTime() is not None and inner.ShownFrame() is None
    assert not any(n.Label() in (b"loop", b"frames_held") for n in nodes)


# -- a moment ago --------------------------------------------------------------------------------------------------------------

@pytest.mark.parametrize("words", [{"loop": .7}, {"delay": .4}, {"speed": .5, "delay": -.3}, {"frames_held": 3}, {"loop": .8, "drawings": 4},
                                   {"loop": .7, "frames_held": 2}, {"time": lambda t: X.sin(3 * t)}])
def test_what_a_part_was_a_moment_ago_is_what_was_drawn(pld_ir, words) -> None:
    """Of a part that plays and formulas move, by a reader outside; and in a layer of ones in it, if the outer is held."""
    k = P.ValueTracker(0)
    hand = P.Dot(key="w").shift(P.UP * k.value + P.RIGHT * X.time())
    inner = P.Layer(hand, **{"frames_held": 1} if "frames_held" in words else {"speed": 2})
    late = P.ValueTracker(X.ago(hand.live.get_center()[0], .3), key="late")
    s = scene(k, late, P.Layer(inner, **words))
    s.play(k.animate.set_value(1), hand.animate.shift(P.RIGHT), run_time=.6)
    s.wait(1.4)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    drawn = [float(ev.points("w", f)[:, 0].mean()) for f in range(20)]
    assert near([ev.prop("late", "value", f)[0] for f in range(20)], [drawn[max(f - 3, 0)] for f in range(20)]) and np.ptp(drawn) > .3


def test_what_a_part_reads_of_a_moment_ago_is_by_its_own_time(pld_ir) -> None:
    k = P.ValueTracker(0)
    s = scene(k, P.Layer(P.Dot(key="w").shift(P.RIGHT * X.ago(k.value, .2)), loop=1.))
    s.play(k.animate(rate_func=P.linear).set_value(1.), run_time=1)
    s.wait(1)
    assert near(places(pld_ir, s), np.maximum(T % 1 - .2, 0))


def test_what_is_put_beside_a_part_goes_by_what_the_part_reads_in_its_time(pld_ir) -> None:
    k = P.ValueTracker(0)
    lead = P.Dot().shift(P.RIGHT * X.time())
    w = P.Layer(lead, part := P.Dot(key="w").shift(P.RIGHT * (lead.live.get_center()[0] + k.value)), loop=.5)
    beside = P.Dot(key="beside").move_to(part.get_center())
    s = scene(k, w, beside)
    s.play(k.animate(rate_func=P.linear).set_value(1.), run_time=1)
    s.wait(1)
    assert near(places(pld_ir, s), 2 * (T % .5)) and near(places(pld_ir, s, "beside"), 2 * (T % .5))


# -- what is refused -----------------------------------------------------------------------------------------------------------

@pytest.mark.parametrize("words, error, says", [
    ({"loop": 0}, ValueError, "more than 0"), ({"loop": -1}, ValueError, "more than 0"), ({"speed": float("inf")}, ValueError, "finite"),
    ({"drawings": 12}, ValueError, "loop="), ({"drawings": 2.5, "loop": 1}, ValueError, "whole"), ({"frames_held": 0}, ValueError, "from 1"),
    ({"frames_held": 1.5}, ValueError, "whole"), ({"frames_held": []}, ValueError, "a list"), ({"speed": "2"}, TypeError, "a number"),
    ({"time": lambda t: t, "speed": 2}, ValueError, "speed="), ({"time": "2"}, TypeError, "function"), ({"time": float("nan")}, ValueError, "finite"),
    ({"speed": X.time()}, NotImplementedError, "time="), ({"loop": X.time()}, NotImplementedError, "a line")])
def test_what_is_no_time(words, error, says) -> None:
    for say in (lambda: runner(**words), lambda: runner().set(**words)):
        with pytest.raises(error, match=says):
            say()


def test_a_part_that_changes_where_the_round_never_gets_is_refused_at_its_line() -> None:
    s = scene(w := P.Layer(dot := P.Dot(key="hat"), loop=.5))
    s.wait(1)
    s.play(dot.animate.shift(P.UP))
    with pytest.raises(DiagnosticError, match="translation of Dot 'hat' changes at 1 s .* never goes past 0.4 s") as e:
        s.to_wire()
    assert e.value.code == "OWN_TIME_NOT_REACHED" and e.value.file == __file__


def test_words_are_a_layers_and_other_names_go_on_to_set() -> None:
    w = runner()
    assert w.set(speed=2, height=3.) is w and w.speed == 2 and np.isclose(w.height, 3)
    w.set(drawing="open")
    assert w.drawing == "open"


def test_the_guides_scene_is_written(monkeypatch) -> None:
    guide = (Path(__file__).resolve().parents[4] / "docs/authoring.md").read_text()
    block = guide.split("### On twos, round and round, slower")[1].split("```python\n")[1].split("```")[0]
    films = []
    monkeypatch.setattr(P, "run", films.append)
    exec(compile(block, "guide", "exec"), {})
    assert len(films) == 1 and films[0].to_wire()
