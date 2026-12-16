"""Manim's `Surface` (manim/mobject/three_d/three_dimensions.py of Manim CE 0.20.1): what the
surface draws (one colour at `fill_opacity`, on both sides), and what is refused by name where
it would draw a different frame: a checkerboard of distinct colours, the faces' outlines (Manim's
default) and a gradient across its faces. Each refusal's printed call is built as printed."""

from __future__ import annotations

import re

import numpy as np
import pytest

import palladion
from palladion import BLUE, BLUE_D, GREEN, RED, WHITE, Group, ParametricSurface, Square, Surface, ValueTracker
from palladion.core import Camera
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject
from palladion.theme.colors import ManimColor, srgb_to_linear
from palladion.timeline import Scene


def f(u, v):
    return (u, v, u * v)


def _scene(*mobjects) -> Scene:
    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    scene = Scene()
    scene.add(*mobjects, Mobject(camera))
    return scene


def _built(*mobjects) -> bytes:
    return _scene(*mobjects).to_wire()


def _refused(make) -> DiagnosticError:
    with pytest.raises(DiagnosticError) as info:
        make()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and (e.file, e.line) == (__file__, make.__code__.co_firstlineno), str(e)
    return e


def _printed(e: DiagnosticError, name: str = "Surface") -> str:
    """The whole call the refusal prints."""
    (call,) = re.findall(rf"`({name}\(f, [^`]*\))`", str(e))
    return call


def _colour(s):
    return tuple(s.node.base("base_color"))


def test_manims_default_surface_is_refused_printing_the_whole_call_that_draws_one_colour():
    e = _refused(lambda: Surface(f))
    call = _printed(e)
    assert call == 'Surface(f, checkerboard_colors=False, fill_color="#29ABCA", stroke_width=0)', str(e)
    assert "Manim's default [BLUE_D, BLUE_E]" in str(e) and "Manim's default 0.5" in str(e)
    s = eval(call)  # the printed call, as printed
    assert _built(s) and _colour(s) == srgb_to_linear(BLUE_D) and s.node.base("opacity") == 1.0


def test_the_printed_call_keeps_the_authors_other_arguments():
    # Manim's checkerboard paints over fill_color: the call names the first face's colour, and the
    # arguments other than the three it prints stay as the author wrote them
    e = _refused(lambda: Surface(f, u_range=(0, 2), resolution=(3, 2), fill_color=RED, fill_opacity=0.5))
    call = _printed(e)
    assert "its arguments other than these three as they are" in str(e)
    s = eval(call[:-1] + ", u_range=(0, 2), resolution=(3, 2), fill_opacity=0.5)")
    assert _built(s) and _colour(s) == srgb_to_linear(BLUE_D) and s.node.base("opacity") == 0.5
    assert s.node.samples == (4, 3) and s.u_range == (0, 2)


def test_a_checkerboard_of_two_colours_prints_the_first_as_the_fill():
    e = _refused(lambda: Surface(f, checkerboard_colors=[RED, GREEN], stroke_width=0))
    call = _printed(e)
    assert call == f'Surface(f, checkerboard_colors=False, fill_color="{RED.to_hex()}", stroke_width=0)', str(e)
    s = eval(call)
    assert _built(s) and _colour(s) == srgb_to_linear(RED)


def test_a_stroke_alone_prints_a_call_with_both_defaults_off():
    e = _refused(lambda: Surface(f, checkerboard_colors=False, stroke_width=1))
    call = _printed(e)
    assert call == 'Surface(f, checkerboard_colors=False, fill_color="#29ABCA", stroke_width=0)', str(e)
    assert "outlines each of its faces" in str(e) and _built(eval(call))


def test_the_checkerboard_reads_each_colour_as_manim_does():
    # ManimColor reads (1, 0, 0) as integers, 1/255 red, and (1.0, 0.0, 0.0) as red: two colours
    e = _refused(lambda: Surface(f, checkerboard_colors=[(1, 0, 0), (1.0, 0.0, 0.0)], stroke_width=0))
    call = _printed(e)
    assert 'fill_color="#010000"' in call, str(e)
    s = eval(call)
    assert _built(s) and _colour(s) == srgb_to_linear(ManimColor((1, 0, 0)))
    s = Surface(f, checkerboard_colors=[(255, 0, 0), (255, 0, 0)], stroke_width=0)  # one colour, Manim's bytes
    assert _colour(s) == srgb_to_linear(ManimColor((255, 0, 0)))


def test_a_checkerboard_of_one_colour_is_that_colour():
    s = Surface(f, checkerboard_colors=[RED, RED], stroke_width=0)
    assert _colour(s) == srgb_to_linear(RED)  # Manim fills every face with it, over fill_color
    assert _colour(Surface(f, checkerboard_colors=[], stroke_width=0)) == srgb_to_linear(BLUE_D)


def test_only_the_checkerboard_entries_its_faces_reach_are_drawn():
    # Manim's face (i, j) takes entry (i + j) % n: one face draws only the first entry
    s = Surface(f, resolution=1, stroke_width=0)  # Manim's default checkerboard: BLUE_D alone
    assert _built(s) and _colour(s) == srgb_to_linear(BLUE_D)
    s = Surface(f, resolution=1, checkerboard_colors=[(1, 0, 0), (1.0, 0.0, 0.0)], stroke_width=0)
    assert _colour(s) == srgb_to_linear(ManimColor((1, 0, 0)))
    s = Surface(f, resolution=(1, 2), checkerboard_colors=[RED, RED, BLUE], stroke_width=0)  # reaches two
    assert _colour(s) == srgb_to_linear(RED)
    e = _refused(lambda: Surface(f, resolution=(1, 2), stroke_width=0))  # both entries drawn
    assert _built(eval(_printed(e)))


def test_the_fill_is_fill_color_else_the_colour_manim_leaves():
    s = Surface(f, fill_opacity=0.4, color=RED, checkerboard_colors=False, stroke_width=0)
    assert s.node.base("opacity") == 0.4 and _colour(s) == srgb_to_linear(BLUE_D)  # fill_color's default wins
    assert _colour(Surface(f, fill_color=None, color=RED, checkerboard_colors=False, stroke_width=0)) == \
        srgb_to_linear(RED)
    assert _colour(Surface(f, fill_color=None, checkerboard_colors=False, stroke_width=0)) == srgb_to_linear(WHITE)


@pytest.mark.parametrize("rgb, srgb", [(np.array([1, 0, 0]), (1 / 255, 0.0, 0.0)),
                                       (np.array([255, 0, 0]), (1.0, 0.0, 0.0))])
def test_the_colours_are_read_as_manim_parses_them(rgb, srgb):
    # Mobject's and VMobject's ManimColor.parse: an array of integers is in 0-255
    s = Surface(f, fill_color=None, color=rgb, checkerboard_colors=False, stroke_width=0)
    assert _built(s) and _colour(s) == srgb_to_linear(srgb)
    assert _colour(Surface(f, fill_color=rgb, checkerboard_colors=False, stroke_width=0)) == srgb_to_linear(srgb)


def test_a_stroke_that_draws_nothing_builds():
    # Manim draws max(0, width): a width below zero draws nothing, as 0 does
    s = Surface(f, checkerboard_colors=False, stroke_width=-1.5)
    s.set_stroke(width=-2)
    scene = _scene(s)
    scene.timeline = s.animate.set_stroke(width=-0.5)
    assert scene.to_wire()
    t = ValueTracker(1.0)
    e = _refused(lambda: Surface(f, checkerboard_colors=False, stroke_width=t.get_value()))
    assert _built(eval(_printed(e)))


def test_resolution_counts_faces_and_func_is_manims():
    s = Surface(f, resolution=(1, 4), checkerboard_colors=False, stroke_width=0)
    assert s.node.samples == (2, 5) and s.func(0.5, 0.25) == (0.5, 0.25, 0.125)


def _surfaces(scene: Scene) -> list:
    """Each Surface node of the scene's wire, as the schema reads it."""
    pkg = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0)
    comp, out = pkg.Composition(), []
    for j in range(comp.NodesLength()):
        n = comp.Nodes(j)
        if n.KindType() == fb.NodeKind.Surface:
            t, s = n.Kind(), fb.Surface()
            s.Init(t.Bytes, t.Pos)
            out.append(s)
    return out


@pytest.mark.parametrize("fn", [lambda u, v: (u, v, 0.0), lambda u, v: (v, u, 0.0)])
def test_manims_surface_is_drawn_on_both_sides_whatever_its_winding(fn):
    (s,) = _surfaces(_scene(Surface(fn, checkerboard_colors=False, stroke_width=0)))
    assert s.DoubleSided()
    (p,) = _surfaces(_scene(ParametricSurface(fn)))
    assert not p.DoubleSided()  # root I1's name keeps the node's one side


def test_parametric_surface_keeps_its_own_defaults_and_refuses_what_surface_does():
    s = ParametricSurface(f)
    assert _colour(s) == srgb_to_linear(BLUE) and _built(s)
    e = _refused(lambda: ParametricSurface(f, checkerboard_colors=[RED, GREEN]))
    call = _printed(e, "ParametricSurface")
    assert call == f'ParametricSurface(f, checkerboard_colors=False, fill_color="{RED.to_hex()}", stroke_width=0)'
    assert _built(eval(call))
    assert _colour(ParametricSurface(f, fill_color=RED, fill_opacity=0.5)) == srgb_to_linear(RED)


def _calls(e: DiagnosticError, on: str) -> list[str]:
    """The setter calls the message names on `on` (`s.` or `s.animate.`), as worded."""
    return re.findall(rf"`({re.escape(on)}set_\w+\([^`]*\))`", str(e))


@pytest.mark.parametrize("refused", [lambda s: s.set_stroke(width=2), lambda s: s.set_style(stroke_width=2),
                                     lambda s: s.set_stroke(color=RED, width=1)])
def test_a_stroke_set_on_a_surface_is_refused_naming_the_setters_calls(refused):
    s = Surface(f, checkerboard_colors=False, stroke_width=0)
    with pytest.raises(NotImplementedError) as info:  # the refusal it was, now named
        refused(s)
    e = info.value
    assert isinstance(e, DiagnosticError) and e.code == "MANIM_FORM_UNSUPPORTED" and e.file == __file__
    calls = _calls(e, "s.")
    assert calls == ["s.set_stroke(width=0)", "s.set_style(stroke_width=0)"], str(e)
    for call in calls:  # the calls, as worded
        exec(call, {"s": s})
    assert _built(s)


def test_a_stroke_on_the_timeline_is_refused_naming_the_animated_calls():
    s = ParametricSurface(f)
    with pytest.raises(DiagnosticError) as info:
        s.animate.set_stroke(width=2)
    calls = _calls(info.value, "s.animate.")
    assert calls == ["s.animate.set_stroke(width=0)", "s.animate.set_style(stroke_width=0)"], str(info.value)
    scene = _scene(s)
    scene.timeline = palladion.Sequential(*(eval(call, {"s": s}) for call in calls))  # as worded
    assert scene.to_wire()


def _two():
    return Surface(f, resolution=(1, 2), checkerboard_colors=False, stroke_width=0)


def test_a_gradient_that_gives_a_surfaces_faces_different_colours_is_refused_naming_one_colour():
    s = Surface(f, resolution=4, checkerboard_colors=False, stroke_width=0)
    e = _refused(lambda: s.set_color_by_gradient(RED, BLUE))
    assert f"`s.set_color('{RED.to_hex()}')`" in str(e) and "16 faces" in str(e)
    assert f"`s.animate.set_color('{RED.to_hex()}')`" in str(e)
    _refused(lambda: Group(_two(), Square()).set_color_by_gradient(RED, BLUE))
    _refused(lambda: _two().animate.set_color_by_gradient(RED, BLUE))
    _refused(lambda: s.set_submobject_colors_by_gradient(RED, BLUE))
    (direct,) = re.findall(r"`(s\.set_color\('#[0-9A-Fa-f]{6}'\))`", str(e))
    exec(direct, {"s": s})  # the remedy, as printed
    assert _built(s) and _colour(s) == srgb_to_linear(RED)
    s = Surface(f, resolution=4, checkerboard_colors=False, stroke_width=0)
    e = _refused(lambda: s.animate.set_color_by_gradient(RED, BLUE))  # on the timeline: its own refusal
    (animated,) = re.findall(r"`(s\.animate\.set_color\('#[0-9A-Fa-f]{6}'\))`", str(e))
    scene = _scene(s)
    scene.timeline = anim = eval(animated)  # the timeline's remedy, as its refusal prints it
    assert scene.to_wire()
    # it animates the surface to its first face's colour: red, as a linear reflectance
    (change,) = [c for c in anim.changes() if c.node is s.node and c.prop == "base_color"]
    end = change.tween[1] if change.tween is not None else change.value(1.0, _colour(s))
    np.testing.assert_allclose([float(x) for x in end], srgb_to_linear(RED), atol=1e-12)


def test_a_gradient_over_a_group_with_a_surface_is_remedied_as_worded():
    # the surface coloured with the one colour named, the gradient given to the other members apart
    s, a, b = _two(), Square(), Square()
    e = _refused(lambda: Group(s, a, b).set_color_by_gradient(RED, BLUE))
    assert "give the gradient to the other members apart" in str(e)
    (direct,) = re.findall(r"`(s\.set_color\('#[0-9A-Fa-f]{6}'\))`", str(e))
    exec(direct, {"s": s})
    Group(a, b).set_color_by_gradient(RED, BLUE)
    assert _built(Group(s, a, b)) and _colour(s) == srgb_to_linear(RED)


def test_a_gradient_that_gives_a_surfaces_faces_one_colour_paints_it():
    # Manim spreads the gradient over the faces: where they all take one colour, so does the surface
    s = Surface(f, resolution=4, checkerboard_colors=False, stroke_width=0)
    s.set_color_by_gradient(RED, RED)
    assert _built(s) and np.allclose(_colour(s), srgb_to_linear(RED))
    s = _two()
    s.set_color_by_gradient(RED, BLUE, RED)  # the two faces take the two red ends
    assert _colour(s) == srgb_to_linear(RED)
    one = Surface(f, resolution=1, checkerboard_colors=False, stroke_width=0)  # one face: Manim's one colour,
    one.set_color_by_gradient(RED, BLUE)  # a gradient of one colour takes the last stop (`color_gradient`)
    assert _built(one) and _colour(one) == srgb_to_linear(BLUE)
    for stops in [(RED, RED), (RED, BLUE, RED)]:
        s = _two()
        scene = _scene(s)
        scene.timeline = s.animate.set_color_by_gradient(*stops)
        assert scene.to_wire()


def test_a_gradient_spreads_over_a_surfaces_faces_as_manim_does():
    # Manim's family counts the two faces: four members take RED, RED, GREEN, BLUE in turn
    a, b = Square(), Square()
    s = _two()
    Group(s, a, b).set_color_by_gradient(RED, RED, GREEN, BLUE)
    assert _colour(s) == srgb_to_linear(RED)
    assert np.allclose(a.get_color(), GREEN) and np.allclose(b.get_color(), BLUE)
