"""The edge of a head as it is drawn, while the head turns."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P

from .test_turnaround import NECK, view


def one_view(yaw: float) -> tuple[P.Head, P.Face]:
    """A head and a view of it that goes toward no other: these change at once, and what is told is of its edge alone."""
    back = P.Face(P.Ellipse(width=2, height=2.6, fill_opacity=1), round=((0, 0), 2, 2.6), view=yaw + math.pi, neck=NECK)
    h = P.Head(view(yaw), back, mirrored=False)
    assert not h._met
    return h, h.views[0]


def edge(h, turn: float, points=None) -> np.ndarray:
    """Where the outline of the head is, or places on it are, turned so far from how it was drawn."""
    f = h.views[0]
    how, path, shape = next((how, p, s) for how, them in f._as.art.items() for p, s, *_ in them if s.points[:, 1].max() > 1.2)
    h.set(turn=f.form.view[0] + turn)
    return f._posed(("art", how), shape.points if points is None else np.array(points, float), path)


def between(p: np.ndarray, low: float, high: float) -> np.ndarray:
    return p[(p[:, 1] > low) & (p[:, 1] < high)]


@pytest.mark.parametrize("turn", [-.3, .3])
def test_the_edges_of_a_head_seen_from_before_stay_and_its_chin_goes(turn) -> None:
    h, _ = one_view(0)
    was, now = (between(edge(h, t), -.3, .6)[:, 0] for t in (0, turn))
    assert abs(was.max() - now.max()) < .06 and abs(was.min() - now.min()) < .06  # by what a round head has less of, seen aslant, 1 - cos
    chin, cheek = (edge(h, turn, [p])[0, 0] - p[0] for p in ((0, -1.15), (math.copysign(.85, turn), 0)))
    assert .1 < chin * math.copysign(1, turn) < .3 and abs(cheek) < .5 * abs(chin)


@pytest.mark.parametrize("way", [1, -1])
def test_a_far_cheek_comes_in_with_the_face_as_that_comes_round_to_us_and_stays_as_it_turns_away(way) -> None:
    """And the far eye keeps its place on it."""
    h, f = one_view(.6 * way)
    far = "left eye" if way > 0 else "right eye"
    at = {t: way * np.array([edge(h, t * way, [(.85 * way, 0)])[0, 0], f[far].get_center()[0]]) for t in (-.3, 0, .3)}
    (cheek, eye), (comes, looks), (goes, turns) = at[0], at[0] - at[-.3], at[.3] - at[0]
    whole = math.sin(.3) * f.form._depth(np.array([(.85 * way, 0.0)]))[0][0]
    assert comes > .8 * whole and abs(goes) < .5 * whole
    assert abs(looks - comes) < .06 and goes < turns < cheek - eye + goes
