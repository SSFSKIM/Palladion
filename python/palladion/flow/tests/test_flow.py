"""`Flow`: where what flows is at each frame, as the engine has it."""

from __future__ import annotations

import copy

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

X = P.expr
SEEN = "in the scene", "shown", "share", "distance", "size"


def ball(r: float = .1):
    return P.Sphere(radius=r)


def line(a=-3.0, b=3.0):
    return P.Line(P.RIGHT * a, P.RIGHT * b)


def each(flow, *names) -> dict:
    """What every thing of a flow has of these: values for `film`."""
    out = {}
    for name in names or SEEN:
        v = [flow[k]._of(name) for k in range(len(flow))]
        out[name.split()[-1]] = v if name in ("in the scene", "turn") else [x[0] for x in v]
    return out


def speeds(got: dict, fps: int = 60) -> np.ndarray:
    """How fast each goes from each frame to the next, nan where it isn't seen in both or comes in anew."""
    v = np.linalg.norm(np.diff(got["scene"], axis=0), axis=2) * fps
    there = got["shown"] > .5
    return np.where(there[1:] & there[:-1] & (np.abs(np.diff(got["share"], axis=0)) < .5), v, np.nan)


def scene(*mobs, wait: float = 1.0):
    s = P.Scene()
    s.add(*mobs)
    if wait:
        s.wait(wait)
    return s


def refused(match: str, code: str = "FLOW_INVALID"):
    return pytest.raises(DiagnosticError, match=f"(?s){code}.*{match}")


# -- along any line --------------------------------------------------------------------------------------------------------------
CURVES = {
    "a line": line,
    "a circle": lambda: P.Circle(2),
    "a plot": lambda: P.Axes([-3, 3], [-2, 2]).plot(lambda x: np.sin(3 * x)),
    "an untraced plot": lambda: P.Axes([-3, 3], [-2, 2]).plot(lambda x: float(np.tanh(x)) if x > -9 else 0.0),
    "a function graph": lambda: P.FunctionGraph(lambda x: x**2 / 4, x_range=[-3, 3]),
    "a helix": lambda: P.Curve3D(lambda t: (np.cos(t), np.sin(t), t / 6), (0, 12)),
    "a curve of points": lambda: P.Curve3D(np.column_stack((np.cos(np.linspace(0, 5, 200)), np.sin(np.linspace(0, 5, 200)), np.linspace(0, 1, 200)))),
    "a drawn helix": lambda: P.Curve3D(lambda t: (np.cos(t), np.sin(t), t / 6), (0, 12), stroke_width=3),
    "a light through points": lambda: P.Curve3D([(0, 0, 0), (1, 0, 1), (2, 1, 1), (3, 1, 0)], smooth=False, emission=P.YELLOW),
    "points": lambda: [[0, 0], [1, 0], [2, 1], [3, 1]],
    "a turned and stretched path": lambda: P.Ellipse(3, 1.4).rotate(.7).shift(P.UP),
    "one in a group with a size": lambda: P.VGroup(P.Circle(1), P.Line(P.LEFT, P.RIGHT)).scale(1.7).shift(P.RIGHT)[0],
}


@pytest.mark.parametrize("curve", CURVES.values(), ids=CURVES.keys())
def test_along_any_line_they_go_at_the_speed_said(curve, film) -> None:
    c = curve()
    f = P.Flow(ball(), along=c, count=12, speed=1.2)
    s = scene(*([c] if isinstance(c, P.Mobject) else []), f, wait=.5)
    got = film(s, **each(f))
    v = speeds(got)
    assert np.nanmedian(v) == pytest.approx(1.2, abs=1e-4) and np.nanmax(v) <= 1.2 + 1e-4  # a chord over a corner is shorter
    assert (np.abs(np.nan_to_num(v, nan=1.2) - 1.2) < 4e-3).mean() > .97
    if isinstance(c, P.Mobject):  # and on it
        for k in (0, 5):
            assert got["scene"][0, k] == pytest.approx(c.at(distance=got["distance"][0, k]).place, abs=1e-4)


def test_things_turn_along_the_line_and_cut_a_corner_as_a_rigid_thing_does(film) -> None:
    square = P.Square(4)
    car, flat = P.Cube(1.0), P.Flow(P.Cube(1.0), along=square, count=4, turn=0)
    f = P.Flow(car, along=square, count=4)
    got = film(scene(f, flat, wait=1), **each(f, "in the scene", "turn"), still=each(flat, "turn")["turn"])
    turn = 2 * np.arctan2(got["turn"][..., 2], got["turn"][..., 3])
    corner = np.mod(turn[0, 0], 2 * np.pi)
    assert corner == pytest.approx(3 * np.pi / 4)  # at the corner, half way round it
    assert np.mod(turn[45, 0], 2 * np.pi) == pytest.approx(np.pi)  # past it, along the side
    assert np.abs(np.diff(np.unwrap(turn[:, 0]))).max() < .1  # it does not jump round
    assert got["still"][..., 3] == pytest.approx(1)


@pytest.mark.parametrize("turn", ["along", "upright"])
def test_in_space_they_stand_up(turn, film) -> None:
    hill = P.Curve3D(lambda t: (t, 0, np.sin(t)), (0, 6))
    f = P.Flow(P.Cube(.1), along=hill, count=5, turn=turn)
    got = film(scene(f, wait=.1), **each(f, "turn", "distance"))
    x, y, z, w = got["turn"][0].T
    ahead, up = np.array([1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)]).T, 1 - 2 * (x * x + y * y)
    slope = np.array([hill.at(distance=d).ahead for d in got["distance"][0]])
    if turn == "along":
        assert ahead == pytest.approx(slope, abs=.02) and (up > .6).all()
    else:
        assert ahead == pytest.approx(np.array([[1, 0, 0]] * 5), abs=1e-4) and up == pytest.approx(1)


def test_lines_in_space_flow_there_as_solids_do(film) -> None:
    hill = P.Curve3D(lambda t: (t, 0, np.sin(t)), (0, 6), stroke_width=3)
    f = P.Flow(P.Line3D((-.1, 0, 0), (.1, 0, 0), stroke_width=2), along=hill, count=5, speed=1)
    got = film(scene(hill, f, wait=.5), **each(f))
    assert not f._course.flat and np.nanmedian(speeds(got)) == pytest.approx(1, abs=1e-4)


def test_a_knot_brings_them_round_as_they_were(film) -> None:
    knot = P.Curve3D(lambda t: (np.sin(t) + 2 * np.sin(2 * t), np.cos(t) - 2 * np.cos(2 * t), -np.sin(3 * t)), (0, 2 * np.pi))
    f = P.Flow(P.Cube(.1), along=knot, count=300)
    got = film(scene(f, wait=.1), **each(f, "turn", "share"))
    q = got["turn"][0][np.argsort(got["share"][0])]
    assert np.abs((q * np.roll(q, 1, axis=0)).sum(1)).min() > .99  # each stands nearly as the one before it, round the end


def test_several_strokes_are_ways_of_their_own_and_one_that_begins_on_another_goes_on_from_it(film) -> None:
    trunk = P.Line(P.LEFT * 3, P.ORIGIN)
    up, down = P.Line(P.ORIGIN, P.RIGHT * 2 + P.UP * 2), P.Line(P.ORIGIN, P.RIGHT * 2 + P.DOWN * 2)
    f = P.Flow(ball(), along=[trunk, up, down], gap=.8, speed=1.5, full=False)
    got = film(scene(trunk, up, down, f, wait=4), **each(f))
    way = f._course.placed.way
    for k in range(60, 240, 13):
        gone = 1.5 * k / 60
        want = [np.arange(gone, -1e-9, -.8)] + [np.arange(gone - 3, -1e-9, -.8)] * 2
        for w, far in enumerate(want):
            long = [3, 2 * 2**.5, 2 * 2**.5][w] - 1e-6
            there = np.sort(got["distance"][k][(way == w) & (got["shown"][k] > .5)])
            there, far = there[there <= long], np.sort(far[far <= long])
            assert there == pytest.approx(far, abs=1e-6), (k, w)
    size = got["size"][200]
    assert (size[(way == 0) & (got["distance"][200] > 2)] == 1).all()  # none shrinks where the line goes on


# -- a line that changes ----------------------------------------------------------------------------------------------------------
def test_on_a_line_that_moves_turns_and_grows_each_keeps_its_share_and_the_speed_is_what_was_said(film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=1.5)
    s = scene(wire, f, wait=0)
    s.play(wire.animate.shift(P.UP).rotate(1).scale(2), run_time=1)
    s.wait(.5)
    got = film(s, **each(f), ends=[list(wire.live.at(share=k).place) for k in (0, 1)])
    a, b = got["ends"][:, :1], got["ends"][:, 1:]
    assert got["scene"] == pytest.approx(a + (b - a) * got["share"][..., None], abs=1e-9)
    long = np.linalg.norm(b - a, axis=2)[:, 0]
    assert got["distance"] == pytest.approx(got["share"] * long[:, None], abs=1e-6)
    gone = np.where(np.diff(got["share"], axis=0) > 0, np.diff(got["share"], axis=0), np.nan) * long[1:, None] * 60
    assert gone[70:] == pytest.approx(np.full_like(gone[70:], 1.5), abs=1e-6, nan_ok=True)
    assert np.nanmax(np.abs(gone - 1.5)) < .05  # while it grows, by the length half way between two frames


def test_on_a_line_between_two_things_that_move_they_stay_on_it(film) -> None:
    a, b = P.Dot(P.LEFT * 2), P.Dot(P.RIGHT * 2)
    wire = P.Line(a.live.get_center(), b.live.get_center())
    f = P.Flow(ball(), along=wire, count=5)
    s = scene(a, b, wire, f, wait=0)
    s.play(b.animate.shift(P.UP * 3 + P.RIGHT * 2), run_time=1)
    s.wait(.5)
    got = film(s, **each(f), ends=[list(a.live.get_center()), list(b.live.get_center())])
    p, q = got["ends"][:, :1], got["ends"][:, 1:]
    assert got["scene"] == pytest.approx(p + (q - p) * got["share"][..., None], abs=1e-9)
    assert np.nanmax(np.abs(speeds(got)[61:] - 1)) < 1e-3


def test_a_curve_that_bends_carries_them(film) -> None:
    k, ax = P.ValueTracker(.2), P.Axes([-3, 3], [-2, 2])
    curve = ax.plot(lambda x: k.value * x**2)
    f = P.Flow(ball(), along=curve, count=6, speed=1.2)
    s = scene(k, ax, curve, f, wait=0)
    s.play(k.animate.set_value(.5), run_time=.5)
    s.wait(.5)
    got = film(s, **each(f), k=k.value)
    unit = ax.c2p(1, 1) - ax.c2p(0, 0)
    x, y = np.moveaxis((got["scene"] - ax.c2p(0, 0))[..., :2] / unit[:2], 2, 0)
    assert np.abs(y - got["k"][:, None] * x**2).max() < 1e-3
    assert np.nanmax(np.abs(speeds(got)[31:] - 1.2)) < 2e-3
    assert np.abs(np.diff(got["share"], axis=0)[:30]).max() < .05  # none jumps


def test_a_line_edited_after_the_flow_was_made_is_followed(film) -> None:
    wire, f = line(), None
    f = P.Flow(ball(), along=wire, count=6, speed=1.5)
    wire.shift(P.UP).rotate(.5).scale(.5)
    got = film(scene(wire, f, wait=.5), **each(f))
    a, b = wire.at(share=0).place, wire.at(share=1).place
    assert got["scene"] == pytest.approx(a + (b - a) * got["share"][..., None], abs=1e-9)
    assert np.nanmedian(speeds(got)) == pytest.approx(1.5)
    bent = P.VMobject().set_points_as_corners([P.LEFT, P.UP, P.RIGHT])
    f = P.Flow(ball(), along=bent, count=6)
    bent.set_points_as_corners([P.LEFT, P.UP, P.RIGHT, P.DOWN, P.LEFT])
    with refused("has another line than when"):
        film(scene(bent, f), **each(f))


def test_a_line_whose_shape_an_animation_changes_is_refused_and_the_advice_works(film) -> None:
    a, b = line(), P.Line(P.LEFT * 3, P.UP * 2)
    f = P.Flow(ball(), along=a, count=3)
    s = scene(a, f, wait=0)
    s.play(P.Transform(a, b))
    with refused("Transform.* changes its shape.*line.copy.*draw it by values that change"):
        s.to_wire()


# -- the speed --------------------------------------------------------------------------------------------------------------------
def test_the_speed_changes_and_none_jumps(film) -> None:
    f = P.Flow(ball(), along=P.Circle(2), count=6, speed=1.5)
    s = scene(f, wait=0)
    s.play(f.animate.set(speed=0), run_time=1)
    s.wait(.5)
    s.play(f.animate.set(speed=-3), run_time=.5)
    f.speed = 2
    s.wait(.5)
    got = film(s, **each(f), speed=f.speed)
    v, said = np.diff(np.unwrap(got["share"] * 2 * np.pi, axis=0), axis=0) * 2 * 60, got["speed"]
    assert v == pytest.approx(((said[1:] + said[:-1]) / 2)[:, None] * np.ones(6), abs=.05)
    assert got["share"][-1, 0] * 4 * np.pi == pytest.approx(np.mod(.75 - .75 + 1, 4 * np.pi), abs=.05)
    assert said[-1] == 2


def test_a_frame_alone_is_that_frame_of_the_film(film) -> None:
    def made():
        f = P.Flow(ball(), along=P.Circle(2), count=6, speed=1.5)
        s = scene(f, wait=0)
        s.play(f.animate.set(speed=0), run_time=1)
        s.wait(.5)
        return s, f

    s, f = made()
    whole = film(s, **each(f))
    s, f = made()
    alone = film(s, "70:71", **each(f))
    assert np.array_equal(alone["scene"][0], whole["scene"][70])


def test_a_speed_by_place_is_exact(film) -> None:
    f = P.Flow(ball(), along=line(), count=6, speed=lambda c: 1 + c.share)
    got = film(scene(f, wait=2), **each(f))
    t = np.arange(100) / 60
    assert got["distance"][:100, 0] == pytest.approx(6 * (np.exp(t / 6) - 1), abs=5e-6)
    by_distance, by_place = (P.Flow(ball(), along=line(), count=6, speed=fn) for fn in (lambda c: 1 + c.distance / 6, lambda c: 1 + (c.place[0] + 3) / 6))
    again = film(scene(by_distance, by_place, wait=1), a=each(by_distance, "distance")["distance"], b=each(by_place, "distance")["distance"])
    assert again["a"] == pytest.approx(got["distance"][:61], abs=1e-9) and again["b"] == pytest.approx(got["distance"][:61], abs=1e-9)


def test_a_speed_a_row_and_products_of_place_row_and_time(film) -> None:
    f = P.Flow(ball(), along=P.Circle(2), speed=[1, 2, -1, .5])
    got = film(scene(f), **each(f, "distance", "turn"))
    assert got["distance"][30] - got["distance"][0] == pytest.approx([.5, 1, -.5, .25], abs=1e-4)
    level = P.ValueTracker(1.)
    f = P.Flow(ball(), along=line(), speed=lambda c: level.value * (1 + c.share) * c.pace, pace=[1., 2., 3.])
    s = scene(level, f, wait=0)
    s.play(level.animate.set_value(0), run_time=1, rate_func=P.linear)
    got = film(s, **each(f))
    first, last = got["distance"][0], got["distance"][-1]
    gone = np.log((1 + last / 6) / (1 + first / 6)) * 6  # by the slowness by place
    assert gone[:2] == pytest.approx([.5, 1.0], abs=1e-3)
    with refused("not as a product.*flow.value"):
        P.Flow(ball(), along=line(), count=3, speed=lambda c: level.value + c.share)
    with refused("does not pass"):
        P.Flow(ball(), along=line(), count=3, speed=lambda c: c.share - .5)
    with refused("which one number can't take the place of"):
        f.speed = 3


def test_a_vessel_slows_them_where_it_is_wide_and_none_lies_on_another(film) -> None:
    wide = lambda c: 1 + .8 * X.exp(-c.place[0]**2)  # noqa: E731
    f = P.Flow(ball(), along=line(-4, 4), count=60, speed=1.2, width=wide)
    got = film(scene(f, wait=1), **each(f))
    v, at = speeds(got), got["scene"]
    along = np.abs(np.diff(at[..., 0], axis=0)) * 60
    w = (1 + .8 * np.exp(-((at[1:, :, 0] + at[:-1, :, 0]) / 2)**2)) / (1 + .8 * np.exp(-16.))
    assert np.nanmax(np.abs(np.where(np.isfinite(v), along - 1.2 / w**2, np.nan))) < 5e-3
    assert np.linalg.norm(at[..., 1:], axis=2).max() < .9 and np.linalg.norm(at[..., 1:], axis=2).max() > .5
    there = (got["shown"] > .5) & (got["size"] > .99)
    for k in range(0, 61, 10):
        p = at[k][there[k]]
        assert (np.linalg.norm(p[:, None] - p[None], axis=2) + 9 * np.eye(len(p))).min() > .2
    with refused("would lie on one another"):
        P.Flow(ball(), along=line(), count=6000, width=.5)


def test_a_vessel_that_widens_as_the_film_goes_on(film) -> None:
    k = P.ValueTracker(0.)
    f = P.Flow(ball(), along=line(-4, 4), count=20, speed=1.2, width=lambda c: 1 + k.value * X.exp(-c.place[0]**2))
    s = scene(k, f, wait=0)
    s.play(k.animate.set_value(1.), run_time=.5)
    s.wait(.5)
    got = film(s, **each(f))
    at = got["scene"]
    along = np.where(np.isfinite(speeds(got)), np.abs(np.diff(at[..., 0], axis=0)) * 60, np.nan)[31:]
    w = 1 + np.exp(-((at[32:, :, 0] + at[31:-1, :, 0]) / 2)**2)
    assert np.nanmax(np.abs(along - 1.2 / w**2)) < 3e-2  # its walls are straight between places .04 apart


# -- where they are at first -----------------------------------------------------------------------------------------------------
def test_evenly_at_random_and_as_said(film) -> None:
    ring = lambda: P.Circle(2)  # noqa: E731
    even, some, same, other = (P.Flow(ball(), along=ring(), count=30, evenly=e, seed=n) for e, n in ((True, 0), (False, 1), (False, 1), (False, 2)))
    said = P.Flow(ball(), along=line(), at=[0, .4, 1.1], speed=2)
    got = film(scene(even, some, same, other, said, wait=.5), **{n: each(f, "distance")["distance"] for n, f in
                                                                 dict(even=even, some=some, same=same, other=other, said=said).items()})
    assert np.diff(np.sort(got["even"][0])) == pytest.approx(4 * np.pi / 30, abs=1e-4)
    assert np.diff(np.sort(got["some"][0])).min() > .2 and np.diff(np.sort(got["some"][0])).max() > .5
    assert np.array_equal(got["some"], got["same"]) and not np.array_equal(got["some"], got["other"])
    assert got["said"][0] == pytest.approx([0, .4, 1.1]) and got["said"][30] == pytest.approx([1, 1.4, 2.1])
    with refused("one of the three"):
        P.Flow(ball(), along=line(), count=3, gap=.1)
    with refused("at most 31 have room|at most 30 have room|have room"):
        P.Flow(ball(), along=line(), count=300, evenly=False)
    with refused("6 long"):
        P.Flow(ball(), along=line(), at=[7])
    assert len(P.Flow(ball(), along=line())) == 16 and len(P.Flow(ball(), along=P.Circle(2), gap=1)) == 13


def test_at_an_open_end_they_grow_in_and_shrink_out_and_on_a_closed_line_they_go_round(film) -> None:
    f, ring, bare = P.Flow(ball(), along=line(), count=6), P.Flow(ball(), along=P.Circle(1), count=6, speed=-1), P.Flow(ball(), along=line(), count=6, grow=0)
    got = film(scene(f, ring, bare, wait=1.5), **each(f), ring=each(ring, "size")["size"], bare=each(bare, "size")["size"],
               round=each(ring, "share")["share"])
    d, size = got["distance"], got["size"]
    assert (size[(d > .2) & (d < 5.8)] == 1).all() and size[d < .02].max() < .05 and size[d > 5.98].max() < .05
    assert (np.abs(np.diff(size, axis=0)) < .2).all()
    assert (got["ring"] == 1).all() and (got["bare"] == 1).all()
    assert got["round"][30] == pytest.approx(np.mod(got["round"][0] - .5 / (2 * np.pi), 1), abs=1e-5)


def test_backwards_from_the_start_they_face_that_way_and_come_in_at_the_end(film) -> None:
    f = P.Flow(ball(), along=line(), count=4, speed=-2, full=False)
    got = film(scene(f, wait=2), **each(f), turn=each(f, "turn")["turn"])
    there = np.where(got["shown"] > .5, got["distance"], np.nan)
    assert np.nanmax(there[0]) == pytest.approx(6) and np.nanmax(there[60, :]) == pytest.approx(4 + np.nan_to_num(np.nanmax(there[60]) - 4))
    assert np.nanmin(there[60]) == pytest.approx(4, abs=1e-6)
    assert np.abs(got["turn"][..., 2]) == pytest.approx(1)  # half round


def test_none_is_under_way_at_first_and_they_stop_and_start_again(film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=2, full=False)
    s = scene(wire, wait=.5)
    s.add(f)
    s.wait(2)
    f.stop()
    s.wait(1)
    f.start()
    s.wait(1)
    got = film(s, **each(f))
    left = np.arange(0, 9, 6.1 / 6)  # how far has been gone when each leaves
    left = left[(left <= 4 + 1e-9) | (left >= 6 - 1e-9)]
    for k in range(31, 270, 17):
        gone = 2 * (k - 30) / 60
        far = np.sort([gone - g for g in left if -1e-9 <= gone - g <= 6])
        assert np.sort(got["distance"][k][got["shown"][k] > .5]) == pytest.approx(far, abs=1e-6), k
    ways = [P.Flow(ball(), along=line(), count=6, speed=2) for _ in range(2)]
    ways[0].stop()
    s = scene(*ways, wait=0)
    s.play(ways[1].animate.set(leaving=False), run_time=1)
    s.wait(3)
    got = film(s, a=each(ways[0], "shown")["shown"], b=each(ways[1], "shown")["shown"])
    assert got["a"][0].sum() == 6 and got["a"][-1].sum() == 0 and got["b"][0].sum() == 6 and got["b"][-1].sum() == 0


# -- one of them, and the whole ----------------------------------------------------------------------------------------------------
def test_one_is_followed_and_reads_what_it_is(film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=1.5, tint=[1, 2, 3, 4, 5, 6])
    mark, tag, which = P.Dot(), P.Square(.3), P.ValueTracker(2.)
    mark.always.move_to(f[3])
    tag.always.next_to(f[3], P.UP, buff=.1)
    s = scene(wire, f, mark, tag, which, wait=.5)
    s.play(wire.animate.shift(P.UP), which.animate.set_value(4), run_time=.5)
    got = film(s, **each(f), mark=list(mark.live.get_center()), tag=list(tag.live.get_bottom()), other=list(f[which.value].get_center()))
    assert got["mark"] == pytest.approx(got["scene"][:, 3], abs=1e-9)
    assert got["tag"] == pytest.approx(got["scene"][:, 3] + [0, .1, 0], abs=1e-6)
    assert got["other"][0] == pytest.approx(got["scene"][0, 2]) and got["other"][-1] == pytest.approx(got["scene"][-1, 4])
    with pytest.raises(DiagnosticError, match="no object of its own"):
        f[3].set_color(P.RED)
    with pytest.raises(IndexError):
        f[6]


def test_what_follows_one_goes_with_it_in_a_group_and_not_twice(film) -> None:
    wire = line()
    f = P.Flow(ball(), along=wire, count=6, speed=1.5)
    mark, tag = P.Dot(), P.Square(.3)
    mark.always.move_to(f[3])
    tag.always.next_to(f[3], P.UP, buff=.1)
    lead = P.Line(tag.live.get_bottom(), f[3])
    whole = P.Group(wire, f, mark, tag, lead).shift(P.UP)
    s = scene(whole, wait=.2)
    s.play(whole.animate.shift(P.RIGHT), run_time=.5)
    s.play(whole.animate.rotate(.5), run_time=.5)
    whole.shift(P.DOWN)
    s.wait(.2)
    got = film(s, **each(f), mark=list(mark.live.get_center()), tag=list(tag.live.get_bottom()), lead=list(lead.live.get_center()))
    assert got["mark"] == pytest.approx(got["scene"][:, 3], abs=1e-9)
    assert got["lead"] == pytest.approx((got["scene"][:, 3] + got["tag"]) / 2, abs=1e-6)


def test_the_camera_follows_one(film) -> None:
    f = P.Flow(ball(), along=P.Circle(2), count=6)
    s = P.Scene()
    s.camera.set(azimuth=-60 * P.DEGREES, elevation=30 * P.DEGREES, distance=8, look_at=f[2])
    s.add(f)
    s.wait(.2)
    assert s.to_wire()


def test_the_things_are_made_by_what_they_are_and_their_columns(film) -> None:
    f = P.Flow(lambda c: P.Sphere(radius=.1, color=P.interpolate_color(P.RED, P.BLUE, c.share), roughness=c.rough), along=line(), count=5,
               rough=[.1, .2, .3, .4, .5], size=lambda c: 1 + c.number / c.count, shown=[1, 0, 1, 1, 1], offset=[0, .1, -.1, .2, 0], grow=0)
    got = film(scene(f, wait=.1), **each(f))
    assert got["size"][0] == pytest.approx(1 + np.arange(5) / 5) and got["shown"][0].tolist() == [1, 0, 1, 1, 1]
    assert got["scene"][0, :, 1] == pytest.approx([0, .1, -.1, .2, 0], abs=1e-6)
    with refused("offset="):
        P.Flow(ball(), along=line(), place=[[0, 0, 0]])
    with refused("rows, and .* things flow"):
        P.Flow(ball(), along=line(), count=5, rough=[1, 2, 3, 4, 5, 6, 7])


def test_in_a_group_they_go_with_their_line_and_alone_they_stay_on_it(film) -> None:
    wire = line()
    f, twin = P.Flow(ball(), along=wire, count=6, speed=1.5), P.Flow(ball(), along=wire, count=6, speed=1.5)
    whole = P.Group(wire, f)
    s = scene(whole, twin, wait=0)
    s.play(whole.animate.shift(P.UP).rotate(1).scale(1.5), twin.animate.shift(P.DOWN).scale(2), run_time=1)
    from palladion.flow.course import _dot, world

    M = world(f.node)
    drawn = [[_dot(M[r][:3], p) + M[r][3] for r in range(3)] for p in [f[k]._of("place") for k in range(6)]]
    got = film(s, **each(f), drawn=drawn, ends=[list(wire.live.at(share=k).place) for k in (0, 1)], twin=each(twin, "in the scene")["scene"])
    a, b = got["ends"][:, :1], got["ends"][:, 1:]
    on = a + (b - a) * got["share"][..., None]
    assert got["scene"] == pytest.approx(on, abs=1e-9) and got["drawn"] == pytest.approx(on, abs=1e-9)
    assert got["twin"] == pytest.approx(on, abs=1e-9)


@pytest.mark.parametrize("how", [lambda m: m.copy(), copy.deepcopy])
def test_a_copy_flows_by_itself_along_the_copy_of_its_line(how, film) -> None:
    wire = line()
    f = P.Flow(lambda c: P.Sphere(radius=.1, roughness=c.rough), along=wire, count=6, speed=1.5, rough=[.1, .2, .3, .4, .5, .6])
    mark = P.Dot()
    mark.always.move_to(f[2])
    whole = P.Group(wire, f, mark)
    twin, alone = how(whole).shift(P.UP * 2), f.copy()
    alone.speed = 3
    s = scene(whole, twin, alone, wait=0)
    s.play(f.animate.set(speed=0), run_time=1)
    s.wait(.2)
    g = twin[1]
    assert g.rows.table is not f.rows.table and g._course is not f._course
    got = film(s, a=each(f, "in the scene")["scene"], b=each(g, "in the scene")["scene"], c=each(alone, "in the scene")["scene"],
               mark=list(twin[2].live.get_center()))
    assert got["a"][0] + [0, 2, 0] == pytest.approx(got["b"][0]) and got["c"][0] == pytest.approx(got["a"][0])
    assert got["b"][-1, 0] == pytest.approx([-3 + 1.5 * 1.2, 2, 0]) and got["c"][-1, 0] == pytest.approx([.6, 0, 0])
    assert got["a"][-1, 0] == pytest.approx([-2.25, 0, 0], abs=1e-3)
    assert got["mark"] == pytest.approx(got["b"][:, 2])


def test_it_fades_and_is_written_twice_the_same(film) -> None:
    f = P.Flow(ball(), along=line(), count=6)
    s = P.Scene()
    s.play(P.FadeIn(f))
    s.play(P.FadeOut(f))
    assert s.to_wire() == s.to_wire()


def test_ten_thousand_are_written_as_ten_are() -> None:
    import time

    def made(n: int) -> tuple[float, int]:
        took = []
        for _ in range(3):  # of this process alone, whatever else the machine does
            since = time.process_time()
            s = scene(P.Flow(ball(.01), along=P.Circle(3), count=n), wait=2)
            size = len(s.to_wire())
            took.append(time.process_time() - since)
        return min(took), size

    (few, small), (many, large) = made(10), made(10_000)
    assert many < few + .5 and large < small + 300_000


def test_far_ones_may_be_fewer_where_they_flow_close_together() -> None:
    """As copies that stand (three_d/tests/test_copies.py); asked once it is known how far each has come, of a copy too."""
    crowd, few, drawn = (P.Flow(m, along=P.Circle(3), count=4000) for m in (ball(.05), ball(.0005), P.Dot()))
    s = scene(crowd, crowd.copy(), few, drawn, wait=1)
    got = [n for n in nodes_of(s) if n.KindType() == fb.NodeKind.Copies]
    assert [kind_of(n, fb.Copies).Thins() for n in got] == [True, True, False, False]


def test_what_has_no_line_is_said_by_name() -> None:
    with refused("draws no line"):
        P.Flow(ball(), along=P.VGroup())
    with refused("rows of 2 or 3 finite numbers"):
        P.Flow(ball(), along=[1, 2, 3])
    with refused("turn='sideways'"):
        P.Flow(ball(), along=line(), turn="sideways")
    with refused("leaves the plane of the picture"):
        P.Flow(P.Dot(), along=P.Curve3D(lambda t: (t, 0, t), (0, 1)))
    with refused("do not flow together"):
        P.Flow([P.Dot(), ball()], along=line(), which=[0, 1])


# -- drawings ---------------------------------------------------------------------------------------------------------------------
def test_a_drawing_flows_as_a_solid_does(film) -> None:
    ring = P.Circle(2)
    dots, balls = (P.Flow(thing, along=ring, count=12, speed=1.2) for thing in (P.Dot(radius=.1), ball()))
    got = film(scene(ring, dots, wait=.5), **each(dots, "in the scene", "turn"))
    solid = film(scene(balls, wait=.5), **each(balls, "in the scene", "turn"))
    assert got["scene"] == pytest.approx(solid["scene"], abs=1e-9)
    assert np.abs((got["turn"] * solid["turn"]).sum(2)) == pytest.approx(1, abs=1e-6)


def test_a_drawn_vessel_slows_them_by_its_width(film) -> None:
    wide = lambda c: 1 + X.exp(-c.place[0]**2)  # noqa: E731
    f = P.Flow(P.Dot(radius=.05), along=line(-4, 4), count=60, speed=1.2, width=wide)
    got = film(scene(f), **each(f))
    v, at = speeds(got), got["scene"]
    along = np.where(np.isfinite(v), np.abs(np.diff(at[..., 0], axis=0)) * 60, np.nan)
    w = 1 + np.exp(-((at[1:, :, 0] + at[:-1, :, 0]) / 2)**2)
    assert np.nanmax(np.abs(along - 1.2 / w)) < 5e-3 and np.abs(at[..., 1]).max() < .95
    assert np.ptp(at[..., 2]) == 0


def test_drawings_and_their_columns_are_written(film) -> None:
    ink = [P.RED, P.GREEN, P.BLUE, P.WHITE]
    f = P.Flow(lambda c: P.VGroup(P.Dot(color=c.ink), P.Triangle(stroke_color=c.ink).scale(.1)), along=line(), count=4, ink=ink, turn=0)
    several = P.Flow([P.Dot(), P.Square(.2)], along=line().shift(P.UP), which=[0, 1, 0, 1])
    s = P.Scene()
    s.play(P.FadeIn(f), P.FadeIn(several))
    s.play(P.Group(f, several).animate.shift(P.UP).scale(1.2))
    assert film(s, **each(f))["shown"].shape[1] == 4


def test_an_object_with_a_line_of_its_own_gives_that_one() -> None:
    for along, many in ((P.NumberLine([0, 5]), 1), (P.Arrow(P.LEFT, P.RIGHT), 1), (P.Axes([0, 3], [0, 3]), 2), (P.VGroup(line(), P.Circle(1)), 2)):
        assert len(P.Flow(P.Dot(radius=.05), along=along, count=8)._course.ways) == many


def paced(speed, **more):
    return lambda: P.Flow(ball(), along=line(), speed=speed, **more)


FLOW = P.ValueTracker(1.)
ADVICE = {
    "a list of values": (paced([FLOW.value, 1.]), "list of numbers", paced(lambda c: FLOW.value * c.pace, pace=[1., .5])),
    "a sum of place and time": (paced(lambda c: FLOW.value + c.share, count=4), "not as a product", paced(lambda c: FLOW.value * (1 + c.share), count=4)),
    "a row's number and no count": (paced(lambda c: 1 + c.number), "Say count=", paced(lambda c: 1 + c.number, count=4)),
    "place": (lambda: P.Flow(ball(), along=line(), place=[[0, 0, 0]]), "at=.*offset=", lambda: P.Flow(ball(), along=line(), at=[1.], offset=.2)),
    "too far along": (lambda: P.Flow(ball(), along=line(), at=[7.]), "Distances from its start", lambda: P.Flow(ball(), along=line(), at=[5.])),
    "a word for a turn": (lambda: P.Flow(ball(), along=line(), count=4, turn="up"), "0 leaves them as they are made",
                          lambda: P.Flow(ball(), along=line(), count=4, turn=0)),
    "a drawing in space": (lambda: P.Flow(P.Dot(), along=P.Curve3D(lambda t: (t, 0, t), (0, 3)), count=4), "Let a solid flow there",
                           lambda: P.Flow(P.Sphere(radius=.1), along=P.Curve3D(lambda t: (t, 0, t), (0, 3)), count=4)),
    "a drawing among solids": (lambda: P.Flow([P.Dot(), ball()], along=line(), count=4, which=[0, 1, 0, 1]), "Let each flow by itself",
                               lambda: P.Group(P.Flow(P.Dot(), along=line(), count=2), P.Flow(ball(), along=line(), count=2))),
    "nothing to go along": (lambda: P.Flow(ball(), along=ball(1), count=4), "Give a line, a shape, a plotted function, a Curve3D, or points",
                            lambda: P.Flow(ball(), along=[P.Square(1), P.Curve3D(lambda t: (t, 0, t), (0, 3)), [[0, 0], [1, 1]]], count=9)),
}


@pytest.mark.parametrize("said, match, advised", ADVICE.values(), ids=ADVICE.keys())
def test_what_is_refused_says_what_to_write_and_that_is_drawn(said, match, advised) -> None:
    with refused(match):
        said()
    scene(advised(), wait=.1).to_wire()


def test_a_functions_speed_is_changed_by_the_value_in_it() -> None:
    flow = P.ValueTracker(1.)
    s, f = P.Scene(), P.Flow(ball(), along=line(), count=4, speed=lambda c: flow.value * (1 + c.share))
    s.add(f)
    with refused("Put a value into the function, `speed=lambda c: flow.value"):
        f.speed = 2
    s.play(flow.animate.set_value(0), run_time=.2)
    s.to_wire()


@pytest.mark.parametrize("words, at", [(dict(speed=.5), lambda t: t / 2), (dict(loop=.75), lambda t: (t + 1e-9) % .75), (dict(frames_held=6), lambda t: (t * 60 + 1e-6) // 6 / 10)],
                         ids=["slow", "in a loop", "held"])
@pytest.mark.parametrize("steady", [True, False], ids=["steady", "faster and faster"])
def test_in_a_layer_with_time_of_its_own_they_go_by_that(words, at, steady, film) -> None:
    s, f = P.Scene(), P.Flow(P.Dot(radius=.1), along=line(), at=[0, 2], speed=1, grow=0)
    s.add(P.Layer(f, **words))
    if steady:
        s.wait(1.5)
    else:
        s.play(f.animate.set(speed=2), run_time=1.5, rate_func=P.linear)
    one, middle = f[0].get_center()[0], (f.node.read_box("anchor", 0) + f.node.read_box("anchor", 3)) / 2
    assert s.to_wire() == s.to_wire()
    got = film(s, one=one, middle=middle)
    t = at(np.arange(len(got["one"])) / 60)
    gone = t if steady else t + t * t / 3
    assert got["one"] == pytest.approx(gone - 3, abs=1e-4) and got["middle"] == pytest.approx(gone - 2, abs=1e-4)
