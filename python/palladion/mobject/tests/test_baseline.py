"""`next_to(..., align="baseline")`: words on one line, whatever letters are in them."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
ON_LINE = dict(align="baseline")


def foot(mob) -> float:
    """The bottom of its ink: of an "n" or an "x", the line it stands on, a letter's roundness aside."""
    return float(mob.get_bottom()[1])


def as_one_text(gap):
    """An "n" where a single text "gapn" has it, the "gap" of it where `gap` is."""
    one = P.Text("gapn")
    one.shift(gap[0].get_center() - one[0].get_center())
    return one[3]


def test_a_word_stands_where_one_text_would_set_it():
    gap = P.Text("gap").shift(2 * P.UP + P.LEFT)
    right, left = P.Text("n").next_to(gap, P.RIGHT, buff=.4, **ON_LINE), P.Text("n").next_to(gap, P.LEFT, **ON_LINE)
    assert np.isclose(foot(right), foot(as_one_text(gap)), atol=1e-6) and np.isclose(foot(left), foot(right))
    assert np.isclose(right.get_left()[0] - gap.get_right()[0], .4)
    assert abs(foot(P.Text("n").next_to(gap, P.RIGHT)) - foot(right)) > .05  # not so by their middles


@pytest.mark.parametrize("words", [
    lambda: P.MathTex(r"\frac{a}{b}", "=", "n")[2], lambda: P.MathTex(r"\frac{a}{b}=n"), lambda: P.DecimalNumber(-7.25),
    lambda: P.DecimalNumber(P.ValueTracker(3).value, value_range=(0, 90)), lambda: P.VGroup(P.Square(), P.Text("gap")),
    lambda: P.Readout("gap ", P.DecimalNumber(P.ValueTracker(3).value, value_range=(0, 9)), " m"),
    lambda: P.Flex(P.Text("gap"), P.Text("n"), align="baseline"), lambda: P.Text("gap\nn"), lambda: P.Text("gap").scale(1.7),
])
def test_all_that_holds_words_has_their_line(words):
    other = words().shift(P.UP)
    a, b = P.Text("n").next_to(other, P.RIGHT, **ON_LINE), P.Text("gap").next_to(other, P.LEFT, **ON_LINE)
    assert np.isclose(foot(a), foot(as_one_text(b)), atol=1e-6)
    back = words().next_to(a, P.RIGHT, **ON_LINE)
    assert np.isclose(foot(P.Text("n").next_to(back, P.RIGHT, **ON_LINE)), foot(a), atol=1e-6)


def test_a_row_and_a_legend_stand_on_lines():
    row = P.VGroup(P.Text("up"), P.Text("gap"), P.Text("n")).arrange(P.RIGHT, buff=.2, **ON_LINE)
    assert np.isclose(foot(row[2]), foot(as_one_text(row[1])), atol=1e-6)
    a, b = (P.VGroup(P.Dot(), P.Text(w)).arrange(P.RIGHT, **ON_LINE) for w in ("gap", "n"))
    dot = [m[0].get_center()[1] - foot(P.Text("n").next_to(m[1], P.RIGHT, **ON_LINE)) for m in (a, b)]
    assert np.isclose(*dot) and .1 < dot[0] < foot(P.Text("x")) + P.Text("x").height * 1.6  # among the small letters


def test_it_holds_in_motion_and_after_a_play(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    gap, along, comes = P.Text("gap", key="gap"), P.Text("n", key="along"), P.Text("in", key="comes").shift(2 * P.DOWN)
    s.add(gap, comes, along.always.next_to(gap, P.RIGHT, **ON_LINE))
    s.play(gap.animate.shift(P.UP).scale(2))
    after = P.Text("on", key="after").next_to(gap, P.LEFT, **ON_LINE)
    s.play(P.FadeIn(after), comes.animate.scale(1.5).next_to(gap, P.RIGHT, buff=2, **ON_LINE))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)

    def line(key, f):  # a text has its first line at height 0 of its own coordinates
        return float.fromhex(ev.node(key, f)["world"][13])

    for f in (0, 4, 7, 10, 15, 20):
        assert np.isclose(line("along", f), line("gap", f), atol=1e-6)
    assert np.isclose(line("after", 20), line("gap", 20), atol=1e-6)
    assert np.isclose(line("comes", 20), line("gap", 20), atol=1e-6) and line("comes", 11) < line("gap", 11) - .5


def test_it_is_said_what_has_no_line():
    n = P.Text("n")
    for call, said in ((lambda: n.next_to(P.Text("a"), P.UP, **ON_LINE), "to the left or the right of"),
                       (lambda: n.next_to((0, 0, 0), P.RIGHT, **ON_LINE), "give it that object"),
                       (lambda: n.next_to(P.Text("a"), P.RIGHT, aligned_edge=P.DOWN, **ON_LINE), "no `aligned_edge`"),
                       (lambda: n.next_to(P.Text("a"), P.RIGHT, align="bottom"), "aligned_edge=P.UP"),
                       (lambda: P.Dot().next_to(P.Dot(), P.RIGHT, **ON_LINE), "holds words that stand on a line")):
        with pytest.raises(ValueError, match=said):
            call()


def test_an_updater_keeps_the_line(tmp_path, pld_ir):  # noqa: F811
    s, gap, n = P.Scene(fps=10), P.Text("gap", key="gap"), P.Text("n", key="n")
    n.add_updater(lambda m: m.next_to(gap, P.RIGHT, align="baseline"))
    s.add(gap, n)
    s.play(gap.animate.shift(P.UP).scale(2))
    s.wait(.1)
    ev = _run(s, tmp_path, pld_ir)
    for f in (1, 4, 10):  # an updater first runs in the first play
        assert np.isclose(*(float.fromhex(ev.node(k, f)["world"][13]) for k in ("n", "gap")), atol=1e-6)


def test_a_row_of_words_and_drawings_beside_each_other(release):
    square, line = P.Square(.3), P.Line(P.ORIGIN, .5 * P.RIGHT)
    P.VGroup(square, line, P.Text("gap"), P.Dot(), P.Dot(), P.Text("up")).arrange(P.RIGHT, align="baseline")
    assert square.get_center()[1] == pytest.approx(line.get_center()[1])
    with pytest.raises(ValueError, match="holds words"):
        P.VGroup(P.Square(), P.Dot()).arrange(P.RIGHT, align="baseline")
