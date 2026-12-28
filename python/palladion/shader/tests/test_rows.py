"""A row shader and its readers, as written for the build (not the build's reflection of the shader)."""

from dataclasses import replace
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.figures import vrm
from palladion.figures.tests.test_figures import small
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .test_effects import NUMBERS, Wire

PLACE = ((-1, -2, -3), (4, 5, 6))
THERE = (0, 1)
TIP = {"range": {"tip": PLACE}, "kinds": {"tip": "place"}}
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
struct Taper : IDataRow {
    struct Params { float hue; };
    struct Row { float4 color; float3 place; float width; };
    static const uint run = 3;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {
        for (int i = 0; i < 3; ++i) {
            Row r;
            r.color = float4(1, p.hue, 0, .5);
            r.place = float3(i, 0, 0);
            r.width = i == 1 ? 1 : 0;
            rows.put(i, r);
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
    ink = P.ShaderRows(file, "Ink", count=4, range={"there": THERE, "place": PLACE}, skin=skin, cloth=cloth, frame=actor,
                       line=[3, 3, 5, 5], amount=.25)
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
    path = P.ShaderRows(file, "Path", count=2, **TIP, amount=0)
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


def test_an_output_means_what_its_name_means_and_kinds_says_the_others(file):
    turn = ((-1,) * 4, (1,) * 4)
    ink = P.ShaderRows(file, "Path", count=2, kinds={"tip": "place", "bend": "turn"},
                       range={"place": PLACE, "turn": turn, "color": ((0, 0, 0), (1, 1, 1)), "light": ((0,) * 4, (9,) * 4), "shown": (0, 1),
                              "which": (0, 7), "there": THERE, "radius": (0, .5), "tip": PLACE, "bend": turn})
    assert [(c.name, c.kind, c.width, c.output) for c in ink.rows.table.columns] == [
        ("place", "place", 3, 0), ("turn", "turn", 4, 1), ("color", "color", 3, 2), ("light", "light", 4, 3), ("shown", "whole", 1, 4),
        ("which", "whole", 1, 5), ("there", "whole", 1, 6), ("radius", "number", 1, 7), ("tip", "place", 3, 8), ("bend", "turn", 4, 9)]


@pytest.mark.parametrize("given, says", [
    (dict(count=0), "count"), (dict(count=2.5), "count"), (dict(count=(2, 4)), "count"), (dict(count=True), "count"),
    (dict(range={}), "range"), (dict(range=[PLACE]), "range"), (dict(range={"a tip": PLACE}), "a tip"),
    (dict(range={"tip": ("place", *PLACE)}), "tip.*least.*greatest"), (dict(range={"tip": 1}), "tip.*least.*greatest"),
    (dict(range={"tip": (0, 1)}), "tip.*'place' takes 2 or 3"),
    (dict(range={"tip": ((0, 1), (2,))}, kinds=None), "tip"), (dict(range={"tip": (2, 1)}, kinds=None), "tip"),
    (dict(range={"tip": (0, np.inf)}, kinds=None), "tip"),
    (dict(kinds={"tip": "unknown"}), "unknown"), (dict(kinds={"tpi": "place"}), "tpi.*tip"), (dict(kinds="place"), "kinds"),
    (dict(kinds={"tip": ["place"]}), "tip"),
    (dict(range={"there": (1, 1)}, kinds=None), "there"), (dict(range={"there": THERE}, kinds={"there": "number"}), "there"),
    (dict(range={"which": (0, .5)}, kinds=None), "which"),
    (dict(line=[0, 1, 1]), "line"), (dict(line=[0, 1.5]), "line"), (dict(range={"line": THERE}, kinds=None, line=[0, 1]), "line"),
    (dict(frame=0), "frame"),
])
def test_unsupported_declarations_name_the_problem(file, given, says):
    with pytest.raises((ValueError, TypeError), match=says):
        P.ShaderRows(file, "Path", **dict(count=2) | TIP | given)


def ink(file, **given):
    return P.ShaderRows(file, "Ink", count=2, range={"place": PLACE}, **given)


def test_a_mesh_is_a_field_like_any_other_and_holds_for_the_film(file):
    skin = mesh()
    rows = ink(file, skin=skin, values={"cloth": skin}, amount=1)
    assert rows.node.points == {"skin": skin.node, "cloth": skin.node} and list(rows.fields) == ["amount"]
    other = rows.copy()
    assert other.node is not rows.node and other.node.points == rows.node.points and other.rows.table.makers() == [other.node]
    with pytest.raises(ValueError, match="skin.*whole film"):
        rows.set(skin=mesh())
    with pytest.raises(ValueError, match="skin.*whole film"):
        rows.skin = mesh()
    with pytest.raises(AttributeError, match="skin.*mesh.*shader alone"):
        rows.value("skin")
    with pytest.raises(AttributeError, match="skin.*mesh.*shader alone"):
        rows.skin


def test_a_mesh_is_named_once_and_has_a_pose_in_this_scene(file):
    skin = mesh()
    with pytest.raises(ValueError, match="skin.*twice"):
        ink(file, skin=skin, values={"skin": 1})
    s = P.Scene()
    s.add(P.Lines(ink(file, skin=skin)))
    s.wait(1)
    with pytest.raises(ValueError, match="skin.*scene"):
        s.to_wire()


@pytest.mark.parametrize("wrong, says", [
    (lambda: P.Mesh(np.eye(3), [(0, 1, 2)]), "from_samples"), (P.Sphere, "from_samples"), (P.Dot, "mesh"),
    (lambda: P.VGroup(P.Dot()), "mesh"), (lambda: P.Group(mesh()), "one mesh"), (lambda: [mesh(), mesh()], "one mesh"),
    (lambda: mesh().live, "itself"),
    (lambda: None, "NoneType"),
])
def test_what_has_no_posed_points_is_refused_by_the_name_of_its_field(file, wrong, says):
    with pytest.raises(TypeError, match=rf"ShaderRows\(skin=.*{says}"):
        ink(file, skin=wrong())


def test_an_actor_is_refused_with_the_skins_to_choose_from_and_a_divided_skin_with_what_undoes_it(file):
    made = str(vrm.Source(small(file.with_suffix(".vrm"))).write(file.parent / "actor"))
    actor = P.Figure(made, alive=0)
    with pytest.raises(TypeError, match=r"skin=.*mesh\(\"face\"\)"):
        ink(file, skin=actor)
    skin = actor.mesh("face")
    skin.node.bent = replace(skin.node.bent, mesh=None)  # as of a file whose artist divides its faces
    with pytest.raises(ValueError, match="skin=.*levels=0"):
        ink(file, skin=skin)


def test_the_words_of_the_table_beside_fields_of_the_same_names(file):
    file.write_text(file.read_text().replace("Points skin; Points cloth; Eye eye; float amount;", "Points frame; float count, kinds; float range[2]; float line; Points key;"))
    skin, thing = mesh(), P.Sphere()
    for word, given in dict(count={}, range={}, frame=dict(frame=thing), line=dict(line=[0, 0]), kinds=dict(kinds={})).items():
        others = {n: 1 for n in ("count", "range", "frame", "line", "kinds") if n != word}
        with pytest.raises(ValueError, match=rf"ShaderRows\({word}=.*values="):
            ink(file, values=others, **given)
    rows = ink(file, frame=thing, line=[4, 4], kinds={}, key=skin, values=dict(frame=skin, count=1, kinds=2, range=(3, 4), line=5))
    assert rows.node.frame is thing.node and rows.node.points == {"frame": skin.node, "key": skin.node} and rows.node.key is None
    assert sorted(rows.fields) == ["count", "kinds", "line", "range"] and len(rows) == 2


def test_a_made_place_is_not_a_host_value_a_formula_input_or_a_copy_position(file):
    rows = P.ShaderRows(file, "Path", count=2, **TIP, amount=1)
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


@pytest.mark.parametrize("kind", ["ordinary", "color", "light"])
def test_lines_take_the_taper_and_ink_from_the_rows_without_tinting_them_yellow(file, kind):
    if kind == "ordinary":
        rows = P.Rows(color=[P.RED, P.BLUE, P.WHITE], place=np.eye(3), width=[0, 1, 0])
    else:
        rows = P.ShaderRows(file, "Taper", count=3, kinds={"color": kind}, hue=.25,
                            range={"color": ((0,) * 4, (1,) * 4), "place": PLACE, "width": (0, 1)})
    plain, tinted = P.Lines(rows), P.Lines(rows, color=P.BLUE, stroke_width=2)
    s = P.Scene()
    s.add(plain, tinted)
    s.wait(1)
    w = Wire(s)
    (table,) = indices(w, fb.NodeKind.Table)
    lines = [w.table(i, fb.Lines) for i in indices(w, fb.NodeKind.Lines)]
    assert [(l.Table(), l.Color(), l.Place(), l.Width()) for l in lines] == [(table, 0, 1, 2)] * 2
    color = w.table(table, fb.Table).Columns(0)
    assert color.Kind() == (fb.ColumnKind.Light if kind == "light" else fb.ColumnKind.Color)
    assert color.Width() == (3 if kind == "ordinary" else 4)
    assert plain.get_color() == P.WHITE and tinted.get_color() == P.BLUE and tinted.get_stroke_width() == 2


def test_taper_alone_keeps_the_default_stroke():
    stroke = P.Lines(P.Rows(place=np.eye(3), width=lambda r: r.number))
    assert stroke.get_color() == P.PURE_YELLOW
    s = P.Scene()
    s.add(stroke)
    s.wait(1)
    w = Wire(s)
    (i,) = indices(w, fb.NodeKind.Lines)
    line = w.table(i, fb.Lines)
    assert (line.Width(), line.Color()) == (1, NONE)


def test_lines_diagnose_numbers_in_place_of_colours():
    with pytest.raises(ValueError, match="Lines.*color.*P.RED"):
        P.Lines(P.Rows(place=np.eye(3), color=[1, 2, 3]))


@pytest.mark.parametrize("opacity", [[0, 1, .5], lambda r: r.number / 2], ids=["array", "formula"])
@pytest.mark.parametrize("ink", [None, [P.RED, P.BLUE, P.WHITE]], ids=["white", "ink"])
def test_an_opacity_column_of_ordinary_rows_is_the_fourth_component_of_the_ink(ink, opacity):
    rows = P.Rows(place=np.eye(3), opacity=opacity, **({} if ink is None else {"color": ink}))
    first, second = P.Lines(rows), P.Lines(rows)
    assert first.get_color() == (P.PURE_YELLOW if ink is None else P.WHITE)
    s = P.Scene()
    s.add(first, second)
    s.wait(1)
    w = Wire(s)
    t = w.table(indices(w, fb.NodeKind.Table)[0], fb.Table)
    a, b = (w.table(i, fb.Lines).Color() for i in indices(w, fb.NodeKind.Lines))
    c = t.Columns(a)
    assert a == b == t.ColumnsLength() - 1 and (c.Kind(), c.Width()) == (fb.ColumnKind.Color, 4)
    if callable(opacity):
        assert c.Source() == fb.ColumnSource.Formula
    else:
        data = fb.ColumnData.GetRootAs(w.wire.resources[c.Data().Index()][1])
        held = data.DoublesAsNumpy().reshape(3, 4)
        assert held[:, 3].tolist() == opacity
        assert np.allclose(held[:, :3], 1 if ink is None else [k.to_rgb() for k in ink])


@pytest.mark.parametrize("columns, says", [
    ({"stroke_width": [0, 1, 0]}, "stroke_width=.*'width'"),
    ({"opacity": np.ones((3, 2))}, "'opacity' is one number"),
    ({"width": [0, np.nan, 1]}, "'width'.*nan.*shown"),
    ({"opacity": [0, np.nan, 1]}, "'opacity'.*nan.*shown"),
])
def test_lines_say_what_an_ordinary_column_cannot_be(columns, says):
    with pytest.raises(ValueError, match=f"Lines.*{says}"):
        P.Lines(P.Rows(place=np.eye(3), **columns))


@pytest.mark.parametrize("name, span, option", [
    ("width", ((0, 0), (1, 1)), "number"),
    ("stroke_width", (0, 1), "width"),
    ("opacity", (0, 1), "opacity="),
    ("shown", (0, 1), "there"),
])
def test_lines_say_when_a_made_output_would_be_taken_for_a_stroke_property(file, name, span, option):
    rows = P.ShaderRows(file, "Ink", count=2, range={"place": PLACE, name: span})
    with pytest.raises(ValueError, match=rf"Lines.*{name}.*{option}"):
        P.Lines(rows)


def test_lines_take_the_shader_rows_themselves_and_not_the_table_inside(file):
    ink = P.ShaderRows(file, "Path", count=2, **TIP, amount=1)
    with pytest.raises(TypeError, match=r"Lines.*P\.ShaderRows.*P\.Lines\(ink\).*ink\.rows"):
        P.Lines(ink.rows, place="tip")


@pytest.mark.parametrize("made", [False, True])
def test_the_number_of_a_line_is_exact_as_the_engine_holds_it(file, made):
    def lines(*ids):
        return P.Lines(P.ShaderRows(file, "Ink", count=len(ids), range={"place": PLACE}, line=ids) if made else
                       P.Rows(place=np.zeros((len(ids), 3)), line=ids))

    with pytest.raises(ValueError, match="Lines.*'line'.*16777217.*row 2.*return_inverse"):
        lines(16777216, 16777216, 16777217, 16777217)
    for ids in ((16777215, 16777216), (16777216, 16777218)):  # one past 2 ** 24 that a float has is a number like any other
        assert lines(*ids).node.by["line"] == "line"
    if not made:
        with pytest.raises(ValueError, match="Lines.*'line'"):
            lines(2**53, 2**53 + 1)


def test_a_part_of_lines_through_another_column_of_the_same_shader_is_of_another_curve(file):
    ink = P.ShaderRows(file, "Ink", count=2, range={"place": PLACE, "tip": PLACE}, kinds={"tip": "place"})
    a, b = P.Lines(ink, color=P.RED), P.Lines(ink, place="tip")
    with pytest.raises(DiagnosticError, match="another curve"):
        a.animate.pointwise_become_partial(b, 0, .5)
    a.animate.pointwise_become_partial(P.Lines(ink, stroke_width=9), 0, .5)  # the same points, however they look
    a.pointwise_become_partial(b, 0, .5)
    assert a.node.by["place"] == "tip" and a.rows is ink and a.get_color() == P.RED


def test_the_maker_is_not_drawable(file):
    ink = P.ShaderRows(file, "Path", count=2, **TIP, amount=1)
    with pytest.raises(TypeError, match="Lines"):
        P.Scene().add(ink)


def test_clouds_cannot_treat_made_columns_as_samples(file):
    ink = P.ShaderRows(file, "Path", count=2, range={"place": PLACE, "radius": (0, 1)})
    with pytest.raises(TypeError, match="shader"):
        P.Cloud(ink.rows)


def test_eye_belongs_to_the_view_not_the_director(file):
    with pytest.raises(TypeError, match="Eye"):
        ink(file, camera=P.Camera())


def test_the_frame_must_exist_in_the_scene(file):
    s = P.Scene()
    path = P.ShaderRows(file, "Path", count=2, **TIP, frame=P.Sphere(), amount=.5)
    s.add(P.Lines(path, place="tip"))
    s.wait(1)
    with pytest.raises(ValueError, match="frame.*scene"):
        s.to_wire()
