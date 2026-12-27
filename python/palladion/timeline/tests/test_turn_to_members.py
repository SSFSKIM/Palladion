"""`turn_to` beside what changes who is there: a replacement, a member that joins or leaves, a thing that goes along with another.
Each film turns as the one that says by `rotate` what is left to that turn."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


def tri(name, x=0., y=0.):
    return P.Polygon((x, y, 0), (x + 1, y, 0), (x, y + .6, 0), key=name)


def drawn(s, keys, pld_ir, folder) -> dict:
    folder.mkdir()
    ev = Evaluated(pld_ir.exe, s, folder)
    return {k: np.asarray(ev.points(k, len(ev.frames) - 1), float)[:, :2] for k in keys}


def play(s, item):
    s.play(item, run_time=.2)


def turn(s, x, to, so_far, how):
    """`x` turned to `to`, by a line or a play, in the words of `how`."""
    kind, line = how
    if kind == "turn_to":
        x.turn_to(to) if line else play(s, x.animate.turn_to(to))
    else:
        by = math.remainder(to - so_far, math.tau)
        x.rotate(by) if line else play(s, x.animate.rotate(by))


def whole(kind, change, so_far=.5):
    """A thing of two, turned by .5; then `change`; then the whole of it turned to 1.3."""
    def film(how):
        s, a, b, c = P.Scene(fps=10), tri("a"), tri("b", 1, 1), tri("c", -1, .5)
        g = kind(a, b)
        s.add(g)
        s.wait(.1)
        play(s, g.animate.rotate(.5))
        change(s, g, a, b, c)
        turn(s, g, 1.3, so_far, how)
        return s
    return film


def replaced(s, g, a, b, c): play(s, P.ReplacementTransform(a, c))
def joined(s, g, a, b, c): g.add(c)
def joined_first(s, g, a, b, c): g.add_to_back(c)
def left(s, g, a, b, c): g.remove(a), s.wait(.1)


def alone(change, so_far):
    """What came into a turned layer, turned by itself."""
    def film(how):
        s, a, b, c = P.Scene(fps=10), tri("a"), tri("b", 1, 1), tri("c", -1, .5)
        g = P.Layer(a, b)
        s.add(g)
        s.wait(.1)
        play(s, g.animate.rotate(.5))
        change(s, g, a, b, c)
        if so_far:
            play(s, g.animate.rotate(so_far))
        turn(s, c, 1.3, so_far, how)
        return s
    return film


def along(who, detach=False):
    def film(how):
        s, hand, cup = P.Scene(fps=10), tri("a"), tri("b", 2, 1)
        s.add(hand, cup)
        s.wait(.1)
        cup.attach_to(hand)
        play(s, hand.animate.rotate(.3))
        if detach:
            cup.detach()
            play(s, hand.animate.rotate(.3))
        turn(s, cup if who == "cup" else hand, 1., .3, how)
        return s
    return film


def by_the_old_name(how):
    s, a, c = P.Scene(fps=10), tri("a"), tri("c", 1, 1).rotate(.7)
    s.add(a)
    s.wait(.1)
    replaced(s, None, a, None, c)
    turn(s, a, 1., .7, how)
    return s


FILMS = {
    **{f"{kind.__name__} {change.__name__}": (whole(kind, change), "b" if change is left else "bc" if change is replaced else "abc")
       for kind in (P.VGroup, P.Layer) for change in (replaced, joined, joined_first, left)},
    "a part that came": (alone(replaced, 0.), "bc"), "a part that came, and went along": (alone(replaced, .2), "bc"),
    "a part that joined, and went along": (alone(joined, .2), "abc"),
    "hand": (along("hand"), "ab"), "cup": (along("cup"), "ab"), "cup set down": (along("cup", True), "ab"),
    "by the old name": (by_the_old_name, "c")}


@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("name", FILMS)
def test_a_turn_counts_what_turned_the_thing_whoever_came_or_went(name, line, pld_ir, tmp_path) -> None:
    film, keys = FILMS[name]
    got, want = (drawn(film((kind, line)), keys, pld_ir, tmp_path / kind) for kind in ("turn_to", "rotate"))
    for k in keys:  # turned alike: they turn about different middles, that of the thing as it was made and that of its box now
        np.testing.assert_allclose(got[k] - got[k].mean(0), want[k] - want[k].mean(0), atol=2e-5, err_msg=k)


@pytest.mark.parametrize("change", [replaced, joined, joined_first, left])
def test_a_layer_whose_parts_changed_turns_about_the_middle_a_group_does(change, pld_ir, tmp_path) -> None:
    keys = "b" if change is left else "bc"
    group, layer = (drawn(whole(kind, change)(("turn_to", False)), keys, pld_ir, tmp_path / kind.__name__) for kind in (P.VGroup, P.Layer))
    for k in keys:
        np.testing.assert_allclose(group[k], layer[k], atol=2e-5, err_msg=k)


@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("kind", [P.VGroup, P.Layer])
@pytest.mark.parametrize("change", [replaced, joined, joined_first, left])
def test_the_script_says_where_the_film_has_what_was_turned(change, kind, line, pld_ir, tmp_path) -> None:
    s, a, b, c = P.Scene(fps=10), tri("a"), tri("b", 1, 1), tri("c", -1, .5)
    g = kind(a, b)
    s.add(g)
    s.wait(.1)
    play(s, g.animate.rotate(.5))
    change(s, g, a, b, c)
    turn(s, g, 1.3, .5, ("turn_to", line))
    turn(s, g, -.4, 1.3, ("turn_to", line))
    its = {"b": b} if change is left else {"b": b, "c": c}
    said = {k: np.asarray(x.get_center(), float)[:2] for k, x in its.items()}
    s.wait(.1)
    for k, x in drawn(s, its, pld_ir, tmp_path / "film").items():
        np.testing.assert_allclose((x.min(0) + x.max(0)) / 2, said[k], atol=2e-5, err_msg=k)


def test_a_group_whose_members_all_came_after_it_was_turned_is_refused_by_name() -> None:
    s, a, b, c, d = P.Scene(fps=10), tri("a"), tri("b", 1, 1), tri("c", -1, .5), tri("d", 0, 2)
    g = P.VGroup(a, b)
    s.add(g)
    s.wait(.1)
    play(s, g.animate.rotate(.5))
    s.play(P.ReplacementTransform(a, c), P.ReplacementTransform(b, d), run_time=.2)
    with pytest.raises(NotImplementedError, match="came into it after it had been turned"):
        g.turn_to(1.3)


def test_a_layer_that_follows_a_value_and_lost_a_part_comes_home(pld_ir, tmp_path) -> None:
    s = P.Scene(fps=10)
    v, a, b = P.ValueTracker(.5), tri("a"), tri("b", 3)
    layer = P.Layer(a, b)
    layer.always.set_x(v.get_value())
    s.add(v, layer)
    s.wait(.1)
    layer.remove(b)
    home = a.get_vertices()
    for angle in (.7, -2, 0):
        s.play(layer.animate.turn_to(angle))
    np.testing.assert_allclose(a.get_vertices(), home, atol=1e-9)
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    np.testing.assert_allclose(ev.points("a", len(ev.frames) - 1)[::4], home, atol=1e-6)
