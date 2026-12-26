"""`P.View(given=)` (C7): the same things with another value of a tracker."""

import copy
import json
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.avoidance import avoid

from .test_inset import composition, views


def seen(pld_ir, scene) -> list:
    """The scene, and for each of its views the frames of what that sees, by the nodes' keys."""
    whole = Evaluated(pld_ir.exe, scene, pld_ir.tmp)
    out = [whole]
    for i, n in enumerate(whole.nodes):
        if n["kind"]["type"] == "Footage" and "view" in n["kind"]["value"]:
            said = subprocess.run([pld_ir.exe, "evaluate", str(whole.package), "--view", str(i)], capture_output=True, text=True)
            assert said.returncode == 0, said.stderr
            one = copy.copy(whole)
            one.frames = [json.loads(line)["nodes"] for line in said.stdout.splitlines()]
            out.append(one)
    return out


def middle(of, key, frame):
    points = of.points(key, frame)
    return (points.min(0) + points.max(0))[:2] / 2


def test_whatever_follows_it_goes_by_what_the_view_gives(pld_ir):
    s = P.Scene(fps=60)
    t, other = P.ValueTracker(1), P.ValueTracker(3)
    dot = P.Dot((t.value, other.value, 0), key="dot")
    s.add(dot, P.View(given={t: 2 * t.value + other.value}, width=5), P.View(given={t: 4, other: t.value}, width=5))
    s.play(t.animate(run_time=1, rate_func=P.linear).set_value(2), other.animate(run_time=1, rate_func=P.linear).set_value(5))
    s.play(t.animate(run_time=1, rate_func=P.linear).increment_value(1))  # goes on from its own value
    comp = composition(s)
    one, two = (v for _, v in views(comp))
    assert one.GivenLength() == 1 and one.Given(0).Value().OutputsLength() == 2 and two.GivenLength() == 2
    own, one, two = seen(pld_ir, s)
    for f, a, b in ((0, 1, 3), (30, 1.5, 4), (90, 2.5, 5), (120, 3, 5)):
        assert np.allclose(middle(own, "dot", f), (a, b), atol=1e-5)
        assert np.allclose(middle(one, "dot", f), (2 * a + b, b), atol=1e-5)
        assert np.allclose(middle(two, "dot", f), (4, a), atol=1e-5)


def test_what_is_worked_out_in_steps_is_so_for_its_value(pld_ir):
    """A morph into a thing whose size a tracker says is made once more for the view, and the scene's stays."""
    s = P.Scene(fps=60)
    t = P.ValueTracker(1)
    ring = P.Circle(1, key="ring")
    wide = P.ParametricFunction(lambda u: (t.value * P.expr.cos(u), P.expr.sin(u), 0), t_range=(0, 6.2))
    s.add(ring, P.View(given={t: 3}, width=5))
    s.play(P.Transform(ring, wide, run_time=1, rate_func=P.linear))
    own, one = seen(pld_ir, s)
    given = json.loads(subprocess.run([pld_ir.exe, "dump", str(own.package)], capture_output=True, text=True, check=True).stdout)["baked"]
    assert len(given["given"]) == 1 and given["given"][0]["outlines"] and given["given"][0]["outlines"] != given["outlines"]


def refused(pld_ir, scene, why):
    with pytest.raises(AssertionError, match="VIEW_UNSUPPORTED.*" + why):
        Evaluated(pld_ir.exe, scene, pld_ir.tmp)


def test_a_value_told_by_what_follows_another_that_is_given(pld_ir):
    """`after` has one value in a picture, the view's; what is given is told by the scene's."""

    def scene(given):
        s = P.Scene(fps=60)
        a, b, c, free = P.ValueTracker(1), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(5)
        b.set_value(a.value + 1)
        c.set_value(b.value + 1)
        s.add(P.Dot((c.value, 0, 0), key="dot"), P.View(given=given(a, c, free), width=5))
        s.wait(0.1)
        return s

    refused(pld_ir, scene(lambda a, c, free: {a: 10, c: 2 * c.value}), "tell it by the trackers themselves")
    _, one = seen(pld_ir, scene(lambda a, c, free: {c: 2 * c.value + free.value + a.value}))
    assert np.allclose(middle(one, "dot", 0), (12, 0), atol=1e-5)


def test_a_place_that_was_chosen_clear_of_what_moves(pld_ir):
    def scene(without, through=False):
        s = P.Scene(fps=60)
        t = P.ValueTracker(1)
        dot, word = P.Dot((t.value, 0, 0)), P.Square(0.4)
        avoid(word, dot, candidates=[(1, 0), (3, 0)], clearance=0.1)
        if through:  # by way of a view that shows them
            small = P.View(only=[dot, word], width=3)
            s.add(dot, word, small, P.View(only=[small], given={t: 3}, width=5))
        else:
            s.add(dot, word, P.View(given={t: 3}, width=5, **({"exclude": word} if without else {})))
        s.wait(0.1)
        return s

    refused(pld_ir, scene(False), "place it by hand")
    refused(pld_ir, scene(False, through=True), "place it by hand")
    with pytest.raises(AssertionError, match="placed by the layout stage"):  # which this tool lacks: the view is no reason
        seen(pld_ir, scene(True))


def test_a_view_in_it_shows_what_is_there(pld_ir):
    """Its things have the value that the view round it gives, and what it gives itself is told by that."""
    def scene(inner):
        s = P.Scene(fps=60)
        t = P.ValueTracker(1)
        dot, still = P.Dot((t.value, 0, 0), key="dot"), P.Square(0.4)
        small = P.View(only=[dot, still], width=3, given=inner and {t: inner(t)})
        s.add(dot, still, small, P.View(given={t: 3}, width=5))
        s.wait(0.1)
        return s

    for inner, at in ((None, 3), (lambda t: 2, 2), (lambda t: 2 * t.value, 6)):
        s = scene(inner)
        whole = Evaluated(pld_ir.exe, s, pld_ir.tmp)
        two = [str(i) for i, n in enumerate(whole.nodes) if n["kind"]["type"] == "Footage"]
        big = next(v for v, w in zip(two, (n for n in whole.nodes if n["kind"]["type"] == "Footage")) if "sees" not in w["kind"]["value"]["view"])
        small = next(v for v in two if v != big)
        said = subprocess.run([pld_ir.exe, "evaluate", str(whole.package), "--view", big, "--view", small], capture_output=True, text=True)
        assert said.returncode == 0, said.stderr
        one = copy.copy(whole)
        one.frames = [json.loads(line)["nodes"] for line in said.stdout.splitlines()]
        assert np.allclose(middle(one, "dot", 0), (at, 0), atol=1e-5)


def test_a_given_value_that_needs_no_other(pld_ir):
    """`c` follows `a` in the scene, and in the view it is told by a number."""
    s = P.Scene(fps=60)
    a, c = P.ValueTracker(1), P.ValueTracker(0)
    c.set_value(a.value + 1)
    s.add(P.Dot((c.value, a.value, 0), key="dot"), P.View(given={a: 3, c: 5}, width=5))
    s.wait(0.1)
    assert np.allclose(middle(seen(pld_ir, s)[1], "dot", 0), (5, 3), atol=1e-5)


def test_a_tracker_with_moments_of_its_own(pld_ir):
    """What a view is told by it is told by it as the scene has it, on the frames that it is shown on."""
    s = P.Scene(fps=60)
    t = P.ValueTracker(0)
    dot = P.Dot((t.value, 0, 0), key="dot")
    s.add(dot, P.View(given={t: 10 + t.value}, width=5))
    s.play(t.animate(run_time=1, rate_func=P.linear).set_value(6))
    t.node.shown_frame = lambda k: 10 * P.expr.floor(k / 10)
    own, one = seen(pld_ir, s)
    for f in (0, 7, 15, 33):
        assert np.allclose(middle(one, "dot", f), middle(own, "dot", f) + (10, 0), atol=1e-5), f


def test_a_value_that_would_follow_itself(pld_ir):
    s = P.Scene(fps=60)
    t, after = P.ValueTracker(1), P.ValueTracker(0)
    after.set_value(t.value + 1)
    s.add(P.Dot((after.value, 0, 0)), P.View(given={t: after.value}, width=5))
    with pytest.raises(AssertionError, match="VIEW_UNSUPPORTED"):
        Evaluated(pld_ir.exe, s, pld_ir.tmp)


def test_what_it_is_refused_for():
    t = P.ValueTracker(1)
    with pytest.raises(TypeError, match="given="):
        P.View(given={3: t})
    with pytest.raises(TypeError, match="given="):
        P.View(given={})
    with pytest.raises(NotImplementedError, match="by a number"):
        P.View(given={t: 2 * t.value}, time=3)
    with pytest.raises(NotImplementedError, match="given="):
        P.View(given={t: 2}).project(P.Dot())
    s = P.Scene()
    dot = P.Dot((t.value, 0, 0))
    s.add(dot, P.View(given={t: 3}), P.Dot((0, t.base, 0)))
    with pytest.raises(DiagnosticError, match="its `base`"):
        s.to_wire()
