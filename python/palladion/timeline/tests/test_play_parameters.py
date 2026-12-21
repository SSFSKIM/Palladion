"""A play's Python pose and the package at the cut must agree, including on retry."""

from array import array

import numpy as np
import pytest

import palladion as P
from palladion.animation import bake
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError


def center(ev, key, frame=-1):
    pts = ev.points(key, frame)
    return (pts.min(0) + pts.max(0)) / 2


@pytest.mark.parametrize("container", [list, np.array, lambda v: array("d", v), type("Vector", (list,), {})])
@pytest.mark.parametrize("via", ["argument", "saved", "item", "copy"])
def test_a_play_owns_its_pivot(pld_ir, container, via):
    s = P.Scene(fps=10)
    a = P.Dot(key="a")
    p = container([1., 0., 0.])
    turn = P.Rotate(a, angle=np.pi, about_point=p)
    saved = turn.about_point
    s.add(a)
    s.play(turn)
    expected = a.get_center()
    pivot = {"argument": p, "saved": saved, "item": turn.about_point, "copy": turn.copy().about_point}[via]
    pivot[0] = 2
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(center(ev, "a"), expected, atol=1e-12)


def test_a_refused_step_cannot_change_the_next_builds_pivot(pld_ir):
    s = P.Scene(fps=10)
    a, probe = P.Dot(key="a"), P.Dot()
    turn = P.Rotate(a, angle=np.pi, about_point=np.array([1., 0., 0.]))
    fail = True

    def step(m, dt):
        if m.get_x() > -1 and fail:
            turn.about_point[0] = 2
            s.wait(.1)
        m.shift(P.UP * dt)

    probe.add_updater(step)
    s.add(a, probe)
    s.play(turn)
    s.wait(.1)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        bake.record(s)
    fail = False
    bake.provide(s, bake.record(s))
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    np.testing.assert_allclose(center(ev, "a"), 2 * P.RIGHT, atol=1e-12)


@pytest.mark.parametrize("make", [
    lambda a, p: P.FadeIn(a, shift=p),
    lambda a, p: P.GrowFromPoint(a, p),
    lambda a, p: P.Rotating(a, about_edge=p),
    lambda a, p: P.Wiggle(a, scale_about_point=p),
    lambda a, p: P.FadeToColor(a, p),
])
def test_deferred_animations_keep_their_recorded_arguments(make):
    def build(mutate):
        s = P.Scene(fps=10)
        a, p = P.Dot(), np.array([1., 0., 0.])
        s.add(a)
        s.play(make(a, p))
        if mutate:
            p[0] = 0.
        return s.to_wire()

    assert build(True) == build(False)


@pytest.mark.parametrize("container", [lambda v: array("d", v), type("Vector", (list,), {})])
@pytest.mark.parametrize("kind", ["shift", "color"])
def test_a_deferred_call_owns_mutable_sequences(pld_ir, kind, container):
    s = P.Scene(fps=10)
    old, new = P.Dot(), P.Dot(key="new")
    row = P.VGroup(old)
    s.add(row)
    s.play(P.ReplacementTransform(old, new))
    vector = container([1., 0., 0.])
    s.play(row.animate.shift(vector) if kind == "shift" else P.FadeToColor(row, vector))
    vector[0] = 0.
    s.wait(.1)
    ev = Evaluated(pld_ir.exe, s, pld_ir.tmp)
    value = center(ev, "new") if kind == "shift" else ev.prop("new", "fill_color", -1)
    np.testing.assert_allclose(value, [1, 0, 0], atol=1e-12)
