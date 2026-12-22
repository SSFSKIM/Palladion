"""`mob.animate.place_in(area)`: `area.place(mob)` in motion, against a placement at rest and in the built package."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.fitting import AreaFitWarning
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured"), pytest.mark.filterwarnings("ignore::palladion.layout.fitting.AreaFitWarning")]

SCALES = {"a": .6, "b": .5}


def page():
    g = P.Grid(width=13, height=7, columns=("1fr", "2fr"), rows=("1fr", "1fr"), areas=["a c", "b c"])
    for name, k in SCALES.items():
        g.area(name, type_scale=k)
    return g


def box(m) -> np.ndarray:
    return np.array([*m.get_corner(P.DL)[:2], *m.get_corner(P.UR)[:2]], dtype=float)


def plot():
    ax = P.Axes((0, 4), (0, 16), within=P.Area(-3, -2, 3, 2), numbers=True)
    return P.VGroup(ax, ax.plot(lambda x: x * x), P.Dot(ax.c2p(2, 4)), P.MathTex("x^2").next_to(ax.c2p(2, 4), P.UL))


MADE = {
    "a drawing": lambda: P.VGroup(P.Square(9), P.Circle(1)),
    "a plot": plot,
    "an equation": lambda: P.MathTex(r"y=a+b+\frac{c}{d}"),
    "a text": lambda: P.Text("three short words"),
    "a table": lambda: P.Table([["1", "2"], ["3", "4"]]),
    "a column as it stands": lambda: P.Group(P.Flex(P.Text("two words"), P.MathTex("x^2"), P.Square(1), direction="column", gap=.2))}


@pytest.mark.parametrize("case", MADE)
@pytest.mark.parametrize("align", [P.UL, P.ORIGIN, P.DR])
def test_it_ends_where_a_placement_at_rest_puts_it(case, align) -> None:
    make = MADE[case]
    s, areas, m = P.Scene(fps=10), page(), make()
    areas.area("c").place(m)
    s.play(P.FadeIn(m))
    for name in ("a", "c", "b", "c", "a"):  # smaller, and to its size again
        s.play(m.animate.place_in(areas.area(name), align=align).set_opacity(.5))
        rest = page().area(name).place(make(), align=align)
        np.testing.assert_allclose(box(m), box(rest), atol=1e-6 if "column" in case else 1e-13)
    s.to_wire()


def test_the_engine_draws_it_there(pld_ir, tmp_path) -> None:
    s, areas = P.Scene(fps=10), page()
    m = P.VGroup(P.Square(3, key="sq"), P.Circle(1, key="ci").shift(3 * P.RIGHT))
    areas.area("c").place(m)
    s.add(m)
    s.play(m.animate.scale(.3).shift(P.DOWN))
    s.play(P.Sequential(m.animate.place_in(areas.area("a"), align=P.DR), m.animate.place_in(areas.area("c"))))
    ev = _run(s, tmp_path, pld_ir)

    def seen(frame):
        p = np.concatenate([ev.points(k, frame) for k in ("sq", "ci")])[:, :2]
        return np.concatenate([p.min(axis=0), p.max(axis=0)])

    def rest(name, align):  # at the size its author gave it last
        return box(page().area(name).place(P.VGroup(P.Square(3), P.Circle(1).shift(3 * P.RIGHT)).scale(.3), align=align))

    np.testing.assert_allclose(seen(20), rest("a", P.DR), atol=1e-6)
    np.testing.assert_allclose(seen(30), rest("c", P.UL), atol=1e-6)


def test_a_chain_places_what_its_calls_before_have_made() -> None:
    s, areas, m = P.Scene(fps=10), page(), P.Square(1)
    s.add(m)
    s.play(m.animate.scale(2).shift(P.UP).place_in(areas.area("a"), align=P.DR).shift(P.LEFT))
    np.testing.assert_allclose(box(m), box(areas.area("a").place(P.Square(2), align=P.DR).shift(P.LEFT)), atol=1e-12)
    s.play(m.animate(run_time=0).place_in(areas.area("c")))
    np.testing.assert_allclose(box(m), box(areas.area("c").place(P.Square(2))), atol=1e-12)
    s.play(m.animate.rotate(.5))
    s.play(m.animate.place_in(areas.area("a")))
    np.testing.assert_allclose(box(m), box(areas.area("a").place(P.Square(2).rotate(.5))), atol=1e-12)
    with pytest.raises(NotImplementedError, match="after a turn in the same chain"):
        m.animate.rotate(.5).place_in(areas.area("a"))


def test_a_number_that_changes_goes_with_what_it_stands_beside(pld_ir, tmp_path) -> None:
    v = P.ValueTracker(1., key="v")

    def make():
        return P.VGroup(P.Square(.5, key="sq"), P.DecimalNumber(v.value, value_range=(0, 1000))).arrange(P.RIGHT)

    s, areas, m = P.Scene(fps=10), page(), make()
    areas.area("c").place(m)
    s.add(v, m)
    s.play(m.animate.shift(P.DOWN))
    for name in ("a", "c"):
        s.play(v.animate.set_value(900 if name == "a" else 2), m.animate.place_in(areas.area(name), align=P.UR).set_opacity(.5))
        rest = page().area(name).place(make(), align=P.UR)
        np.testing.assert_allclose(box(m[0]), box(rest[0]), atol=1e-12)
    ends = box(m[0])
    p = _run(s, tmp_path, pld_ir).points("sq", 30)[:, :2]
    np.testing.assert_allclose([*p.min(axis=0), *p.max(axis=0)], ends, atol=1e-6)


def test_a_column_goes_where_its_type_keeps_its_size() -> None:
    def make():
        return P.Flex(P.Text("two words", font_size=24), P.MathTex("x^2"), P.Square(1), direction="column", gap=.2,
                      align="center")

    s, column = P.Scene(fps=10), make()
    P.Area(-2, -3, 6, 3, "wide").place(column)
    s.add(column)
    s.play(column.animate.place_in(P.Area(-6, -3, -3, 3, "narrow")))
    for m, rest in zip(column, P.Area(-6, -3, -3, 3, "narrow").place(make())):
        np.testing.assert_allclose(box(m), box(rest), atol=1e-6)


def test_what_no_motion_of_the_whole_makes_is_refused_by_name() -> None:
    s, areas = P.Scene(fps=10), page()
    text = P.Text("a much longer line of words, which has to stand on several lines in here")
    areas.area("c").place(text)
    s.add(text)
    with pytest.raises(ValueError, match=r"area 'a' it stands on other lines.*P\.ReplacementTransform\(old, new"):
        text.animate.place_in(areas.area("a"))
    row = P.Flex(P.Square(.5), P.Square(.5), justify="space_between")
    areas.area("c").place(row)
    s.add(row)
    with pytest.raises(ValueError, match="sets its parts out anew"):
        row.animate.place_in(areas.area("a"))
    wide = P.VGroup(P.MathTex("x"), P.Square(8))
    s.add(wide)
    small = P.Area(-6, -3, -3, 0, "small")
    with pytest.raises(DiagnosticError, match=r"(?s)6.80 wide where there is 3.00.*smallest.*page.area\('small', type_scale=0.37\)"):
        wide.animate.place_in(small)
    small = P.Area(-6, -3, -3, 0, "small", type_scale=.37)
    s.play(wide.animate.place_in(small))
    assert box(wide)[2] <= -3


def test_what_an_author_may_write_instead_names_it() -> None:
    s, area, m = P.Scene(fps=10), page().area("a"), P.Square(1)
    np.testing.assert_allclose(box(m.place_in(area)), box(area.place(P.Square(1))))  # at rest too
    s.add(m)
    s.wait(.1)
    for write, said in ((lambda: m.animate.move_to(area), r"area 'a'\).*animate\.place_in\(area\)"),
                        (lambda: m.animate.place(area), r"mob\.animate\.place_in\(area\)"),
                        (lambda: area.animate, r"mob\.animate\.place_in\(area\)"),
                        (lambda: area.place(m), r"mob\.animate\(run_time=0\)\.place_in\(area\)"),
                        (lambda: m.animate.place_in(P.UP), r"an area, as `page\.area"),
                        (lambda: m.live.place_in(area), "read of the engine's state")):
        with pytest.raises((TypeError, AttributeError, DiagnosticError), match=said):
            write()


def test_a_shrink_is_said_as_a_placement_says_it() -> None:
    s, m = P.Scene(fps=10), P.Square(5)
    s.add(m)
    with warnings.catch_warnings(record=True) as said:
        warnings.simplefilter("always")
        m.animate.place_in(P.Area(0, 0, 2, 2, "small"))
    assert [w.category for w in said] == [AreaFitWarning] and "0.40 of its size to fit area 'small'" in str(said[0].message)
    assert said[0].filename == __file__
