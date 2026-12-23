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


def two():
    return P.VGroup(P.Square(key="sq"), P.Circle(key="ci").shift(3 * P.RIGHT))


APART = {
    "in a sequence": lambda g, a: P.Sequential(g[1].animate.shift(3 * P.RIGHT), g.animate.place_in(a)),
    "in a succession": lambda g, a: P.Succession(g[0].animate.scale(2), g.animate.place_in(a)),
    "one after the other in a lag": lambda g, a: P.LaggedStart(g[1].animate.shift(P.UP), g.animate.place_in(a), lag_ratio=1),
    "beside, and first": lambda g, a: P.Parallel(g[1].animate(run_time=1).shift(P.UP), P.Sequential(P.Wait(1), g.animate.place_in(a))),
    "left unknown": lambda g, a: P.Sequential(P.ApplyWave(g[1], rate_func=lambda t: t / 2), g.animate.place_in(a)),
}


@pytest.mark.parametrize("declared", [False, True])
@pytest.mark.parametrize("play", APART.values(), ids=list(APART))
def test_a_part_that_changes_between_the_line_and_the_start_is_refused(play, declared) -> None:
    s, g = P.Scene(fps=10), two()
    s.add(g)
    with pytest.raises(ValueError, match=r"(?s)place_in\(VGroup of 2.*in area 'a' were worked out.*first, in a play of its own"):
        if declared:
            s.timeline = play(g, page().area("a"))
            s.to_wire()
        else:
            s.play(play(g, page().area("a")))


WHOLE = {
    "moved": lambda g, a: P.Sequential(g.animate.shift(P.UP).scale(.5), g.animate.place_in(a)),
    "shown": lambda g, a: P.Sequential(P.FadeIn(g, shift=P.UP), g.animate.place_in(a)),
    "painted": lambda g, a: P.Sequential(g[1].animate.set_color(P.RED), g.animate.place_in(a)),
    "placed twice": lambda g, a: P.Sequential(g.animate.place_in(P.Area(1, 1, 3, 3, "x")), g.animate.place_in(a)),
    "a part changed after": lambda g, a: P.Sequential(g.animate.place_in(a), g[1].animate.shift(3 * P.RIGHT)),
}


@pytest.mark.parametrize("declared", [False, True])
@pytest.mark.parametrize("play", WHOLE.values(), ids=list(WHOLE))
def test_what_moves_as_one_first_still_ends_in_the_area(play, declared, pld_ir, tmp_path, monkeypatch) -> None:
    def made():
        s, g = P.Scene(fps=10), two()
        s.add(g)
        if declared:
            s.timeline = play(g, page().area("a"))
        else:
            s.play(play(g, page().area("a")))
        return s

    ev = _run(made(), tmp_path, pld_ir)
    p = np.concatenate([ev.points(k, len(ev.frames) - 1) for k in ("sq", "ci")])[:, :2]
    rest = box(page().area("a").place(two()))
    if play is not WHOLE["a part changed after"]:
        np.testing.assert_allclose([*p.min(axis=0), *p.max(axis=0)], rest, atol=1e-6)
    wire = made().to_wire()
    monkeypatch.setattr("palladion.layout.moving_in.check", lambda *a, **k: None)
    monkeypatch.setattr("palladion.layout.moving_in.check_timeline", lambda scene: None)
    assert made().to_wire() == wire


def ends_inside(parts, area) -> None:
    a = np.array([box(m) for m in parts])
    assert (a[:, :2] >= [area.x0 - 1e-3, area.y0 - 1e-3]).all() and (a[:, 2:] <= [area.x1 + 1e-3, area.y1 + 1e-3]).all()


@pytest.mark.parametrize("words", [False, True])
@pytest.mark.parametrize("change", [lambda m: m.animate.scale(1.5), lambda m: m.animate.shift(.3 * P.RIGHT), lambda m: m.animate.scale(.5)],
                         ids=["larger", "moved", "smaller"])
@pytest.mark.parametrize("align", [P.UL, P.ORIGIN, P.DR])
def test_a_layout_with_an_item_a_play_changed_ends_inside(words, change, align, pld_ir, tmp_path) -> None:
    items = [P.Text("two words", font_size=24) if words else P.Square(1), P.Square(1, key="sq")]
    s, row, area = P.Scene(fps=10), P.Flex(*items, gap=.2), P.Area(-6, -3, -2, 3, "a")
    s.add(row)
    s.play(change(row[1]))
    s.play(row.animate.place_in(area, align=align))
    ends_inside(row, area)
    said = box(row[1])
    p = _run(s, tmp_path, pld_ir).points("sq", 20)[:, :2]
    np.testing.assert_allclose([*p.min(axis=0), *p.max(axis=0)], said, atol=1e-6)


def test_the_items_of_a_layout_go_there_as_they_stand(pld_ir, tmp_path) -> None:
    area = P.Area(-6, -3, -3, 3, "a")
    s, row = P.Scene(fps=10), P.Flex(P.Square(1, key="first"), P.Square(1, key="second"), gap=.2)
    s.add(row)
    s.play(row[1].animate.scale(3))
    with pytest.raises(ValueError, match=r"Square in it would end .* past area 'a': a play has enlarged.*`P\.Group\(\*mob\[0\]\)"):
        P.Group(row).animate.place_in(area)
    s.play(P.Group(*row).animate.place_in(area))
    ends_inside(row, area)
    said = [box(m) for m in row]
    ev = _run(s, tmp_path, pld_ir)
    for key, there in zip(("first", "second"), said):
        p = ev.points(key, 20)[:, :2]
        np.testing.assert_allclose([*p.min(axis=0), *p.max(axis=0)], there, atol=1e-6)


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


# -- an object with updaters --------------------------------------------------------------------------
def dimmed(v, **_):
    """Its updater only paints it."""
    q = P.Square(1, key="sq")
    return P.VGroup(q.add_updater(lambda m: m.set_stroke(opacity=1 - v.get_value())), P.Circle(.3, key="ci").next_to(q, P.RIGHT))


def labelled(v, attached=True):
    """Its label keeps itself beside it."""
    q = P.Square(1, key="sq")
    c = P.Circle(.3, key="ci").next_to(q, P.RIGHT)
    return P.VGroup(q, c.add_updater(lambda m: m.next_to(q, P.RIGHT)) if attached else c)


def carried(make, items, declared):
    s, v = P.Scene(fps=10), P.ValueTracker(0)
    g = make(v)
    s.add(g, v)
    if declared:
        s.timeline = P.Sequential(*items(g, v))
    else:
        for x in items(g, v):
            s.play(x)
    return s


HERE = P.Area(-6, -3, -1, 0, "here")


def drawn_inside(s, tmp_path, pld_ir) -> None:  # noqa: F811
    ev = _run(s, tmp_path, pld_ir)
    p = np.concatenate([ev.points(k, len(ev.frames) - 1)[:, :2] for k in ("sq", "ci")])
    assert (p >= [HERE.x0 - 1e-6, HERE.y0 - 1e-6]).all() and (p <= [HERE.x1 + 1e-6, HERE.y1 + 1e-6]).all()


@pytest.mark.parametrize("declared", [False, True])
@pytest.mark.parametrize("make, before", [(dimmed, False), (dimmed, True), (labelled, False)],
                         ids=["painted", "painted before", "a label that follows"])
def test_an_updater_that_has_moved_nothing_yet_is_no_matter(make, before, declared, pld_ir, tmp_path) -> None:
    s = carried(make, lambda g, v: [*([v.animate.set_value(.5)] if before else []), g.animate.place_in(HERE)], declared)
    drawn_inside(s, tmp_path, pld_ir)


@pytest.mark.parametrize("declared", [False, True])
def test_an_updater_that_runs_before_it_starts_is_refused_at_its_line(declared, pld_ir, tmp_path) -> None:
    with pytest.raises(ValueError, match=r"place_in.* the updater at .*, attached at test_place_in.py:\d+, runs before it starts "
                                         r"and moves or sizes Circle 'ci', so it could end outside\. Place it first"):
        carried(labelled, lambda g, v: [P.Wait(.5), g.animate.place_in(HERE)], declared).to_wire()
    s = carried(lambda v: labelled(v, attached=False), lambda g, v: [
        P.Wait(.5), g.animate.place_in(HERE), P.AddUpdater(g[1], lambda m: m.next_to(g[0], P.RIGHT)),
        g[0].animate.shift(P.UP)], declared)
    ev = _run(s, tmp_path, pld_ir)
    sq, ci = (ev.points(k, len(ev.frames) - 1) for k in ("sq", "ci"))
    np.testing.assert_allclose(ci[:, 0].min() - sq[:, 0].max(), P.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, atol=1e-6)


@pytest.mark.parametrize("off", [False, True], ids=["", "and is off"])
def test_an_updater_that_has_moved_a_part_before_the_line_is_refused_at_its_line(off) -> None:
    s, g = P.Scene(fps=10), labelled(None)
    s.add(g)
    s.wait(.5)
    if off:
        s.play(P.ClearUpdaters(g[1]))
    with pytest.raises(ValueError, match=r"place_in.* attached at test_place_in.py:\d+, has moved or sized Circle 'ci' in a "
                                         r"play before it\. Place it first"):
        g.animate.place_in(HERE)
    wait = P.Scene(fps=10)  # what the message names
    g = labelled(None, attached=False)
    wait.add(g)
    wait.play(g.animate.place_in(HERE))
    wait.play(P.AddUpdater(g[1], lambda m: m.next_to(g[0], P.RIGHT)))
    wait.wait(.5)
    wait.to_wire()


def test_an_updater_attached_after_it_or_with_no_time_between(pld_ir, tmp_path) -> None:
    def follow(g):
        return P.AddUpdater(g[1], lambda m: m.next_to(g[0], P.RIGHT))

    for name, items in {"after": lambda g, v: [P.Wait(.5), g.animate.place_in(HERE), follow(g), P.Wait(.2)],
                        "just before": lambda g, v: [P.Wait(.5), follow(g), g.animate.place_in(HERE)]}.items():
        (tmp_path / name).mkdir()
        s = carried(lambda v: labelled(v, attached=False), items, True)
        drawn_inside(s, tmp_path / name, pld_ir)
