"""Numbers on a grid as a node: what a wire says of one, that the build takes it, and what is refused as it is given."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import Scene, Shader
from palladion.core.fields import Axis, SampledField
from palladion.core.tables import Table
from palladion.core.tests.test_paints import kind_of, nodes_of
from palladion.core.tests.test_tables import build
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.ir import schema_fb as fb

STEP = 705_600_000 // 24


def gas() -> SampledField:
    f = SampledField(Axis(4, -1, .5), Axis(3, 1, -1, "mirror"), Axis(2, 0, 1, "repeat"), step=STEP, flow="velocity")
    f.constant("ground", np.arange(24, dtype=np.float16).reshape(2, 3, 4))
    f.sampled("heat")
    f.sampled("velocity", 3)
    f.sample({"heat": np.zeros((5, 2, 3, 4)), "velocity": np.ones((5, 2, 3, 4, 3), np.float32)}, count=5)
    return f


def test_a_field_is_written_and_built(tmp_path) -> None:
    s, f = Scene(fps=10), gas()
    s.beat(1)
    s.add(f)
    at = next(n for n in nodes_of(s) if n.KindType() == fb.NodeKind.SampledField)
    got = kind_of(at, fb.SampledField)
    axes = [got.Axes(i) for i in range(got.AxesLength())]
    assert [(a.Count(), a.First(), a.Step(), a.Past()) for a in axes] == [
        (4, -1, .5, fb.Spread.Pad), (3, 1, -1, fb.Spread.Reflect), (2, 0, 1, fb.Spread.Repeat)]
    assert (got.ColumnsLength(), got.SamplesLength(), got.Samples(0).Count(), got.SampleStep(), got.Flow()) == (3, 1, 5, STEP, 2)
    assert [at.Properties(i).Id() for i in range(at.PropertiesLength())] == [fb.PropertyId.SampleTime]  # the scene's, by an expression
    assert build(s, tmp_path) == ""


def test_an_array_has_the_shape_of_the_grid_the_last_axis_first() -> None:
    f = SampledField(Axis(4, 0, 1), Axis(3, 0, 1))
    assert f.shape == (3, 4)
    f.constant("a", np.zeros((3, 4)))
    f.constant("b", np.zeros((3, 4, 2)))
    assert [c.width for c in f.columns] == [1, 2]
    with pytest.raises(ValueError, match="'c' is 3 by 4 numbers, not 4 by 3"):
        f.constant("c", np.zeros((4, 3)))
    with pytest.raises(TypeError, match="a formula reads the field"):
        f.formula("d", 1.0)
    with pytest.raises(ValueError, match="has no column 'e': it has a, b"):
        f.column("e")
    with pytest.raises(ValueError, match="1 to 3 axes"):
        SampledField()


def test_one_sample_may_leave_its_count_out() -> None:
    f = SampledField(Axis(3, 0, 1), Axis(2, 0, 1), step=STEP)
    f.sampled("a"), f.sampled("v", 2)
    for a, v in (((2, 3), (2, 3, 2)), ((1, 2, 3), (1, 2, 3, 2))):
        f.sample({"a": np.zeros(a), "v": np.zeros(v)})
    assert [(s.count, s.values["a"].shape, s.values["v"].shape) for s in f.samples] == [(1, (6, 1), (6, 2))] * 2


def test_small_numbers_take_two_bytes(tmp_path) -> None:
    t = Table(3)
    assert [t.constant(str(k), np.array([1, 2, 200], k)).values.dtype for k in (np.uint8, np.int16, np.float32, np.int64)] == [
        np.float16, np.float32, np.float32, np.float64]


def test_a_shader_that_reads_one_takes_it_into_the_scene() -> None:
    f = gas()
    e = Shader((("a.slang", "x"),), "E", textures={"heat": f.column("heat")})
    assert e.makers() == [f]


def test_a_formula_reads_a_column_at_a_place_and_a_moment():
    f = SampledField(Axis(5, 0.0, 1.0), step=FLICKS_PER_SECOND)
    f.sampled("a", 1)
    f.sample({"a": [[10.0 * t + x for x in range(5)] for t in range(3)]}, count=3)
    column = f.column("a")
    assert float(column.at(2.5, moment=1.5)) == 17.5
    assert float(column.at(99, moment=99)) == 24.0
    e = column.at(X.param(0))
    assert e.op == X.Op.Field and e.args[0] is X.param(0) and e.args[1].owner.node is f and e.has_time
    assert not column.at(X.param(0), moment=1).has_time
    with pytest.raises(ValueError, match="one for each axis"):
        column.at(1, 2)
    g = X.Graph()
    g.index(e), g.index(column.at(1, moment=2))
    assert len(g.columns) == 1 and len(g.reads) == 1


def waves(size=(8, 4)) -> tuple[SampledField, Shader]:
    f = SampledField(Axis(8, 0, .5, "repeat"), Axis(4, 0, .5, "repeat"))
    maker = Shader((("w.slang", "x"),), "Waves", size=size)
    f.made("height", maker, (-1, -2), (1, 2))
    return f, maker


def test_a_column_that_a_shader_makes_names_it_and_what_it_lies_between(tmp_path) -> None:
    s = Scene(fps=10)
    s.beat(1)
    f, maker = waves()
    s.add(maker, f)
    all_nodes = nodes_of(s)
    got = kind_of(next(n for n in all_nodes if n.KindType() == fb.NodeKind.SampledField), fb.SampledField).Columns(0)
    assert all_nodes[got.Maker()].KindType() == fb.NodeKind.Shader
    assert (got.Source(), got.Width(), list(got.LeastAsNumpy()), list(got.GreatestAsNumpy())) == (fb.ColumnSource.Made, 2, [-1, -2], [1, 2])
    assert f.makers() == [maker]


def test_what_a_shader_makes_no_script_reads_and_a_wrong_size_or_bound_is_refused() -> None:
    f, maker = waves()
    with pytest.raises(ValueError, match="'height' is made by a shader in each frame, so no script"):
        f.values(0, [0.], [0.])
    with pytest.raises(ValueError, match="of its texture's size"):
        waves((4, 8))
    for least, greatest in (((1, 0), (0, 1)), (0, (1, 2)), (0, float("inf"))):
        with pytest.raises(ValueError, match="its least and greatest are finite numbers"):
            f.made("b", maker, least, greatest)


@pytest.mark.parametrize("past", ["edge", "repeat", "mirror"])
def test_a_curve_is_the_same_by_the_samples_round_a_place_and_by_all_there_are(past, monkeypatch) -> None:
    from palladion.core import fields

    rng = np.random.default_rng(4)
    for counts in ((7,), (1,), (2, 5), (4, 3, 6)):
        f = SampledField(*(Axis(n, .5, -.25, past) for n in counts))
        f.constant("v", rng.integers(0, 4, (*f.shape, 2)).astype(float), between="curve")
        places = np.concatenate([rng.uniform(-4, 4, (400, len(counts))), .5 - .25 * rng.integers(-9, 15, (40, len(counts)))])
        both = []
        for least in (1e9, 0):  # until so much is read never all, or all at once
            monkeypatch.setattr(fields, "_kept", fields._Kept())
            monkeypatch.setattr(fields._kept, "of", lambda v, moment, work, _, make, least=least: None if work <= least else make())
            both.append(f.values(0, list(places.T)))
        np.testing.assert_array_equal(*both)
