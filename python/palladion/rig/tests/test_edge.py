"""The edge of a head as it is drawn, while the head turns."""

from __future__ import annotations

import math

import numpy as np
import pytest

from .test_turnaround import view


def edge(f, turn: float, points=None) -> np.ndarray:
    """Where the outline of the head is, or places on it are, turned so far from how it was drawn."""
    how, h, shape = next((how, h, s) for how, them in f._art.items() for h, s, *_ in them if s.points[:, 1].max() > 1.2)
    f.set(turn=turn)
    return f._posed(("art", how), shape.points if points is None else np.array(points, float), h)


def between(p: np.ndarray, low: float, high: float) -> np.ndarray:
    return p[(p[:, 1] > low) & (p[:, 1] < high)]


@pytest.mark.parametrize("turn", [-.3, .3])
def test_the_edges_of_a_head_seen_from_before_stay_and_its_chin_goes(turn) -> None:
    f = view(0)
    was, now = (between(edge(f, t), -.3, .6)[:, 0] for t in (0, turn))
    assert abs(was.max() - now.max()) < .06 and abs(was.min() - now.min()) < .06  # by what a round head has less of, seen aslant, 1 - cos
    chin, cheek = (edge(f, turn, [p])[0, 0] - p[0] for p in ((0, -1.15), (math.copysign(.85, turn), 0)))
    assert .1 < chin * math.copysign(1, turn) < .3 and abs(cheek) < .5 * abs(chin)


@pytest.mark.parametrize("way", [1, -1])
def test_a_far_cheek_comes_in_with_the_face_as_that_comes_round_to_us_and_stays_as_it_turns_away(way) -> None:
    """And the far eye keeps its place on it."""
    f = view(.6 * way)
    far = "left eye" if way > 0 else "right eye"
    at = {t: way * np.array([edge(f, t * way, [(.85 * way, 0)])[0, 0], f[far].get_center()[0]]) for t in (-.3, 0, .3)}
    (cheek, eye), (comes, looks), (goes, turns) = at[0], at[0] - at[-.3], at[.3] - at[0]
    whole = math.sin(.3) * f.form._depth(np.array([(.85 * way, 0.0)]))[0][0]
    assert comes > .8 * whole and abs(goes) < .5 * whole
    assert abs(looks - comes) < .06 and goes < turns < cheek - eye + goes
