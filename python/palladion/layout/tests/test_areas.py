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
    (dict(rows=(1, "auto"), areas=["title title", "math plot"]), "rows are sized by what they hold"),
    (dict(width=None), "no `width`"),
    (dict(width=None, columns=2), "columns are sized by what they hold.*give `columns=` as lengths or shares"),
    (dict(height=None), "no `height`"),
])
def test_an_area_no_stated_length_fixes_is_refused(more, said):
    with pytest.raises(ValueError, match=said):
        page(**more).area("math")


def test_columns_and_rows_that_are_only_counted_share_an_empty_page_equally():
    g = P.Grid(width=12, height=6, rows=4, areas=["title title", "math plot", "math plot", "note note"])
    assert rect(g.area("title")) == (-6, 1.5, 6, 3) and rect(g.area("plot")) == (0, -1.5, 6, 1.5)
    assert rect(P.Grid(width=12, height=6, rows=(1, "1fr"), areas=["a b c", "d d d"]).area("b")) == (-2, 2, 2, 3)
    assert rect(P.Grid(width=12, height=6, areas=["one", "two"]).area("two")) == (-6, -3, 6, 0)
    filled = P.Grid(P.Square(1), P.Square(3), width=12, height=6, columns=2, areas=["a b"])
    with pytest.raises(ValueError, match="columns are sized by what they hold"):
        filled.area("a")


def test_a_grid_that_says_nothing_of_its_columns_is_told_the_three_ways():
    with pytest.raises(TypeError, match=r"columns=2.*columns=\(5, \"1fr\"\).*areas=\["):
        P.Grid(width=12, height=6)
    with pytest.raises(ValueError, match="every row names every column"):
        P.Grid(areas=["a b", "c"])


def test_an_area_of_a_plot_whose_range_moves_is_where_the_axes_show_it_at_that_line():
    view = P.LiveRange((0, 7), (3, 8))
    ax = P.Axes(x_range=view, y_range=(0, 9), within=P.Area(-5, -3, 5, 3), numbers=True)
    left = ax.x_axis.get_start()[0]
    s = P.Scene(fps=30)
    s.add(ax)

    def part():
        return P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(7, 3)[:2])

    right = part().x1  # 7, the end of the range
    assert np.allclose(part().x0, left + 4 / 7 * (right - left))
    s.play(view.to(1))
    assert np.allclose(part().x0, left + 1 / 5 * (right - left)) and np.allclose(part().x1, left + 4 / 5 * (right - left))
    edge = P.ValueTracker(5.)
    assert np.allclose(P.Area(*ax.c2p(4, 0)[:2], *ax.c2p(edge.value, 3)[:2]).x1, left + 2 / 5 * (right - left))


# -- an area divided further -----------------------------------------------------------------
def test_an_area_is_divided_into_rows_and_columns_of_any_form_a_page_takes():
    plot = page().area("plot")  # from -0.5 to 6.6, 7 high
    top, middle, low = plot.rows(3, gap=.5)
    assert np.allclose([a.height for a in (top, middle, low)], 2)
    assert rect(top) == (-.5, 1.5, 6.6, 3.5) and rect(low) == (-.5, -3.5, 6.6, -1.5)
    facts, side = plot.columns(("1fr", 4), gap=.6)
    assert np.allclose(rect(facts), (-.5, -3.5, 2., 3.5)) and np.allclose(rect(side), (2.6, -3.5, 6.6, 3.5))
    one, = plot.rows(1)
    assert rect(one) == rect(plot)


def test_a_part_of_an_area_is_an_area_to_divide_again_and_to_plan_as_a_page():
    a, b = page().area("plot").rows((2, "1fr"), gap=.4)
    left, right = b.columns(("1fr", "2fr"))
    assert np.isclose(left.x1, right.x0) and np.isclose(right.width, 2 * left.width) and left.y1 == b.y1
    inner = P.Grid(within=b, columns=(2, "1fr"), rows=(1, "1fr"), column_gap=.2, areas=["name name", "row  bars"])
    assert np.allclose(rect(inner.area("name")), (b.x0, b.y1 - 1, b.x1, b.y1))
    assert np.allclose(rect(inner.area("bars")), (b.x0 + 2.2, b.y0, b.x1, b.y1 - 1))
    assert rect(P.Grid(within=inner.area("bars"), areas=["all"]).area("all")) == rect(inner.area("bars"))
    eq = right.place(P.MathTex("a=b"))
    assert inside(eq, right) and rect(P.Area(0, 0, 4, 2).columns(2)[1]) == (2, 0, 4, 2)


def test_a_case_more_in_an_area_moves_nothing_beside_it():
    def cells(n):
        g = page()
        return [rect(g.area("math")), *(rect(a) for a in g.area("plot").columns(n, gap=.3))]

    two, three = cells(2), cells(3)
    assert two[0] == three[0] and three[1][0] == two[1][0] and three[3][2] == two[2][2]


def test_type_stated_for_an_area_holds_in_its_parts_and_a_misfit_there_names_the_whole():
    small = page().area("math", type_scale=.9)
    parts = small.rows(2)
    assert [a.type_scale for a in (*parts, P.Grid(within=small, areas=["all"]).area("all"))] == [.9] * 3
    eq = parts[0].place(P.MathTex("a=b", font_size=40))
    assert np.isclose(eq.width, .9 * P.MathTex("a=b", font_size=40).width)
    math = page().area("math")
    math.place(P.MathTex("a=b"))  # settles the type of the whole, which is not stated for its parts
    first, second = math.rows(2)
    assert first.type_scale is None
    first.place(P.MathTex("a=b"))
    wide = first.place(P.MathTex("a=" + "b" * 22, font_size=48), breaks=False)
    with pytest.raises(DiagnosticError, match=r"row 1 of area 'math'.*\n.*fits with `page.area\('math', type_scale=0.\d+\)`"):
        scene(wide).to_wire()


@pytest.mark.parametrize("make, said", [
    (lambda a: a.rows((4, 5)), r"area 'plot'\.rows\(\(4, 5\)\): its rows and the gaps between them take 9.00 and it is 7.00 high"),
    (lambda a: a.columns(3, gap=4), r"take 8.00 and it is 7.10 wide, 0.90 too little|the other tracks, the gaps"),
    (lambda a: a.rows(0), "a count of equal rows, or the size of each"),
    (lambda a: a.rows(("auto", 2)), "rows are sized by what they hold"),
    (lambda a: a.columns(2, gap=-1), "the gap is what lies between"),
    (lambda a: a.columns(2.5), "a count of tracks, or the tracks"),
    (lambda a: P.Grid(P.Square(), within=a, columns=1), r"`area.place\(P.Grid\(a, b, columns=2\)\)`"),
    (lambda a: P.Grid(within=a, width=3, areas=["x"]), "as large as the area: leave out"),
    (lambda a: P.Grid(within="plot", areas=["x"]), r"an area, as `page.area\(\"plot\"\)`"),
    (lambda a: P.Grid(within=a, rows=(4, 5), areas=["x", "y"]).area("x"), "rows and the gaps between them take 9.00"),
])
def test_a_division_that_leaves_the_area_or_has_no_size_is_refused(make, said):
    with pytest.raises((TypeError, ValueError), match=said):
        make(page().area("plot"))


@pytest.mark.parametrize("edge", [lambda: P.expr.time(), lambda: P.ValueTracker(P.expr.time()).value])
def test_an_edge_that_follows_the_time_is_refused_shortly(edge):
    with pytest.raises(ValueError, match="an edge follows a value that has no number known at this line") as said:
        P.Area(0, 0, 1 + edge(), 3)
    assert len(str(said.value)) < 500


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
    with pytest.raises(DiagnosticError, match=r"VGroup of 2 \(test_areas.py:\d+\) in area 'math' is .* 0.85, the smallest"):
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


# -- what a stack draws, and where ---------------------------------------------------------
TWO_FRACTIONS = r"abcdefg+\frac{x}{y}+\frac{z}{t}"
PARAGRAPH = ("Let us write a long paragraph whose words do not fit on one line of the width LaTeX gives it, so that "
             "$a = b + c$ stands on a line that nobody broke by hand")


def ink(mob):
    return (*mob.get_corner(P.DL)[:2], *mob.get_corner(P.UR)[:2])


def misfit(mob):
    found = mob.__dict__.get("_area_misfit")
    return found and found.message


@pytest.mark.parametrize("made, width, said", [
    (lambda: P.Square(6.0), 3.0, r"too small for Square in it, 6\.00 wide where there is 3\.00"),
    (lambda: P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbbb}"), 2.0, r"MathTex .* wide where there is 2\.00"),
    (lambda: P.Text("a incomprehensibilities"), 2.0, r"Text .* wide where there is 2\.00"),
])
def test_what_overflows_the_width_its_container_gives_it_is_named(made, width, said):
    item = made()
    row = P.Flex(item, P.Text("a"), gap=0.2)
    row.layout(item, width=width)
    with pytest.raises(DiagnosticError, match=said):
        scene(page().area("math").place(row)).to_wire()


def test_an_item_its_author_moved_out_of_the_area_is_named():
    square = P.Square(1.0)
    stack = P.Flex(P.Text(WORDS), square, direction="column", gap=0.2)
    square.shift(5 * P.RIGHT)
    with pytest.raises(DiagnosticError, match=r"too small for Square in it, which ends 0\.\d\d past the area's right"):
        scene(page().area("math").place(stack)).to_wire()


@pytest.mark.parametrize("align", [P.UL, P.DR])
def test_the_ink_of_a_stack_is_inside_the_area_and_not_only_its_lines(align):
    area = page().area("math")
    top, low = P.Text("Áb"), P.Text("jpg")
    area.place(P.Flex(top, low, direction="column", gap=0.2), align=align)
    assert inside(top, area) and inside(low, area) and area.type_scale == 1.0
    tight = P.Area(0, 0, 3, 0.5)  # the line of a text is 0.48 high, its letters 0.67
    assert "high where there is 0.50" in misfit(tight.place(P.Flex(P.Text("jpgl"), direction="column")))


@pytest.mark.parametrize("scale", [0.5, 2.0])
def test_a_scaled_stack_breaks_its_equations_at_the_size_they_are_drawn(scale):
    area = page().area("math")
    eq = P.MathTex(LONG, font_size=48 / scale)
    stack = area.place(P.Flex(eq, direction="column", padding=0.1 / scale).scale(scale))
    alone = page().area("math").place(P.MathTex(LONG))
    assert misfit(stack) is None and area.type_scale == 1.0 and inside(eq, area)
    assert eq.height == pytest.approx(alone.height, abs=1e-3)
    inner = P.MathTex(LONG, font_size=48 / scale)
    nested = P.Flex(P.Flex(inner, direction="column").scale(scale), direction="column")
    assert misfit(page().area("math").place(nested)) is None
    assert inner.height == pytest.approx(alone.height, abs=1e-3)


def test_breaks_that_fit_the_height_are_taken_before_smaller_type():
    big = P.Area(0, 0, 13, 7)
    low = big.place(P.MathTex(TWO_FRACTIONS), breaks=[r"+\frac{x}"])
    tall = big.place(P.MathTex(TWO_FRACTIONS), breaks=[r"+\frac{z}"])
    width = max(low.width, tall.width) + 0.01
    assert width < P.MathTex(TWO_FRACTIONS).width and low.height < tall.height - 0.1
    assert P.Area(0, 0, width, 7).place(P.MathTex(TWO_FRACTIONS)).height == pytest.approx(tall.height)
    area = P.Area(0, 0, width, low.height + 0.01)
    assert area.place(P.MathTex(TWO_FRACTIONS)).height == pytest.approx(low.height) and area.type_scale == 1.0

    def stack():
        return P.Flex(P.Text("so"), P.MathTex(TWO_FRACTIONS), direction="column", gap=0.2)

    free = P.Area(0, 0, width, 7).place(stack())
    assert free[1].height == pytest.approx(tall.height, abs=1e-3)
    area = P.Area(0, 0, width, free.height - 0.1)
    kept = area.place(stack())
    assert kept[1].height == pytest.approx(low.height, abs=1e-3) and area.type_scale == 1.0 and misfit(kept) is None


def test_a_paragraph_latex_broke_takes_the_lines_of_its_area():
    area = page().area("math")
    t = area.place(P.Tex(PARAGRAPH))
    assert inside(t, area) and area.type_scale == 1.0 and t.height > 1.5
    assert t.select_tex("a = b + c").height < 0.5
    glyphs = t.declare_glyphs()
    boxes = np.array([ink(g) for g in glyphs])
    lines = np.split(boxes, np.flatnonzero(np.diff(boxes[:, 0]) < -1) + 1)
    assert len(lines) > 3
    for above, below in zip(lines, lines[1:]):  # from the area's left side, one under the other
        assert below[0, 0] == pytest.approx(area.x0, abs=0.06) and below[:, 3].max() < above[:, 1].min() + 0.02
    rows = P.Tex(r"one two three four five\\six seven eight nine ten")
    height = rows.height
    assert "wide where there is 2.00" in misfit(P.Area(0, 0, 2, 7).place(rows))  # its author's rows
    assert rows.height == pytest.approx(height * 0.85) or rows.height == pytest.approx(height)
    scene(t).to_wire()


def test_a_stack_with_no_type_leaves_the_type_scale_to_the_first_that_has_some():
    area = page(columns=(3.0, "1fr")).area("math")
    area.place(P.Flex(P.Square(1.0)))
    assert area.type_scale is None
    with pytest.warns(AreaFitWarning):
        area.place(P.MathTex(r"\frac{aaaaaaaaaaaa}{bbbbbbbbbbbbbb}"))
    assert area.type_scale == 0.94
    said = misfit(page(columns=(3.0, "1fr")).area("math").place(P.Flex(P.Square(4.0))))
    assert "4.00 wide where there is 3.00" in said and "type scale" not in said


# -- placing again, and what is refused ----------------------------------------------------
def test_letters_first_used_on_broken_lines_go_back_with_the_text():
    wide = P.Area(-6, -1, 7, 0)
    text = page().area("math").place(P.Text(WORDS))
    text[0].set_color(P.RED)
    wide.place(text, align=P.DR)
    fresh = P.Text(WORDS)
    fresh[0].set_color(P.RED)
    wide.place(fresh, align=P.DR)
    assert text.text == WORDS and np.allclose(ink(text), ink(fresh), atol=1e-4)
    assert np.allclose(text.node.translation, fresh.node.translation, atol=1e-4)
    for a, b in zip(text, fresh, strict=True):
        assert np.allclose(ink(a), ink(b), atol=1e-4)


def drawn(mob):
    return [ink(g) for g in mob.copy().declare_glyphs()]


@pytest.mark.parametrize("made, again", [
    (lambda: P.Text(WORDS), dict(breaks=["two"])),
    (lambda: P.MathTex(LONG), dict(breaks=["=z"])),
    (lambda: P.MathTex(LONG), dict(warned=True)),
])
def test_a_placement_that_is_refused_leaves_the_one_before_it(made, again):
    mob = page().area("math", type_scale=0.9).place(made())
    before, source = drawn(mob), mob.node.source
    area = page(columns=(3.0, "1fr"), height=1.0).area("math")
    if again.pop("warned", False):
        area = page(columns=(5.2, "1fr"), height=2.0).area("math")
        with warnings.catch_warnings(), pytest.raises(AreaFitWarning):
            warnings.simplefilter("error")
            area.place(mob)
    else:
        with pytest.raises(ValueError):
            area.place(mob, **again)
    assert area.type_scale is None and mob.node.source == source
    assert np.allclose(before, drawn(mob), atol=1e-6)


def test_a_refused_placement_does_not_hide_the_misfit_before_it():
    text = P.Area(0, 0, 1, 1).place(P.Text("incomprehensibilities"))
    with pytest.raises(ValueError, match="breaks between words"):
        page().area("math").place(text, breaks=["a"])
    with pytest.raises(DiagnosticError, match="AREA_MISFIT|does not fit"):
        scene(text).to_wire()


@pytest.mark.parametrize("edges, scale", [
    ((0, 0, 0, 1), None), ((1, 0, 0, 1), None), ((0, 0, 1, float("nan")), None), ((0, 0, float("inf"), 1), None),
    ((0, 0, 1, 1), 0), ((0, 0, 1, 1), -2), ((0, 0, 1, 1), float("nan")),
])
def test_an_area_that_is_no_rectangle_or_has_no_type_scale_is_refused(edges, scale):
    with pytest.raises(ValueError, match="P.Area|type_scale"):
        P.Area(*edges, type_scale=scale)


def test_a_track_with_no_room_left_is_refused_by_its_area():
    with pytest.raises(ValueError, match=r"area\('plot'\): it is 0\.00 wide"):
        page(columns=(13.2, "1fr"), column_gap=0).area("plot")


def test_a_page_out_of_the_flow_is_refused_by_name():
    inner = page()
    outer = P.Flex(inner, P.Square())
    outer.layout(inner, in_flow=False)
    with pytest.raises(TypeError, match="out of the flow"):
        inner.area("math")


def test_the_type_scale_that_fits_is_found_below_a_fraction_of_a_percent():
    area = P.Area(0, 0, 13, 1)
    width = P.MathTex(r"\frac{aaaa}{b}").width
    said = P.Area(0, 0, width * 0.8505, 3, type_scale=0.854).place(P.MathTex(r"\frac{aaaa}{b}"))
    assert said.__dict__["_area_misfit"].needs == 0.85
    lost = P.Area(0, 0, width * 0.5, 3, type_scale=0.854).place(P.MathTex(r"\frac{aaaa}{b}"))
    assert "None" not in misfit(lost) and "wide where there is" in misfit(lost) and area.type_scale is None


def test_misfits_that_read_alike_are_counted_one_by_one():
    area = P.Area(0, 0, 1, 1)
    texts = [area.place(P.Text("incomprehensibilities")) for _ in range(3)]
    with pytest.raises(DiagnosticError, match=r"3 objects do not fit(.|\n)*, 3 times\."):
        scene(*texts, texts[0].copy()).to_wire()


def test_a_scene_stopped_by_a_misfit_lets_the_next_one_start():
    text = P.Area(0, 0, 1, 1).place(P.Text("incomprehensibilities"))
    s = P.Scene(fps=30)
    s.play(P.FadeIn(text))
    with pytest.raises(DiagnosticError):
        s.to_wire()
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        after = P.Scene(fps=30)
        after.play(P.FadeIn(P.Square()))
        after.to_wire()


# -- slots of a stated height ------------------------------------------------------------------
def fraction(size=48):
    return P.MathTex(r"x=\frac{a}{b}", font_size=size)


@pytest.mark.parametrize("make", [fraction, lambda: P.Tex(r"one\\two"), lambda: P.MathTable([[1, 2], [3, 4]])])
@pytest.mark.parametrize("said", ["height", "basis"])
def test_type_higher_than_the_slot_its_author_gives_it_is_named(make, said):
    a, b = make(), make()
    stack = P.Flex(a, P.Flex(b, direction="column"), direction="column", gap=.05)
    stack.layout(a, **{said: .1})
    assert "high where there is 0.10" in misfit(page().area("math").place(stack))
    stack = P.Flex(b := make(), direction="column")
    stack.layout(b, **{said: 2.5})
    assert misfit(page().area("math").place(stack)) is None


@pytest.mark.parametrize("tracks, inside", [((.3, .3, "1fr"), False), ((1., 1., "1fr"), True), (("auto", .3, 1.2), True)])
def test_an_item_higher_than_the_tracks_of_its_cells_is_named(tracks, inside):
    grid = P.Grid(P.Text("a"), fraction(), P.Text("Áj"), columns=1, rows=tracks, height=4)
    if tracks[0] == "auto":
        grid.layout(grid[1], row_span=2, row=2)
        grid.layout(grid[2], row=1)
    found = misfit(page().area("math").place(grid))
    assert found is None if inside else "high where there is 0.30" in found


def test_letters_may_pass_the_line_of_a_slot_as_high_as_it():
    word = P.Text("Ájp")
    stack = P.Flex(word, P.Text("Ájp"), direction="column")
    stack.layout(word, height=.48)
    assert misfit(page().area("math").place(stack)) is None


def members_shown(made):
    """An object placed in an area too small for it, dropped, and one of its members."""
    whole, member = made()
    P.Area(0, 0, 1, 1).place(whole)
    return member


def paired(make):
    def made():
        long, short = P.Text("incomprehensibilities"), P.Text("b")
        return make(long, short), long
    return made


def labelled(long):
    brace = P.BraceLabel(P.Line(P.LEFT, P.RIGHT), long, label_constructor=P.Text)
    return brace, brace.label


def tabled():
    table = P.Table([["incomprehensibilities", "b"], ["c", "d"]])
    return table, table.get_entries()[1]


@pytest.mark.parametrize("made", [
    paired(lambda a, b: P.VGroup(a, b).arrange(P.DOWN)), paired(lambda a, b: P.Group(a, b).arrange(P.DOWN)),
    paired(lambda a, b: P.VGroup(P.VGroup(a), b).arrange(P.DOWN)), paired(lambda a, b: P.Flex(a, b, direction="column")),
    paired(lambda a, b: P.Grid(a, b, columns=1)), tabled, lambda: labelled("incomprehensibilities"),
    lambda: ((v := P.Variable(3, P.Text("incomprehensibilities"))), v.value)],
    ids=["group", "Group", "nested", "flex", "grid", "table", "brace label", "variable"])
def test_a_misfit_is_said_when_only_members_of_what_was_placed_are_shown(made):
    import gc

    member = members_shown(made)
    gc.collect()
    s = P.Scene(fps=30)
    s.timeline = P.Sequential(P.Add(member), P.Wait(.1))
    with pytest.raises(DiagnosticError, match=r"AREA_MISFIT: 1 object does not fit its area\.\n.*wide where there is 1\.00"):
        s.to_wire()


def test_a_misfit_is_not_looked_for_once_it_is_gone():
    import gc

    from palladion.layout.fitting import refuse_misfits

    gc.collect()
    asked = []

    def handles():
        asked.append(1)
        return []

    refuse_misfits(handles)
    before = len(asked)  # another test may still hold one
    moved = P.Area(0, 0, 1, 1).place(P.Text("incomprehensibilities"))
    P.Area(0, 0, 9, 1).place(moved)
    gc.collect()
    refuse_misfits(handles)
    assert len(asked) == 2 * before
    wide = P.Area(0, 0, 1, 1).place(P.Text("incomprehensibilities"))
    copied = wide.copy()
    del wide
    gc.collect()
    refuse_misfits(handles)
    assert len(asked) == 2 * before + 1
    with pytest.raises(DiagnosticError, match="does not fit"):
        scene(copied).to_wire()


def test_a_label_that_follows_something_outside_is_told_so_when_it_is_placed_alone():
    dot = P.Dot()
    with pytest.raises(ValueError, match=r"place\(Text 'here'\): it follows what the Path .* draws"):
        page().area("math").place(P.Text("here").always.next_to(dot, P.DOWN))


def test_the_middle_of_an_area():
    top, _ = P.Area(-1., 0., 3., 4.).rows(2)
    assert top.get_center().tolist() == [1., 3., 0.]
