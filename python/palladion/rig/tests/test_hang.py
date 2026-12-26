"""How a thread lies on a leg: what `hang.leans` says of any thread over any bone."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.rig.hang import NEAR, Hem, Threads, leans, spreads


def swept(side: int):
    """Threads from places on a body over a thigh that is lifted from straight down to a little above level."""
    for out, long, thick in ((.2, 1.0, .1), (.5, 1.2, .15), (.85, .7, .3), (.3, 2.0, .1), (.8, .5, .2)):
        ups = np.linspace(0, 1.9, 96)
        yield out, long, thick, ups, np.array([leans((side * out, 0.0), (0.0, 0.0), (side * math.sin(v), -math.cos(v)), thick, long, side, np) for v in ups])


@pytest.mark.parametrize("side", (-1, 1))
def test_a_thread_is_lifted_evenly_and_never_stands_up(side: int) -> None:
    for out, long, thick, ups, turns in swept(side):
        assert np.isfinite(turns).all() and np.abs(np.diff(np.maximum(turns, -.2))).max() < 6 * (ups[1] - ups[0]), (out, long)
        ends = -long * np.cos(turns)
        assert (ends < np.maximum(-np.cos(ups), 0) + 2.2 * thick).all(), (out, long)


@pytest.mark.parametrize("side", (-1, 1))
def test_a_thread_that_reaches_down_a_thigh_lies_outside_of_it(side: int) -> None:
    for out, long, thick, ups, turns in swept(side):
        for v, turn in zip(ups, turns):
            b = np.array([math.sin(v), -math.cos(v)])
            n = np.array([out, 0.0])
            if (b - n) @ b < NEAR[1] * long or n @ np.array([-b[1], b[0]]) < thick:
                continue  # it begins near the knee, or in the leg
            for q in np.linspace(0, 1, 21) * long:
                p = n + q * np.array([math.sin(turn), -math.cos(turn)])
                t = np.clip(p @ b, 0, 1)
                assert np.hypot(*(p - t * b)) > thick - 1e-6, (out, long, v)


def test_what_is_too_long_goes_aside() -> None:
    assert spreads(1.2, 1.0, np) < -1
    turns = [spreads(h, 1.0, np) for h in np.linspace(.999, 0, 40)]
    assert turns[0] == pytest.approx(0, abs=.01) and (np.diff(turns) >= -1e-9).all() and turns[-1] == pytest.approx(math.pi / 2)


@pytest.mark.parametrize("many", (13, 40, 400))
def test_a_thread_runs_along_the_edge_that_was_drawn(many: int) -> None:
    """However densely an outline is told, or a lump would go through the cloth as it swings."""
    edge = lambda y: .3 + .35 * np.maximum(.4 - y, 0) ** 1.3  # noqa: E731
    y = np.linspace(1.1, -1.7, many)
    outline = np.r_[np.c_[edge(y), y], np.c_[-edge(y), y][::-1]]
    pocket = np.array([(.1, -.3), (.2, -.3), (.2, -.5), (.1, -.5)])
    hem = Hem.of([outline], (0, 0), 1.0).and_(Hem.of([pocket], (0, 0), 1.0))
    rows = np.linspace(1.1, -1.7, 20 * many)  # of a picture, its edge pixels row by row
    picture = Hem.of([], (0, 0), 1.0, [np.stack([np.c_[-edge(rows), rows], np.c_[edge(rows), rows]], 1).reshape(-1, 2)])
    for h in (hem, picture):
        t = Threads((0, 0), 1.0, h, .8)
        for side, k in ((-1, 0), (1, 2)):
            off = side * t.rest[k, :, 0] - edge(t.rest[k, :, 1])
            assert np.abs(off[:-1]).max() < .012 and np.abs(np.diff(off[:-1], 2)).max() < .012
    assert Hem.of([pocket], (0, 0), 1.0).and_(Hem.of([outline], (0, 0), 1.0)) == hem


@pytest.mark.parametrize("thick", (0.0, .2, .4))
def test_cloth_leaves_the_body_clear_of_a_lifted_thigh(thick: float) -> None:
    """One that is wide all the way up would begin at the joint, under the round of a thigh that is level."""
    y = np.linspace(1.1, -.9, 30)
    hem = Hem.of([np.r_[np.c_[np.full(30, .5), y], np.c_[np.full(30, -.5), y][::-1]]], (0, 0), 1.0)
    assert Threads((0, 0), 1.0, hem, None, thick).rise > 1.4 * thick
