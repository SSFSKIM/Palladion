"""Tables as collections (C3 AD2, AD5, Z4; V6 M3): an entry is in its row and its column at
once, an edit through either is the entry's own in scene coordinates, a table whose rows
appear one at a time keeps every slot from the start, and what a table makes is keyed
from its key. Placement against Manim is `test_table_goldens.py`."""

from __future__ import annotations

import importlib.util
from pathlib import Path

import numpy as np
import pytest

from palladion.animation import FadeIn
from palladion.core import Node
from palladion.geometry import Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import RecordedBoxes, using_measure_provider
from palladion.table import MathTable, MobjectTable, Table
from palladion.text import Text
from palladion.theme.constants import RIGHT, UP
from palladion.timeline import Scene, Sequential

_spec = importlib.util.spec_from_file_location("v6_owners", Path(__file__).resolve().parents[2] / "tex" / "tests" /
                                               "owners.py")
OW = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(OW)


@pytest.fixture(autouse=True)
def boxes():
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))) as provider:
        yield provider


def test_an_entry_is_in_its_row_and_its_column_and_an_edit_through_either_is_its_own() -> None:
    t = Table([["a", "b", "c"], ["d", "e", "f"]], row_labels=[Text("R1"), Text("R2")],
              col_labels=[Text("C1"), Text("C2"), Text("C3")])
    t.shift(2 * RIGHT)
    rows, columns = t.get_rows(), t.get_columns()
    e = t.get_entries_without_labels((2, 3))
    assert rows[2][3] is e and columns[3][2] is e and t.get_entries((3, 4)) is e
    label = t.get_row_labels()[1]
    assert rows[2][0] is label and columns[0][2] is label
    before, col_before = e.get_center(), columns[3].get_center()
    rows[2].shift(UP)  # through the row: the column holding the entry sees it moved
    np.testing.assert_allclose(columns[3][2].get_center(), before + UP, atol=1e-12)
    # e stays the column's lowest member (rows are more than 1 apart): its bottom rose by 1
    columns[3].scale(2)  # through the column, about the column's centre in scene coordinates
    np.testing.assert_allclose(columns[3].get_center(), col_before + UP / 2, atol=1e-12)
    assert e.width == pytest.approx(2 * t.get_entries_without_labels((1, 1)).width)


def test_a_table_keys_what_it_makes_and_keeps_the_authors_keys() -> None:
    t = Table([["a", "b"], ["c", "d"]], col_labels=[Text("x", key="cx"), Text("y")], include_outer_lines=True,
              key="t")
    assert [m.key for m in t.get_entries_without_labels()] == ["t.entry.1.1", "t.entry.1.2", "t.entry.2.1",
                                                              "t.entry.2.2"]
    assert [m.key for m in t.get_col_labels()] == ["cx", None]
    assert [m.key for m in t.get_horizontal_lines()] == [f"t.horizontal_line.{n}" for n in range(4)]
    assert [m.key for m in t.get_vertical_lines()] == [f"t.vertical_line.{n}" for n in range(3)]
    t.add_highlighted_cell((2, 1)).add_highlighted_cell((2, 1))
    assert [m.key for m in t.submobjects[:2]] == ["t.highlight.2.1.2", "t.highlight.2.1"]
    assert t.get_entries((2, 1)).background_rectangle is t.submobjects[0]
    assert t.get_cell((1, 1)).key is None and t.get_highlighted_cell((1, 1)).key is None
    plain = Table([["a"]])
    assert plain.get_entries()[0].key is None
    squares = [[Square(key="mine"), Square()]]
    assert [m.key for m in MobjectTable(squares, key="m").get_entries()] == ["mine", None]


def test_a_converter_is_given_the_entry_key_only_when_it_takes_one() -> None:
    """D: keys are given at construction or not at all. A converter whose signature takes
    `key` (by name or `**kwargs`) is passed the entry's derived key, so what it makes keys
    its own pieces from it; any other is called as Manim calls it and what it returns
    stays as it is: a collection, an author's subclass taking only the source, an existing
    mobject a converter returns, an author's mobject passed through."""
    from palladion.geometry import Vector
    from palladion.mobject import VGroup
    from palladion.tex import MathTex

    vectors = Table([[RIGHT]], element_to_mobject=Vector, key="t")
    v = vectors.get_entries()[0]
    assert (v.key, v.tip.key) == ("t.entry.1.1", "t.entry.1.1.tip")

    class Plain(MathTex):
        def __init__(self, source):
            super().__init__(source)

    t = MobjectTable([[Square()]], element_to_mobject=VGroup, key="t")
    assert isinstance(t.get_entries()[0], VGroup) and t.get_entries()[0].key is None
    assert Table([["a", "b"]], element_to_mobject=Plain, key="p").get_entries()[1].key is None
    q = Square()
    assert Table([["a"]], element_to_mobject=lambda _: q, key="r").get_entries()[0] is q and q.key is None
    MobjectTable([[q]], key="a")
    MobjectTable([[q]], key="b")
    assert q.key is None
    assert MobjectTable([[q]], element_to_mobject=lambda m, **kw: m, key="c").get_entries()[0] is q
    assert q.key is None


def test_style_keywords_are_the_kernels_own_setters() -> None:
    t = Table([["a"]], background_stroke_opacity=0.25, color="#FF0000", z_index=2)
    assert t.z_index == 2
    with pytest.raises(TypeError):
        Table([["a"]], not_a_style=1)


_COPY_HOOK = pytest.mark.xfail(strict=True, reason="a copy of a node-less handle keeps its key: the kernel's copy has "
                                                   "no hook a collection can clear it in (copying.copy_handle)")


@_COPY_HOOK
def test_a_copy_of_a_keyed_table_is_unkeyed_alone_and_inside_a_copied_group(pld_ir) -> None:
    from palladion.mobject import VGroup

    t = Table([["a", "b"]], key="T")
    alone, grouped = t.copy(), VGroup(t).copy()[0]
    assert (alone.key, grouped.key) == (None, None)
    for table in (t, alone, grouped):
        table.add_highlighted_cell((1, 1))
    s = Scene(fps=30)
    s.add(t, alone, grouped)
    p = pld_ir.build(s)
    assert p.returncode == 0, p.stderr


def test_create_waits_for_the_animations_and_says_so_at_the_authors_line() -> None:
    t = Table([["a"]])
    with pytest.raises(DiagnosticError) as info:
        t.create()
    assert info.value.code == "MANIM_IDIOM" and info.value.file == __file__


def _rows_one_at_a_time(table) -> Scene:
    s = Scene(fps=30)
    s.add(*table.get_horizontal_lines(), *table.get_vertical_lines())
    rows = table.get_rows()
    s.timeline = Sequential(FadeIn(rows[0], run_time=1, key="row0"),
                            *(FadeIn(r, run_time=1, key=f"row{k}").at(2.0 * k) for k, r in enumerate(rows[1:], start=1)))
    return s


def test_rows_introduced_at_cues_keep_every_slot_from_the_start(monkeypatch) -> None:
    """AD5: presence is per node. Each entry is hidden until its own row's introduction
    (one presence step, in the interval of the FadeIn of its row, top row first), the
    lines are on screen from the start, and no entry is placed again: every slot is the
    one the table had when it was made."""
    t = MathTable([["a", "b"], ["c", "d"], ["e", "f"]], include_outer_lines=True, key="t")
    slots = {e.key: e.get_center().copy() for e in t.get_entries()}
    steps: dict[str, list] = {}
    tween = Node.tween

    def record(node, prop, **kw):
        if prop == "visible":
            steps.setdefault(node.key, []).append(kw["during"].label)
        return tween(node, prop, **kw)

    monkeypatch.setattr(Node, "tween", record)
    _rows_one_at_a_time(t).to_wire()
    assert steps == {f"t.entry.{i}.{j}": [f"row{i - 1}"] for i in (1, 2, 3) for j in (1, 2)}  # lines: none
    for e in t.get_entries():
        np.testing.assert_array_equal(e.get_center(), slots[e.key])
    rows = t.get_rows()
    assert [r.get_center()[1] for r in rows] == sorted((r.get_center()[1] for r in rows), reverse=True)


def test_rows_introduced_at_cues_on_the_built_timeline(pld_ir) -> None:
    """The same on what `pld-ir` builds and evaluates: before the second row's cue only
    the lines and the top row are drawn; after it the second row too, each entry drawn
    in the slot it had from the start, and nothing already drawn drawn anywhere else."""
    cells = [[Square(0.5, key=f"s{i}{j}") for j in range(2)] for i in range(2)]
    t = MobjectTable(cells, include_outer_lines=True, key="t")
    top, second = {"s00", "s01"}, {"s10", "s11"}
    assert cells[0][0].get_center()[1] > cells[1][0].get_center()[1]  # row 0 is the top row
    p = pld_ir.build(_rows_one_at_a_time(t))
    assert p.returncode == 0, p.stderr
    lines = {f"t.horizontal_line.{n}" for n in range(3)} | {f"t.vertical_line.{n}" for n in range(3)}
    at = {k: pld_ir.draws(k) for k in (0, 15, 59, 61, 90)}
    assert at[0].keys() == lines  # the top row fades in from opacity 0
    assert at[15].keys() == at[59].keys() == lines | top
    assert at[61].keys() == at[90].keys() == lines | top | second
    assert at[0].items() <= at[15].items() and at[59].items() <= at[61].items() and at[61] == at[90]


def _squares() -> MobjectTable:
    return MobjectTable([[Square(1.0), Square(0.5)], [Square(0.7), Square(1.2)]], include_outer_lines=True,
                        key="t")


@pytest.mark.parametrize("place", OW.PLACEMENTS)
def test_cells_and_lines_are_where_manims_are_relative_to_the_entries_under_any_placement(place) -> None:
    """Z4: an accessor builds from the members in the frame they share, so under an owner a
    cell, a highlighted cell and the lines are the unowned table's, mapped by the owner."""
    ref, t = _squares(), _squares()
    affine = OW.PLACEMENTS[place](t, t.get_entries()[0])
    for pos in ((1, 1), (2, 2), (1, 2)):
        OW.assert_mapped(t.get_cell(pos), ref.get_cell(pos), affine, f"cell {pos}")
        OW.assert_mapped(t.get_highlighted_cell(pos), ref.get_highlighted_cell(pos), affine, f"highlight {pos}")
    for got, want in zip([*t.get_horizontal_lines(), *t.get_vertical_lines()],
                         [*ref.get_horizontal_lines(), *ref.get_vertical_lines()], strict=True):
        OW.assert_mapped(got, want, affine, "line")


@pytest.mark.parametrize("place", OW.PLACEMENTS)
def test_an_added_highlight_draws_where_the_detached_one_reads(place) -> None:
    ref, t = _squares(), _squares()
    affine = OW.PLACEMENTS[place](t, t.get_entries()[0])
    detached = t.get_highlighted_cell((2, 1))
    t.add_highlighted_cell((2, 1))
    ref.add_highlighted_cell((2, 1))
    np.testing.assert_allclose(t.submobjects[0].get_all_points(), detached.get_all_points(), rtol=0, atol=1e-9)
    OW.assert_mapped(t.submobjects[0], ref.submobjects[0], affine)
