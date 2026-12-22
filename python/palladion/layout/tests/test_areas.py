"""Areas of a page and what is placed in them, measured by the daemon (`Grid.area`, `Area.place`)."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.fitting import AreaFitWarning
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]

LONG = r"y=a+b+\frac{c}{d}+e^{x}+f=\sqrt{h+i}+j+k=\left(\frac{a}{b}\right)^2"
WORDS = "one two three four five six seven eight nine ten"


def page(**more):
    given = dict(width=13.2, height=7.0, columns=(5.4, "1fr"), column_gap=0.7, areas=["math plot"])
    return P.Grid(**{**given, **more})


def rect(a):
    return a.x0, a.y0, a.x1, a.y1


def inside(mob, area, slack=1e-3):
    lo, hi = mob.get_corner(P.DL), mob.get_corner(P.UR)
    return (lo[0] >= area.x0 - slack and lo[1] >= area.y0 - slack and hi[0] <= area.x1 + slack
            and hi[1] <= area.y1 + slack)


def scene(*mobs):
    s = P.Scene(fps=30)
    s.add(*mobs)
    s.wait(0.1)
    return s


# -- the page ------------------------------------------------------------------------------
def test_an_area_is_known_before_the_grid_holds_anything():
    g = page()
    assert rect(g.area("math")) == (-6.6, -3.5, -1.2, 3.5)
    assert rect(g.area("plot")) == (-0.5, -3.5, 6.6, 3.5)
    assert g.area("math") is g.area("math")


def test_an_area_is_where_the_page_stands_when_asked():
    g = page(areas=["title title", "math plot"], rows=(1.0, "1fr"), row_gap=0.5, padding=0.2)
    before = g.area("math")
    g.shift(P.RIGHT + 2 * P.UP)
    assert rect(before) == (-6.4, -3.3, -1.0, 1.8)
    assert rect(g.area("math")) == (-5.4, -1.3, 0.0, 3.8)
    assert rect(g.area("title")) == (-5.4, 4.3, 7.4, 5.3)


def test_the_page_with_items_and_a_page_in_a_page_are_solved_by_the_layout():
    inner = P.Grid(width=6.0, height=4.0, columns=("1fr", "2fr"), areas=["a b"])
    outer = P.Grid(inner, P.Square(1.0), width=12.0, height=6.0, columns=(8.0, "1fr"), areas=["x y"])
    assert rect(outer.area("x")) == (-6.0, -3.0, 2.0, 3.0)
    assert rect(inner.area("a")) == (-6.0, -1.0, -4.0, 3.0)
    outer.scale(0.5)
    assert rect(outer.area("y")) == (1.0, -1.5, 3.0, 1.5) and rect(inner.area("b")) == (-2.0, -0.5, 0.0, 1.5)


@pytest.mark.parametrize("more, said", [
    (dict(columns=("auto", "1fr")), "columns are sized by what they hold"),
    (dict(columns=2), "columns are sized by what they hold"),
    (dict(areas=["title title", "math plot"]), "rows are sized by what they hold"),
    (dict(width=None), "no `width`"),
    (dict(height=None), "no `height`"),
])
def test_an_area_no_stated_length_fixes_is_refused(more, said):
    with pytest.raises(ValueError, match=said):
        page(**more).area("math")


def test_an_unknown_area_and_a_turned_page_are_refused():
    with pytest.raises(ValueError, match="its areas are 'math', 'plot'"):
        page().area("maths")
    with pytest.raises(ValueError, match="names no areas"):
        page(areas=None).area("math")
    with pytest.raises(ValueError, match="turned"):
        page().rotate(0.3).area("math")


# -- one equation or text ------------------------------------------------------------------
@pytest.mark.parametrize("align", [P.UL, P.UP, P.RIGHT, P.DR, P.ORIGIN])
def test_what_fits_keeps_its_size_and_goes_where_it_is_aligned(align):
    area = page().area("math")
    eq = P.MathTex("a=b")
    width = eq.width
    assert area.place(eq, align=align) is eq
    centre = np.array([(area.x0 + area.x1) / 2, (area.y0 + area.y1) / 2])
    assert eq.width == pytest.approx(width)
    assert np.allclose(eq.get_critical_point(align)[:2], centre + np.array(align[:2]) * [area.width / 2, area.height / 2])
    assert eq._glyphs is None and area.type_scale == 1.0  # nothing it does not need is declared


def test_a_wide_equation_breaks_and_stays_the_same_equation():
    area = page().area("math")
    eq = area.place(P.MathTex(LONG))
    assert inside(eq, area) and eq.tex_string == LONG and area.type_scale == 1.0
    equals = eq.select_tex("=")
    x = [g.get_left()[0] for g in equals]
    y = [g.get_center()[1] for g in equals]
    assert x[1] == pytest.approx(x[2]) and y[0] > y[1] + 0.4 > y[2] + 0.8
    assert eq.get_left()[0] == pytest.approx(eq.select_tex("y").get_left()[0]) and x[1] > area.x0 + 0.3
    # Still an ordinary object: moved, and its parts animated.
    at = equals[1].get_center()
    eq.shift(P.RIGHT)
    assert np.allclose(equals[1].get_center(), at + P.RIGHT)
    s = scene(eq)
    s.play(eq[0].animate.set_color(P.RED), equals.animate.shift(P.UP))
    s.play(P.TransformMatchingTex(eq, page().area("plot").place(P.MathTex("y=a+b"))))
    s.to_wire()


def test_the_author_states_the_breaks_or_forbids_them():
    area = page().area("math")
    eq = area.place(P.MathTex("a=b+c+d"), breaks=["+c", "+ d"])
    assert eq.height > 1.2 and area.type_scale == 1.0
    with pytest.raises(ValueError, match=r"no line can begin at '\+e'"):
        area.place(P.MathTex("a=b+c+d"), breaks=["+e"])
    with pytest.raises(TypeError, match="a list of the TeX"):
        area.place(P.MathTex("a=b+c+d"), breaks="+c")
    with pytest.raises(ValueError, match="breaks between words"):
        area.place(P.Text("a b"), breaks=["b"])
    whole = area.place(P.MathTex(LONG), breaks=False)
    assert whole.height < 1.2 and whole.__dict__["_area_misfit"].needs is None


def test_a_wide_text_breaks_at_words_whether_or_not_its_letters_are_in_use():
    area = page().area("math")
    plain = area.place(P.Text(WORDS))
    coloured = P.Text(WORDS)
    coloured[0:3].set_color(P.RED)
    area.place(coloured)
    assert inside(plain, area) and plain._glyphs is None
    for a, b in ((P.UL, P.UL), (P.DR, P.DR)):
        assert np.allclose(plain.get_corner(a), coloured.get_corner(b), atol=1e-4)
    assert np.allclose(plain[-1].get_center(), coloured[-1].get_center(), atol=1e-4)


def test_a_paragraph_breaks_at_words_and_not_in_its_formulas():
    area = page().area("math")
    t = area.place(P.Tex("Let $a = b + c$ be as long as it needs, and then stop"))
    formula = t.select_tex("a = b + c")
    assert inside(t, area) and t.height > 0.9 and formula.height < 0.5


def test_placing_again_starts_from_the_size_its_author_gave():
    g = page()
    math, plot = g.area("math", type_scale=0.9), g.area("plot")
    for made in (lambda: P.MathTex(LONG), lambda: P.Text(WORDS), lambda: P.Circle(4.0),
                 lambda: P.VGroup(P.Text("hello"), P.Square(1.0)).arrange(P.DOWN)):
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            once, twice = made(), made()
            plot.place(once)
            math.place(twice)
            for again in (twice.copy(), twice):
                plot.place(again)
                assert np.allclose(once.get_corner(P.DR), again.get_corner(P.DR), atol=1e-4)


# -- the type scale of an area -------------------------------------------------------------
TALL = r"\frac{1}{1+\frac{1}{1+\frac{1}{1+\frac{1}{x}}}}"


def test_the_first_placed_settles_the_type_scale_and_says_so():
    area = page(columns=(3.0, "1fr")).area("math")
    first = P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbb}")
    natural = first.width
    assert natural > 3.0
    with pytest.warns(AreaFitWarning, match=r"MathTex .* is 3\.16 wide where there is 3\.00 .* set at 0\.94 of its size"):
        area.place(first)
    assert area.type_scale == 0.94 and first.width == pytest.approx(natural * 0.94) and inside(first, area)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        later = area.place(P.MathTex("a"))
    assert later.width == pytest.approx(P.MathTex("a").width * 0.94)


def test_every_misfit_of_the_scene_is_in_one_report_with_the_scale_that_fits_all():
    area = page(columns=(3.0, "1fr")).area("math")
    short = area.place(P.MathTex("a=b"))
    wide = area.place(P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbb}"))
    wider = area.place(P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbbb}"))
    s = P.Scene(fps=30)
    s.add(P.MathTex("z", engine="tex"))  # a page not bound yet, which the search for misfits leaves alone
    s.play(P.Write(short))
    s.play(P.TransformMatchingTex(short, wide))  # drawn by a transform alone
    s.play(P.FadeIn(wider[0]))
    with pytest.raises(DiagnosticError) as e:
        s.to_wire()
    said = str(e.value)
    assert e.value.code == "AREA_MISFIT" and "2 objects do not fit" in said
    assert "it fits at 0.94" in said and "settled by MathTex 'a=b'" in said
    needs = min(m.__dict__["_area_misfit"].needs for m in (wide, wider))
    assert needs < 0.94 and f"Everything placed there fits with `page.area('math', type_scale={needs:g})`" in said

    area = page(columns=(3.0, "1fr")).area("math", type_scale=needs)
    scene(*(area.place(P.MathTex(m.tex_string)) for m in (short, wide, wider))).to_wire()


def test_what_no_scale_fits_stops_the_build_and_what_is_not_drawn_does_not():
    area = page(columns=(2.0, "1fr")).area("math")
    lost = area.place(P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbbb}"))
    scene(P.Square()).to_wire()
    with pytest.raises(DiagnosticError, match=r"wide where there is 2\.00 .* at type scale 0\.85, the smallest") as e:
        scene(lost).to_wire()
    assert "Everything placed" not in str(e.value)


def test_height_is_fitted_with_width():
    area = page(height=1.4).area("math")
    with pytest.warns(AreaFitWarning, match="high where there is 1.40"):
        eq = area.place(P.MathTex(TALL))
    assert inside(eq, area)


def test_a_type_scale_given_after_something_is_placed_is_refused():
    g = page()
    g.area("math").place(P.MathTex("a"))
    with pytest.raises(ValueError, match="settled by MathTex 'a'"):
        g.area("math", type_scale=0.9)


# -- stacks and the rest -------------------------------------------------------------------
def test_a_stack_takes_the_width_and_fits_its_type():
    area = page().area("math")
    text, eq = P.Text(WORDS), P.MathTex(LONG)
    stack = area.place(P.Flex(text, eq, P.MathTex("a=b"), direction="column", gap=0.3, padding=0.1))
    assert stack.width == pytest.approx(area.width) and inside(stack, area)
    assert eq.height > 1.5 and eq.width <= area.width - 0.2 + 1e-3
    assert stack[2].get_top()[1] < eq.get_bottom()[1] - 0.2 and eq.get_top()[1] < text.get_bottom()[1]
    scene(stack).to_wire()


def test_a_stack_too_tall_takes_smaller_type_then_stops_the_build():
    area = page().area("math")
    lines = lambda n: P.Flex(*(P.Text("one two three four five six seven eight") for _ in range(n)),
                             direction="column", gap=0.2)
    with pytest.warns(AreaFitWarning, match="high where there is 7.00"):
        stack = area.place(lines(4))
    assert 0.85 <= area.type_scale < 1 and inside(stack, area)
    with pytest.raises(DiagnosticError, match="Flex .* high where there is 7.00"):
        scene(page().area("math").place(lines(9))).to_wire()


def test_an_item_wider_than_the_stack_is_named():
    area = page().area("math")
    stack = area.place(P.Flex(P.Square(6.0), P.Text("a"), direction="column"))
    with pytest.raises(DiagnosticError, match=r"too small for Square in it, 6\.00 wide where there is 5\.40"):
        scene(stack).to_wire()


def test_a_shape_is_drawn_smaller_and_a_group_with_type_only_down_to_readable_type():
    area = page().area("math")
    with pytest.warns(AreaFitWarning, match="Square, 9.00 by 9.00, is drawn at 0.60 of its size"):
        big = area.place(P.Square(9.0), align=P.ORIGIN)
    assert big.width == pytest.approx(5.4) and area.type_scale is None
    group = area.place(P.VGroup(P.Text("hello"), P.Square(9.0)).arrange(P.DOWN))
    with pytest.raises(DiagnosticError, match="VGroup in area 'math' is .* 0.85, the smallest"):
        scene(group).to_wire()


def test_what_is_not_the_areas_to_place_is_refused():
    area = page().area("math")
    row = P.Flex(P.Text("a"), P.Text("b"))
    with pytest.raises(ValueError, match="place the container"):
        area.place(row[0])
    with pytest.raises(TypeError, match="one object"):
        area.place([P.Text("a")])
    with pytest.raises(ValueError, match="a corner or a side"):
        area.place(P.Text("a"), align=(0.5, 0, 0))


def test_an_equation_in_a_row_breaks_in_the_width_it_is_given():
    eq = P.MathTex(LONG)
    row = P.Flex(P.Text("so"), eq, gap=0.2)
    row.layout(eq, width=4.6)
    area = page().area("math")
    area.place(row)
    assert inside(row, area) and eq.height > 1.5 and eq.get_right()[0] <= area.x1 + 1e-3
    scene(row).to_wire()
