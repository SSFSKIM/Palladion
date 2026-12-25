"""Painted surfaces: P.PaintedMaterial, and the lamps that an author's own is told of."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as pl
from palladion.core import Light
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import srgb_to_linear
from palladion.shader.effects import color_of

from .test_effects import NUMBERS
from .test_materials import Worn

FIVE = ["#6a5c90", "#8f7cab", "#c79db4", "#ffd9a6", "#ffeec4"]


def rgb(c):
    return color_of(c)


def sun(kind="directional", **kw):
    return Light(kind=kind, **kw)


def test_one_colour_is_followed_by_the_others_and_five_are_all_of_them():
    s = pl.Scene()
    s.add(pl.Sphere(material=pl.PaintedMaterial(FIVE[2])), pl.Cube(material=pl.PaintedMaterial(FIVE)), pl.Torus(color=pl.RED, material=pl.PaintedMaterial()))
    s.wait(1)
    w = Worn(s)
    one, five, own = map(w.fields, w.made_of())
    assert [f["count", 0] for f in (one, five, own)] == [(1,), (5,), (0,)]
    assert np.allclose(one["colors", 0], rgb(FIVE[2]), atol=1e-6)
    assert np.allclose([five["colors", k] for k in range(5)], [rgb(c) for c in FIVE], atol=1e-6)
    assert np.allclose([one["edges", k] for k in range(3)], [[.22], [.36], [.84]])
    assert np.allclose([five["edges", k] for k in range(4)], [[.2], [.4], [.6], [.8]])
    assert all(w.shader(i).LampsLength() == 0 for i in w.shaders)


def test_it_follows_a_lamp_of_the_scene():
    s, lamp = pl.Scene(), pl.Mobject(sun())
    s.add(lamp, pl.Sphere(material=pl.PaintedMaterial(pl.RED, lamp=lamp)), pl.Cube(material=pl.PaintedMaterial(pl.RED, lamp=lamp.node)))
    s.wait(1)
    w = Worn(s)
    a, b = map(w.shader, w.made_of())
    assert a.TypeName() == b.TypeName() == b"PaintedByLamp"
    assert w.nodes[a.Lamps(0)].KindType() == fb.NodeKind.Light and a.Lamps(0) == b.Lamps(0)


def test_a_lamp_that_the_scene_lacks_is_named():
    s = pl.Scene()
    s.add(pl.Sphere(material=pl.PaintedMaterial(pl.RED, lamp=sun())))
    with pytest.raises(Exception, match="names a lamp that is not in the scene"):
        s.to_wire()


@pytest.mark.parametrize("lamps, says", [(sun("fill"), "a light from all round"), (pl.Dot(), "a sun or a rectangle"), ([sun() for _ in range(5)], "up to four")])
def test_what_is_no_lamp_to_follow(lamps, says):
    with pytest.raises((TypeError, ValueError), match=says):
        pl.PaintedMaterial(pl.RED, lamp=lamps)


@pytest.mark.parametrize("given, says", [
    (dict(color=[pl.RED]), "a list of 2 to 8"), (dict(color=[pl.RED] * 9), "a list of 2 to 8"),
    (dict(color=FIVE, edges=[.5]), "5 colours have 4 edges"), (dict(color=pl.RED, edges=[.5]), "three, where shade")])
def test_colours_and_edges_that_do_not_go_together(given, says):
    with pytest.raises(ValueError, match=says):
        pl.PaintedMaterial(**given)


def test_its_colours_and_numbers_are_set_read_and_moved():
    s, paint, many = pl.Scene(), pl.PaintedMaterial(pl.RED), pl.PaintedMaterial(FIVE)
    s.add(pl.Sphere(material=paint), pl.Cube(material=many))
    paint.color = pl.BLUE
    paint.set(edges=[.1, .2, .3], fill=.4)
    many.set(colors=FIVE[::-1])
    assert len(many.colors) == 5 and len(many.edges) == 4 and len(paint.edges) == 3
    s.play(paint.animate.set(color=pl.GREEN, softness=.2), many.animate.set(edges=[.1, .2, .3, .4], colors=FIVE))
    w = Worn(s)
    one, five = map(w.fields, w.made_of())
    assert np.allclose(one["colors", 0], rgb(pl.BLUE), atol=1e-6) and np.allclose(one["edges", 1], .2) and np.allclose(one["fill", 0], .4)
    assert np.allclose(five["colors", 0], rgb(FIVE[4]), atol=1e-6)
    moved = {(w.nodes[i].Parent(), w.table(i, fb.ShaderValue).Field().decode()) for i, prop in w.tracks if prop == NUMBERS}
    a, b = w.made_of()
    assert {(a, "colors"), (a, "softness"), (b, "edges"), (b, "colors")} <= moved


def test_what_it_does_not_have_is_said():
    one, many, own = pl.PaintedMaterial(pl.RED), pl.PaintedMaterial(FIVE), pl.PaintedMaterial()
    with pytest.raises(ValueError, match="several colours has `colors`"):
        many.set(color=pl.RED)
    with pytest.raises(ValueError, match="made with 5"):
        many.set(colors=FIVE[:3])
    with pytest.raises(ValueError, match="own colour has none"):
        own.set(color=pl.RED)
    with pytest.raises(AttributeError, match="several colours"):
        many.color
    with pytest.raises(ValueError):
        one.set(count=3)
    with pytest.raises(ValueError, match="first of `colors`"):
        many.set(shade=pl.RED)
    with pytest.raises(ValueError, match="the shade's is the first"):
        pl.PaintedMaterial(FIVE, shade=pl.RED)


CLAY = """import palladion.shader;
struct Clay : ISurfaceMaterial {
    struct Params { [Color] float3 base; };  // at.base is another's
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, 0.0, 0.5); }
};
struct Own : ISurfaceMaterial {
    struct Params { float rough; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint here) { if (p.rough > 0.0) { return metalRough(here.base, 0.0, 0.5); } return metalRough(0.5, 0.0, 0.5); }
};
"""


def test_a_surface_keeps_its_colour_where_its_shader_reads_it_and_only_there(tmp_path):
    (tmp_path / "clay.slang").write_text(CLAY)
    clay, own = pl.ShaderMaterial(tmp_path / "clay.slang", "Clay", values={"base": pl.RED}), pl.ShaderMaterial(tmp_path / "clay.slang", "Own", rough=.5)
    assert np.allclose(pl.Sphere(material=clay).node.base_color, srgb_to_linear(pl.RED))
    ball = pl.Sphere(color=pl.GREEN, material=own)
    ball.set_color(pl.BLUE)
    assert np.allclose(ball.node.base("base_color"), srgb_to_linear(pl.BLUE))
    with pytest.raises(DiagnosticError, match="color= beside"):
        pl.Sphere(material=clay).set_color(pl.BLUE)


def test_a_copy_goes_its_own_way():
    lamp = sun()
    paint = pl.PaintedMaterial(FIVE, lamp=lamp)
    other = paint.copy()
    other.set(colors=FIVE[::-1])
    s = pl.Scene()
    s.add(pl.Mobject(lamp), pl.Sphere(material=paint), pl.Cube(material=other))
    s.wait(1)
    w = Worn(s)
    assert np.allclose([w.fields(i)["colors", 0] for i in w.made_of()], [rgb(FIVE[0]), rgb(FIVE[4])], atol=1e-6)
    assert other.node.lamps == (lamp,) and other.node is not paint.node
    with pytest.raises(ValueError, match="made with 5"):
        other.set(colors=FIVE[:2])


def test_the_surfaces_own_colour_stays_its_own():
    s, ball, plain = pl.Scene(), pl.Sphere(color=pl.RED, material=pl.PaintedMaterial()), pl.Sphere(material=pl.PaintedMaterial(pl.RED))
    assert np.allclose(ball.node.base_color, srgb_to_linear(pl.RED))
    ball.set_color(pl.GREEN)
    ball.material = pl.PaintedMaterial(fill=.3)
    assert np.allclose(ball.node.base("base_color"), srgb_to_linear(pl.GREEN))
    with pytest.raises(DiagnosticError, match="color= beside"):
        plain.set_color(pl.BLUE)
    s.add(ball)
    s.play(ball.animate.set_color(pl.BLUE))
    w = Worn(s)
    assert (w.surfaces[0], fb.PropertyId.BaseColor) in w.tracks
