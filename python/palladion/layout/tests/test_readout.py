"""`P.Readout`: words and numbers that change, on one line that stands still."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import ink, measured, name, read  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def number(value, low, high, **more):
    return P.DecimalNumber(value, **{"num_decimal_places": 1, "value_range": (low, high), "font_size": 36, **more})


def test_the_parts_stand_on_one_baseline_in_their_order_with_the_spaces_written():
    v = P.ValueTracker(3.)
    line = P.Readout("ab ", number(v.value, 0, 100), "cd", P.Integer(12, font_size=36), P.MathTex("x", font_size=36))
    boxes = [read(m) for m in line]
    for i in (0, 2, 3, 4):  # none of these letters goes under the baseline
        assert boxes[i][1] == pytest.approx(boxes[0][1], abs=.012), i
    gaps = [b[0] - a[2] for a, b in zip(boxes, boxes[1:])]
    assert gaps[0] > 3 * gaps[2] > 0  # "ab " and then "cd" against 12
    assert gaps[1] > 2 * boxes[1][2] / 100 and gaps[3] == pytest.approx(gaps[0], abs=.02)
    cap, digit = P.Text("H", font_size=line[0]._font_size).height, P.MathTex("1", font_size=36).height
    assert cap == pytest.approx(digit, rel=.06)  # the words are as large as the number
    assert boxes[2][0] - boxes[1][0] >= P.DecimalNumber(100., num_decimal_places=1, font_size=36).width


def test_what_it_is_placed_by_does_not_change_with_the_value(pld_ir, tmp_path):  # noqa: F811
    """Beside something that turns, by a rule: the words stay where they are and the number keeps
    its left edge, while it follows what the square draws, whose width is no number at the start."""
    def run(rule):
        square = P.Square(key="square")
        side = P.np.linalg.norm(square.live.get_corner(P.UR) - square.live.get_corner(P.DL))
        n = number(side, 0, 9)
        line = P.Readout("side ", n, " cm")
        rule(line, square)
        for part, key in ((line[0], "words"), (line[2], "unit")):
            part.node.key = key
        name(n)
        s = P.Scene(fps=10)
        s.add(square, line)
        s.play(square.animate(rate_func=P.linear).rotate(P.PI / 4))
        ev = _run(s, tmp_path, pld_ir)
        at = [[float.fromhex(v) for v in ev.node(key, f)["world"][12:14]] for f in range(11) for key in ("words", "unit")]
        return np.array(at).reshape(11, 4), np.array([ink(ev, n, f) for f in range(11)]), line

    at, _, line = run(lambda line, square: P.Area(-6, -3, 0, -2).place(line, align=P.LEFT))
    assert np.ptp(at, axis=0).max() < 1e-9 and read(line)[0] == pytest.approx(-6)
    at, digits, line = run(lambda line, square: line.always.next_to(square, P.DOWN, buff=.3))
    assert np.ptp(at[:, [0, 2]], axis=0).max() < 1e-6  # it follows the square's bottom, not its own digits
    assert np.ptp(digits[:, 0]) < .03 and np.ptp(digits[:, 2]) > np.ptp(digits[:, 0])


def test_the_words_after_a_number_move_only_with_the_count_of_its_digits(pld_ir, tmp_path):  # noqa: F811
    v = P.ValueTracker(-10.)
    n = number(v.value, -100, 2000)
    line = P.Readout("total ", n, " euros", ", ", number(v.value * 2, -200, 4000))
    before, room = read(line[0]), read(line)
    line[2].node.key = "euros"
    name(n)
    s = P.Scene(fps=60)
    s.add(v, line)
    s.play(v.animate(rate_func=P.linear, run_time=2).set_value(2000))
    ev, seen, ends = _run(s, tmp_path, pld_ir), {}, []
    for f in range(121):
        value = -10 + 2010 * f / 120
        at, box = float.fromhex(ev.node("euros", f)["world"][12]), ink(ev, n, f)
        seen.setdefault((len(f"{abs(round(value, 1)):,.1f}"), round(value, 1) < 0), set()).add(round(at, 6))
        ends.append(at - box[2])
        assert box[0] > before[2]
    assert all(len(places) == 1 for places in seen.values()) and len(seen) >= 4
    assert max(ends) - min(ends) < .1 and read(line) == pytest.approx(room)


def test_it_moves_and_scales_as_one_object():
    v = P.ValueTracker(3.)
    line = P.Readout("speed ", number(v.value, 0, 100), " m/s")
    line.scale(.5).to_edge(P.DOWN)
    width = line.width
    assert line.get_bottom()[1] == pytest.approx(-3.5)
    assert P.SurroundingRectangle(line, buff=0).width == pytest.approx(width)
    s = P.Scene(fps=30)
    s.add(v, line)
    s.play(line.animate.shift(P.UP), v.animate.set_value(88.))
    s.play(P.FadeOut(line))
    s.to_wire()


@pytest.mark.parametrize("parts, said", [
    (lambda v: ("a", P.DecimalNumber(v)), "says how far it goes"),
    (lambda v: ("a", v), r"P.DecimalNumber\(value, value_range="),
    (lambda v: ("a", 3), r"P.Integer"),
    (lambda v: (), "needs its parts"),
    (lambda v: ("a", P.Text("b").rotate(.3)), "turn the readout"),
])
def test_what_is_no_part_of_a_line_is_refused(parts, said):
    with pytest.raises((TypeError, ValueError), match=said):
        P.Readout(*parts(P.ValueTracker(1.).value))


def test_a_group_that_follows_what_is_drawn_is_told_of_the_readout():
    square = P.Square()
    n = P.DecimalNumber(square.live.get_width(), value_range=(0, 9))
    with pytest.raises(ValueError, match=r"P.Readout\("):
        P.Area(-6, -3, 0, 3).place(P.VGroup(P.Text("side"), n).arrange(P.RIGHT))
