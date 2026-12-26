"""`curve.at(share=...)` and `curve.at(distance=...)`."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P

X = P.expr


def bent():
    return P.VMobject().set_points_smoothly([[-3, 0, 0], [-1, 1.5, 0], [0, -1, 0], [2, .5, 0]])


@pytest.mark.parametrize("curve", [lambda: P.Line(P.LEFT, P.RIGHT * 2), bent, lambda: P.Circle(2), lambda: P.Axes([-3, 3], [-2, 2]).plot(lambda x: x**3 / 9),
                                   lambda: P.Square(2).rotate(.4).shift(P.UP), lambda: P.VGroup(P.Circle(1), bent()).scale(.7)[1]])
def test_a_share_is_manims_to_the_last_bit(curve) -> None:
    c = curve()
    for s in (0, .1, 1 / 3, .77, 1):
        assert np.array_equal(c.at(share=s).place, c.point_from_proportion(s))
    v = P.ValueTracker(.3)
    assert [str(a) for a in c.at(share=v.value).place] == [str(a) for a in c.point_from_proportion(v.value)]
    with pytest.raises(ValueError, match="not between 0 and 1"):
        c.at(share=1.2)


@pytest.mark.parametrize("curve", [bent, lambda: P.CubicBezier(P.LEFT, P.UP * 2, P.RIGHT * 3, P.DOWN)], ids=["smooth", "a cubic"])
def test_a_share_is_the_same_place_in_the_script_and_in_the_film(curve, film) -> None:
    c, shares = curve(), (0, .1, 1 / 3, .77, 1)
    s = P.Scene()
    s.add(c)
    s.wait(.1)
    s.play(c.animate.shift(P.UP).scale(2), run_time=.1)
    said = [c.at(share=k) for k in shares]
    got = film(s, place=[list(c.live.at(share=k).place) for k in shares], left=[list(c.live.at(share=k).left) for k in shares])
    assert got["place"][-1] == pytest.approx(np.array([x.place for x in said], float), abs=1e-9)
    assert got["left"][-1] == pytest.approx(np.array([x.left for x in said], float), abs=2e-2)


@pytest.mark.parametrize("read", [dict(share=.4), dict(distance=1.)], ids=["a share", "a distance"])
def test_a_place_on_a_line_that_becomes_something_else_is_refused(read) -> None:
    s, line, dot = P.Scene(), bent(), P.Dot()
    dot.always.move_to(line.live.at(**read).place)
    s.add(line, dot)
    s.play(P.Transform(line, P.Circle()))
    with pytest.raises(Exception, match="reads the points|read of|point_from_proportion"):
        s.to_wire()


def test_a_distance_is_true_length() -> None:
    c = P.Circle(2)
    spot = c.at(distance=np.pi)
    assert spot.place == pytest.approx([0, 2, 0], abs=1e-4)
    assert spot.turn == pytest.approx(np.pi) or spot.turn == pytest.approx(-np.pi)
    assert spot.beside(.5) == pytest.approx([0, 1.5, 0], abs=1e-4)
    assert c.at(distance=np.pi + 4 * np.pi).place == pytest.approx([0, 2, 0], abs=1e-3)
    line = P.Line(P.ORIGIN, P.RIGHT * 4)
    assert line.at(distance=1).place.tolist() == pytest.approx([1, 0, 0]) and line.at(distance=9).place.tolist() == pytest.approx([4, 0, 0])
    b = bent()
    p = np.array([b.at(distance=d).place for d in np.linspace(0, 4, 41)])
    assert np.linalg.norm(np.diff(p, axis=0), axis=1) == pytest.approx(.1, abs=2e-3)
    with pytest.raises(TypeError, match="share=.*distance="):
        b.at()


def test_it_is_live_of_a_line_that_moves_and_bends(film) -> None:
    s = P.Scene()
    line, bend = P.Line(P.LEFT * 2, P.RIGHT * 2), P.ValueTracker(0.)
    ax = P.Axes([-3, 3], [-2, 2])
    curve = ax.plot(lambda x: bend.value * x**2 / 3)
    s.add(line, bend, ax, curve)
    s.play(line.animate.shift(P.UP).scale(2), bend.animate.set_value(1.), run_time=1)
    got = film(s, share=list(line.live.at(share=.75).place), far=list(line.live.at(distance=3.).place), on=list(curve.live.at(distance=X.time() + 1).place),
               two=list(curve.live.at(distance=X.time() + 1.01).place), ends=[list(line.live.get_left()), list(line.live.get_right())])
    left, right = got["ends"][:, 0], got["ends"][:, 1]
    long = np.linalg.norm(right - left, axis=1)[:, None]
    assert got["share"] == pytest.approx(left + .75 * (right - left), abs=1e-9)
    assert got["far"] == pytest.approx(left + 3 / long * (right - left), abs=1e-9)
    unit = ax.c2p(1, 1) - ax.c2p(0, 0)
    x, y = ((got["on"] - ax.c2p(0, 0))[:, :2] / unit[:2]).T
    assert y[-1] == pytest.approx(x[-1]**2 / 3, abs=2e-3)
    assert np.linalg.norm(got["two"] - got["on"], axis=1) == pytest.approx(.01, abs=2e-4)


def test_after_a_play_it_is_of_the_line_as_it_stands() -> None:
    s = P.Scene()
    line = P.Line(P.LEFT * 2, P.RIGHT * 2)
    s.add(line)
    s.play(line.animate.shift(P.UP))
    assert line.at(share=.5).place.tolist() == pytest.approx([0, 1, 0]) and line.at(distance=1).place.tolist() == pytest.approx([-1, 1, 0])


def test_a_table_of_rows_goes_by_it(film) -> None:
    s = P.Scene()
    knot = P.Curve3D(lambda t: (np.sin(t) + 2 * np.sin(2 * t), np.cos(t) - 2 * np.cos(2 * t), -np.sin(3 * t)), (0, 2 * np.pi))
    beads = P.Copies(P.Cube(.1), P.Rows(50, place=lambda r: knot.at(distance=.2 * r.number + X.time()).place,
                                        turn=lambda r: knot.at(distance=.2 * r.number + X.time()).turn))
    s.add(knot, beads)
    s.wait(.5)
    got = film(s, at=list(beads.rows[7].place), turn=list(beads.rows[7].turn))
    assert np.linalg.norm(np.diff(got["at"], axis=0), axis=1) * 60 == pytest.approx(1, abs=2e-3)
    assert np.linalg.norm(got["turn"], axis=1) == pytest.approx(1, abs=1e-6)
    assert got["at"][0] == pytest.approx(knot.at(distance=1.4).place, abs=1e-5)
    assert knot.at(share=0).place == pytest.approx([0, -1, 0], abs=1e-6)


def test_an_updater_goes_along_it_and_a_morph_of_it_is_refused(film) -> None:
    def made(then):
        s, line, dot = P.Scene(), bent(), P.Dot()
        dot.add_updater(lambda m: m.move_to(line.at(distance=X.time()).beside(.5)))
        s.add(line, dot)
        then(s, line)
        return s, line, dot

    s, line, dot = made(lambda s, line: s.play(line.animate.shift(P.UP), run_time=1))
    got = film(s, dot=list(dot.live.get_center()))
    assert got["dot"][30] == pytest.approx(line.at(distance=.5).beside(.5) + [0, .5, 0], abs=1e-3)
    with pytest.raises(Exception, match="reads the points|read of"):
        made(lambda s, line: s.play(P.Transform(line, P.Circle())))[0].to_wire()


# -- one of `P.Copies`, and all of them -------------------------------------------------------------------------------------------
@pytest.mark.parametrize("thing", [lambda: P.Dot(radius=.1), lambda: P.Sphere(radius=.1)], ids=["a drawing", "a solid"])
def test_what_follows_one_copy_goes_with_it_as_the_whole_is_moved(thing, film) -> None:
    s, field, mark = P.Scene(), P.Copies(thing(), P.Rows(place=[[0, 0, 0], [2, 0, 0], [4, 1, 0]])), P.Dot()
    mark.always.move_to(field[1])
    s.add(field, mark)
    s.play(field.animate.shift(P.UP * 3), run_time=.1)
    s.play(field.animate.rotate(np.pi, about_point=P.ORIGIN), run_time=.1)
    s.wait(.1)
    got = film(s, mark=list(mark.live.get_center()))["mark"]
    assert got[0] == pytest.approx([2, 0, 0], abs=1e-6) and got[6] == pytest.approx([2, 3, 0], abs=1e-6) and got[-1] == pytest.approx([-2, -3, 0], abs=1e-6)


@pytest.mark.parametrize("thing", [lambda: P.Dot(radius=.1), lambda: P.Sphere(radius=.1)], ids=["drawings", "solids"])
@pytest.mark.parametrize("held", [False, True], ids=["alone", "in a group"])
def test_the_box_of_copies_at_each_moment_holds_them_all(thing, held, film) -> None:
    rows = P.Rows(3, place=lambda r: (r.number * (1 + X.time()), r.number, 0))
    s, field = P.Scene(), P.Copies(thing(), rows)
    of = P.Group(field) if held else field
    s.add(of)
    s.wait(1)
    got = film(s, middle=list(of.live.get_center()), width=of.live.width)
    t = np.arange(len(got["width"])) / 60
    assert got["width"] == pytest.approx(2 * (1 + t) + .2, abs=1e-3) and got["middle"][:, 0] == pytest.approx(1 + t, abs=1e-3)


@pytest.mark.parametrize("edit", [lambda m: m.move_to(P.UP * 3), lambda m: m.scale(2), lambda m: m.rotate(1.), lambda m: m.next_to(P.ORIGIN, P.UP)])
def test_solid_copies_are_moved_in_a_play_as_by_a_line(edit, film) -> None:
    def field():
        return P.Copies(P.Sphere(radius=.1), P.Rows(place=[[0, 0, 0], [2, 0, 0], [4, 1, 0]]))

    s, played, said = P.Scene(), field(), edit(field())
    s.add(played, said)
    s.play(edit(played.animate), run_time=.1)
    s.wait(.1)
    got = film(s, **{n: [list(f[k].get_center()) for k in range(3)] for n, f in (("played", played), ("said", said))})
    assert got["played"][-1] == pytest.approx(got["said"][-1], abs=1e-6)
