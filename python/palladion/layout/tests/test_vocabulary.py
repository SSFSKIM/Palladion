"""The container vocabulary (C3 V8, M2): `Flex` and `Grid` keywords, grid tracks, and
`layout(...)` for a container's own members and an item's, as the package carries them."""

from __future__ import annotations

import pytest

from palladion import expr as X
from palladion import timeline as TL
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex, Grid
from palladion.mobject import VMobject

from .wire import Package

T = fb.TrackSizing
A = fb.FlexAlign


def rect(w: float = 1.0, h: float = 1.0, key: str | None = None) -> VMobject:
    x, y = w / 2, h / 2
    return VMobject(key=key).set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])


def emitted(*handles) -> Package:
    s = TL.Scene(fps=30)
    s.add(*handles)
    return Package(s.to_wire())


# -- constructors ---------------------------------------------------------------------------

def test_todays_constructor_calls_emit_what_they_did() -> None:
    row = Flex(rect(key="a"), rect(key="b"), direction="column", wrap=True, align="center", justify="end", gap=0.5,
               padding=0.25, key="row")
    grid = Grid(rect(key="c"), columns=2, rows=1, column_gap=0.1, row_gap=0.2, key="grid")
    p = emitted(row, grid)
    assert p.container("row") == {"direction": fb.FlexDirection.Column, "wrap": True, "align": A.Center,
                                  "justify": fb.FlexJustify.End, "gap": 0.5, "padding": 0.25}
    assert p.container("grid") == {"columns": 2, "rows": 1, "column_gap": 0.1, "row_gap": 0.2}  # no new member
    assert p.item("a") is None and p.item("c") is None


def test_a_containers_own_size_and_the_grids_members_are_keywords() -> None:
    row = Flex(rect(), width=6.0, height=X.time(), key="row")
    grid = Grid(rect(key="t"), rect(key="e"), columns=("auto", "1fr", 2.5, "min", "max", "0.5fr"),
                rows=["auto", 1], areas=["t t t t t t", "e . . . . ."], width=7, padding=0.3, align="baseline",
                justify="center", key="grid")
    p = emitted(row, grid)
    assert p.container("row")["width"] == 6.0 and p.container("row")["height"] == "expr"
    g = p.container("grid")
    assert g["columns"] == 6 and g["rows"] == 2
    assert g["column_tracks"] == ((T.Auto, 0.0), (T.Fraction, 1.0), (T.Fixed, 2.5), (T.MinContent, 0.0),
                                  (T.MaxContent, 0.0), (T.Fraction, 0.5))
    assert g["row_tracks"] == ((T.Auto, 0.0), (T.Fixed, 1.0))
    assert g["areas"] == ("t t t t t t", "e . . . . .")
    assert (g["width"], g["padding"], g["align"], g["justify_items"]) == (7.0, 0.3, A.Baseline, A.Center)


@pytest.mark.parametrize("bad", ["fr", "0fr", "-1fr", "1 fr x", "auto-fit", -1.0, float("inf"), None, True])
def test_a_track_that_is_none_of_the_forms_is_refused_naming_them(bad) -> None:
    with pytest.raises((ValueError, TypeError), match=r'"auto", a length.*"1fr"|"<n>fr".*"min".*"max"'
                                                      r'|finite and >= 0'):
        Grid(columns=("auto", bad))


def test_a_column_count_or_tracks_is_one_keyword() -> None:
    with pytest.raises(TypeError, match="a count of tracks, or the tracks as a list or tuple"):
        Grid(columns="auto 1fr")
    with pytest.raises(TypeError, match="whole number"):
        Grid(columns=True)
    for bad in (2.0, "2"):
        with pytest.raises(TypeError, match="a count of tracks, or the tracks as a list or tuple"):
            Grid(columns=bad)  # a count is whole; a length alone is no track list


def test_a_refused_constructor_owns_nothing() -> None:
    a = rect()
    with pytest.raises(ValueError):
        Flex(a, direction="diagonal")
    with pytest.raises(TypeError, match="wrap is True or False"):
        Flex(a, wrap=1)
    Flex(a)  # a is free to join another container


# -- layout(...) -----------------------------------------------------------------------------

def test_layout_sets_the_containers_own_members_and_chains() -> None:
    row = Flex(rect(key="a"), gap=0.2, width=3.0, key="row")
    assert row.layout(gap=0.8, direction="column").layout(width=None, wrap=True) is row
    p = emitted(row).container("row")
    assert (p["direction"], p["wrap"], p["gap"], "width" in p) == (fb.FlexDirection.Column, True, 0.8, False)
    grid = Grid(rect(key="c"), columns=("auto", "1fr"), key="grid")
    grid.layout(columns=3, rows=("2fr",), justify="end", areas=["c c c"])
    g = emitted(grid).container("grid")
    assert (g["columns"], g.get("column_tracks"), g["rows"], g["row_tracks"]) == (3, None, 1, ((T.Fraction, 2.0),))
    assert (g["justify_items"], g["areas"]) == (A.End, ("c c c",))


def test_layout_with_an_item_sets_what_the_item_states() -> None:
    a, b, inner = rect(key="a"), rect(key="b"), Flex(rect(), key="inner")
    grid = Grid(a, b, inner, columns=2, key="grid")
    grid.layout(a, grow=1, shrink=0.5, basis=2.0, align="center", justify="end", area="title", width=3.0,
                height=X.time()).layout(b, column=1, row=2, column_span=2, row_span=1, in_flow=False)
    grid.layout(inner, align="stretch")
    s = TL.Scene(fps=30)
    s.add(grid)
    p = Package(s.to_wire())
    assert p.item("a") == {"grow": 1.0, "shrink": 0.5, "basis": 2.0, "align_self": fb.ItemAlign.Center,
                           "justify_self": fb.ItemAlign.End, "area": "title", "width": 3.0, "height": "expr"}
    assert p.item("b") == {"in_flow": False, "column": 1, "row": 2, "column_span": 2, "row_span": 1}
    assert p.item("inner") == {"align_self": fb.ItemAlign.Stretch}
    grid.layout(a, area=None, width=None, basis=None)  # absent again
    assert set(Package(s.to_wire()).item("a")) == {"grow", "shrink", "align_self", "justify_self", "height"}


def test_what_layout_refuses_names_the_form_to_write() -> None:
    a, stray, inner = rect(key="a"), rect(key="stray"), Flex(rect(), key="inner")
    row = Flex(a, inner, key="row")
    with pytest.raises(ValueError, match=r"not an item of Flex 'row'.*row\.add\(item\)"):
        row.layout(stray, grow=1)
    with pytest.raises(ValueError, match=r"takes grow, shrink.*not 'colour'"):
        row.layout(a, colour=1)
    with pytest.raises(ValueError, match=r"gap is the container's own member.*row\.layout\(gap=\.\.\.\)"):
        row.layout(a, gap=1)
    with pytest.raises(ValueError, match=r"grow is an item's member.*row\.layout\(item, grow=\.\.\.\)"):
        row.layout(grow=1)
    with pytest.raises(ValueError, match=r"place in the flow is not a member.*row\.reorder"):
        row.layout(a, order=2)
    with pytest.raises(ValueError, match=r"Flex 'inner' is itself a container.*inner\.layout\(width=\.\.\.\)"):
        row.layout(inner, width=2.0)
    with pytest.raises(TypeError, match="in_flow of .* is True or False"):
        row.layout(a, in_flow=0)
    with pytest.raises(ValueError, match="area=None"):
        Grid(c := rect(), columns=1).layout(c, area="")
    with pytest.raises(ValueError, match="takes columns, rows"):
        Grid(columns=1).layout(wrap=True)


def test_a_refused_layout_changes_nothing() -> None:
    a = rect(key="a")
    row = Flex(a, gap=0.5, key="row")
    row.layout(a, grow=2)
    with pytest.raises(ValueError):
        row.layout(gap=1.0, direction="diagonal")
    with pytest.raises(ValueError):
        row.layout(a, shrink=1.0, grow=-1)
    p = emitted(row)
    assert p.container("row")["gap"] == 0.5 and p.container("row")["direction"] == fb.FlexDirection.Row
    assert p.item("a") == {"grow": 2.0}


def test_layout_after_the_timeline_names_the_animate_form() -> None:
    a = rect()
    row = Flex(a)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.shift((1, 0, 0)))
    with pytest.raises(DiagnosticError, match=r"mob\.animate\.layout\(\.\.\.\)") as e:
        row.layout(gap=1.0)
    assert e.value.code == "BASE_EDIT_AFTER_TIMELINE"


@pytest.mark.parametrize("bad", [iter(["auto", "1fr"]), {"auto"}, (t for t in ["auto"])])
def test_tracks_and_areas_are_a_list_or_tuple(bad) -> None:
    with pytest.raises(TypeError, match="a list or tuple"):
        Grid(columns=bad)
    with pytest.raises(TypeError, match="a list or tuple"):
        Grid(columns=1, areas=bad)


def test_tracks_and_areas_are_taken_once_as_a_tuple() -> None:
    columns, areas = ["auto", "1fr"], ["a b"]
    grid = Grid(rect(key="a"), columns=columns, areas=areas, key="grid")
    columns.append("min")
    areas.append("c d")
    g = emitted(grid).container("grid")
    assert (g["columns"], len(g["column_tracks"]), g["areas"]) == (2, 2, ("a b",))


def test_an_items_members_are_not_edited_once_the_timeline_has_taken_it() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    a = rect(key="a")
    row = Flex(a, rect(key="b"), key="row")
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(a.animate.shift((1, 0, 0)))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        row.layout(a, width=4.0)
    assert a.node.layout_item is None


def test_a_recursive_shuffle_is_decided_by_its_seed_alone() -> None:
    import random

    from palladion.core import Group
    from palladion.mobject.owner import Owner

    def order(global_seed: int) -> list:
        random.seed(global_seed)
        parts = [rect(key=f"p{i}") for i in range(6)]
        holder = Owner(Group(key="holder"), *parts)  # an owner, not a container: its own shuffle
        row = Flex(holder, rect(key="x"), key="row")
        row.shuffle(recursive=True, seed=1)
        after = random.random()
        random.seed(global_seed)
        return [p.node.key for p in holder.submobjects], after == random.random()

    (first, untouched), (second, _) = order(0), order(12345)
    assert first == second and untouched  # the seed decides it, and the process's generator is left alone
