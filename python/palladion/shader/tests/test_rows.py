"""A row shader and its readers, as written for the build (not the build's reflection of the shader)."""

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.figures import vrm
from palladion.figures.tests.test_figures import small
from palladion.ir import schema_fb as fb

from .test_effects import NUMBERS, Wire

PLACE = ("place", (-1, -2, -3), (4, 5, 6))
THERE = ("whole", 0, 1)
NONE = 2**32 - 1


@pytest.fixture
def file(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    path = tmp_path / "ink.slang"
    path.write_text("""import palladion.shader;
struct Ink : IDataRow {
    struct Params { Points skin; Points cloth; Eye eye; float amount; };
    struct Row { uint there; float3 place; };
    static const uint run = 2;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        for (uint i = 0; i < run; ++i) {
            Row r; r.there = 1; r.place = float3(float(i), p.amount, 0.0); rows.put(i, r);
        }
    }
};
struct Path : IDataRow {
    struct Params { float amount; };
    struct Row { float3 tip; };
    static const uint run = 1;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        Row r; r.tip = float3(0.0, p.amount, 0.0); rows.put(0, r);
    }
};
""")
    return path


def mesh(offset=0):
    return P.Mesh.from_samples(24, np.array([np.eye(3), np.eye(3) + .1]) + offset, [(0, 1, 2)])


def indices(w, kind):
    return [i for i, n in enumerate(w.nodes) if n.KindType() == kind]


@pytest.mark.parametrize("at", [None, Fraction(1, 2)])
def test_a_table_in_row_order_and_its_inputs_survive_whole_and_one_frame_wires(file, at):
    s, cloth = P.Scene(), mesh()
    actor = P.Figure(str(vrm.Source(small(file.with_suffix(".vrm"))).write(file.parent / "actor")), alive=0)
    skin = actor.mesh("face")
    ink = P.ShaderRows(file, "Ink", count=4, columns={"there": THERE, "place": PLACE},
                       points={"skin": skin, "cloth": cloth}, frame=actor, line=[3, 3, 5, 5], amount=.25)
    a = P.Lines(ink, color=P.RED, stroke_width=2, closed=True)
    assert a.get_color() == P.RED and a.get_stroke_width() == 2
    s.add(actor, cloth, a, P.Lines(ink, color=P.BLUE))
    s.play(ink.animate.set(amount=.75))
    w = Wire(s, at=at)
    (table,) = indices(w, fb.NodeKind.Table)
    (maker,) = indices(w, fb.NodeKind.Shader)
    got = w.shader(maker)
    assert (got.Point(), got.Width(), got.Height(), got.TypeName()) == (fb.ShaderPoint.DataRow, 0, 0, b"Ink")
    assert w.fields(maker) == {("amount", 0): (.25,)}
    assert any(w.nodes[node].Parent() == maker and prop == NUMBERS for node, prop in w.tracks)
    surfaces = {w.table(i, fb.Surface).SourceType(): i for i in indices(w, fb.NodeKind.Surface)}
    body, dress = surfaces[fb.SurfaceSource.SkinnedMesh], surfaces[fb.SurfaceSource.SampledMesh]
    assert got.Frame() == w.nodes[body].Parent() != 0
    assert {p.Field(): p.Surface() for p in (got.Points(i) for i in range(got.PointsLength()))} == {b"skin": body, b"cloth": dress}
    t = w.table(table, fb.Table)
    assert (t.Rows(), t.ColumnsLength(), t.SamplesLength()) == (4, 3, 0)
    there, place, line = (t.Columns(i) for i in range(3))
    assert [(c.Name(), c.Source(), c.Maker(), c.Output(), c.Kind(), c.Width(), list(c.LeastAsNumpy()), list(c.GreatestAsNumpy()))
            for c in (there, place)] == [
        (b"there", fb.ColumnSource.Made, maker, 0, fb.ColumnKind.Whole, 1, [0], [1]),
        (b"place", fb.ColumnSource.Made, maker, 1, fb.ColumnKind.Place, 3, [-1, -2, -3], [4, 5, 6])]
    assert (line.Name(), line.Source(), line.Kind(), line.Maker()) == (b"line", fb.ColumnSource.Constant, fb.ColumnKind.Whole, NONE)
    assert list(fb.ColumnData.GetRootAs(w.wire.resources[line.Data().Index()][1]).DoublesAsNumpy()) == [3, 3, 5, 5]
    lines = [w.table(i, fb.Lines) for i in indices(w, fb.NodeKind.Lines)]
    assert [(l.Table(), l.Place(), l.Line(), l.Shown(), l.Closed()) for l in lines] == [(table, 1, 2, 0, True), (table, 1, 2, 0, False)]


def test_without_a_surface_a_frame_or_presence_and_with_a_copy(file):
    s = P.Scene()
    path = P.ShaderRows(file, "Path", count=2, columns={"tip": PLACE}, amount=0)
    other = path.copy().set(amount=1)
    s.add(P.Lines(path, place="tip"), P.Lines(other, place="tip"))
    s.wait(1)
    w = Wire(s)
    lines = [w.table(i, fb.Lines) for i in indices(w, fb.NodeKind.Lines)]
    assert [(l.Place(), l.Shown(), l.Line()) for l in lines] == [(0, NONE, NONE)] * 2
    shaders = [w.table(l.Table(), fb.Table).Columns(0).Maker() for l in lines]
    assert [w.fields(i)["amount", 0] for i in shaders] == [(0,), (1,)]
    assert [(w.shader(i).PointsLength(), w.shader(i).Frame()) for i in shaders] == [(0, NONE)] * 2


def test_the_same_lines_read_ordinary_rows():
    s = P.Scene()
    rows = P.Rows(place=np.eye(3), shown=[1, 0, 1], line=[1, 1, 2])
    s.add(P.Lines(rows))
    s.wait(1)
    w = Wire(s)
    (i,) = indices(w, fb.NodeKind.Lines)
    l = w.table(i, fb.Lines)
    assert (l.Place(), l.Shown(), l.Line()) == (0, 1, 2) and not indices(w, fb.NodeKind.Shader)


@pytest.mark.parametrize("given, says", [
    (dict(count=0), "count"), (dict(count=2.5), "count"), (dict(columns={}), "columns"),
    (dict(columns={"tip": ("place", 0, 1)}), "tip"),
    (dict(columns={"tip": ("number", (0, 1), (2,))}), "tip"),
    (dict(columns={"tip": ("number", 2, 1)}), "tip"), (dict(columns={"tip": ("number", 0, np.inf)}), "tip"),
    (dict(columns={"tip": ("unknown", 0, 1)}), "unknown"),
    (dict(columns={"there": ("whole", 1, 1)}), "there"), (dict(columns={"there": ("number", 0, 1)}), "there"),
    (dict(line=[0, 1, 1]), "line"), (dict(line=[0, 1.5]), "line"), (dict(frame=0), "frame"),
    (dict(points={"skin": None}), "skin"),
])
def test_unsupported_declarations_name_the_problem(file, given, says):
    with pytest.raises((ValueError, TypeError), match=says):
        P.ShaderRows(file, "Path", **dict(count=2, columns={"tip": PLACE}) | given)


def test_points_are_named_once_and_have_a_pose_in_this_scene(file):
    skin = mesh()
    with pytest.raises(TypeError, match="skin"):
        P.ShaderRows(file, "Ink", count=2, columns={"place": PLACE}, points={"skin": P.Mesh(np.eye(3), [(0, 1, 2)])})
    with pytest.raises(ValueError, match="skin"):
        P.ShaderRows(file, "Ink", count=2, columns={"place": PLACE}, points={"skin": skin}, values={"skin": 1})
    s = P.Scene()
    s.add(P.Lines(P.ShaderRows(file, "Ink", count=2, columns={"place": PLACE}, points={"skin": skin})))
    s.wait(1)
    with pytest.raises(ValueError, match="skin.*scene"):
        s.to_wire()


def test_a_made_place_is_not_a_host_value_a_formula_input_or_a_copy_position(file):
    rows = P.ShaderRows(file, "Path", count=2, columns={"tip": PLACE}, amount=1)
    with pytest.raises(ValueError, match="tip.*shader"):
        rows[0].tip
    with pytest.raises(ValueError, match="tip.*shader"):
        P.Rows(2, place=lambda row: rows[row.row].tip)
    with pytest.raises(TypeError, match="shader"):
        P.Lines(rows, place="tip").get_center()
    with pytest.raises(TypeError, match="shader"):
        P.Copies(P.Sphere(), rows.rows)
    with pytest.raises(ValueError, match="place"):
        P.Lines(rows)


def test_the_maker_is_not_drawable(file):
    ink = P.ShaderRows(file, "Path", count=2, columns={"tip": PLACE}, amount=1)
    with pytest.raises(TypeError, match="Lines"):
        P.Scene().add(ink)


def test_clouds_cannot_treat_made_columns_as_samples(file):
    ink = P.ShaderRows(file, "Path", count=2, columns={"place": PLACE, "radius": ("number", 0, 1)})
    with pytest.raises(TypeError, match="shader"):
        P.Cloud(ink.rows)


def test_eye_belongs_to_the_view_not_the_director(file):
    with pytest.raises(TypeError, match="Eye"):
        P.ShaderRows(file, "Ink", count=2, columns={"place": PLACE}, camera=P.Camera())


def test_the_frame_must_exist_in_the_scene(file):
    s = P.Scene()
    path = P.ShaderRows(file, "Path", count=2, columns={"tip": PLACE}, frame=P.Sphere(), amount=.5)
    s.add(P.Lines(path, place="tip"))
    s.wait(1)
    with pytest.raises(ValueError, match="frame.*scene"):
        s.to_wire()
