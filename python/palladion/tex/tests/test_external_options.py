"""Geometry-dependent options wait for the external page, not a second construction."""

import pytest

import palladion as P
from palladion.core import invocation
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex
from palladion.tex import SingleStringMathTex, tex_lock
from palladion.tex.tests.test_external import project, require_tex  # noqa: F401


@pytest.fixture
def scene(project):
    s = P.Scene(fps=30)
    s.lock_dir, s.blob_store = project[0].with_suffix(".lock"), project[1]
    return s


def test_color_map_waits_for_materialization_and_does_not_repaint_copies(scene, monkeypatch):
    require_tex()
    with monkeypatch.context() as m:
        m.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("a read asked for TeX"))
        eq = P.MathTex("x+y", engine="tex", tex_to_color_map={"x": P.RED})
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            float(eq.width)
        assert not scene.lock_dir.exists()
        copy = eq.copy().set_fill(P.BLUE)
    scene.materialize_tex(copy, eq)
    assert [g.get_fill_color() for g in eq[0]] == [P.RED, P.WHITE, P.WHITE]
    assert [g.get_fill_color() for g in copy[0]] == [P.BLUE] * 3
    assert copy[0][0].get_stroke_color() == P.RED
    eq[0][0].set_color(P.GREEN)
    edited = eq.copy()
    scene.materialize_tex(eq, edited)
    assert eq[0][0].get_color() == edited[0][0].get_color() == P.GREEN


def test_single_string_sorts_at_binding_and_never_reorders_an_authors_edit(scene):
    require_tex()
    eq = SingleStringMathTex(r"x\kern-2em y", engine="tex", organize_left_to_right=True)
    scene.materialize_tex(eq)
    assert [g.index for g in eq] == [1, 0]
    eq.invert()
    scene.materialize_tex(eq)
    assert [g.index for g in eq] == [0, 1]


def test_first_locked_width_applies_size_then_paint_and_order(scene, monkeypatch):
    require_tex()

    def equation(**options):
        return P.MathTex("x", r"\kern-2em y", engine="tex", **options)

    scene.materialize_tex(equation(substrings_to_isolate=["x"]))
    monkeypatch.setattr(tex_lock, "find_tools", lambda *a: pytest.fail("asked for TeX"))
    eq = equation(width=40, tex_to_color_map={"x": P.RED}, organize_left_to_right=True)
    assert eq.width == pytest.approx(2)  # width alone is scaled by font_size / 960
    assert [p.tex_string for p in eq] == [r"\kern-2em y", "x"]
    assert eq[1][0].get_color() == P.RED
    eq.scale(2)
    assert eq.width == pytest.approx(4)
    assert equation(height=1, width=3, substrings_to_isolate=["x"]).width == pytest.approx(3)


def test_first_locked_selection_keeps_its_painted_glyphs(scene):
    require_tex()
    eq = P.MathTex("x", engine="tex", tex_to_color_map={"x": P.RED}, height=2)
    scene.materialize_tex(eq.copy())
    assert eq[0][0].get_color() == P.RED
    assert eq.height == pytest.approx(2)
    assert eq.get_center() == pytest.approx([0, 0, 0])


def test_cold_handover_finishes_options_before_write_takes_the_glyphs(scene, project):
    require_tex()
    eq = P.MathTex("x", engine="tex", tex_to_color_map={"x": P.RED}, height=2)
    with invocation.building(scene, project[0], project[1].root):
        scene.timeline = P.Write(eq)
        assert not scene.lock_dir.exists()
        assert scene.to_wire(for_build=True).startswith(b"PLDN")
    assert eq.height == pytest.approx(2)
    assert eq[0][0].get_color() == P.RED


def test_font_size_read_observes_requested_scale_even_before_a_box_read(scene):
    require_tex()
    eq = P.MathTex("x", engine="tex", height=2)
    scene.materialize_tex(eq.copy())
    natural = P.MathTex("x", engine="tex")
    assert eq.font_size == pytest.approx(48 * 2 / natural.height)


def test_empty_paint_does_not_lose_an_earlier_family_override(scene):
    require_tex()
    eq = P.MathTex("x", engine="tex", tex_to_color_map={"x": P.RED})
    eq.set_color(P.BLUE).set_color_by_tex_to_color_map({"missing": P.GREEN})
    scene.materialize_tex(eq)
    assert eq[0][0].get_color() == P.BLUE


@pytest.mark.parametrize("options", [{"height": 2}, {"width": 40}, {"organize_left_to_right": True}])
def test_cold_flex_build_settles_options_without_layout(scene, project, fake, options):
    require_tex()
    eq = P.MathTex("x", r"\kern-2em y", engine="tex", **options)
    with invocation.building(scene, project[0], project[1].root):
        scene.add(Flex(eq, P.Dot()))
        scene.timeline = P.Wait(.2)
        assert scene.to_wire(for_build=True).startswith(b"PLDN")
    # No layout provider: inspect the size handed to layout, not the resulting slot.
    if "organize_left_to_right" in options:
        assert [p.tex_string for p in eq] == [r"\kern-2em y", "x"]
    else:
        x0, y0, x1, y1 = eq.ink_box()
        extent = y1 - y0 if "height" in options else x1 - x0
        assert extent * eq.node.current("scale")[0] == pytest.approx(2)


def test_constructor_size_and_order_precede_an_authored_transform(scene):
    require_tex()
    eq = P.MathTex("x", r"\kern-2em y", engine="tex", height=2, organize_left_to_right=True)
    eq.node.translation = (4, 5, 0)
    eq.node.scale = (3, 3, 3)
    eq.node.angle = 3 * P.PI
    scene.materialize_tex(eq)
    assert eq.node.current("angle") == pytest.approx(3 * P.PI)  # starting turn of any subsequent animation
    assert eq.height == pytest.approx(6)
    assert eq.get_center() == pytest.approx([4, 5, 0])
    assert [p.tex_string for p in eq] == [r"\kern-2em y", "x"]


@pytest.mark.parametrize("options", [{"height": 0}, {"height": 2, "tex_to_color_map": {"x": P.RED, "y": "invalid"}}])
def test_failed_options_refuse_partial_ink_on_reads_and_retried_handover(scene, options):
    require_tex()
    eq = P.MathTex("x", "y", engine="tex", **options)
    part = eq[0]
    scene.add(eq)
    scene.timeline = P.Wait(.2)
    with pytest.raises(DiagnosticError, match="TYPESET_INVALID"):
        scene.to_wire(for_build=True)
    for read in (eq.ink_box, lambda: eq.height, lambda: eq[0], lambda: part[0], scene.to_wire):
        with pytest.raises(DiagnosticError, match="TYPESET_INVALID"):
            read()


def test_empty_part_sorts_at_the_unplaced_equations_origin(scene):
    require_tex()
    eq = P.MathTex("x", r"\phantom{z}", "y", engine="tex", organize_left_to_right=True)
    scene.materialize_tex(eq)
    assert [p.tex_string for p in eq] == ["x", r"\phantom{z}", "y"]
