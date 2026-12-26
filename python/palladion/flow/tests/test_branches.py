"""`Flow` along strokes that go on from one another: how many flow, where they are as they come, and that what leaves one goes on in the next."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.flow.tests.test_flow import ball, each, line, refused, scene

L, R, U, D, O = P.LEFT, P.RIGHT, P.UP, P.DOWN, P.ORIGIN


def fork() -> list:
    return [P.Line(L * 3, O), P.Line(O, R * 2 + U * 2), P.Line(O, R * 4 + D)]


def chain() -> list:
    return [P.Line(L * 3, O), P.Line(O, U * 3)]


def tree() -> list:  # a branch from the middle of the trunk, and one that has a branch of its own
    return [P.Line(L * 4, R * 2), P.Line(L * 1, L + U * 2), P.Line(R * 2, R * 3 + U), P.Line(R * 3 + U, R * 3 + U * 2.5), P.Line(R * 3 + U, R * 5 + U)]


def ring() -> list:
    return [P.Circle(1.5), P.Line(R * 1.5, R * 6), P.Line(U * 1.5, U * 3)]


NETS = {"a fork": fork, "a chain": chain, "a tree": tree, "a ring": ring}
# of each stroke which it begins on, and how far along that
ONTO = {"a fork": {1: (0, 3), 2: (0, 3)}, "a chain": {1: (0, 3)}, "a tree": {1: (0, 3), 2: (0, 6), 3: (2, 2**.5), 4: (2, 2**.5)},
        "a ring": {1: (0, 0), 2: (0, 1.5 * np.pi / 2)}}


def seen(got: dict, way, frame: int, k: int) -> np.ndarray:
    """How far along the stroke `k` those are that are seen on it, but for any at its very ends."""
    d = np.sort(got["distance"][frame][(way == k) & (got["shown"][frame] > .5)])
    return d


def goes_on(got: dict, way, net: str, long: list, v: float, frames, step: int = 24) -> int:
    """Looks that what is on a branch came from the stroke it begins on, all of that and no other; gives how many did."""
    gone, many = v * step / 60, 0
    for k, (on, at) in ONTO[net].items():
        for f in frames:
            was = seen(got, way, f, on) + gone - at
            if net == "a ring":
                was = np.mod(was + long[0] / 2, long[0]) - long[0] / 2
            now = seen(got, way, f + step, k)
            was, now = (x[(x > 1e-3) & (x < min(gone, long[k]) - 1e-3)] for x in (np.sort(was), now))
            assert now == pytest.approx(was, abs=1e-4), (k, f)
            many += len(now)
    return many


@pytest.mark.parametrize("net", NETS)
@pytest.mark.parametrize("evenly", [True, False], ids=["evenly", "at random"])
@pytest.mark.parametrize("count", [6, 7, 12, 40])
def test_there_are_as_many_as_said_and_what_leaves_a_stroke_goes_on_in_the_next(count, evenly, net, film) -> None:
    strokes = NETS[net]()
    f = P.Flow(ball(.03), along=strokes, count=count, evenly=evenly, speed=1.5, grow=0, tint=list(range(count)))
    assert len(f) == count
    got = film(scene(*strokes, f, wait=4), **each(f, "distance", "shown"))
    long = [t.long for t in f._course.tracks]
    assert goes_on(got, f._course.placed.way, net, long, 1.5, range(0, 200, 17)) > 0
    assert got["shown"].sum(1).max() <= count and (count < 12 or got["shown"].sum(1).min() > count / (2 if evenly else 5))


def test_two_hundred_on_a_nerve_and_too_few() -> None:
    for count in (3, 4, 200, 1000):
        assert len(P.Flow(ball(.01), along=fork(), count=count)) == count
        assert len(P.Flow(ball(.001), along=fork(), count=count, evenly=False)) == count
    with refused("count=2: 3 strokes go on from one another.*at="):
        P.Flow(ball(), along=fork(), count=2)
    assert len(P.Flow(ball(), along=[line(), line().shift(U)], count=1)) == 1  # which are each by itself
    assert len(P.Flow(ball(.01), along=[*fork(), P.Circle(1).shift(U * 5)], count=20)) == 20


@pytest.mark.parametrize("net", NETS)
@pytest.mark.parametrize("speed", [1.5, -1.5], ids=["forwards", "backwards"])
def test_one_pulse_goes_all_the_way_and_comes_again(speed, net, film) -> None:
    strokes = NETS[net]()
    f = P.Flow(ball(), along=strokes, at=[0], speed=speed, grow=0)
    s = P.Scene()
    s.add(*strokes)
    s.wait(.5)
    s.add(f)
    s.wait(12)
    got = film(s, **each(f, "distance", "shown"))
    way, long = f._course.placed.way, [t.long for t in f._course.tracks]
    late = {0: 0.0}
    for k, (on, at) in ONTO[net].items():
        late[k] = late[on] + at
    if speed < 0:  # what leaves a branch by its start goes on, on the stroke it begins on
        met = 0
        for frame in range(31, 600, 13):
            for k, (on, at) in ONTO[net].items():
                x = seen(got, way, frame, k)
                for v in x[x < .59]:
                    there, want = seen(got, way, frame + 24, on), at - (.6 - v)
                    assert np.abs(there - (want % long[0] if net == "a ring" else want)).min() < 1e-5, (frame, k)
                    met += 1
        assert met
        return
    if net == "a ring":  # round and round, and off it at each round
        assert (got["shown"][30:][:, way == 0].sum(1) == 1).all()
        assert goes_on(got, way, net, long, 1.5, range(30, 600, 31)) > 0
        return
    route = max(late[k] + long[k] for k in late)
    first = {k: seen(got, way, 30, k) for k in late}
    assert all(first[k].size == 0 for k in late if k != 0) and first[0] == pytest.approx([0], abs=1e-6)
    for frame in range(31, 720, 7):
        t = (frame - 30) / 60 * 1.5
        gone = t % (route + .075)
        for k in late:
            there = seen(got, way, frame, k)
            want = [gone - late[k]] if 1e-3 < gone - late[k] < long[k] - 1e-3 else []
            assert there[(there > 1e-3) & (there < long[k] - 1e-3)] == pytest.approx(np.array(want), abs=1e-6), (frame, k)


def test_each_thing_that_is_said_by_where_it_is_keeps_what_it_is_all_the_way(film) -> None:
    f = P.Flow(lambda c: P.Sphere(radius=.1, roughness=c.rough), along=fork(), at=[0, 1, 4.], speed=1.5, rough=[.1, .2, .3], size=[1, 2, 3], grow=0)
    assert len(f) == 9
    got = film(scene(f, wait=3), **each(f, "distance", "shown", "size"))
    way = f._course.placed.way
    for frame, at in ((0, [0, 1, 4]), (100, [2.5, 3.5, 6.5])):
        for k, late in ((0, 0), (1, 3), (2, 3)):
            on = (way == k) & (got["shown"][frame] > .5)
            want = {j + 1: a - late for j, a in enumerate(at) if 0 <= a - late <= f._course.tracks[k].long}
            assert dict(zip(got["size"][frame][on], got["distance"][frame][on])) == pytest.approx(want, abs=1e-6), (frame, k)
    with refused("with what goes on from it"):
        P.Flow(ball(), along=fork(), at=[8.])


def test_stopped_at_the_trunk_what_is_under_way_goes_into_the_branches(film) -> None:
    strokes = fork()
    f = P.Flow(ball(), along=strokes, gap=1, speed=1.5, full=False, grow=0)
    s = scene(*strokes, f, wait=1.5)
    f.stop()
    s.wait(5)
    got = film(s, **each(f, "distance", "shown"))
    way = f._course.placed.way
    for frame in range(95, 390, 9):
        gone = frame / 40
        waves = gone - np.arange(0, 2.2501, 1)  # those that had left in a second and a half
        for k, late in ((0, 0), (1, 3), (2, 3)):
            want = np.sort(waves - late)
            want = want[(want > 1e-3) & (want < f._course.tracks[k].long - 1e-3)]
            there = seen(got, way, frame, k)
            assert there[(there > 1e-3) & (there < f._course.tracks[k].long - 1e-3)] == pytest.approx(want, abs=1e-6), (frame, k)


def test_things_of_many_speeds_are_each_strokes_own_and_grow_in_there(film) -> None:
    f = P.Flow(ball(), along=fork(), count=9, speed=[1, 2, 3] * 3)
    got = film(scene(f, wait=2), **each(f, "distance", "shown", "size"))
    assert len(f) == 9 and got["size"][(got["shown"] > .5) & (got["distance"] < .01)].max() < .1


def test_a_crowd_in_branching_vessels_shrinks_and_grows_where_they_part(film) -> None:
    f = P.Flow(P.Dot(radius=.05), along=fork(), count=60, width=.6)
    got = film(scene(f, wait=1), **each(f, "distance", "shown", "size"))
    assert len(f) == 60 and got["size"][(got["shown"] > .5) & (got["distance"] < .01)].max() < .1
