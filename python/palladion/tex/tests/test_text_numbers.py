"""Numbers in a text's face (`DecimalNumber(font=...)`, `mob_class=Text`). What a `Text` of the same
characters draws is the oracle: both are set in one face, whose figures have one width."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.mobject.frame import frame_of
from palladion.plot.regions import at_base
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
FACES = [dict(font="Noto Serif"), dict(font="Noto Serif", weight=P.BOLD), dict(font="Palladion Text", slant=P.ITALIC)]


def written(v: float, places: int, unit: str, face: dict) -> str:
    return f"{v:,.{places}f}{unit}".replace("-", "–" if face["font"] == "Noto Serif" else "−")


def box(mob) -> list[float]:
    return [mob.get_left()[0], mob.get_right()[0], mob.get_bottom()[1], mob.get_top()[1]]


@pytest.mark.parametrize("face", FACES)
def test_a_constant_number_is_the_text_of_its_characters(face):
    n = P.DecimalNumber(-1234.5, unit=" °C", font_size=36, color=P.RED, **face)
    t = P.Text(written(-1234.5, 2, " °C", face), font_size=36, **face)
    assert box(n) == pytest.approx(box(t), abs=1e-6)
    assert n.get_color() == P.Color(P.RED) and len(n) == 10 and n.unit_sign is n[-1]
    assert P.DecimalNumber(2, mob_class=P.Text).node.style == P.Text("2").node.style


@pytest.mark.parametrize("face", FACES)
def test_a_changing_number_shows_at_each_value_what_a_text_of_it_does(face):
    rng, v = random.Random(5), P.ValueTracker(0.5)
    n = P.DecimalNumber(v.value, num_decimal_places=1, unit=" °C", value_range=(-2000, 2000), **face)
    line = n._line_base()
    for value in [0.5, *(round(rng.choice((9, 99, 999, 1999)) * rng.uniform(-1, 1), 1) for _ in range(40))]:
        v.set_value(value)
        l, r, b, t = (float(at_base(c, "a number")) for c in n._follow.layout.box)
        said = P.Text(written(value, 1, " °C", face), **face)
        x0, y0, x1, y1 = said.ink_box()
        assert (r - l, b - line, t - line) == pytest.approx((x1 - x0, y0, y1), abs=2e-3), value


def test_its_digits_stand_still_and_it_starts_where_the_constant_stands():
    v = P.ValueTracker(88.8)
    n = P.DecimalNumber(v.value, num_decimal_places=1, value_range=(0, 100), font="Noto Serif")
    assert box(n) == pytest.approx(box(P.DecimalNumber(88.8, num_decimal_places=1, font="Noto Serif")), abs=1e-6)
    spans = []
    for value in (88.8, 11.1, 70.4):
        v.set_value(value)
        spans.append([float(at_base(c, "a number")) for c in n._follow.layout.span])
    assert np.ptp(spans, axis=0) == pytest.approx([0, 0], abs=1e-9)


@pytest.mark.parametrize("edge, side", [(P.LEFT, 0), (P.RIGHT, 1)])
def test_a_new_value_keeps_the_edge_and_the_line_it_stands_on(edge, side):
    n = P.DecimalNumber(1.5, font="Noto Serif", edge_to_fix=edge).scale(2).shift(P.UP)
    at, line = box(n)[side], n._digits_bottom()
    n.set_value(-360.25)
    assert box(n)[side] == pytest.approx(at, abs=1e-6) and n._digits_bottom() == pytest.approx(line, abs=1e-9)
    assert n.font_size == pytest.approx(96, rel=1e-6)
    s = P.Scene(fps=10)
    s.add(n)
    s.play(P.ChangeDecimalToValue(n, 20))
    s.to_wire()


def test_a_value_past_its_range_and_a_place_that_moves_leave_it_where_it_stands():
    v = P.ValueTracker(5.)
    n = P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 9), font="Noto Serif").shift(P.UP)
    left, line = box(n)[0], n._line_base()
    n.set_value(12345)
    assert box(n)[0] == pytest.approx(left, abs=.03) and n._line_base() == pytest.approx(line, abs=1e-9)
    assert n.width == pytest.approx(P.Text("12,345").width, abs=2e-3)
    dot = P.Dot(P.UP)
    middle = P.DecimalNumber(dot.live.get_x(), font="Noto Serif")  # no value is known as it is made
    assert middle._follow.anchor == (0.0, pytest.approx(-P.Text("0").height / 2 + .01, abs=.02))


@pytest.mark.parametrize("edge, side", [(P.LEFT, 0), (P.RIGHT, 1)])
def test_a_constant_that_comes_to_follow_a_value_keeps_its_edge(edge, side):
    s, dot = P.Scene(fps=10), P.Dot(3 * P.RIGHT)
    for value, known in ((P.ValueTracker(88.).value, True), (100 * dot.live.get_x(), False)):
        n = P.DecimalNumber(1.5, font="Noto Serif", edge_to_fix=edge)
        at, line = box(n)[side], n._digits_bottom()
        n.set_value(value)
        assert n._line_base() == pytest.approx(line, abs=1e-9)
        if known:
            assert box(n)[side] == pytest.approx(at, abs=1e-6)
        s.add(dot, n)
    s.to_wire()


def test_in_a_line_of_words_it_is_as_large_as_they_are_and_of_one_face():
    line = P.Readout("Day ", P.Integer(12, mob_class=P.Text, font_size=36), " of 30")
    said = P.Text("Day 12 of 30", font_size=36)
    assert line.height == pytest.approx(said.height, abs=1e-6) and line.width == pytest.approx(said.width, rel=.03)
    v = P.ValueTracker(3.)
    n = P.DecimalNumber(v.value, value_range=(-9, 99), mob_class=P.Text)
    words = P.Readout("at ", n, " °C")[0]
    assert frame_of(n).t[1] + n._line_base() == pytest.approx(frame_of(words).t[1], abs=1e-6), "on one line"


def test_a_container_never_breaks_one_into_lines():
    """A text's letters stand on the lines its container's width gives it; a number stays on one."""
    v = P.ValueTracker(3.)
    still, moves = (P.DecimalNumber(x, unit=" kg of flour", value_range=(0, 99), font="Noto Serif") for x in (1.5, v.value))
    alone = still.width, still.height
    column = P.Flex(still, moves, direction="column", width=2, gap=.2)
    s = P.Scene(fps=10)
    s.add(column)
    assert (still.width, still.height) == pytest.approx(alone, abs=1e-4)
    assert column.height > 2 * alone[1] and column.width == pytest.approx(2)
    s.play(column.animate.layout(width=3))
    s.to_wire()


def test_in_an_area_a_table_and_beside_what_moves():
    v = P.ValueTracker(3.)

    def number(**more):
        return P.DecimalNumber(v.value, value_range=(-20, 200), font="Noto Serif", **more)

    s, page, dot = P.Scene(fps=10), P.Grid(width=12, height=6, areas=["a b"]), P.Dot()
    a, b = number(), number(include_background_rectangle=True).next_to(dot, P.UP)
    page.area("a").place(a)
    table = P.Table([[number(), "x"], ["y", number()]],
                    element_to_mobject=lambda x: x if isinstance(x, P.Mobject) else P.Text(x))
    s.add(a, b, page.area("b").place(table), dot, number().always.next_to(dot, P.DOWN),
          P.DecimalNumber(dot.live.get_x(), font="Noto Serif"))
    s.play(v.animate.set_value(150), dot.animate.shift(P.RIGHT))
    s.play(P.FadeOut(a))
    s.to_wire()


def test_what_is_not_a_text_is_refused_by_name():
    for unit in (r"\%", r"^\circ", "m^2"):
        with pytest.raises(ValueError, match=r"its unit is words in that face.*not TeX"):
            P.DecimalNumber(1, unit=unit, font="Noto Serif")
    assert P.DecimalNumber(5, unit=" $", font="Noto Serif").width > P.DecimalNumber(5, font="Noto Serif").width
    with pytest.raises(ValueError, match='no bundled font family "Noto Sans"'):
        P.DecimalNumber(1, font="Noto Sans")
    with pytest.raises(NotImplementedError, match="or a text's with mob_class=Text"):
        P.DecimalNumber(1, mob_class=P.Tex)
