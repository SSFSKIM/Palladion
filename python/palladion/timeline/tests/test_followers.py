"""What follows an object, or a group that it is in, goes over to what takes its place, and nothing jumps."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.ink import middle
from palladion.core import Group as Node
from palladion.mobject.owner import Owner
from palladion.timeline.followers import FollowRefused, FollowWarning

EVEN = {"rate_func": lambda t: t}
A, B, C, D = (-3., 0.), (2., 1.), (-1., 0.), (0., -2.)


def even(change, *its):
    return change(*its, **EVEN)


class Stage:
    """`a` and `c` in a group on the scene, `b` and `d` not there yet, and a dot that is to follow something."""

    def __init__(self):
        self.a, self.c = (P.Square(.6, key=k).shift(x * P.RIGHT) for k, x in (("a", -3), ("c", -1)))
        self.b, self.d = (P.Circle(.3, key=k).shift((*at, 0.)) for k, at in (("b", B), ("d", D)))
        self.g, self.dot = P.VGroup(self.a, self.c), P.Dot(key="dot")
        self.s = P.Scene(fps=10)
        self.s.add(self.g, self.dot)

    def way(self, pld_ir, *plays, of="dot") -> list:
        """The middle of `of` in every frame."""
        self.s.timeline = P.Sequential(*plays, P.Wait(.2))
        ev = Evaluated(pld_ir.exe, self.s, pld_ir.tmp)
        return [middle(ev, f, of)[:2] for f in range(len(ev.frames))]


def between(p, q, share):
    return np.array(p) + (np.array(q) - p) * share


def follows(way, *stops) -> None:
    """It goes evenly from each stop to the next, ten frames each, from the film's start."""
    for k, (p, q) in enumerate(zip(stops, stops[1:])):
        for f in range(11):
            np.testing.assert_allclose(way[10 * k + f], between(p, q, f / 10), atol=1e-6, err_msg=f"{k}: {f}")


def up(p):
    return p[0], p[1] + 1


@pytest.mark.parametrize("change", [P.ReplacementTransform, P.FadeTransform])
def test_by_name(change, pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.a)
    follows(x.way(pld_ir, even(change, x.a, x.b), x.b.animate(**EVEN).shift(P.UP)), A, B, up(B))


@pytest.mark.parametrize("into", ["what is not there yet", "what is in sight"])
def test_by_a_group_in_a_group(into, pld_ir) -> None:
    x = Stage()
    if into == "what is in sight":
        x.s.add(x.b)
    x.dot.always.move_to(P.VGroup(P.VGroup(x.a)))
    follows(x.way(pld_ir, even(P.ReplacementTransform, x.a, x.b), x.b.animate(**EVEN).shift(P.UP)), A, B, up(B))


def test_by_a_group(pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.g)
    way = x.way(pld_ir, even(P.ReplacementTransform, x.a, x.b), x.b.animate(**EVEN).shift(P.UP))
    follows(way[10:], (.5, .5), (.5, 1.))
    assert max(np.abs(np.diff(way, axis=0)).max(1)) < .3


def test_the_parts_of_what_matches_go_their_ways_and_the_follower_from_box_to_box(pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.a)
    way = x.way(pld_ir, even(P.TransformMatchingShapes, x.a, x.b), x.b.animate(**EVEN).shift(P.UP))
    follows(way[10:], B, up(B))
    assert tuple(way[0]) == pytest.approx(A) and max(np.abs(np.diff(way, axis=0)).max(1)) < 1.


def test_a_chain_and_back(pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.a)
    R = P.ReplacementTransform
    follows(x.way(pld_ir, even(R, x.a, x.b), even(R, x.a, x.d), even(R, x.d, x.a), x.a.animate(**EVEN).shift(P.UP)),
            A, B, D, A, up(A))


def test_it_stays_with_the_last_that_was_there_until_its_name_comes_back(pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.a)
    way = x.way(pld_ir, even(P.ReplacementTransform, x.a, x.b), P.FadeOut(x.b), P.FadeIn(x.a), x.a.animate(**EVEN).shift(P.UP))
    follows([*way[:20], B], A, B, B)
    follows(way[20:], A, A, up(A))


def test_an_object_whose_successor_has_gone_goes_over_to_another(pld_ir) -> None:
    x = Stage()
    x.dot.always.move_to(x.a)
    way = x.way(pld_ir, even(P.ReplacementTransform, x.a, x.b), P.FadeOut(x.b), even(P.ReplacementTransform, x.a, x.d),
                x.a.animate(**EVEN).shift(P.UP))
    follows([*way[:20], B], A, B, B)
    follows(way[20:], A, D, up(D))


def test_what_comes_keeps_to_the_place_it_was_put_by(pld_ir) -> None:
    x = Stage()
    x.b.always.next_to(x.a, P.UP)
    way = x.way(pld_ir, even(P.ReplacementTransform, x.a, x.b), x.c.animate.shift(P.UP), of="b")
    assert tuple(way[0]) == pytest.approx(A)
    np.testing.assert_allclose(way[10:], [way[10]] * len(way[10:]), atol=1e-9)
    assert way[10][0] == pytest.approx(A[0]) and .5 < way[10][1] < 1.


def test_what_comes_into_a_group_that_it_follows_is_refused(pld_ir) -> None:
    for by in ("itself", "a label"):
        x = Stage()
        if by == "itself":
            x.b.always.next_to(x.g, P.UP)
        else:
            x.dot.always.next_to(x.g, P.UP)
            x.b.always.next_to(x.dot, P.UP)
        x.s.timeline = P.Sequential(P.ReplacementTransform(x.a, x.b), P.Wait(.2))
        with pytest.raises(FollowRefused, match=r"follows .*, and .* puts .*, whose place goes by that, into it"):
            x.s.to_wire()


@pytest.mark.parametrize("moves", ["b", "the whole"])
def test_a_part_of_what_is_drawn_as_one(moves, pld_ir) -> None:
    x = Stage()
    whole = Owner(Node(type_name="Whole", key="whole"), p := P.Square(.6).shift(3 * P.LEFT), P.Square(.6).shift(P.LEFT))
    x.s.add(whole)
    x.dot.always.move_to(whole)
    way = x.way(pld_ir, even(P.ReplacementTransform, p, x.b),
                (x.b if moves == "b" else whole).animate(**EVEN).shift(P.UP))
    follows(way[10:], (.5, .5), (.5, 1. if moves == "b" else 1.5))
    assert tuple(way[0]) == pytest.approx((-2., 0.)) and max(np.abs(np.diff(way, axis=0)).max(1)) < .3


@pytest.mark.parametrize("seen", [True, False])
def test_what_follows_a_point_goes_on_as_it_was_and_warns(seen, pld_ir) -> None:
    old, new = (P.ParametricFunction(lambda t, y=y: (t, y * t, 0), t_range=[0, 1]) for y in (0, 1))
    s, dot = P.Scene(fps=10), P.Dot(key="dot")
    dot.move_to(old.at_fraction(.5).point)
    s.add(old, dot)
    s.timeline = P.Sequential(old.animate.shift(P.UP), *(() if seen else (P.FadeOut(dot),)),
                              P.ReplacementTransform(old, new), P.Wait(.2))
    with warnings.catch_warnings(record=True) as told:
        warnings.simplefilter("always")
        s.to_wire()
    said = [str(w.message) for w in told if issubclass(w.category, FollowWarning)]
    assert len(said) == seen and all("dot follows a point of what ReplacementTransform at" in m for m in said)
