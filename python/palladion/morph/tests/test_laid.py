"""Two drawings laid on each other (`morph.laid`), on shapes whose answer is known."""

import numpy as np
import pytest

from palladion.morph.laid import SQUARES, Picture, lay


class Shape:
    """A drawing told by how far each place is inside of it, more than 0 there; `colour`: of places."""

    def __init__(self, inside, box=(-1.3, -1.3, 1.3, 1.3), colour=None, much=1.0):
        self.inside, self.box, self.colour, self.much = inside, box, colour or (lambda p: np.full((len(p), 3), .5)), much

    def __call__(self, low, cell, size):
        y, x = np.mgrid[:size[1], :size[0]] + .5
        p = np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2)
        a = np.clip(self.inside(p) / cell + .5, 0, 1)[:, None] * self.much
        return np.concatenate([self.colour(p) * a, a], 1).reshape(size[1], size[0], 4)


disc = lambda r, at=(0, 0): lambda p: r - np.linalg.norm(p - at, axis=1)  # noqa: E731


def stroke(a, b, r):
    """A line with round ends."""
    a, d = np.array(a, float), np.subtract(b, a)
    return lambda p: r - np.linalg.norm(p - a - np.clip((p - a) @ d / (d @ d), 0, 1)[:, None] * d, axis=1)


def both(*shapes):
    return lambda p: np.max([s(p) for s in shapes], 0)


def outline(drawing, n=1024):
    from palladion.morph.laid.outline import lines

    x0, y0, x1, y1 = drawing.box
    c = max(x1 - x0, y1 - y0) / n
    return [np.array([x0, y0]) + (p + .5) * c for p in lines(drawing((x0, y0), c, (n, n))[..., 3])]


def off(points, line):
    from scipy.spatial import cKDTree

    return cKDTree(np.concatenate([np.linspace(a, b, 8) for a, b in zip(line, np.roll(line, -1, 0))])).query(points)[0]


HAND = both(disc(.6), stroke((0, 0), (0, 1.1), .16), stroke((0, 0), (-1.0, .6), .16))
LESS = both(disc(.6), stroke((0, 0), (-1.0, .6), .16))
CELL = 2.6 * 1.1 / SQUARES


def test_a_drawing_laid_on_itself_stays():
    laid = lay(Shape(HAND), Shape(HAND))
    p = np.random.default_rng(1).uniform(-1, 1, (50, 2))
    assert np.allclose(laid.same(p), p) and np.allclose(laid.way(p, 1), p)
    assert laid.alone == [] and laid.apart[0] == 0
    assert laid.sure([(0, 0), (0, .9)]).min() > .9


def test_a_drawing_that_is_bent_is_found_again():
    bend = lambda p: p + .12 * np.stack([np.sin(2 * p[:, 1]), np.cos(1.5 * p[:, 0])], 1)  # noqa: E731

    def back(p):
        q = p
        for _ in range(30):
            q = p - (bend(q) - q)
        return q

    first, second = Shape(HAND), Shape(lambda p: HAND(back(p)))
    laid = lay(first, second)
    line = np.concatenate(outline(first))
    line = line[line[:, 1] > .2]  # nothing says how far a round edge has slid along itself
    assert np.quantile(np.linalg.norm(laid.same(line) - bend(line), axis=1), .9) < .04
    assert laid.alone == [] and laid.apart[0] < .05


@pytest.mark.parametrize("turned", [False, True])
def test_both_have_one_outline_halfway(turned):
    a, b = Shape(HAND), Shape(both(disc(.63, (.05, 0)), stroke((0, 0), (.25, 1.05), .17), stroke((0, 0), (-1.0, .4), .15)))
    laid = lay(b, a) if turned else lay(a, b)
    for of, drawing in enumerate((b, a) if turned else (a, b)):
        far = off(laid.way(np.concatenate(outline(drawing)), of), laid.outline[0])
        assert np.quantile(far, .5) < .12 * CELL and np.quantile(far, .95) < .5 * CELL


def test_what_only_one_has_goes_behind_an_edge():
    laid = lay(Shape(HAND), Shape(LESS))
    part, = laid.alone
    assert part.of == 0 and part.line[:, 1].max() > 1.2 and .1 < part.size < .4
    assert .3 < part.edge[:, 1].mean() < .75  # where the finger begins
    gone = laid.way(part.line, 0)
    root = part.root
    gone = root + part.small * (gone - root) + part.away
    assert (LESS(gone) > -.02).all()
    # and the hand it came from is as it was
    p = np.random.default_rng(2).uniform(-.4, .3, (50, 2))
    assert np.linalg.norm(laid.same(p) - p, axis=1).max() < .03
    assert laid.sure([(0, 1.0)])[0] < .2 < .8 < laid.sure([(0, -.3)])[0]


def test_the_way_can_be_gone_back_and_neither_is_the_first():
    a, b = Shape(HAND), Shape(both(disc(.55, (.1, 0)), stroke((0, 0), (.5, .9), .2), stroke((0, 0), (-.9, .8), .15)))
    laid, other = lay(a, b), lay(b, a)
    p = np.random.default_rng(3).uniform(-1, 1, (200, 2))
    assert np.abs(laid.same(laid.same(p, 0), 1) - p).max() < .05 * CELL
    assert np.array_equal(laid.same(p, 0), other.same(p, 1))
    assert [q.of for q in laid.alone] == [1 - q.of for q in other.alone]


def test_places_that_are_known_are_kept():
    laid = lay(Shape(disc(1)), Shape(disc(1)), marks=[((-.3, 0), (.1, .1))])
    assert np.linalg.norm(laid.same([(-.3, 0)]) - (.1, .1)) < .03
    laid = lay(Shape(disc(1)), Shape(disc(1, (0, .001))), marks=[((-.3, 0), (.1, .1))])
    assert np.linalg.norm(laid.same([(-.3, 0)]) - (.1, .1)) < .05


def test_a_hole_only_one_has_is_closed_from_its_edge():
    ring = lambda p: np.minimum(disc(1)(p), -disc(.35, (.2, 0))(p))  # noqa: E731
    laid = lay(Shape(ring), Shape(disc(1)))
    part, = laid.alone
    assert part.of == 1 and np.allclose(part.line.mean(0), (.2, 0), atol=.05)
    assert len(laid.outline) == 2


def test_two_that_cannot_be_one_shape_are_told():
    lying, standing = Shape(stroke((-1, 0), (1, 0), .15)), Shape(stroke((0, -1), (0, 1), .15))
    much, where = lay(lying, standing).apart
    assert much > .4 and where is not None
    assert lay(lying, Shape(stroke((-1, .1), (1, 0), .16))).apart[0] < .1


def test_what_is_painted_inside_is_found_though_its_light_comes_from_the_other_side():
    def painted(at, light):
        marks = [(stroke(*(np.add(at, q) for q in ends), r), dark) for *ends, r, dark in (
            ((-.3, .2), (.1, .3), .05, .3), ((.1, .3), (.25, .05), .04, .3), ((-.2, -.2), (.2, -.3), .07, .25), ((-.05, .1), (0, -.1), .05, .2))]

        def colour(p):
            v = .5 + .15 * light * p[:, 0]
            for inside, dark in marks:
                v = np.where(inside(p) > 0, v - light * dark, v)
            return np.stack([v, .8 * v, .6 * v], 1)
        return Shape(disc(1), colour=colour)

    laid = lay(painted((-.1, 0), 1), painted((.1, .05), -1))
    assert np.linalg.norm(laid.same([(-.1, .1), (-.1, -.25)]) - [(.1, .15), (.1, -.2)], axis=1).max() < .05


def test_a_drawing_that_is_half_clear_has_its_outline():
    laid = lay(Shape(HAND, much=.4), Shape(LESS))
    assert [p.of for p in laid.alone] == [0]


def test_a_picture_lies_where_it_is_put():
    pixels = np.zeros((40, 80, 4), np.uint8)
    pixels[10:, 20:60] = 255, 0, 0, 255
    a = Picture(pixels, ((.1, 0), (0, .1)), (1, 2))
    assert np.allclose(a.box, (3, 2, 7, 5))
    on = a((0, 0), .5, (20, 20))
    assert on[5:9, 7:13, 3].min() > .9 and on[..., 3].sum() == pytest.approx(48, rel=.03) and np.allclose(on[6, 9], (1, 0, 0, 1))
    laid = lay(a, Picture(pixels, ((.1, 0), (0, .1)), (1.4, 2)))
    assert np.allclose(laid.same([(5, 3)]), (5.4, 3), atol=.05)


def test_nothing_cannot_be_laid():
    with pytest.raises(ValueError, match="nothing in it"):
        lay(Shape(disc(1)), Shape(disc(-1)))


def test_separate_pieces_go_with_those_beside_them():
    two = lambda r, q: Shape(both(disc(r, (-.65, 0)), disc(q, (.65, 0))))  # noqa: E731
    laid = lay(two(.49, .48), two(.48, .49))
    assert np.abs(laid.same([(-.65, 0), (.65, 0)]) - [(-.65, 0), (.65, 0)]).max() < .02
    assert laid.apart[0] < .02 and len(laid.outline) == 2


def test_a_small_piece_that_both_have_stays():
    dotted = both(disc(.75, (-.2, 0)), disc(.075, (1, 0)))
    for other in dotted, both(disc(.76, (-.2, 0)), disc(.08, (1.02, 0))):
        laid = lay(Shape(dotted), Shape(other))
        assert laid.alone == [] and len(laid.outline) == 2 and laid.sure([(1, 0)])[0] > .8


def test_thin_ones_that_do_not_meet_are_told():
    line = lambda y: Shape(stroke((-1, y), (1, y), .008))  # noqa: E731
    laid = lay(line(.4), line(-.4))
    assert laid.apart[0] > .4 or np.abs(laid.way([(0, .4)])[0, 1]) < .02


def test_what_goes_is_hidden_even_where_little_hides_it():
    bars = both(*(stroke((-1, y), (1, y), .025) for y in (-.6, -.2, .2, .6)))
    laid = lay(Shape(both(bars, disc(.17))), Shape(bars))
    for part in laid.alone:
        gone = part.root + part.small * (laid.way(part.line, part.of) - part.root) + part.away
        assert (bars(gone) > -.02).all()


def test_marks_that_turn_a_drawing_turn_it():
    marks = [((-.5, 0), (.5, 0)), ((.5, 0), (-.5, 0))]
    laid = lay(Shape(HAND), Shape(HAND), marks=marks)
    assert np.abs(laid.same([(-.5, 0), (.5, 0)]) - [(.5, 0), (-.5, 0)]).max() < .1
    laid = lay(Shape(disc(1)), Shape(disc(1)), marks=marks)
    assert np.abs(laid.same([(-.5, 0), (0, .3)]) - [(.5, 0), (0, -.3)]).max() < .02 and laid.apart[0] < .02
    assert np.abs(laid.way([(1, 0)], 0, .5) - laid.way([(-1, 0)], 1, .5)).max() < .02


def test_a_strong_bend_is_undone_as_well():
    laid = lay(Shape(disc(1)), Shape(disc(1)), marks=[((-.75, 0), (.4, 0))])
    p = np.random.default_rng(4).uniform(-.6, .6, (100, 2))
    assert np.abs(laid.same(laid.same(p, 0), 1) - p).max() < .1 * CELL
    other = lay(Shape(disc(1)), Shape(disc(1)), marks=[((.4, 0), (-.75, 0))])
    assert np.array_equal(laid.same(p, 0), other.same(p, 1))


def test_two_that_lie_far_from_each_other_are_brought_together():
    laid = lay(Shape(HAND), Shape(lambda p: HAND((p - (30, 4)) / 2) * 2, box=(27.4, 1.4, 32.6, 6.6)))
    p = np.array([(0, 0), (0, 1), (-.8, .5)])
    assert np.abs(laid.same(p) - (2 * p + (30, 4))).max() < .05
    assert np.abs(laid.way(p, 0, 0) - p).max() < 1e-6 and laid.apart[0] < .02


def test_a_part_with_a_hole_says_so():
    ring = lambda p: np.maximum(np.minimum(disc(1)(p), -disc(.5)(p)), disc(.25)(p))  # noqa: E731
    part, = lay(Shape(disc(1)), Shape(ring)).alone
    hole, = part.holes
    assert part.of == 0 and np.linalg.norm(hole, axis=1).mean() == pytest.approx(.25, abs=.03)


def test_half_clear_is_as_sure_as_whole():
    laid = lay(Shape(disc(1), much=.4), Shape(disc(1), much=.4))
    assert laid.sure([(0, 0), (.5, .5)]).min() > .9


def test_a_picture_reaches_to_its_border():
    strip = Picture(np.full((1, 40, 4), 255, np.uint8))
    laid = lay(strip, strip)
    line, = laid.outline
    assert np.allclose([*line.min(0), *line.max(0)], (0, 0, 40, 1), atol=.1)
    small = Picture(np.full((100, 100, 4), 255, np.uint8), ((1e-5, 0), (0, 1e-5)))
    assert small((0, 0), 1.0, (4, 4)).shape == (4, 4, 4)
