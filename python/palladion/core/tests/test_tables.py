"""Tables of rows: what a wire says of one, that the build takes it, what a copy reads, and what one frame needs."""

from __future__ import annotations

import subprocess

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import Group, Scene, Table, Tracker
from palladion.core.scene import SceneInvalid
from palladion.core.tables import NUMBER
from palladion.core.tests.test_lights import package
from palladion.core.tests.test_one_frame import PLD_IR
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.core.tests.test_reach import _reached, _scene
from palladion.ir import schema_fb as fb

STEP = 705_600_000 // 24


def flock(wind) -> Table:
    t = Table(3, numbers=[10, 11, 40], step=STEP, time=E.time() * .5)
    t.constant("size", np.array([1, 2, 3], np.float32))
    t.sampled("place", 3, "place", rate="speed")
    t.sampled("speed", 3)
    t.formula("tint", (t.cell("size") / 3, t.cell("place", 2, row=t.row() - 1), wind), "color")
    t.formula("name", t.cell(NUMBER, row=2))
    t.sample({"place": np.zeros((2, 2, 3)), "speed": np.ones((2, 2, 3))}, rows=[0, 2], count=2)
    t.sample({"place": np.ones((3, 3)), "speed": np.ones((3, 3))})
    return t


def build(s: Scene, folder) -> str:
    if not PLD_IR.exists():
        pytest.skip("no pld-ir built")
    (folder / "s.wire").write_bytes(s.to_wire())
    p = subprocess.run([str(PLD_IR), "build", str(folder / "s.wire"), "-o", str(folder / "s.pldn")], capture_output=True, text=True)
    return "" if p.returncode == 0 else p.stdout + p.stderr


def test_a_table_is_written_and_built(tmp_path) -> None:
    s = Scene(fps=10)
    s.beat(1)
    wind = Tracker()
    wind.value = (.5, 0)
    t = flock(wind.read("value"))
    s.add(t, wind)
    comp = package(s).Composition()
    at = next(i for i, n in enumerate(nodes_of(s)) if n.KindType() == fb.NodeKind.Table)
    got = kind_of(nodes_of(s)[at], fb.Table)
    assert (got.Rows(), got.SampleStep()) == (3, STEP)
    assert [nodes_of(s)[at].Properties(i).Id() for i in range(nodes_of(s)[at].PropertiesLength())] == [fb.PropertyId.SampleTime]
    columns = [got.Columns(i) for i in range(got.ColumnsLength())]
    assert [(c.Name(), c.Kind(), c.Width(), c.Source()) for c in columns] == [
        (b"size", fb.ColumnKind.Number, 1, fb.ColumnSource.Constant), (b"place", fb.ColumnKind.Place, 3, fb.ColumnSource.Sampled),
        (b"speed", fb.ColumnKind.Number, 3, fb.ColumnSource.Sampled), (b"tint", fb.ColumnKind.Color, 3, fb.ColumnSource.Formula),
        (b"name", fb.ColumnKind.Number, 1, fb.ColumnSource.Formula)]
    assert [c.Rate() for c in columns] == [0xFFFFFFFF, 2] + [0xFFFFFFFF] * 3
    samples = [got.Samples(i) for i in range(got.SamplesLength())]
    assert [(x.Count(), x.ValuesLength(), x.Rows() is None) for x in samples] == [(2, 2, False), (1, 2, True)]
    reads = [comp.ColumnReads(i) for i in range(comp.ColumnReadsLength())]
    assert [(r.Table(), r.Column(), r.Component()) for r in reads] == [(at, 0, 0), (at, 1, 2), (at, 0, NUMBER)]
    assert build(s, tmp_path) == ""


def test_what_the_arrays_hold_is_the_builds_to_refuse(tmp_path) -> None:
    s = Scene(fps=10)
    s.beat(1)
    t = Table(2)
    t.constant("size", [1, np.inf])
    s.add(t)
    assert "TABLE_INVALID" in (said := build(s, tmp_path)) and "holds a value that is not finite, value 1" in said


def test_arrays_of_another_shape_are_refused_as_they_are_given() -> None:
    t = Table(2)
    with pytest.raises(ValueError, match="'size' has 3 rows, and the table 2"):
        t.constant("size", [1, 2, 3])
    t.sampled("place", 2)
    with pytest.raises(ValueError, match="a value for each sampled column"):
        t.sample({})
    with pytest.raises(ValueError, match="for 1 samples of 1 rows, 2 wide"):
        t.sample({"place": [(0, 0), (1, 1)]}, rows=[1])
    with pytest.raises(ValueError, match="no column 'colour': it has place"):
        t.cell("colour")


def test_a_copys_formula_reads_the_copy() -> None:
    nodes = Table(2)
    nodes.constant("place", [0, 1])
    edges = Table(1)
    edges.formula("end", nodes.cell("place", row=1) + edges.cell(NUMBER))
    alone, both = edges.copy(), Group(nodes, edges).copy()

    def reads(t: Table) -> list:
        g = E.Graph()
        g.index(t.columns[0].formula[0])
        return [c.table for c in g.columns]

    assert [a is b for a, b in zip(reads(alone), (nodes, alone), strict=True)] == [True, True]
    assert [a is b for a, b in zip(reads(both.children[1]), both.children, strict=True)] == [True, True]


def test_a_table_that_is_not_on_the_scene_is_named() -> None:
    s = Scene()
    away = Table(1)
    away.constant("size", [1])
    here = Table(1)
    here.formula("size", away.cell("size", row=0))
    s.add(here)
    with pytest.raises(SceneInvalid, match="a value of a table, Table.size.0., is Table"):
        s.to_wire()


def test_a_frame_needs_what_a_tables_formulas_read() -> None:
    wind, other, away = Tracker(), Tracker(), Table(1)
    away.formula("push", wind.read("value"))
    t = Table(1)
    t.formula("place", away.cell("push", row=0))
    hidden = Group(wind, away, other)
    hidden.visible = 0.0
    s, _ = _scene(1, t, hidden)
    kept = _reached(s, 0).nodes
    assert [id(n) in kept for n in (t, away, wind, other)] == [True, True, True, False]
