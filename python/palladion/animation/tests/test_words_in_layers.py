"""`always` at a line after a play, of what is in a layer that is turned, sized or moved: it is said of the scene, as before the
first play."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation.tests.golden import Evaluated


def corner(x=0., **kw):
    return P.Polygon((x, 0, 0), (x + 2, 0, 0), (x, 1, 0), **kw)


def seen(ev, key, f) -> np.ndarray:
    return ev.points(key, f)[::4, :2]


PLACES = {"made so": lambda L: L.rotate(.4).shift(P.UP).scale(.5), "moved alone": lambda L: L.shift(P.UP + P.RIGHT),
          "by a play": lambda L: L.animate.rotate(.4).shift(P.UP).scale(.5), "at a line": lambda L: L.rotate(.4).stretch(2, 1)}
WORDS = {"set_x": (lambda x, v, d: x.set_x(v), (1, 0)), "set_y": (lambda x, v, d: x.set_y(-v), (0, -1)),
         "move_to": (lambda x, v, d: x.move_to((v, 2 * v, 0)), (1, 2)), "shift": (lambda x, v, d: x.shift((0, v, 0)), (0, 1)),
         "next_to": (lambda x, v, d: x.next_to(d, P.UR), (1, 0))}
WHAT = {"a thing": lambda a: (a, P.Layer(a, corner(3))), "a group": lambda a: (P.VGroup(a, corner(3)), None),
        "a part of a group": lambda a: (a, P.VGroup(a, corner(3))), "in a layer in a layer": lambda a: (a, P.Layer(P.Layer(a).rotate(1), corner(3)))}


def made(what, key):
    x, held = WHAT[what](corner(key=key))
    return x, held if isinstance(held, P.Layer) else P.Layer(held or x)


@pytest.mark.parametrize("place", PLACES)
def test_a_word_said_after_a_play_goes_the_scene_s_way(pld_ir, tmp_path, place) -> None:
    """Beside each its like, placed by the same word with numbers."""
    s, v, d, its = P.Scene(fps=10), P.ValueTracker(0.), P.Dot((0, 1, 0)), []
    s.add(v, d)
    for what in WHAT:
        for word, (say, way) in WORDS.items():
            key = f"{what}, {word}"
            (x, L), (still, other) = made(what, key), made(what, key + ", still")
            s.add(L, other)
            its.append((key, x, still, L, other, say, np.array(way)))
    layers, early = [held for _, _, _, *two, _, _ in its for held in two], place != "at a line"
    if not early:
        s.wait(.1)
    moves = [PLACES[place](held) for held in layers]
    if place == "by a play":
        s.play(*moves, run_time=.1)
    elif early:
        s.wait(.1)
    for _, x, still, _, _, say, _ in its:
        say(x.always, v.get_value(), d)
        say(still, 0, d)
    s.play(v.animate(rate_func=R.linear).set_value(2), d.animate(rate_func=R.linear).shift(2 * P.RIGHT))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    for key, *_, way in its:
        for f in (0, 5, 10):
            np.testing.assert_allclose(seen(ev, key, 1 + f), seen(ev, key + ", still", 1 + f) + f / 5 * way, atol=1e-6, err_msg=f"{key} at {f}")


def test_a_value_turns_and_sizes_it_about_its_own_middle_there(pld_ir, tmp_path) -> None:
    s, v = P.Scene(fps=10), P.ValueTracker(0.)
    a, b = corner(key="a"), corner(key="b")
    s.add(v, P.Layer(a, corner(3)).rotate(.4).shift(P.UP), P.Layer(b, corner(3)).rotate(-1).scale(2))
    s.wait(.1)
    a.always.rotate(v.get_value())
    b.always.scale(1 + v.get_value())
    s.play(v.animate(rate_func=R.linear).set_value(1))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)

    def about(x):
        return (x.min(axis=0) + x.max(axis=0)) / 2

    was, to = seen(ev, "a", 1), seen(ev, "a", 11)
    M = np.array([[math.cos(1), -math.sin(1)], [math.sin(1), math.cos(1)]])
    np.testing.assert_allclose(to, (was - about(was)) @ M.T + about(was), atol=1e-6)
    was, to = seen(ev, "b", 1), seen(ev, "b", 11)
    np.testing.assert_allclose(to, 2 * (was - about(was)) + about(was), atol=1e-6)


def test_a_layer_that_is_turned_after_the_word_takes_it_along(pld_ir, tmp_path) -> None:
    s, v = P.Scene(fps=10), P.ValueTracker(0.)
    a = corner(key="a")
    L = P.Layer(a, corner(3)).rotate(.4)
    s.add(v, L)
    s.wait(.1)
    a.always.set_x(v.get_value())
    s.play(L.animate.rotate(.5))
    s.play(v.animate.set_value(2))
    s.wait(.2)
    ev = Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(seen(ev, "a", 21) - seen(ev, "a", 11), [(2 * math.cos(.5), 2 * math.sin(.5))] * 3, atol=1e-6)


OWN = {"move_to": lambda L, d: L.move_to((.3, .2, 0)), "next_to": lambda L, d: L.next_to(d, P.RIGHT), "set_x": lambda L, d: L.set_x(.3),
       "scale, move_to": lambda L, d: L.scale(1.3).move_to((.3, .2, 0)), "move_to, turn": lambda L, d: L.move_to((.3, .2, 0)) and L.rotate(1.)}


@pytest.mark.parametrize("held", ("a layer", "a layer in it"))
def test_a_layer_moved_by_its_own_middle_stays_so_when_a_part_goes_by_something_later(pld_ir, tmp_path, held) -> None:
    """Beside each its like, of which no part does."""
    s, d, its = P.Scene(fps=10), P.Dot((1, .5, 0)), []
    s.add(d)
    for move in OWN:
        for like in ("", ", like"):
            a, c = corner(key=move + like + "a"), P.Square(.3, key=move + like + "c").shift(P.UL)
            L = P.Layer(a, c) if held == "a layer" else P.Layer(P.Layer(a, c))
            s.add(L)
            its.append((move + like, a, L))
    s.wait(.1)
    for name, _, L in its:
        OWN[name.partition(", like")[0]](L, d)
    s.wait(.2)
    for name, a, _ in its:
        if "like" not in name:
            a.always.set_x(d.live.get_x())
    s.play(d.animate.shift(P.RIGHT), run_time=.2)
    s.wait(.1)
    ev, wrong = Evaluated(pld_ir, s, tmp_path), []
    for move in OWN:
        for f in range(len(ev.frames)):
            for part in "ac" if f < 3 else "c":
                if np.abs(seen(ev, move + part, f) - seen(ev, f"{move}, like{part}", f)).max() > 2e-5:
                    wrong.append((move, part, f))
        a = ev.points(move + "a", len(ev.frames) - 1)[:, 0]
        if abs((a.min() + a.max()) / 2 - 2) > 2e-5:
            wrong.append((move, "goes by the dot"))
    assert not wrong


BOTH = {"set_x": lambda x, v: x.set_x(v), "move_to": lambda x, v: x.move_to((v, -v, 0)), "shift": lambda x, v: x.shift((v, 0, 0)),
        "rotate": lambda x, v: x.rotate(v), "scale": lambda x, v: x.scale(1 + v)}


@pytest.mark.parametrize("between", (False, True))
def test_a_word_on_the_layer_and_then_one_on_a_part_of_it(pld_ir, tmp_path, between) -> None:
    """Said of what follows a value, in the order said, after a play: beside each its like, placed by the same words with a number."""
    s, v, its = P.Scene(fps=10), P.ValueTracker(.2), []
    s.add(v)
    for one in BOTH:
        for two in BOTH:
            key = f"{one}, {two}"
            pair = [(a := corner(key=key + k), P.Layer(a, P.Square(.3).shift(P.UL))) for k in ("", ", like")]
            s.add(pair[0][1])
            its.append((key, one, two, *pair))
    s.wait(.1)
    for _, one, _, (_, L), _ in its:
        BOTH[one](L.always, v.get_value())
    if between:
        s.wait(.1)
    for _, _, two, (a, _), _ in its:
        BOTH[two](a.always, v.get_value())
    s.play(v.animate.set_value(1.), run_time=.3)
    for _, one, two, _, (a, L) in its:
        BOTH[one](L, 1.)
        BOTH[two](a, 1.)
        s.add(L)
    s.wait(.1)
    ev = Evaluated(pld_ir, s, tmp_path)
    f = len(ev.frames) - 1
    assert not [key for key, *_ in its if np.abs(seen(ev, key, f) - seen(ev, key + ", like", f)).max() > 2e-5]
