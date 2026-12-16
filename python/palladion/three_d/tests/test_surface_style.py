"""Manim's `Surface` (manim/mobject/three_d/three_dimensions.py of Manim CE 0.20.1): what the
surface draws (one colour, `fill_color`, at `fill_opacity`), and what is refused by name
where it would draw a different frame: a checkerboard of distinct colours and the faces'
outlines, which is Manim's default."""

from __future__ import annotations

import pytest

from palladion import BLUE, BLUE_D, GREEN, RED, ParametricSurface, Surface
from palladion.core import Camera
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject
from palladion.theme.colors import srgb_to_linear
from palladion.timeline import Scene


def f(u, v):
    return (u, v, u * v)


def _built(*mobjects) -> bytes:
    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    scene = Scene()
    scene.add(*mobjects, Mobject(camera))
    return scene.to_wire()


def _refused(make) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as info:
        make()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and (e.file, e.line) == (__file__, make.__code__.co_firstlineno), str(e)
    return e


def _colour(s):
    return tuple(s.node.base("base_color"))


def test_manims_default_surface_is_refused_naming_the_form_that_draws_one_colour():
    e = _refused(lambda: Surface(f))
    assert "`Surface(f, checkerboard_colors=False, stroke_width=0)`" in str(e)
    assert "Manim's default [BLUE_D, BLUE_E]" in str(e) and "Manim's default 0.5" in str(e)
    s = Surface(f, checkerboard_colors=False, stroke_width=0)  # the remedy, as worded
    assert _built(s)
    assert _colour(s) == srgb_to_linear(BLUE_D) and s.node.base("opacity") == 1.0


def test_a_checkerboard_of_two_colours_names_the_first_as_the_fill():
    e = _refused(lambda: Surface(f, checkerboard_colors=[RED, GREEN], stroke_width=0))
    assert f'`Surface(f, checkerboard_colors=False, fill_color="{RED.to_hex()}")`' in str(e), str(e)
    s = Surface(f, checkerboard_colors=False, fill_color=RED.to_hex(), stroke_width=0)  # the call, as worded
    assert _built(s) and _colour(s) == srgb_to_linear(RED)


def test_a_stroke_alone_names_a_width_of_0():
    e = _refused(lambda: Surface(f, checkerboard_colors=False, stroke_width=1))
    assert "`Surface(f, stroke_width=0)`" in str(e) and "outlines each of its faces" in str(e)


def test_a_checkerboard_of_one_colour_is_that_colour():
    s = Surface(f, checkerboard_colors=[RED, RED], stroke_width=0)
    assert _colour(s) == srgb_to_linear(RED)  # Manim fills every face with it, over fill_color
    assert _colour(Surface(f, checkerboard_colors=[], stroke_width=0)) == srgb_to_linear(BLUE_D)


def test_fill_opacity_is_the_nodes_opacity_and_color_is_not_drawn():
    s = Surface(f, fill_opacity=0.4, color=RED, checkerboard_colors=False, stroke_width=0)
    assert s.node.base("opacity") == 0.4 and _colour(s) == srgb_to_linear(BLUE_D)  # Manim's faces take fill_color


def test_resolution_counts_faces_and_func_is_manims():
    s = Surface(f, resolution=(1, 4), checkerboard_colors=False, stroke_width=0)
    assert s.node.samples == (2, 5) and s.func(0.5, 0.25) == (0.5, 0.25, 0.125)


def test_parametric_surface_keeps_its_own_defaults_and_refuses_what_surface_does():
    s = ParametricSurface(f)
    assert _colour(s) == srgb_to_linear(BLUE) and _built(s)
    e = _refused(lambda: ParametricSurface(f, checkerboard_colors=[RED, GREEN]))
    assert f'`ParametricSurface(f, checkerboard_colors=False, fill_color="{RED.to_hex()}")`' in str(e)
    assert _colour(ParametricSurface(f, fill_color=RED, fill_opacity=0.5)) == srgb_to_linear(RED)


def test_a_stroke_set_on_a_surface_is_refused_by_name():
    s = ParametricSurface(f)
    with pytest.raises(NotImplementedError) as info:  # the refusal it was, now named
        s.set_stroke(width=2)
    assert isinstance(info.value, DiagnosticError) and info.value.code == "MANIM_FORM_UNSUPPORTED"
    assert info.value.file == __file__ and "`stroke_width=0`" in str(info.value)
    s.set_stroke(width=0)  # the remedy
    assert _built(s)
