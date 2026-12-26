"""A flat shape painted by an author's shader, P.ShaderPaint: what the package holds, what moves it, and what is refused at the line."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as pl
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from .test_effects import LOOK, NUMBERS, Wire

HATCH = LOOK.with_name("hatch.slang")


def hatch(**fields):
    return pl.ShaderPaint(HATCH, "Hatch", **dict(ink=pl.WHITE, gap=.2) | fields)


class Painted(Wire):
    """What the paths of a scene's wire are painted with: the node that each one's fill and stroke uses, None for a colour."""

    def __init__(self, scene, **kw):
        super().__init__(scene, **kw)
        kinds = [n.KindType() for n in self.nodes]
        self.shaders = [i for i, k in enumerate(kinds) if k == fb.NodeKind.Shader]
        self.uses = [tuple(u and u.Node() for u in (p.FillPaint(), p.StrokePaint()))
                     for p in (self.table(i, fb.Path2D) for i, k in enumerate(kinds) if k == fb.NodeKind.Path2D)]


def test_shapes_share_a_paint_and_the_scene_holds_it_once():
    s, ink = pl.Scene(), hatch()
    s.add(pl.Circle(fill_color=ink, fill_opacity=1), pl.Square(stroke_color=ink), pl.Square(color=pl.RED), pl.Star(color=ink, fill_opacity=1))
    s.wait(1)
    w = Painted(s)
    (of,) = w.shaders
    assert w.uses == [(of, None), (None, of), (None, None), (of, of)]
    assert w.shader(of).Point() == fb.ShaderPoint.Paint and w.nodes[of].Parent() == 0 and w.effects == []
    assert np.allclose(w.fields(of)["gap", 0], .2)


def test_a_field_moves_on_all_that_wear_it_and_a_copy_goes_its_own_way():
    s, ink = pl.Scene(), hatch()
    a, b = pl.Circle(fill_color=ink, fill_opacity=1), pl.Square(fill_color=ink.copy(), fill_opacity=1)
    s.add(a, b)
    s.play(ink.animate.set(gap=.5), a.animate.shift(pl.RIGHT))
    w = Painted(s)
    assert len(w.shaders) == 2 and len({f for f, _ in w.uses}) == 2
    assert {w.nodes[i].Parent() for i, prop in w.tracks if prop == NUMBERS} == {w.uses[0][0]}
    assert a.get_fill_color() is ink and a.copy().get_fill_color() is ink


def test_a_shape_that_enters_later_brings_its_paint_and_one_that_turns_into_another_keeps_it():
    s, ink = pl.Scene(), hatch()
    a, b = pl.Circle(fill_color=ink, fill_opacity=1), pl.Square(fill_color=ink, fill_opacity=1)
    s.wait(1)
    s.play(pl.FadeIn(a))
    s.play(pl.ReplacementTransform(a, b))
    w = Painted(s)
    (of,) = w.shaders
    assert {f for f, _ in w.uses} == {of}


def test_lamps_shine_on_what_it_paints():
    s, ink, lamp = pl.Scene(), hatch(), pl.Lamp((2, 2))
    s.add(lamp, pl.Circle(fill_color=ink, fill_opacity=1).set_light(lamp))
    s.wait(1)
    w = Painted(s)
    (of,) = w.shaders
    (paint,) = {f for f, _ in w.uses if f is not None}
    assert w.table(paint, fb.FormPaint).Base().Node() == of


def test_a_colour_set_before_the_scene_plays_takes_its_place():
    dot = pl.Circle(fill_color=hatch(), fill_opacity=1)
    dot.set_fill(pl.RED)
    s = pl.Scene()
    s.add(dot)
    s.wait(1)
    w = Painted(s)
    assert w.shaders == [] and w.uses == [(None, None)]


def test_what_draws_it_in_one_colour_takes_its_first():
    assert np.allclose(pl.Circle(fill_color=hatch(ink=pl.BLUE)).node.fill_color, pl.Circle(fill_color=pl.BLUE).node.fill_color)


def test_it_does_not_turn_from_a_colour_or_into_another():
    for change in (lambda plain, worn, ink: plain.animate.set_fill(ink), lambda plain, worn, ink: worn.animate.set_fill(pl.RED),
                   lambda plain, worn, ink: worn.animate.set_fill(hatch()), lambda plain, worn, ink: pl.Transform(plain, worn)):
        s, ink = pl.Scene(), hatch()
        plain, worn = pl.Circle(fill_color=pl.RED, fill_opacity=1), pl.Square(fill_color=ink, fill_opacity=1)
        s.add(plain, worn)
        with pytest.raises(NotImplementedError, match="does not turn into .*fade"):
            s.play(change(plain, worn, ink))
            s.to_wire()


@pytest.mark.parametrize("give, says", [
    (lambda ink: pl.Sphere(color=ink), "a ShaderPaint is for a flat shape"),
    (lambda ink: pl.Text("ink", color=ink), "shapes made of paths take a gradient, a picture or a ShaderPaint"),
    (lambda ink: pl.Scene().add(ink), "a paint draws nothing of its own"),
    (lambda ink: pl.Scene().camera.add_effects(ink), "give it to a shape, as its fill_color="),
    (lambda ink: pl.ShaderEffect(LOOK, "Vignette", ink=ink), "a paint is for a shape")])
def test_where_it_does_not_go(give, says):
    with pytest.raises((TypeError, NotImplementedError, DiagnosticError), match=says):
        give(hatch())


def test_a_texture_goes_where_a_colour_goes():
    paper = pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)
    s = pl.Scene()
    s.add(pl.Square(fill_color=paper, fill_opacity=1), pl.Circle().set_fill(paper, 1))
    s.wait(1)
    w = Painted(s)
    (of,) = {u[0] for u in w.uses if u[0]}  # one paint shows it on both
    assert w.shader(of).Point() == fb.ShaderPoint.Paint and len(w.shaders) == 2
    assert paper.copy()._as_paint() is not paper._as_paint()
