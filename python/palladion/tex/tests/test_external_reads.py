"""Reads of deferred or cached external ink need the current build's page."""

import pytest

import palladion as P
from palladion.core.invocation import building
from palladion.ir.diagnostics import DiagnosticError
from palladion.tex.tests.test_external import lock_sample, project, require_tex  # noqa: F401
from palladion.tex.tests.test_external_options import scene  # noqa: F401


def equation(**options):
    # The recorded page has six items in the radical and four in the equality.
    return P.MathTex(r"\sqrt{x^2 + 1}", r" = \frac{a}{b}", arg_separator="", engine="tex", **options)


def mapped():
    return P.MathTex("x+y", engine="tex", tex_to_color_map={"x": P.RED})


def test_fade_blends_from_the_map_on_the_first_locked_read(scene):
    require_tex()
    scene.materialize_tex(mapped())
    eq = mapped().fade_to(P.BLUE, .5)
    for glyph, start in zip(eq[0], [P.RED, P.WHITE, P.WHITE], strict=True):
        blend = pytest.approx([(a + b) / 2 for a, b in zip(start, P.BLUE, strict=True)])
        assert tuple(glyph.get_color()) == blend


@pytest.mark.parametrize("group", [False, True], ids=["typeset", "group"])
def test_match_reads_mapped_source_before_treating_it_as_uniform(scene, group, fake):
    require_tex()
    scene.materialize_tex(mapped())
    dest = P.VGroup(P.VGroup(P.Square(), P.Square(), P.Square())) if group else P.MathTex("abc")
    dest.match_style(mapped())
    assert [g.get_color() for g in dest[0]] == [P.RED, P.WHITE, P.WHITE]


@pytest.mark.parametrize("edit", ["fade", "match"])
def test_cold_family_paint_read_names_materialization_before_editing(scene, edit):
    eq, dest = mapped(), P.VGroup(P.Square()).set_color(P.GREEN)
    with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX.*materialize_tex"):
        if edit == "fade":
            eq.fade_to(P.BLUE, .5)
        else:
            dest.match_style(eq)
    assert not scene.lock_dir.exists()
    assert dest.get_color() == P.GREEN
    assert not eq.glyphs_declared


def test_replacing_the_map_needs_no_page_even_for_a_subsequent_blend(scene):
    require_tex()
    eq = mapped().set_color(P.BLUE).fade_to(P.WHITE, .5)
    assert not eq.glyphs_declared
    scene.materialize_tex(eq)
    assert all(g.get_color() == eq[0][1].get_color() for g in eq[0])


@pytest.mark.parametrize("size", [{"height": 2}, {"width": 40}])
def test_settled_font_size_cannot_size_a_shape_in_an_unbound_build(project, size):
    script, store = project
    lock_sample(project)
    with building(P.Scene(fps=30), script, store.root):
        eq = equation(**size)
        assert eq.font_size != 48
        eq = eq.copy()
    with building(P.Scene(fps=30), script.with_name("other.py"), store.root):
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            P.Square(side_length=eq.font_size)


@pytest.mark.parametrize("read", [
    lambda eq, part: len(eq[0]),
    lambda eq, part: len(part),
    lambda eq, part: len(part.submobjects),
    lambda eq, part: len(part.get_family()),
    lambda eq, part: len(eq.declare_glyphs()),
    lambda eq, part: len(eq.submobjects),
    lambda eq, part: eq.get_num_points(),
    lambda eq, part: P.Write(part).run_time,
], ids=["part", "saved-part", "members", "family", "glyphs", "equation-members", "points", "write"])
def test_cached_structure_cannot_size_a_shape_in_an_unbound_build(project, read):
    script, store = project
    lock_sample(project)
    with building(P.Scene(fps=30), script, store.root):
        eq = equation()
        part = eq[0]
        assert len(part) == 6
        assert read(eq, part) > 0
    with building(P.Scene(fps=30), script.with_name("other.py"), store.root):
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            P.Square(side_length=read(eq, part))


@pytest.mark.parametrize("source", ["equation", "part"])
def test_match_cannot_read_a_cached_family_in_an_unbound_build(project, source):
    script, store = project
    lock_sample(project)
    eq = equation()
    with building(P.Scene(fps=30), script, store.root):
        eq[0][0].set_color(P.RED)
        src = eq if source == "equation" else eq[0]
    with building(P.Scene(fps=30), script.with_name("other.py"), store.root):
        with pytest.raises(DiagnosticError, match="UNMATERIALIZED_EXTERNAL_TEX"):
            P.VGroup(P.VGroup(P.Square())).match_style(src)
