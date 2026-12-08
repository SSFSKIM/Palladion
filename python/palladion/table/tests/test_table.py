"""Tables as collections (C3 AD2, AD5, Z4; V6 M3): an entry is in its row and its column at
once, an edit through either is the entry's own in scene coordinates, a table whose rows
appear one at a time keeps every slot from the start, and what a table makes is keyed
from its key. Placement against Manim is `test_table_goldens.py`."""

from __future__ import annotations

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


def test_create_waits_for_the_animations_and_says_so_at_the_authors_line() -> None:
    t = Table([["a"]])
    with pytest.raises(DiagnosticError) as info:
        t.create()
    assert info.value.code == "MANIM_IDIOM" and info.value.file == __file__


def _rows_one_at_a_time(table) -> Scene:
    s = Scene(fps=30)
    s.add(*table.get_horizontal_lines(), *table.get_vertical_lines())
    rows = table.get_rows()
    s.timeline = Sequential(FadeIn(rows[0], run_time=1), *(FadeIn(r, run_time=1).at(2.0 * k)
                                                           for k, r in enumerate(rows[1:], start=1)))
    return s


def test_rows_introduced_at_cues_keep_every_slot_from_the_start(monkeypatch) -> None:
    """AD5: presence is per node. Each entry is hidden until its own row's introduction
    (one presence step, in that row's interval), the lines are on screen from the start,
    and no entry is placed again: every slot is the one the table had when it was made."""
    t = MathTable([["a", "b"], ["c", "d"], ["e", "f"]], include_outer_lines=True, key="t")
    slots = {e.key: e.get_center().copy() for e in t.get_entries()}
    steps: dict[str, list] = {}
    tween = Node.tween

    def record(node, prop, **kw):
        if prop == "visible":
            steps.setdefault(node.key, []).append(kw["during"])
        return tween(node, prop, **kw)

    monkeypatch.setattr(Node, "tween", record)
    _rows_one_at_a_time(t).to_wire()
    rows = [[e.key for e in r] for r in t.get_rows()]
    assert sorted(steps) == sorted(k for r in rows for k in r)  # the lines have none
    assert all(len(v) == 1 for v in steps.values())
    intervals = [{id(steps[k][0]) for k in r} for r in rows]
    assert all(len(i) == 1 for i in intervals) and len(set.union(*intervals)) == 3
    assert {e.key: e.get_center() for e in t.get_entries()}.keys() == slots.keys()
    for e in t.get_entries():
        np.testing.assert_array_equal(e.get_center(), slots[e.key])


def test_rows_introduced_at_cues_on_the_built_timeline(pld_ir) -> None:
    """The same on what `pld-ir` builds and evaluates: before the second row's cue only
    the lines and the first row are drawn; after it every entry is, and nothing already
    drawn is drawn anywhere else."""
    cells = [[Square(0.5, key=f"s{i}{j}") for j in range(2)] for i in range(2)]
    t = MobjectTable(cells, include_outer_lines=True, key="t")
    p = pld_ir.build(_rows_one_at_a_time(t))
    assert p.returncode == 0, p.stderr
    lines = pld_ir.draws(0)
    assert len(lines) == 6  # the first row fades in from opacity 0
    first, before_cue, after_cue, end = (pld_ir.draws(k) for k in (15, 59, 61, 90))
    assert first.keys() == before_cue.keys() and len(first) == 8 and lines.items() <= first.items()
    assert first.items() <= after_cue.items() and len(after_cue) == 10 and after_cue == end
