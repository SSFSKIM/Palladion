"""`P.Readout`: words and numbers that change, on one line that stands still."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_item_animations import drawn, films  # noqa: F401
from palladion.layout.tests.test_number_items import ink, measured, name, read  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.tex.tests.test_following_number import drawn as drawn_by

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def number(value, low, high, **more):
    return P.DecimalNumber(value, **{"num_decimal_places": 1, "value_range": (low, high), "font_size": 36, **more})


def test_the_parts_stand_on_one_baseline_in_their_order_with_the_spaces_written():
    line = P.Readout("ab ", P.DecimalNumber(3., num_decimal_places=1, font_size=36), "cd", P.Integer(12, font_size=36), P.MathTex("x", font_size=36))
    boxes = [read(m) for m in line]
    for i in (0, 2, 3, 4):  # none of these letters goes under the baseline
        assert boxes[i][1] == pytest.approx(boxes[0][1], abs=.012), i
    gaps = [b[0] - a[2] for a, b in zip(boxes, boxes[1:])]
    assert gaps[0] > 3 * gaps[2] > 0  # "ab " and then "cd" against 12
    assert gaps[1] == pytest.approx(gaps[2], abs=.02) and gaps[3] == pytest.approx(gaps[0], abs=.02)
    cap, digit = P.Text("H", font_size=line[0]._font_size).height, P.MathTex("1", font_size=36).height
    assert cap == pytest.approx(digit, rel=.06)  # the words are as large as the number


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


@pytest.mark.parametrize("more, advance", [({"mob_class": P.MathTex}, .5), ({}, .559)], ids=["equation", "words"])
def test_nothing_in_the_line_moves_but_with_the_count_of_the_digits(more, advance, films):  # noqa: F811
    """While a number counts, each digit stands in the middle of its slot, and what follows at one distance."""
    v = P.ValueTracker(-10.)
    line = P.Readout("total ", number(v.value, -100, 2000, **more), " euros", ", ", number(v.value * 2, -200, 4000, **more))
    before, room = read(line[0]), read(line)
    s = P.Scene(fps=60)
    s.add(v, line)
    s.play(v.animate(rate_func=P.linear, run_time=2).set_value(2000))
    film, stood, gaps, em = films.of(s), {}, [], line[1].node.style.font_size
    for f in range(120):
        shown = f"{round(-10 + 2010 * f / 120, 1):,.1f}"
        boxes = drawn(film, f)[:, :4]
        glyphs = boxes[boxes[:, 0].argsort()][1:2 + len(shown)]  # after "total", to "euros"
        middles = (glyphs[:-1, 0] + glyphs[:-1, 2]) / 2
        assert glyphs[0, 0] > before[2]
        for i, x in enumerate([*middles, glyphs[-1, 0]]):
            stood.setdefault((len(shown), shown[0] == "-", i), []).append(x)
        gaps.append(glyphs[-1, 0] - middles[-1])
        apart = [b - a for a, b, two in zip(middles, middles[1:], zip(shown, shown[1:])) if "".join(two).isdigit()]
        np.testing.assert_allclose(apart, advance * em, atol=.03 * em)  # the font's advance
    assert len({(count, minus) for count, minus, _ in stood}) >= 4
    assert max(np.ptp(x) for x in stood.values()) < .03 * em and np.ptp(gaps) < .03 * em
    assert read(line) == pytest.approx(room)


@pytest.mark.parametrize("value", [-1111.11, -7.25, 0., 14.71, 120.4, 1111.17, 4488.])
@pytest.mark.parametrize("more", [{}, {"unit": r"\%"}, {"unit": "^\\circ", "num_decimal_places": 0}, {"include_sign": True},
                                  {"num_decimal_places": 2, "show_ellipsis": True}], ids=["plain", "unit", "raised", "sign", "dots"])
def test_a_number_in_a_line_is_set_as_one_equation_would_set_it(value, more):
    """Its glyphs stand to one another as the build sets the same string, with no arrangement of Manim's."""
    v = P.ValueTracker(value)
    n = number(v.value, -5000, 5000, mob_class=P.MathTex, **more)
    P.Readout("is ", n, " so")
    whole = P.DecimalNumber(value, font_size=36, **{"num_decimal_places": 1, **more})
    em, src = whole.node.style.font_size, whole.node.source.encode()
    want = np.array([it.ink[:2] for it in whole._structure.items]) * em
    got = np.array([at for _, *at in drawn_by(n)])
    assert [t for t, *_ in drawn_by(n)] == [src[a:b].decode() for a, b in (it.source for it in whole._structure.items)]
    np.testing.assert_allclose(got - got[0], want - want[0], atol=2e-3 * em)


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


def held(way, line):
    """The line alone, in a group, in a row, or in a group with something larger."""
    if way == "alone":
        return line
    if way == "row":
        return P.VGroup(line, P.Text("tail", font_size=30)).arrange(P.RIGHT)
    return P.VGroup(P.Square(.5), P.VGroup(line, P.Text("under", font_size=30)).arrange(P.DOWN, aligned_edge=P.LEFT)).arrange(P.UP)


@pytest.mark.parametrize("way", ["alone", "row", "nested"])
@pytest.mark.parametrize("edit", [None, "words", "number", "added"])
def test_every_form_of_a_place_lands_alike_and_stands_still(way, edit, pld_ir, tmp_path):  # noqa: F811
    """Its box is one box: placed by the plain form, `.always`, `.animate`, or after a play that
    changed the value, it stands in one place, and what is placed by it does too, at any value."""
    def run(form):
        v = P.ValueTracker(3.)
        line = P.Readout("go ", number(v.value, 0, 100000), " m,", number(-v.value, -100000, 0), " km")
        if edit in ("words", "number"):
            line[0 if edit == "words" else 1].scale(1.6)
        elif edit:
            line.add(P.Dot(line.get_corner(P.UR) + np.array([.3, .4, 0])))
        line[0].node.key = "words"
        mob, s = held(way, line), P.Scene(fps=10)
        s.add(v)
        if form == "plain":
            mob.to_edge(P.RIGHT)
        elif form == "always":
            mob.always.to_edge(P.RIGHT)
        beside = P.Dot(key="always")
        beside.always.next_to(line, P.RIGHT)
        s.add(mob, beside, P.Dot(line.live.get_corner(P.UR), key="live"))
        if form == "plain":
            s.add(P.Dot(key="placed").next_to(line, P.RIGHT))
        if form == "after":
            s.play(v.animate(run_time=.3).set_value(70000.))
        if form in ("animate", "after"):
            s.play(mob.animate(run_time=.3).to_edge(P.RIGHT))
        if form == "after":
            s.play(v.animate(run_time=.3).set_value(3.))
        s.play(v.animate(run_time=1, rate_func=P.linear).set_value(100000.))
        mark = P.Dot((0, 3, 0), key="animate")
        s.play(P.Add(mark))
        s.play(mark.animate(run_time=.2).next_to(line, P.RIGHT))
        ev = _run(s, tmp_path, pld_ir)
        last = len(ev.frames) - 1
        words = np.array([[float.fromhex(q) for q in ev.node("words", f)["world"][12:14]] for f in range(last - 12, last + 1)])
        marks = [np.array([ev.points(k, f)[:, :2].mean(axis=0) for f in range(last - 12, last + 1)]) for k in ("always", "live")]
        for places in (words, *marks):
            assert np.ptp(places, axis=0).max() < 1e-4, form
        for k in ("animate", *(["placed"] if form == "plain" else [])):
            np.testing.assert_allclose(ev.points(k, last)[:, :2].mean(axis=0), marks[0][-1], atol=1e-4, err_msg=k)
        return np.concatenate([words[-1], *(m[-1] for m in marks)])

    plain = run("plain")
    for form in ("always", "animate", "after"):
        np.testing.assert_allclose(run(form), plain, atol=1e-4, err_msg=form)


def test_its_room_is_that_of_the_parts_as_they_are_now():
    def line():
        return P.Readout("a ", number(P.ValueTracker(3.).value, 0, 1000), " m")

    made = np.array(read(line()))
    larger = line()
    larger.add(P.Square(6))
    np.testing.assert_allclose(read(larger), (-3, -3, 3, 3), atol=1e-6)
    words = line()
    words[0].scale(4)
    assert read(words)[0] < made[0] - .1 and read(words)[3] > made[3] + .1
    unit = line()
    unit[2].scale(4)
    assert read(unit)[2] > made[2] + .1
    digits = line()
    digits[1].scale(3)
    assert read(digits)[2] > made[2] + .1


def test_a_live_number_added_to_a_line_that_is_made_is_named():
    line = P.Readout("a ", number(P.ValueTracker(3.).value, 0, 100))
    line.add(number(P.ValueTracker(3.).value, 0, 100))
    with pytest.raises(ValueError, match="give the line all its numbers as it is made"):
        line.get_left()


def test_a_line_with_no_live_number_is_copied_with_its_room():
    line = P.Readout("a ", P.Integer(3), " m")
    twin = line.copy().shift(P.UP)
    np.testing.assert_allclose(np.array(read(twin)) - read(line), (0, 1, 0, 1), atol=1e-6)


@pytest.mark.parametrize("change", [
    lambda line: P.FadeTransform(line, P.Text("other")), lambda line: P.ReplacementTransform(line, P.Text("other")),
    lambda line: P.Rotate(line, .3), lambda line: P.Indicate(line), lambda line: P.FadeOut(line),
    lambda line: line.animate.set_opacity(.5), lambda line: line.animate.set_color(P.RED)])
@pytest.mark.parametrize("enter", [P.FadeIn, P.Write, P.Create])
def test_the_room_draws_nothing_and_holds_up_no_animation(enter, change, pld_ir, tmp_path):  # noqa: F811
    v = P.ValueTracker(3.)  # a number that follows a value is shown by a fade, wherever it stands
    line = P.Readout("a ", number(v.value if enter is P.FadeIn else 3., 0, 1000), " m")
    line._room.node.key = "room"
    s = P.Scene(fps=10)
    s.add(v)
    s.play(enter(line, run_time=.3))
    s.play(change(line), v.animate.set_value(900.))
    ev = _run(s, tmp_path, pld_ir)
    shown = [ev.node("room", f)["visible"] for f in range(len(ev.frames))]
    assert not any(float.fromhex(v) if isinstance(v, str) else v for v in shown)


def test_its_colour_is_that_of_the_numbers_and_equations_that_are_given_none():
    v = P.ValueTracker(3.)
    own, part = number(v.value, 0, 9, color=P.YELLOW), P.MathTex("x", "=", "y")
    part[0].set_color(P.GREEN)
    dot = P.Dot()
    line = P.Readout("a ", number(v.value, 0, 9), P.MathTex("y^2"), P.Integer(3), own, part, dot, color=P.RED)
    assert [m.get_color() for m in line[:4]] == [P.RED] * 4
    assert all(g.get_color() == P.RED for g in line[1].declare_glyphs())
    assert own.get_color() == P.YELLOW and dot.get_color() == P.WHITE
    assert [part[i].get_color() for i in range(3)] == [P.GREEN, P.RED, P.RED]
    assert P.Readout("a ", number(v.value, 0, 9))[1].get_color() == P.WHITE


def em(part) -> float:
    return part.node.style.font_size


@pytest.mark.parametrize("changes", [True, False])
@pytest.mark.parametrize("text", [{}, {"font": "sans-serif", "weight": P.BOLD}, {"slant": P.ITALIC}])
def test_words_numbers_and_units_are_of_one_piece(changes, text):
    """One face and one size, whatever an equation's digits look like."""
    v = P.ValueTracker(41.)
    value = v.value if changes else 41.
    n = P.DecimalNumber(value, num_decimal_places=0, value_range=(0, 99))
    line = P.Readout("41 ", n, "°, 41 ", P.Integer(41), font_size=30, **text)
    first = line[0].node.style
    for part in line:
        got = part.node.style
        assert got.font_size == first.font_size and got.weight == first.weight and got.italic == first.italic
    for number in (line[1], line[3]):
        digits = number if number.value_tracker is None else P.DecimalNumber(41, num_decimal_places=0, font_size=30, **(text or {"mob_class": P.Text}))
        want = P.Text("41", font_size=30, **text)
        assert digits.height == pytest.approx(want.height, abs=1e-3) and digits.width == pytest.approx(want.width, rel=.06)
    boxes = [read(m) for m in line]
    assert all(b[1] == pytest.approx(boxes[1][1], abs=.012) for b in boxes[::2] if b is not boxes[2])
    s = P.Scene(fps=10)
    s.add(v, line)
    s.play(v.animate.set_value(7.))
    s.to_wire()


def test_a_number_keeps_the_face_and_the_size_it_was_given():
    own = P.DecimalNumber(3., font="monospace", font_size=60)
    large, scaled = P.Integer(3, font_size=60), P.Integer(3).scale(2)
    line = P.Readout("a ", own, large, scaled, " b", font_size=30)
    a = em(line[0])
    assert em(own) == 2 * a and own.node.style.font_family.startswith("Noto Sans Mono")
    assert large.node.style.font_family == line[0].node.style.font_family == scaled.node.style.font_family
    assert em(scaled) == a and scaled.height == pytest.approx(2 * P.Text("3", font_size=30).height, rel=.02)  # and its scale
    assert large.height == pytest.approx(P.Integer(3, font_size=60).height, rel=.08)  # as large as outside the line
    alone = P.Readout("a ", P.Integer(3, font_size=30))  # the words are as large as it looked
    assert em(alone[0]) == pytest.approx(em(alone[1])) and alone[1].height == pytest.approx(P.Integer(3, font_size=30).height, rel=.08)


def test_a_line_without_words_keeps_the_look_of_its_equation():
    n = P.DecimalNumber(P.ValueTracker(3.).value, value_range=(0, 9))
    line = P.Readout(P.MathTex(r"\theta =", font_size=36), " ", n)
    assert em(n) == pytest.approx(em(line[0])) and n._KIND == "math"
    assert P.Readout(P.Integer(3), " ", P.Integer(4))[1].height == pytest.approx(P.Integer(4).height)
    assert em(P.Readout(P.Integer(3), font_size=30)[0]) == em(P.Integer(3, font_size=30))
    words = P.Readout(P.Text("speed", font="sans-serif", font_size=30), " ", P.Integer(3))
    assert words[1].node.style == words[0].node.style


@pytest.mark.parametrize("unit, same", [(r"\%", "%"), ("^\\circ", "°"), (r"^{\circ}", "°"), (r"\,\mathrm{m/s^2}", " m/s²"),
                                        (r"\text{ cm}", " cm"), (r"\mathrm{cm}^{3}", "cm³"), (r"\mu\mathrm{m}", "µm")])
def test_a_unit_written_as_tex_is_of_the_words_too(unit, same):
    v = P.ValueTracker(3.)
    line, other = (P.Readout("at ", P.DecimalNumber(v.value, value_range=(0, 9), unit=u), " or ", P.Integer(5, unit=u)) for u in (unit, same))
    np.testing.assert_allclose(read(line), read(other), atol=1e-6)
    np.testing.assert_allclose(line[1]._kept_room, other[1]._kept_room, atol=1e-6)
    assert line[1]._KIND == line[3]._KIND == "text" and line[3].node.source == other[3].node.source


@pytest.mark.parametrize("unit", [r"\mathrm{s}^{-1}", r"\sqrt{s}", "x_1", r"$m$", r"\text{m"])
def test_a_unit_that_words_cannot_say_is_an_equation_as_before(unit):
    from palladion.tex.numbers import unit_in_words

    assert unit_in_words(unit) is None


def test_a_unit_that_only_an_equation_can_write_keeps_one_as_large_as_the_words():
    n = P.DecimalNumber(3., num_decimal_places=0, unit=r"\frac{m}{s}")
    line = P.Readout("H ", n, font_size=40)
    assert n._KIND == "math" and P.MathTex("3", font_size=n._font_size).height == pytest.approx(line[0].height, rel=.08)


def test_a_number_with_a_digit_of_its_own_colour_is_left_as_it_is():
    n = P.DecimalNumber(3.5, num_decimal_places=1)
    n[0].set_color(P.RED)
    line = P.Readout("a ", n)
    assert n[0].get_color() == P.RED and n._KIND == "math" and read(line[1])[1] == pytest.approx(read(line[0])[1], abs=.012)


def test_what_a_number_was_told_before_goes_with_it():
    v = P.ValueTracker(3.)
    for n in (number(v.value, 0, 9, font_size=48, key="n"), P.DecimalNumber(3., key="n")):
        n._size_given = False
        n.set_color(P.YELLOW).set_opacity(.5)
        n.z_index = 4
        node = n.node
        line = P.Readout("a ", n, color=P.RED)
        assert n.node is node and n.node.key == "n" and n.z_index == 4 and n.get_color() == P.YELLOW and n.get_fill_opacity() == .5
        assert all(g.get_color() == P.YELLOW for g in n.declare_glyphs()) and line[0].get_color() == P.RED


def test_a_signed_number_leaves_no_gap_before_it_while_it_is_positive():
    """The room of the sign is at the line's end."""
    v = P.ValueTracker(.9)
    signed, plain = (P.Readout("sin t = ", number(v.value, low, 1)) for low in (-1, 0))
    gap = [read(line[1])[0] - read(line[0])[2] for line in (signed, plain)]
    assert gap[0] == pytest.approx(gap[1]) and read(signed)[2] > read(signed[1])[2] + .1


@pytest.mark.parametrize("unit, ems", [(" m", 1 / 3), (r"\,m", 1 / 6), (r"\text{ m}", 1 / 3), (r"\,\text{ m}", .5),
                                       (r"\mathrm{\;m}", 5 / 18), (r"\quad m", 1.), (r"\hspace{.4em}m", .4), ("m", 0.)])
def test_a_unit_keeps_the_space_it_begins_with(unit, ems):
    """In every form of a number: Manim's, which places ink, loses it."""
    v = P.ValueTracker(3.)
    bare = r"\text{m}" if "text" in unit else r"\mathrm{m}" if "mathrm" in unit else "m"
    for make in (lambda u: P.DecimalNumber(3., unit=u, font_size=36), lambda u: P.DecimalNumber(v.value, unit=u, font_size=36),
                 lambda u: P.Readout(number(v.value, 0, 9, unit=u))):
        assert make(unit).width - make(bare).width == pytest.approx(ems * 36 / 96, abs=2e-3)


def test_a_colour_that_follows_a_value_is_a_colour_the_number_was_given():
    """The line stopped with TIME_VARYING_READ, comparing it with white."""
    v = P.ValueTracker(3.)
    warm = (1., 1. - v.value / 9, 1. - v.value / 9)
    own, part = number(v.value, 0, 9, color=warm), P.MathTex("x", "=")
    part[0].set_color(warm)
    held = [repr(m.get_color()) for m in (own, part[0])]
    line = P.Readout("a ", own, part, number(v.value, 0, 9), color=P.BLUE)
    assert [repr(m.get_color()) for m in (own, part[0])] == held
    assert part[1].get_color() == line[0].get_color() == line[3].get_color() == P.BLUE
    s = P.Scene(fps=10)
    s.add(v, line)
    s.play(v.animate.set_value(9.))
    s.to_wire()
