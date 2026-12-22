"""A native layout query is a static wire of just the measured subtree."""

import subprocess

import pytest

from palladion import core, expr
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.core import nodes, scene
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.measure import _describe
from palladion.layout.projection import project
from palladion.mobject import Mobject

from .wire import FLICKS, Package, _as, _value


def _project(root):
    return project(*_describe(Mobject(root)))


def _props(package, key):
    n = package.comp.Nodes(package.index(key))
    return {p.Id(): _value(p.ValueType(), p.Value()) for p in
            (n.Properties(i) for i in range(n.PropertiesLength()))}


def test_the_ir_builds_the_layout_tree_and_maps_slots_across_group_contents(pld_ir, tmp_path):
    eq = core.Equation("hi", mode="paragraph", environment="center", markers=(1,), key="eq")
    eq.translation = (3, 2, 1)
    branch = core.Group(eq, key="branch")
    branch.rotation = (0.5, 0.5, 0.5, 0.5)
    group = core.Group(branch, key="group")
    group.scale = (2, 3, 4)
    path = core.Path([fb.PathVerb.MoveTo, fb.PathVerb.QuadTo], [(0, 0), (2, 3), (1, 1)], key="arc")
    path.angle = 0.75  # turning the control points differs from turning their box
    path.set_layout_item(order=-1, grow=2, basis=1.25, align_self="end")
    row = core.Flex(group, path, key="row", gap=0.125, wrap=True, width=5)
    row.scale = 1.5
    row.set_layout_item(area="a", grow=2, basis=expr.time())  # a grid ignores flex-only members
    text = core.Text("title", style=core.TextStyle("Test Face", 0.375, 600, True), key="title")
    root = core.Grid(row, text, columns=2, column_tracks=(core.GridTrack("auto"), core.GridTrack("fraction", 2)),
                     rows=1, areas=("a b",), padding=0.5, key="grid")
    wire, indices = _project(root)
    p = Package(wire)
    assert p.keys == ["", "grid", "row", "group", "branch", "eq", "arc", "title"]
    assert tuple(p.keys[i] for i in indices) == ("grid", "row", "group", "arc", "title")
    assert p.children("row") == ["group", "arc"] and p.children("branch") == ["eq"]
    assert p.container("grid")["column_tracks"] == ((fb.TrackSizing.Auto, 0), (fb.TrackSizing.Fraction, 2))
    assert p.container("grid")["areas"] == ("a b",) and p.item("row") == {"area": "a"}
    assert p.container("row")["gap"] == 0.125 and p.container("row")["wrap"]
    assert p.item("arc") == {"order": -1, "grow": 2, "basis": 1.25, "align_self": fb.ItemAlign.End}
    assert _props(p, "row") == {fb.PropertyId.Scale: (1.5, 1.5, 1.5)}
    assert _props(p, "group") == {fb.PropertyId.Scale: (2, 3, 4)}
    assert _props(p, "branch") == {fb.PropertyId.Rotation: (0.5, 0.5, 0.5, 0.5)}
    assert _props(p, "eq") == {fb.PropertyId.Translation: (3, 2, 1)}
    assert _props(p, "arc") == {fb.PropertyId.Angle: 0.75}
    data = fb.PathData.GetRootAs(container.read(wire).resources[0][1], 0)
    assert data.PointsAsNumpy().tolist() == [0, 0, 2, 3, 1, 1]
    e = _as(fb.Equation, p.comp.Nodes(p.index("eq")).Kind())
    assert (e.Mode(), e.Environment(), e.Markers(0)) == (fb.EquationMode.TexParagraph, b"center", 1)
    t = _as(fb.Text, p.comp.Nodes(p.index("title")).Kind())
    style = t.Style()
    assert (t.Source(), style.FontFamily(), style.FontSize(), style.Weight(), style.Italic()) == (
        b"title", b"Test Face", 0.375, 600, True)
    assert p.lengths == [FLICKS // 30] and (p.pkg.FrameRate().Num(), p.pkg.FrameRate().Den()) == (30, 1)
    (tmp_path / "query").write_bytes(wire)
    result = subprocess.run([pld_ir, "build", tmp_path / "query", "-o", tmp_path / "query.pldn"],
                            capture_output=True, text=True)
    assert result.returncode == 0, result.stderr


def test_does_not_capture_the_scene_or_touch_its_nodes_and_guards(monkeypatch):
    author = core.Scene()
    other = core.Tracker(key="other")
    leaf = core.Text("x", key="leaf", type_name="Caption")
    leaf.site = ("line.py", 81)
    leaf.translation = (other.read("value"), 1, 0)  # added after placement
    leaf.opacity = other.read("value")
    leaf.angle = 0.4
    leaf.tween("angle", to=2, during=author.beat(7))
    leaf.scale = (2, expr.time(), 3)  # whole scale varies, none measured
    hidden = core.Equation("private", engine="tex").set_layout_item(in_flow=False)
    root = core.Flex(hidden, leaf, key="row")
    root.angle = other.read("value")  # places the whole solution
    author.add(root, other)
    author.blob("a" * 64)
    before = author.to_wire()

    def not_a_build(*args):
        pytest.fail("the layout read entered an authoring hook")

    with monkeypatch.context() as m:
        m.setattr(scene, "WIRE_CHECKS", [not_a_build])
        m.setattr(scene, "WRITTEN_CHECKS", [not_a_build])
        m.setattr(nodes, "_JOINS", [not_a_build])
        wire, indices = _project(root)
        assert project(*_describe(Mobject(root))) == (wire, indices)
    p = Package(wire)
    assert p.keys == ["", "row", "leaf"] and indices == (1, 2)
    n = p.comp.Nodes(indices[1])
    assert (n.TypeName(), n.Provenance().File(), n.Provenance().Line()) == (b"Caption", b"line.py", 81)
    assert _props(p, "row") == {} and _props(p, "leaf") == {fb.PropertyId.Angle: 0.4}
    assert p.comp.TracksLength() == p.comp.ReadsLength() == p.pkg.BlobsLength() == 0
    assert leaf.parent is root and root.parent is author.root and author.to_wire() == before


def test_letters_that_did_not_move_are_left_out_of_a_wrapped_texts_question():
    glyph = core.Glyph((0, 1), key="g")
    glyph.opacity = core.Tracker().read("value")  # paint does not enter the layout
    wire, indices = _project(core.Flex(core.Text("xy", glyph, key="t"), width=2))
    assert Package(wire).children("t") == [] and indices == (1, 2)


def test_a_letter_that_moved_is_measured_with_the_items_it_binds():
    glyph = core.Glyph((0, 1), alternates=[((1, 2), 0)], key="g")
    glyph.translation = (0, 1, 0)
    glyph.opacity = core.Tracker().read("value")  # paint does not enter the layout
    root = core.Flex(core.Text("xy", glyph, key="t"), width=2)
    wire, indices = _project(root)
    p = Package(wire)
    assert p.children("t") == ["g"] and indices == (1, 2)
    node = p.comp.Nodes(p.index("g"))
    assert node.KindType() == fb.NodeKind.Glyph and p.comp.ReadsLength() == 0
    # Binding precedes layout: every item must be declared, including alternates.
    alt = _as(fb.Glyph, node.Kind()).Alternates(0)
    assert alt is not None and (alt.SourceStart(), alt.SourceEnd()) == (1, 2)


def test_a_placed_glyph_has_the_same_static_inputs_as_the_build():
    glyph = core.Glyph((0, 1), alternates=[((1, 2), 0)], key="g")
    glyph.translation = (2, 3, 0)
    glyph.angle = expr.time()
    glyph.choice = 1
    glyph.visible = 0
    root = core.Flex(core.Group(core.Equation("xy", glyph)))
    wire, _ = _project(root)
    assert _props(Package(wire), "g") == {fb.PropertyId.Translation: (2, 3, 0), fb.PropertyId.Choice: 1}


def test_a_glyph_placement_read_from_the_scene_is_refused_by_name():
    glyph = core.Glyph((0, 1), key="g")
    glyph.angle = core.Tracker().read("value")
    with pytest.raises(TypeError, match="Glyph 'g'.*angle.*read from the scene"):
        _project(core.Flex(core.Text("x", glyph)))


def test_the_choice_of_an_unmoved_glyph_does_not_affect_its_line_box():
    glyph = core.Glyph((0, 1), alternates=[((1, 2), 0)], key="g")
    glyph.choice = core.Tracker().read("value")
    wire, _ = _project(core.Flex(core.Equation("xy", glyph)))
    assert not _props(Package(wire), "g")


def test_an_external_equation_needs_its_locked_outlines():
    eq = core.Equation("x", engine="tex", key="formula")
    before = scene.scenes()
    with pytest.raises(DiagnosticError) as exc:
        _project(core.Flex(core.Group(eq)))
    assert exc.value.code == "UNMATERIALIZED_EXTERNAL_TEX"
    assert scene.scenes() == before  # even while the traceback holds the private scene


@pytest.mark.parametrize("declared", [False, True])
def test_locked_tex_uses_the_builds_path_or_group_of_glyph_paths(declared):
    from palladion.tex.external import Page

    eq = core.Equation("x", engine="tex", key="formula")
    data = (b'<svg xmlns="http://www.w3.org/2000/svg"><g id="a">'
            b'<rect x="10" y="2" width="3" height="2"/></g></svg>')
    eq._tex_page = Page.read(data, {"a": (0, 1)})
    if declared:
        glyph = core.Glyph((0, 1), key="ink")
        glyph.translation = (2, 3, 0)
        eq.add(glyph)
    root = core.Flex(eq)
    wire, _ = _project(root)
    p = Package(wire)
    assert p.comp.Nodes(p.index("formula")).KindType() == (fb.NodeKind.Group if declared else fb.NodeKind.Path2D)
    if declared:
        assert _props(p, "ink") == {fb.PropertyId.Translation: (2, 3, 0)}
    author = core.Scene().add(root)
    assert container.read(wire).resources == container.read(author.to_wire()).resources
    assert data not in wire
