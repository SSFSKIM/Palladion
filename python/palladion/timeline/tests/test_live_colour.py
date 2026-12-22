"""A colour that follows a value: `interpolate_color(a, b, x.value)` or `expr.where(..., a, b)` in every
colour setter, evaluated by the engine at each frame; refused by name where nothing would draw it."""

from __future__ import annotations

import json
import subprocess

import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError

from .test_stroke_joins import f32

RED, BLUE, GREEN = P.PURE_RED, P.PURE_BLUE, P.PURE_GREEN


def _colours(pld_ir, scene, frames=(0, 5, 9)) -> list:
    """The first draw's red, green and blue at each frame."""
    r = pld_ir.build(scene)
    assert r.returncode == 0, r.stderr
    out = []
    for frame in frames:
        r = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / "scene.pldn"), "--frame", str(frame)],
                           capture_output=True, text=True, check=True)
        c = json.loads(r.stdout)["overlay"]["steps"][0]["draws"][0]["paint"]["value"]["color"]
        out.append(tuple(round(f32(c[k]), 2) for k in "xyz"))
    return out


def _scene(put):
    s, t = P.Scene(fps=10), P.ValueTracker(0)
    s.add(t)
    put(s, t)
    s.play(t.animate(rate_func=P.linear).set_value(1))
    return s


def _mix(t):
    return P.interpolate_color(RED, BLUE, t.value)


@pytest.mark.parametrize("make", [
    lambda t: P.Square(fill_opacity=1).set_color(_mix(t)),
    lambda t: P.Square(fill_opacity=1, color=_mix(t)),
    lambda t: P.Line().set_stroke(RED.interpolate(BLUE, t.value)),
    lambda t: P.VGroup(P.Square(), P.Dot()).set_color(_mix(t)),
    lambda t: P.Circle().match_color(P.Square().set_color(_mix(t))),
    lambda t: P.Square().set_color(_mix(t)).copy(),
    lambda t: P.Square().set_color((1 - t.value, 0, t.value)),
], ids=["set", "made with", "a stroke", "a group", "matched", "copied", "three numbers"])
def test_a_colour_follows_a_value(make, pld_ir):
    assert _colours(pld_ir, _scene(lambda s, t: s.add(make(t)))) == [(1, 0, 0), (.5, 0, .5), (.1, 0, .9)]


def test_a_colour_chosen_by_a_condition(pld_ir):
    dot = lambda t: P.Dot(color=X.where(t.value > .5, "#00FF00", RED))  # noqa: E731
    assert _colours(pld_ir, _scene(lambda s, t: s.add(dot(t)))) == [(1, 0, 0), (1, 0, 0), (0, 1, 0)]


def test_an_animation_goes_on_from_a_colour_that_follows_a_value(pld_ir):
    s, t = P.Scene(fps=10), P.ValueTracker(0)
    m = P.Square(fill_opacity=1).set_color(_mix(t))
    s.add(t, m)
    s.play(t.animate(rate_func=P.linear).set_value(1))
    s.play(m.animate(rate_func=P.linear).set_color(GREEN))
    assert _colours(pld_ir, s, (0, 10, 15)) == [(1, 0, 0), (0, 0, 1), (0, .5, .5)]


def test_what_a_live_colour_cannot_do_is_refused_by_name():
    t = P.ValueTracker(0)
    square = P.Square().set_color(_mix(t))
    with pytest.raises(DiagnosticError, match=r"a colour that follows a value has no \.to_hex.*interpolate_color"):
        square.get_color().to_hex()
    with pytest.raises(NotImplementedError, match="lit surface does not follow a value"):
        P.ParametricSurface(lambda u, v: (u, v, 0)).set_color(_mix(t))
    with pytest.raises(AttributeError, match="no attribute 'nonsense'"):
        square.get_color().nonsense


def test_a_live_colour_on_the_node_of_a_number_is_refused_and_on_the_number_reaches_its_glyphs():
    def number(put):
        s, t = P.Scene(fps=10), P.ValueTracker(0)
        n = P.DecimalNumber(t.value)
        put(n, _mix(t))
        s.add(t, n)
        s.play(t.animate.set_value(1))
        s.to_wire()
        return n

    with pytest.raises(ValueError, match=r"DecimalNumber: its node's fill_color follows a value, but the node draws "
                                         r"nothing.*`mob\.set_color\(\.\.\.\)`"):
        number(lambda n, c: setattr(n.node, "fill_color", c))
    n = number(lambda n, c: n.set_color(c))
    assert all(isinstance(g.node.base("fill_color")[0], X.Expr) for g in n._glyphs)
