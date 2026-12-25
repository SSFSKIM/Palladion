"""Solid figures that walk: the plain form's feet stay where they were put, and in a scene a walk is a change of place with a body that goes along."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import walking as W
from palladion.figures.figure import Figure
from palladion.rig import walk as G
from palladion.rig.tests.test_figure import values

from .test_stage import file  # noqa: F401  (a fixture)

FPS = 24


def on_the_ground(way, leg):
    """Where a foot is over the ground at each of its rows, in the figure's space as it stood at first, and whether it stands."""
    zero = 0 * way.times
    turn, at = way.rows.get(("place", "turn"), zero), np.stack([way.rows.get(("place", k), zero) for k in "xyz"], 1)
    off = np.stack([way.rows.get((leg.name, k), zero) for k in "xyz"], 1) + leg.end
    c, s = np.cos(turn), np.sin(turn)
    p = np.stack([c * off[:, 0] - s * off[:, 1], s * off[:, 0] + c * off[:, 1], off[:, 2]], 1) + at
    stands = np.ones(len(turn), bool)
    for off_, on, *_ in way.feet[leg.name]:
        stands &= (way.q < off_ - .35) | (way.q > on + .22)
    return p, stands


@pytest.mark.parametrize("path, ends", [([(0, 0), (0, -2.5)], None), ([(0, 0), (-1.2, 1.4)], .4), ([(0, 0), (.7, -1), (0, -2.4)], None), (None, 2.5)], ids=["ahead", "behind it", "round", "on the spot"])
def test_a_foot_on_the_ground_stays_there(path, ends, file):  # noqa: F811
    F = Figure(file)
    path = None if path is None else W.Path(path)
    way = W.Way(F, path, 0.0 if path is None else path.long, [G.NATURAL], ends=ends)
    for leg in F.legs:
        p, stands = on_the_ground(way, leg)
        parts = np.split(np.flatnonzero(stands), np.flatnonzero(np.diff(np.flatnonzero(stands)) > 1) + 1)
        assert len(parts) >= 2 and max(np.ptp(p[i], axis=0).max() for i in parts if len(i)) < .004, (leg.name, [(way.q[i[0]].round(2), way.q[i[-1]].round(2), np.ptp(p[i], axis=0).round(4)) for i in parts])
        assert all(abs(v[0]) < 1e-9 and abs(v[-1]) < 1e-9 for n, v in way.rows.items() if n[0] != "place")
    if ends is not None:
        assert math.remainder(way.far[1] - ends, 2 * math.pi) == pytest.approx(0, abs=1e-9)
    if path is not None:
        assert np.allclose(way.far[0][:2], path.place(path.long))


def test_it_walks_to_a_thing_and_goes_on_from_there(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .5, 0)).rotate(.7, axis=(0, 0, 1), about_point=(1, .5, 0))
    table = P.Box(.8, .4, .7).move_to((-1.5, -1.5, .35))
    s.add(girl, table)
    girl["left foot"], girl["head"]
    first, then = P.Walk(girl, to=table), P.Walk(girl, to=(.5, .5), facing=(.5, -3, 0), mood="hurried")  # both made before one is played
    s.play(first)
    here = girl.get_center()
    assert np.hypot(*(np.asarray(here)[:2] - (-1.5, -1.5))) < .95
    s.play(then, P.Act(girl, {.5: {"right hand": {"at": "chin"}, "gaze": table}}))
    s.play(P.Walk(girl, by=-.5))
    s.wait(.2)
    A, b = girl._stands_at()
    rows = values(s, tmp_path, pld_ir)
    assert np.allclose(b, (.5, 1.0, 0), atol=1e-6) and np.allclose(A, np.eye(3), atol=1e-6)
    world = np.array([[float.fromhex(v) for v in r["at left foot"]["world"][12:15]] for r in rows])
    assert np.allclose(world[-1], A @ np.asarray(girl.plain.rig.bones[girl.plain.card.side(girl.plain.card.body["foot"], "left")]["rest"])[:3, 3] + b, atol=1e-4)
    low = world[:, 2].min()
    still = np.hypot(*np.diff(world[:, :2], axis=0).T)[(world[1:, 2] < low + .003) & (world[:-1, 2] < low + .003)]
    assert len(still) > 20 and np.median(still) < 2e-4


def test_what_a_walk_refuses(file):  # noqa: F811
    girl = P.Figure(file)
    with pytest.raises(ValueError, match="say one of them"):
        P.Walk(girl)
    with pytest.raises(ValueError, match="nowhere to go"):
        P.Walk(girl, to=(0, 0, 0))
    with pytest.raises(TypeError, match="bouncy"):
        P.Walk(girl, by=1, bouncy=2)


def test_it_sits_down_before_what_it_turned_its_back_to_and_stands_up(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    stool = P.Cylinder(radius=.18, height=.05).move_to((0, -2, .42))
    s.add(girl, stool)
    s.play(P.Walk(girl, to=stool, facing="away"))
    A, b = girl._stands_at()
    assert np.allclose(A @ (0, -1, 0), (0, 1, 0), atol=1e-6) and np.allclose(b[:2], (0, -2 + W.BEFORE * girl.plain.legs[0].long), atol=1e-6)
    leg = girl["left foot"].get_center()
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": stool}}}))
    assert np.allclose(girl["left foot"].get_center(), leg, atol=.03)
    low = girl["hips"].get_center()[2]
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": None}}}))
    assert girl["hips"].get_center()[2] > low + .15
    s.play(P.Walk(girl, by=.6))
    assert np.allclose(girl._stands_at()[1][:2], (0, b[1] + .6), atol=1e-6)
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": (0, -1.6, .45)}}}))
    with pytest.raises(ValueError, match="have it stand up first"):
        s.play(P.Walk(girl, by=1))
