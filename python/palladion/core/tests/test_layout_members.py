"""V8's layout members in the core (C3 V8, Z6): a container's own size and the grid's
tracks, areas and alignment; what a node states as an item of its container; and the
scene's declared layout poses. The core emits them; the layout SDK names them for authors."""

from __future__ import annotations

import hashlib

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import (FROM_CURRENT, Equation, Flex, Grid, GridTrack, Group, ParametricCurve, Path,
                            SampledCurve, Scene, Surface, Text, Tracker)
from palladion.core import nodes as N
from palladion.core import scene as S
from palladion.ir import container
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir import schema_fb as fb

V = fb.PathVerb
SQUARE = ([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [[0, 0], [1, 0], [1, 1], [0, 1]])
NONE = 0xFFFFFFFF


def package(scene: Scene):
    return fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)


def as_(cls, table):
    out = cls()
    out.Init(table.Bytes, table.Pos)
    return out


def value(pkg, union_type: int, table) -> tuple:
    """A Value as numbers (a Constant) or expression node indices (an ExprRef); None when absent."""
    if table is None:
        return None
    if union_type == fb.Value.Constant:
        c = as_(fb.Constant, table)
        return tuple(c.Values(i) for i in range(c.ValuesLength()))
    assert union_type == fb.Value.ExprRef
    r = as_(fb.ExprRef, table)
    return ("expr", *(r.Outputs(i) for i in range(r.OutputsLength())))


def present(table, field: int) -> bool:
    """Whether field `field` (its schema id) is written in `table`."""
    return table._tab.Offset(4 + 2 * field) != 0


# -- field ids ------------------------------------------------------------------------

# Explicit `(id: N)`s of cpp/ir/schema/package.fbs, read there by hand: the core takes ids
# from schema_fb's Add functions (N.field_id), and this pins a few against the schema text.
FBS_IDS = {
    ("FlexContainer", "direction"): 0, ("FlexContainer", "gap"): 5, ("FlexContainer", "width"): 9,
    ("FlexContainer", "height"): 11, ("GridContainer", "padding"): 11, ("GridContainer", "column_tracks"): 12,
    ("GridContainer", "justify_items"): 16, ("LayoutItem", "in_flow"): 0, ("LayoutItem", "basis"): 5,
    ("LayoutItem", "row_span"): 12, ("LayoutItem", "height"): 16,
}


def test_field_ids_come_from_the_generated_module() -> None:
    for (table, member), stated in FBS_IDS.items():
        assert N.field_id(table, member) == stated, (table, member)
    # Every member the core names is a field of its table, listed in field order, each once.
    for table, members in N.LAYOUT_TABLES.items():
        ids = [N.field_id(table, m) for m in members]
        assert ids == sorted(set(ids)), table


# -- a scene that uses none of them ------------------------------------------------------

def timeline_scene() -> Scene:
    s = Scene(fps=30)
    a, b = s.beat(1), s.beat(2)
    s.timeline = s.seq(a, b)
    p = Path(*SQUARE, key="p")
    t = Tracker(key="t")
    s.add(Group(p, key="g"), t)
    p.opacity = 0.5
    p.tween("translation", to=(1.0, 0.0, 0.0), during=a, rate=lambda x: x * x)
    t.tween("value", to=(2.0, 0.0), during=b)
    s.cue("c", 0.5)
    return s


def container_scene() -> Scene:
    s = Scene(fps=24)
    a = s.beat(2)
    p, q = Path(*SQUARE, key="p"), Path(*SQUARE)
    row = Flex(p, Text("label"), q, direction="column", wrap=True, align="center", justify="space_between",
               gap=E.time() * 0.1, padding=0.2, key="row")
    grid = Grid(Equation(r"x^2"), Path(*SQUARE), Text("b"), columns=2, rows=2, column_gap=0.1,
                row_gap=E.sin(E.time()) * 0.5 + 0.5)
    s.add(Group(row, grid))
    q.tween("opacity", to=0.0, during=a)
    return s


def wire_structure_scene() -> Scene:
    s = Scene(fps=30, default_lights=False)
    a = Path([0, 1, 4], [[0, 0], [1, 0]], key="a")
    a.fill_color = (1.0, 0.0, 0.0)
    a.opacity = E.sin(E.time()) * 0.5
    curve = ParametricCurve(lambda t: (t, t * t), (0, 1))
    s.add(Group(a, curve), Equation(r"\frac{1}{2}"), Surface(lambda u, v: (u, v, 0.0)),
          SampledCurve(lambda x: x ** 3, (0, 1), 5))
    s.timeline = s.beat(1)
    return s


def default_containers_scene() -> Scene:
    """Containers left at every default (zero gaps and padding), each nested once in the other."""
    s = Scene(fps=30)
    s.add(Flex(Group(), Grid(Path(*SQUARE), Text("a"), columns=1)),
          Grid(Flex(Group(), Group()), Text("b"), columns=1))
    s.timeline = s.beat(1)
    return s


# The SHA-256 of each scene's wire bytes as the base this change was written on (d09e0788)
# emitted them, with every provenance, the script's name and the schema version held fixed
# (sites move with this file's lines, the version with landing order). A change to the
# emitter's output for packages without layout members fails here: re-record only from
# the head this applies to, before its own core change. Retaken at schema 36, which has no
# runtime inputs (ops renumbered, no table of inputs): every other wire dumps equal to the one before,
# and wire_structure_scene's opacity has the number 0.5 where it had an input of that default.
BASE = {
    timeline_scene: "0b628fe963a1be81f9e57b7b0c302e402a97ad3ce3f633f3b21477c674591b25",
    container_scene: "257f223df0053a3efa0c4bbf6bca8a558d7e7af87a42fa3bc4dab968b87b9437",
    wire_structure_scene: "2c00df816dddf8f931c03cc86e4df7584f23557ef65899e57fd229c8d7dba6b0",
    default_containers_scene: "916a42c0c44329c26b71064e0b625ec0ed43864365c5d020b8b2ded22d4c6ccf",
}


@pytest.mark.parametrize("make", list(BASE), ids=lambda f: f.__name__)
def test_a_scene_without_layout_members_emits_the_bytes_it_did(make, monkeypatch) -> None:
    provenance = S._Emitter.provenance
    monkeypatch.setattr(S._Emitter, "provenance", lambda self, site: provenance(self, ("scene.py", 1)))
    monkeypatch.setattr(S, "_site_path", lambda file: "scene.py")
    monkeypatch.setattr(S.ir, "SCHEMA_VERSION", 8)
    scene = make()
    assert hashlib.sha256(scene.to_wire()).hexdigest() == BASE[make]
    pkg = package(scene)
    comp = pkg.Composition()
    assert comp.LayoutPosesIsNone()
    for i in range(comp.NodesLength()):
        node = comp.Nodes(i)
        assert not present(node, 11)  # layout_item
        if node.KindType() == fb.NodeKind.FlexContainer:
            assert not any(present(as_(fb.FlexContainer, node.Kind()), f) for f in (8, 9, 10, 11))
        if node.KindType() == fb.NodeKind.GridContainer:
            assert not any(present(as_(fb.GridContainer, node.Kind()), f) for f in range(6, 17))


# -- container members ------------------------------------------------------------------

def test_a_containers_own_size_and_the_grids_members_are_emitted() -> None:
    s = Scene()
    flex = Flex(Path(*SQUARE), width=4, height=E.time() + 1.0)
    tracks = [GridTrack("auto"), GridTrack("fraction", 1), GridTrack("fixed", 0.5)]
    grid = Grid(Text("a"), Text("b"), columns=2, padding=0.25, column_tracks=tracks, row_tracks=(GridTrack(),),
                areas=["title title", "eq note"], align="baseline", justify_items="center", width=6.0)
    s.add(flex, grid)
    comp = package(s).Composition()
    f = as_(fb.FlexContainer, comp.Nodes(1).Kind())
    assert value(None, f.WidthType(), f.Width()) == (4.0,)
    assert value(None, f.HeightType(), f.Height())[0] == "expr"
    g = as_(fb.GridContainer, comp.Nodes(3).Kind())
    assert value(None, g.WidthType(), g.Width()) == (6.0,) and g.Height() is None
    assert value(None, g.PaddingType(), g.Padding()) == (0.25,)
    assert [(g.ColumnTracks(i).Sizing(), g.ColumnTracks(i).Value()) for i in range(g.ColumnTracksLength())] == [
        (fb.TrackSizing.Auto, 0.0), (fb.TrackSizing.Fraction, 1.0), (fb.TrackSizing.Fixed, 0.5)]
    assert g.RowTracksLength() == 1
    assert [g.Areas(i).decode() for i in range(g.AreasLength())] == ["title title", "eq note"]
    assert (g.Align(), g.JustifyItems()) == (fb.FlexAlign.Baseline, fb.FlexAlign.Center)
    # Set after construction, and made absent again.
    flex.set_layout(width=None, gap=0.5)
    f = as_(fb.FlexContainer, package(s).Composition().Nodes(1).Kind())
    assert f.Width() is None and value(None, f.GapType(), f.Gap()) == (0.5,)


def test_a_grids_alignment_defaults_to_stretch() -> None:
    # The schema's default for a grid's align and justify_items is Stretch (CSS's
    # `normal`): an unset one is unwritten and reads as Stretch, so a grid that names no
    # alignment emits the bytes it did. A stated one is written (the builder forces
    # defaults), "start" included.
    s = Scene()
    s.add(Grid(Text("a"), columns=1), Grid(Text("b"), columns=1, align="stretch", justify_items="start"))
    comp = package(s).Composition()
    unset = as_(fb.GridContainer, comp.Nodes(1).Kind())
    assert not present(unset, 15) and not present(unset, 16)
    assert (unset.Align(), unset.JustifyItems()) == (fb.FlexAlign.Stretch, fb.FlexAlign.Stretch)
    stated = as_(fb.GridContainer, comp.Nodes(3).Kind())
    assert present(stated, 15) and present(stated, 16)
    assert (stated.Align(), stated.JustifyItems()) == (fb.FlexAlign.Stretch, fb.FlexAlign.Start)


def test_wrong_container_members_are_refused() -> None:
    with pytest.raises(ValueError, match="GridTrack.sizing"):
        GridTrack("1fr")
    with pytest.raises(TypeError, match="sequence of GridTrack"):
        Grid(columns=1, column_tracks=GridTrack())
    with pytest.raises(TypeError, match="sequence of str"):
        Grid(columns=1, areas="a b")
    with pytest.raises(ValueError, match="FlexContainer has no member 'grow'"):
        Flex().set_layout(grow=1)
    with pytest.raises(ValueError, match="cannot be absent"):
        Flex().set_layout(gap=None)
    with pytest.raises(ValueError, match="align is one of"):
        Grid(columns=1, align="middle")
    with pytest.raises(TypeError, match="callable"):
        Flex(width=lambda t: t)
    # A track's value is bounded where it is written, as the build bounds it, in the modes that read it; a
    # content-sized track's is unread, so any value is its own.
    for sizing, v in [("fraction", 0), ("fraction", -1), ("fraction", float("nan")), ("fixed", -0.5),
                      ("fixed", float("inf"))]:
        with pytest.raises(ValueError, match="GridTrack"):
            GridTrack(sizing, v)
    assert GridTrack("fixed", 0).value == 0.0 and GridTrack("min_content").value == 0.0
    for sizing in ("auto", "min_content", "max_content"):
        for v in (float("nan"), float("-inf"), -3):
            assert GridTrack(sizing, v).sizing == sizing
    # FROM_CURRENT is a clip's start, never a layout value: the members containers had before (gap, padding,
    # the grid's gaps) refuse it in their constructor keywords too.
    for make in (lambda: Flex(width=FROM_CURRENT), lambda: Grid(columns=1, padding=FROM_CURRENT),
                 lambda: Flex().set_layout(gap=FROM_CURRENT), lambda: Path(*SQUARE).set_layout_item(basis=FROM_CURRENT),
                 lambda: Flex(gap=FROM_CURRENT), lambda: Flex(padding=FROM_CURRENT),
                 lambda: Grid(columns=1, column_gap=FROM_CURRENT), lambda: Grid(columns=1, row_gap=FROM_CURRENT)):
        with pytest.raises(TypeError, match="FROM_CURRENT"):
            make()


def test_a_refused_constructor_keyword_leaves_the_children_free() -> None:
    # The keywords are checked before the children are adopted: the author's retry is not "already has a parent".
    a, b = Path(*SQUARE), Text("b")
    for refused in (lambda: Flex(a, b, direction="diagonal"), lambda: Flex(a, b, wrap="yes"),
                    lambda: Flex(a, b, width=FROM_CURRENT), lambda: Flex(a, b, gap=None),
                    lambda: Grid(a, b, columns=1, align="middle"), lambda: Grid(a, b, columns=1.5),
                    lambda: Grid(a, b, columns=1, column_tracks=GridTrack())):
        with pytest.raises((TypeError, ValueError)):
            refused()
        assert a.parent is None and b.parent is None
    row = Flex(a, width=2)
    grid = Grid(b, columns=1, align="center")
    assert (a.parent, b.parent, row.width, grid.align) == (row, grid, (2.0,), fb.FlexAlign.Center)


def test_a_flag_is_a_bool() -> None:
    # Only a bool (NumPy's too) is a flag: a string, FROM_CURRENT or a callable is refused, naming the member.
    s = Scene()
    a = Path(*SQUARE)
    row = Flex(a)
    s.add(row)
    iv = s.beat(1)
    for v in ("false", FROM_CURRENT, lambda t: t, 0, None):
        with pytest.raises((TypeError, ValueError), match="wrap"):
            Flex(wrap=v)
        with pytest.raises((TypeError, ValueError), match="in_flow"):
            a.set_layout_item(in_flow=v)
        with pytest.raises((TypeError, ValueError), match="in_flow"):
            s.layout_pose(row, {a: {"in_flow": v}}, during=iv)
    with pytest.raises(TypeError, match="Flex FlexContainer.wrap is a bool, not str"):
        row.set_layout(wrap="false")
    assert a.layout_item is None and row.wrap is False and s._layout_poses == []
    assert Flex(wrap=np.bool_(True)).wrap is True
    assert a.set_layout_item(in_flow=np.False_).layout_item == {"in_flow": False}


def test_a_constant_expression_is_its_value_and_a_varying_one_is_refused_where_it_is_read() -> None:
    # A Bool expression is a flag and a number expression a count, through their guarded conversions: a
    # constant emits the bytes its plain value does; a varying one raises TIME_VARYING_READ at the author's line.
    def wire(columns, wrap, order, in_flow) -> bytes:
        s = Scene()
        cell = Text("x")
        row = Flex(Path(*SQUARE), wrap=wrap)
        s.add(Grid(cell, columns=columns), row)
        s.timeline = iv = s.beat(1)
        cell.set_layout_item(order=order, in_flow=in_flow)
        s.layout_pose(row, {row: {"wrap": wrap}}, during=iv)
        return s.to_wire()

    assert wire(E.const(2), E.const(True), E.const(-1), E.const(False)) == wire(2, True, -1, False)
    for make in (lambda: Flex(wrap=E.time() < 3), lambda: Grid(columns=E.time() + 1),
                 lambda: Path(*SQUARE).set_layout_item(in_flow=E.time() > 1),
                 lambda: Path(*SQUARE).set_layout_item(row=E.floor(E.time()))):
        with pytest.raises(DiagnosticError) as info:
            make()
        assert info.value.code == "TIME_VARYING_READ" and info.value.file == __file__
    # The wrong kinds stay refused: a fractional count, a number as a flag, a flag as a count.
    with pytest.raises(TypeError, match="columns is a whole number"):
        Grid(columns=E.const(1.5))
    with pytest.raises(TypeError, match="wrap is a bool, not Expr"):
        Flex(wrap=E.const(1))
    with pytest.raises(TypeError, match="order is a whole number, not Expr"):
        Path(*SQUARE).set_layout_item(order=E.const(True))


# -- items ------------------------------------------------------------------------------

def test_an_items_members_are_emitted_and_only_those_set() -> None:
    s = Scene()
    a, b = Path(*SQUARE), Text("b")
    s.add(Grid(a, b, columns=2))
    a.set_layout_item(grow=1, basis=0.5, area="title", column_span=2, align_self="center", in_flow=False,
                      order=-1, width=E.time())
    comp = package(s).Composition()
    item = comp.Nodes(2).LayoutItem()
    assert (item.Grow(), item.InFlow(), item.Order(), item.ColumnSpan()) == (1.0, False, -1, 2)
    assert value(None, item.BasisType(), item.Basis()) == (0.5,)
    assert value(None, item.WidthType(), item.Width())[0] == "expr"
    assert item.Area().decode() == "title" and item.AlignSelf() == fb.ItemAlign.Center
    ids = [N.field_id("LayoutItem", m) for m in ("grow", "basis", "area", "column_span", "align_self", "in_flow",
                                                  "order", "width")]
    ids += [N.field_id("LayoutItem", m) - 1 for m in ("basis", "width")]  # and the unions' types
    assert [f for f in range(17) if present(item, f)] == sorted(ids)
    assert comp.Nodes(3).LayoutItem() is None
    a.set_layout_item(basis=None, area=None, width=None, grow=0)  # absent again; grow keeps a value
    item = package(s).Composition().Nodes(2).LayoutItem()
    assert item.Basis() is None and item.Area() is None and item.Width() is None and item.Grow() == 0.0


def test_wrong_item_members_are_refused() -> None:
    g = Grid(columns=1)
    with pytest.raises(ValueError, match="LayoutItem has no member 'gap'"):
        Path(*SQUARE).set_layout_item(gap=1)
    with pytest.raises(ValueError, match="is a container, whose own width is Flex.width"):
        Flex().set_layout_item(width=1)
    with pytest.raises(ValueError, match=r"column_span is in \[1, "):
        g.set_layout_item(column_span=0)
    with pytest.raises(TypeError, match="whole number"):
        g.set_layout_item(row=1.5)
    with pytest.raises(ValueError, match="cannot be absent"):
        g.set_layout_item(grow=None)
    for member, v in [("grow", -1), ("shrink", -0.5), ("grow", float("inf")), ("shrink", float("nan"))]:
        with pytest.raises(ValueError, match=f"LayoutItem.{member} is finite and >= 0"):
            g.set_layout_item(**{member: v})
    assert g.layout_item is None  # nothing set by a refused call


def test_an_area_is_a_name() -> None:
    # A letter or _, then letters, digits, _ and - (ASCII); empty is refused, since the package cannot tell it
    # from absent (automatic placement).
    s = Scene()
    cell = Text("x")
    grid = Grid(cell, columns=1)
    s.add(grid)
    iv = s.beat(1)
    for v in ("", "1a", "a b", "-a", "\u00e9t\u00e9", "a.b"):
        with pytest.raises(ValueError, match="LayoutItem.area is a name"):
            cell.set_layout_item(area=v)
        with pytest.raises(ValueError, match="LayoutItem.area is a name"):
            s.layout_pose(grid, {cell: {"area": v}}, during=iv)
    assert cell.layout_item is None and s._layout_poses == []
    assert cell.set_layout_item(area="_title-2").layout_item == {"area": "_title-2"}


# -- poses ------------------------------------------------------------------------------

def test_a_pose_names_its_container_interval_rate_and_sets() -> None:
    s = Scene()
    a, b = Path(*SQUARE), Text("b")
    row = Flex(a, b, width=4)
    s.add(row)
    iv = s.beat(1)
    s.timeline = iv
    pose = s.layout_pose(row, {row: {"width": None, "gap": 0.5, "direction": "column"},
                               b: {"in_flow": False, "grow": 2, "basis": E.time()}},
                         during=iv, rate=lambda p: p * p, site=("author.py", 7))
    assert pose.container is row and pose.during is iv
    comp = package(s).Composition()
    assert comp.LayoutPosesLength() == 1
    p = comp.LayoutPoses(0)
    assert (p.Node(), p.Interval(), p.Provenance().Line()) == (1, 0, 7)
    assert p.Provenance().File().decode() == "author.py"
    assert p.Rate() != NONE and comp.Expr().Nodes(p.Rate()).Op() == fb.ExprOp.Mul
    on_row, on_b = p.Sets(0), p.Sets(1)
    # Fields strictly ascending whatever order they were named in; a member named None is in
    # `fields` and absent from the state.
    assert (on_row.Node(), on_row.StateType(), on_row.FieldsAsNumpy().tolist()) == (
        1, fb.LayoutState.FlexContainer, [0, 5, 9])
    state = as_(fb.FlexContainer, on_row.State())
    assert state.Direction() == fb.FlexDirection.Column and state.Width() is None
    assert value(None, state.GapType(), state.Gap()) == (0.5,)
    assert [f for f in range(12) if present(state, f)] == [0, 4, 5]  # direction, gap's type and value
    assert (on_b.Node(), on_b.StateType(), on_b.FieldsAsNumpy().tolist()) == (3, fb.LayoutState.LayoutItem, [0, 2, 5])
    item = as_(fb.LayoutItem, on_b.State())
    assert (item.InFlow(), item.Grow()) == (False, 2.0) and value(None, item.BasisType(), item.Basis())[0] == "expr"
    assert [f for f in range(17) if present(item, f)] == [0, 2, 4, 5]  # only what is named (and basis's type)
    # A pose with no rate is linear; the base is untouched by a pose.
    s.layout_pose(row, {a: {"order": 1}}, during=s.beat(0))
    s.timeline = s.seq(iv, s._intervals[-1])
    comp = package(s).Composition()
    assert comp.LayoutPoses(1).Rate() == NONE and comp.Nodes(2).LayoutItem() is None
    assert value(None, as_(fb.FlexContainer, comp.Nodes(1).Kind()).WidthType(),
                 as_(fb.FlexContainer, comp.Nodes(1).Kind()).Width()) == (4.0,)


def test_a_pose_makes_any_named_value_absent() -> None:
    # Every Value member, the base's included, may be named absent in a pose; the constructors are as they were.
    s = Scene()
    row, grid = Flex(Path(*SQUARE)), Grid(Text("a"), columns=1)
    s.add(row, grid)
    s.timeline = iv = s.beat(1)
    s.layout_pose(row, {row: {"gap": None, "padding": None}}, during=iv)
    s.layout_pose(grid, {grid: {"column_gap": None, "row_gap": None, "padding": None}}, during=iv)
    comp = package(s).Composition()
    flex_set, grid_set = comp.LayoutPoses(0).Sets(0), comp.LayoutPoses(1).Sets(0)
    assert flex_set.FieldsAsNumpy().tolist() == [5, 7]
    assert [f for f in range(12) if present(as_(fb.FlexContainer, flex_set.State()), f)] == []
    assert grid_set.FieldsAsNumpy().tolist() == [3, 5, 11]
    assert [f for f in range(17) if present(as_(fb.GridContainer, grid_set.State()), f)] == []
    with pytest.raises(ValueError, match="cannot be absent"):
        row.set_layout(gap=None)  # a container's own gap stays a value
    with pytest.raises(TypeError, match="FROM_CURRENT"):
        s.layout_pose(row, {row: {"gap": FROM_CURRENT}}, during=iv)


def test_a_grid_pose_sets_tracks_and_areas() -> None:
    s = Scene()
    cell = Text("x")
    grid = Grid(cell, columns=2)
    s.add(grid)
    s.timeline = iv = s.beat(1)
    s.layout_pose(grid, {grid: {"column_tracks": [GridTrack("fraction", 2)], "areas": ["a b"], "align": "end"},
                         cell: {"area": "b", "justify_self": "end"}}, during=iv)
    p = package(s).Composition().LayoutPoses(0)
    assert p.Sets(0).FieldsAsNumpy().tolist() == [12, 14, 15]
    g = as_(fb.GridContainer, p.Sets(0).State())
    assert (g.ColumnTracks(0).Sizing(), g.ColumnTracks(0).Value(), g.Areas(0).decode(), g.Align()) == (
        fb.TrackSizing.Fraction, 2.0, "a b", fb.FlexAlign.End)
    assert p.Sets(1).FieldsAsNumpy().tolist() == [7, 8]


def test_wrong_poses_are_refused_at_the_authors_line() -> None:
    s = Scene()
    a, other = Path(*SQUARE), Path(*SQUARE)
    inner = Flex()
    row = Flex(a, inner)
    s.add(row, other)
    iv = s.beat(1)
    with pytest.raises(TypeError, match="a Flex or a Grid"):
        s.layout_pose(Group(), {}, during=iv)
    with pytest.raises(ValueError, match="'Path' is neither"):
        s.layout_pose(row, {other: {"grow": 1}}, during=iv)
    with pytest.raises(ValueError, match="FlexContainer has no member 'grow'"):
        s.layout_pose(row, {row: {"grow": 1}}, during=iv)  # the container's own state is its kind's
    with pytest.raises(ValueError, match="LayoutItem has no member 'gap'"):
        s.layout_pose(row, {a: {"gap": 1}}, during=iv)
    with pytest.raises(ValueError, match="whose own height is Flex.height"):
        s.layout_pose(row, {inner: {"height": 1}}, during=iv)
    with pytest.raises(ValueError, match="an interval of this scene"):
        s.layout_pose(row, {a: {"grow": 1}}, during=Scene().beat(1))
    with pytest.raises(TypeError, match="map a node to its members"):
        s.layout_pose(row, [(a, {"grow": 1})], during=iv)
    with pytest.raises(TypeError, match="members of Path map a member to its value, not a list"):
        s.layout_pose(row, {a: [("grow", 1)]}, during=iv)
    # A rate is one value, the shaped progress.
    for rate in (lambda p: (p, p * p), lambda p: []):
        with pytest.raises(ValueError, match="a layout pose's rate returns one value"):
            s.layout_pose(row, {a: {"grow": 1}}, during=iv, rate=rate)
    assert s._layout_poses == []
    # A child moved away after its pose was declared: refused when the package is written, naming the pose.
    s.layout_pose(row, {a: {"grow": 1}}, during=iv, site=("author.py", 9))
    row.children.remove(a)
    a.parent = None
    other.add(a)
    with pytest.raises(ValueError, match="the layout pose at author.py:9: Path is no longer a child of Flex"):
        s.to_wire()


def test_a_failed_compile_takes_its_poses_and_items_back() -> None:
    s = Scene()
    a = Path(*SQUARE)
    row = Flex(a)
    s.add(row)
    s.timeline = iv = s.beat(1)
    a.set_layout_item(grow=1)
    before = s.to_wire()

    class Boom(Exception):
        pass

    with pytest.raises(Boom):
        with s.compiling():
            s.layout_pose(row, {a: {"grow": 2}}, during=iv)
            a.set_layout_item(grow=3, area="x")
            row.set_layout(width=2)
            raise Boom()
    assert s.to_wire() == before
    assert a.layout_item == {"grow": 1.0} and row.width is None
