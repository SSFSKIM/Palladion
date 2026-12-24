"""A path of one point stands where it reads: in the box of what holds it, and as the end of a morph.

A `VectorizedPoint` draws nothing, so a film shows where the engine has it only by what is placed
by it. Where that should be is worked out here from the points themselves.
"""

import math
import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.layout.tests.test_item_animations import drawn, films  # noqa: F401
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def started(at, **style):
    path = P.VMobject(**style)
    path.start_new_path((*at, 0))
    return path


def seen(film, frame) -> np.ndarray:
    """The middle of each thing drawn, left to right."""
    d = drawn(film, frame)
    return np.array(sorted(((d[:, :2] + d[:, 2:4]) / 2).tolist()))


def member(r: random.Random):
    """A small square or a point, with where its middle is and half its side."""
    at = r.uniform(-3, 3), r.uniform(-2, 2)
    kind = r.choice(["square", "point", "started"])
    if kind == "square":
        return P.Square(.1).move_to((*at, 0)), at, .05
    return P.VectorizedPoint((*at, 0)) if kind == "point" else started(at, stroke_width=0), at, 0.


@pytest.mark.parametrize("laid_out", [False, True])
@pytest.mark.parametrize("seed", range(16))
def test_a_group_with_points_is_sized_and_turned_about_the_middle_of_all_of_it(seed, laid_out, films) -> None:  # noqa: F811
    r = random.Random(seed)
    members, at, half = zip((P.Square(.1), (0., 0.), .05), *(member(r) for _ in range(r.randint(1, 4))), strict=True)
    at, half = np.array(at), np.array(half)[:, None]
    g = P.VGroup(P.VGroup(*members[:2]), *members[2:]) if r.random() < .5 else P.VGroup(*members)
    s = P.Scene(fps=8)
    s.add(P.Flex(g, P.Square(.2), gap=.4) if laid_out else g)
    at = at + np.array(members[0].get_center(), dtype=float)[:2]  # where the layout has put the first

    def middle():
        return ((at - half).min(axis=0) + (at + half).max(axis=0)) / 2

    k, a = r.uniform(.4, 1.6), r.choice([0, math.pi / 2, math.pi])
    s.play(g.animate(run_time=.5).scale(k))
    c = middle()
    at, half = c + k * (at - c), k * half
    s.play(P.Rotate(g, a, run_time=.5))
    c = middle()
    at = c + (at - c) @ np.array([[math.cos(a), math.sin(a)], [-math.sin(a), math.cos(a)]])
    s.play(P.Wait(.25))
    film = films.of(s)
    found = seen(film, len(film.frames) - 1)
    squares = at[half[:, 0] > 0]
    assert len(found) == len(squares) + laid_out
    for place in squares:
        assert np.abs(found - place).max(axis=1).min() < 2e-3


POINTS = {
    "a point": lambda: P.VectorizedPoint((1, 1, 0)),
    "a path just started": lambda: started((1, 1), stroke_width=4),
    "the point of a shape": lambda: P.Square().shift((1, 1, 0)).get_point_mobject(),
}


@pytest.mark.parametrize("morph", [P.Transform, P.ReplacementTransform])
@pytest.mark.parametrize("make", POINTS.values(), ids=list(POINTS))
def test_a_shape_shrinks_to_a_point_and_grows_from_one_where_it_stands(make, morph, films) -> None:  # noqa: F811
    for away in (True, False):
        s, dot, point = P.Scene(fps=8), P.Dot((3, 0, 0)), make()
        one, other = (dot, point) if away else (point, dot)
        s.add(one)
        s.play(morph(one, other, rate_func=P.linear))
        film = films.of(s)
        for f in range(1, 8):  # on the line between them
            t = f / 8 if away else 1 - f / 8
            np.testing.assert_allclose(seen(film, f), [(3 - 2 * t, t)], atol=2e-3)


def test_what_is_beside_a_group_goes_with_its_point(films) -> None:  # noqa: F811
    s, point = P.Scene(fps=8), P.VectorizedPoint((1, 1, 0))
    g, above = P.VGroup(P.Square(.2).move_to((3, 0, 0)), point), P.Square(.2)
    above.always.next_to(g, P.UP, buff=.3)
    s.add(g, above)
    s.play(point.animate.shift((4, 1, 0)))
    s.play(P.Wait(.25))
    film = films.of(s)
    assert seen(film, 0)[0] == pytest.approx([(1 + 3.1) / 2, 1.4], abs=2e-3)
    assert seen(film, len(film.frames) - 1)[1] == pytest.approx([(2.9 + 5) / 2, 2.4], abs=2e-3)


def test_a_point_draws_nothing_and_a_path_reads_by_its_curves(films) -> None:  # noqa: F811
    s = P.Scene(fps=8)
    s.add(P.VectorizedPoint((1, 1, 0)), P.Square(.2))
    s.play(P.Wait(.25))
    assert len(seen(films.of(s), 0)) == 1
    path = P.Line((0, 0, 0), (2, 0, 0))
    path.start_new_path((9, 9, 0))  # Manim's box is over the ends of the curves
    assert np.array(path.get_center(), dtype=float) == pytest.approx([1, 0, 0])
