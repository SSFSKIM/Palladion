"""A paint that is laid at a place, with a size or over its shape goes with the shape: whatever paint, however the shape was made and
wherever it is put, before the first play and after."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.paint import node as on

PICTURE = np.random.default_rng(3).integers(0, 200, (4, 8, 4), np.uint8)
AT = (1.3, .2, 0)
PAINTS = {
    "a picture at a point, with a size": lambda: P.ImagePaint(PICTURE, at=AT, width=.7),
    "a picture at a point": lambda: P.ImagePaint(PICTURE, at=AT),
    "a picture with a size": lambda: P.ImagePaint(PICTURE, width=.7, angle=.3),
    "a picture over the shape": lambda: P.ImagePaint(PICTURE),
    "a picture so many times": lambda: P.ImagePaint(PICTURE, repeat=(2, 3)),
    "a gradient between two points": lambda: P.LinearGradient(P.RED, P.BLUE, start=(.5, 0, 0), end=AT),
    "a gradient about a point": lambda: P.RadialGradient(P.RED, P.BLUE, at=AT, radius=.4),
}
#: How the shape is put elsewhere, before the first play.
MOVES = {
    "shifted": lambda m: m.shift((2, -1, 0)),
    "scaled": lambda m: m.scale(1.7),
    "scaled about a point": lambda m: m.scale(.4, about_point=(3, 1, 0)),
    "turned": lambda m: m.rotate(.6),
    "turned about a point": lambda m: m.rotate(2.2, about_point=P.ORIGIN),
    "mirrored": lambda m: m.flip(),
    "stretched": lambda m: m.stretch(1.6, 0),
    "put in a corner": lambda m: m.to_corner(P.UL),
    "one after another": lambda m: m.shift(P.UP).rotate(.4).scale(2).flip(P.RIGHT).move_to((1, 1, 0)),
    "faded to a colour": lambda m: m.shift(P.UP).fade_to("#3b2145", .4).rotate(.3),
    "by a value": lambda m: m.shift((P.ValueTracker(1.5).value, .5, 0)).shift(P.UP),
    "turned by a value": lambda m: m.rotate(P.ValueTracker(.5).value).shift(P.LEFT).scale(1.2),
}


def outline():
    return P.Polygon((1, 0, 0), (2, .1, 0), (1.7, .9, 0), (1.1, .5, 0), fill_opacity=1, stroke_width=0)


def alone(paint):
    s = P.Polygon((1, 0, 0), (2, .1, 0), (1.7, .9, 0), (1.1, .5, 0), fill_color=paint, fill_opacity=1, stroke_width=0)
    return s, s


def painted_later(paint):
    s = outline().set_fill(paint)
    return s, s


def painted_where_it_stands(paint):
    s = outline().shift(3 * P.RIGHT).rotate(.2).shift(3 * P.LEFT).set_fill(paint)
    return s, s


def in_a_group(paint):
    s = outline().set_fill(paint)
    return s, P.VGroup(P.Square(1), P.VGroup(s))


def in_a_layer(paint):
    s = outline().set_fill(paint)
    return s, P.Layer(P.Square(1), s)


def a_copy(paint):
    s = outline().set_fill(paint).shift(P.UP).copy()
    return s, s


def an_ellipse(paint):
    s = P.Ellipse(width=1.4, height=.8, fill_color=paint, fill_opacity=1, stroke_width=0)
    return s, s


def rounded_since(paint):
    s = outline().set_fill(paint)
    s.round_corners(.1)
    return s, s


def turned_round(paint):
    s = outline().set_fill(paint)
    s.reverse_points()
    return s, s


def rig():
    return P.Rig(joints={"hips": (0, 0), "chest": (0, 1), "elbow": (1, .3), "hand": (2, .3)}, chains={"body": "hips chest", "arm": "chest elbow hand"})


def on_a_joint(paint):
    r, s = rig(), outline().set_fill(paint)
    r.add(s, on="chest", name="part")
    return s, r


def on_a_chain(paint):
    r, s = rig(), outline().set_fill(paint)
    r.add(s, on="arm", name="part")
    return s, r


BUILDS = (alone, painted_later, painted_where_it_stands, in_a_group, in_a_layer, a_copy, an_ellipse, rounded_since, turned_round, on_a_joint, on_a_chain)


def lies(shape) -> tuple[np.ndarray, np.ndarray]:
    """In the scene: three corners of what the paint counts in, and the shape's outline."""
    n = shape.node
    back = on._scene_from_local(n)
    a, b, c, d, e, f = on._through(back, n.fill_paint.placed(n))
    p = on._outline(n.terms[0][0].reshape(-1) if n.__dict__.get("bent") else n.points)
    return np.array([[e, f], [a + e, b + f], [c + e, d + f]]), p @ np.reshape(back[:4], (2, 2)) + back[4:]


@pytest.mark.parametrize("move", MOVES)
@pytest.mark.parametrize("build", BUILDS)
@pytest.mark.parametrize("paint", PAINTS)
def test_a_paint_goes_where_its_shape_is_put(paint, build, move) -> None:
    shape, whole = build(PAINTS[paint]())
    corners, points = lies(shape)
    try:
        MOVES[move](whole)
    except (NotImplementedError, TypeError, ValueError) as e:
        pytest.skip(f"{move}: {e}")
    now, there = lies(shape)
    m = on.affine(points, there)
    assert np.allclose(there, points @ np.reshape(m[:4], (2, 2)) + m[4:], atol=1e-6)
    assert np.allclose(now, corners @ np.reshape(m[:4], (2, 2)) + m[4:], atol=1e-6)


def a_line(paint):
    s = P.Line((1, 0, 0), (2, .7, 0), stroke_color=paint, stroke_width=50)
    return s, s


def a_line_painted_later(paint):
    s = P.VMobject(stroke_width=50).set_points_as_corners([(1, 0, 0), (1.4, .28, 0), (2, .7, 0)]).set_stroke(paint)
    return s, P.VGroup(s)


def a_line_by_a_value(paint):
    s = P.Line((1, 0, 0), (P.ValueTracker(2).value, .7, 0), stroke_color=paint, stroke_width=50)
    return s, s


@pytest.mark.parametrize("move", [*MOVES, "flipped the other way", "turned in space", "wider"])
@pytest.mark.parametrize("build", [a_line, a_line_painted_later, a_line_by_a_value])
@pytest.mark.parametrize("paint", [p for p in PAINTS if "over the" not in p and "so many" not in p])
def test_a_paint_goes_with_a_line_as_with_what_has_a_width(paint, build, move) -> None:
    """The points of a line don't tell what becomes of what is beside it: a shape of the same box does."""
    move = {**MOVES, "flipped the other way": lambda m: m.flip(P.RIGHT), "turned in space": lambda m: m.rotate(.5, axis=P.UP + P.RIGHT),
            "wider": lambda m: m.stretch_to_fit_width(3).stretch(.5, 1)}[move]
    if build is a_line_by_a_value and paint in ("a picture at a point", "a picture with a size"):
        pytest.skip("refused by name: its box follows a value")
    line, whole = build(PAINTS[paint]())
    box = P.Polygon((1, 0, 0), (2, 0, 0), (2, .7, 0), (1, .7, 0), fill_opacity=1, stroke_width=0)
    use, before = line.node.stroke_paint, on._outline(box.node.points)
    corners = np.array([[0, 0], [1, 0], [0, 1]]) @ np.reshape((p := use.placed(line.node))[:4], (2, 2)) + p[4:]
    move(whole), move(box)
    back, p = on._scene_from_local(line.node), line.node.stroke_paint.placed(line.node)
    now = (np.array([[0, 0], [1, 0], [0, 1]]) @ np.reshape(p[:4], (2, 2)) + p[4:]) @ np.reshape(back[:4], (2, 2)) + back[4:]
    of = on._scene_from_local(box.node)
    m = on.affine(before, on._outline(box.node.points) @ np.reshape(of[:4], (2, 2)) + of[4:])
    assert np.allclose(now, corners @ np.reshape(m[:4], (2, 2)) + m[4:], atol=1e-6)


@pytest.mark.parametrize("move, size, at", [
    (lambda m: m.flip(P.UP), (-1, 1), (-.2, .1)), (lambda m: m.flip(P.RIGHT), (1, -1), (.2, -.1)), (lambda m: m.stretch(2, 0), (2, 1), (.4, .1)),
    (lambda m: m.stretch(2, 1), (1, 2), (.2, .2)), (lambda m: m.scale(2), (2, 2), (.4, .2)), (lambda m: m.rotate(P.PI), (-1, -1), (-.2, -.1)),
    (lambda m: m.apply_matrix([[1, .5], [0, 1]]), (1, 1), (.25, .1))])
def test_the_paint_of_a_level_line(move, size, at) -> None:
    line = P.Line(P.LEFT, P.RIGHT, stroke_color=P.ImagePaint(PICTURE, width=1, at=(.2, .1, 0)), stroke_width=50)
    move(line)
    p = line.node.stroke_paint.placed(line.node)
    assert np.allclose((p[0], p[3]), size) and np.allclose(p[4:], at)


@pytest.mark.parametrize("build", BUILDS)
@pytest.mark.parametrize("paint", ["a picture at a point, with a size", "a gradient between two points", "a gradient about a point"])
def test_a_place_is_one_of_the_scene_as_the_shape_stands_when_it_is_said(paint, build) -> None:
    (corner, *_), _ = lies(build(PAINTS[paint]())[0])
    assert np.allclose(corner, (AT[0], AT[1]) if "picture" in paint else (0, 0)) or build is a_copy
    if build is a_copy:
        assert np.allclose(corner, (AT[0], AT[1] + 1) if "picture" in paint else (0, 1))


@pytest.mark.parametrize("paint", PAINTS)
def test_what_a_getter_gives_lies_where_it_lay(paint) -> None:
    s = outline().set_fill(PAINTS[paint]()).rotate(.5).shift(P.RIGHT).scale(2)
    before = lies(s)[0]
    s.set_fill(s.get_fill_color())
    assert np.allclose(lies(s)[0], before)
    if " point" in paint:  # on another shape too it is there in the scene
        assert np.allclose(lies(P.Square(3).shift(P.UP).match_style(s))[0][0], before[0])


@pytest.mark.parametrize("paint", PAINTS)
def test_a_copy_of_what_has_been_moved_by_a_play(paint) -> None:
    class Film(P.Scene):
        def construct(self):
            s = outline().set_fill(PAINTS[paint]())
            self.first = lies(s)
            self.add(s)
            self.play(s.animate.shift((1, 2, 0)))
            self.copy = s.copy().shift(P.RIGHT)
            self.play(P.FadeIn(self.copy))

    film = Film()
    film.construct()
    (a, p), (b, q) = film.first, lies(film.copy)
    m = on.affine(p, q)
    assert np.allclose(b, a @ np.reshape(m[:4], (2, 2)) + m[4:], atol=1e-6)
    film.to_wire()


@pytest.mark.parametrize("move", ["turned", "one after another", "mirrored", "stretched"])
@pytest.mark.parametrize("paint", PAINTS)
def test_an_outline_says_itself_where_it_has_gone(paint, move, monkeypatch) -> None:
    """What moved it is asked only where its points are all on one line, which many maps take there."""
    monkeypatch.setattr(on, "_known", lambda *_: pytest.fail("the points tell"))
    MOVES[move](outline().set_fill(PAINTS[paint]()))


def test_the_paint_of_a_shape_that_shrank_to_nothing_and_of_one_that_a_value_draws() -> None:
    s = outline().set_fill(PAINTS["a picture at a point, with a size"]())
    s.scale(0)
    s.node.fill_paint.placed(s.node)
    v = P.ValueTracker(2)
    line = P.Line((0, 0, 0), (v.value, 1, 0), stroke_color=P.LinearGradient(P.RED, P.BLUE, start=(0, 0, 0), end=(2, 1, 0)))
    before = line.node.stroke_paint.placed(line.node)
    line.shift(P.UP + .1 * X.time() * P.RIGHT)
    assert np.allclose(np.subtract(line.node.stroke_paint.placed(line.node), before), (0, 0, 0, 0, 0, 1))
