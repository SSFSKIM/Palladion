"""Reads after plays agree with the package at the same cut."""

import os
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import plain_reads

from .read_programs import program, run


@pytest.fixture(autouse=True)
def _reads_let_go():
    yield
    plain_reads.HOOK[0] = None


def _same(pld_ir, scene, objects, reads):
    scene.wait(.1)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        ev = Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    for key, got in reads.items():
        if got is None:
            continue
        pts = ev.points(key, -1)
        want = (pts.min(0) + pts.max(0)) / 2
        np.testing.assert_allclose(got, want, atol=1e-9, err_msg=key)


def _center(x):
    try:
        return x.get_center()
    except DiagnosticError as e:
        assert e.code == "PLAY_READ_UNKNOWN"


@pytest.mark.parametrize("case", ["branch end", "instant before common start", "same-frame reader", "flex slot",
                                  "parallel hold", "group hold"])
def test_reads_are_the_values_the_play_leaves(pld_ir, case):
    s = P.Scene(fps=10)
    a, b, new = P.Dot(key="a"), P.Dot(P.RIGHT, key="b"), P.Dot(3 * P.RIGHT, key="new")
    objects = {"a": a, "b": b}
    if case == "branch end":
        g = P.LaggedStart(P.Succession(P.Wait(1)), P.Wait(.8), lag_ratio=.5)
        s.add(a, b)
        s.play(g, P.Wait(2).until(g.end), a.animate(run_time=.2).shift(P.UP).at(g.end),
               a.animate(run_time=.2).move_to(P.RIGHT).at(1.6))
    elif case == "instant before common start":
        s.add(a)
        s.play(a.animate(run_time=0).shift(P.RIGHT), a.animate.move_to(P.UP), a.animate.set_fill(P.RED))
    elif case == "same-frame reader":
        s.add(a, b)
        s.play(P.Sequential(a.animate(run_time=0).move_to(b), b.animate(run_time=0).shift(P.UP)))
    elif case == "flex slot":
        row = P.Flex(a, b, gap=.5)
        s.add(row)
        s.play(P.ReplacementTransform(a, new))
        s.play(row.animate.shift(P.UP))
        objects = {"b": b, "new": new}
    else:
        t = P.ValueTracker(1)
        a.move_to((0, t.value, 0))
        s.add(a, t)
        move = a.animate.shift(P.UP)
        if case == "parallel hold":
            s.play(move, a.animate(suspend_mobject_updating=True).set_fill(P.RED))
        else:
            s.play(P.AnimationGroup(move, suspend_mobject_updating=True))
        objects = {"a": a}
    _same(pld_ir, s, objects, {k: _center(x) for k, x in objects.items()})


def test_random_plays_read_what_the_package_draws(pld_ir):
    """The long search is python3 -m palladion.timeline.tests.read_programs --count 20000."""
    total, refused, answered, failures = 0, 0, 0, []
    for seed in range(160):
        doc = program(seed)
        counts, wrong, error = run(doc, pld_ir.exe, pld_ir.tmp, pld_ir.tmp / "blobs")
        total += counts["built"]
        refused += counts["refused"]
        answered += counts["answered"]
        if wrong:
            failures.append((doc, wrong))
    print(f"built {total}; answered {answered}; refused {refused}")
    assert not failures, failures[:3]
    assert total > 60 and answered > 700


def test_a_long_sequence_is_ordered_without_comparing_every_pair(monkeypatch):
    calls = 0
    from palladion.timeline.order import Order

    before = Order.before

    def count(self, a, b):
        nonlocal calls
        calls += 1
        return before(self, a, b)

    monkeypatch.setattr(Order, "before", count)
    tracker = P.ValueTracker()
    s = P.Scene()
    s.add(tracker)
    s.play(P.Sequential(*(tracker.animate(run_time=1 / 60).increment_value(1) for _ in range(800))))
    assert float(tracker.get_value()) == 800
    assert calls <= 1600

