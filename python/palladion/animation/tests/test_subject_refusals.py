"""Subjects drawn by a node with none of the points an animation reads (a layout container,
whose items are the shapes; a surface, whose geometry the build makes), refused by name at
the author's line, each beside the form its refusal names, written as worded, which builds
(`pld-ir build`). V10's authoring grid meets these subjects; without the refusal the build
refuses the package late, or Python raises a bare error away from any diagnostic."""

from __future__ import annotations

import subprocess
import sys

import pytest

import palladion
from palladion import UP, AnimationGroup, Circle, FadeIn, FadeOut, ParametricSurface, Square, VGroup
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex, Grid
from palladion.mobject import Mobject
from palladion.timeline import Scene, Sequential, Wait

KINDS = ("flex", "grid", "surface")


def _camera() -> list:
    """What shows 3D content: a camera above the plane z = 0, looking down."""
    from palladion.core import Camera

    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    return [Mobject(camera)]


def _subject(kind: str, up: bool = False):
    """(subject, what shows it): a row or a grid of two shapes, or a surface, two units up
    with `up`."""
    if kind == "flex":
        s, shown = Flex(Square(), Circle(), gap=0.5), []
    elif kind == "grid":
        s, shown = Grid(Square(), Circle(), columns=2, column_gap=0.5), []
    else:
        s = ParametricSurface(lambda u, v: (u, v, 0.0), u_range=(-1, 1), v_range=(-1, 1), resolution=(4, 4))
        shown = _camera()
    if up:
        s.shift(2 * UP)
    return s, shown


def _here() -> int:
    """The caller's line."""
    return sys._getframe(1).f_lineno


def _played(kind: str, make) -> Scene:
    """A scene of `make(a, b)`, `a` and `b` two subjects of `kind`, `a` on screen and `b`
    two units up (each run on subjects of its own, as an author's next run makes them)."""
    a, shown = _subject(kind)
    b, _ = _subject(kind, up=True)
    scene = Scene(fps=30)
    scene.add(*shown, a)
    scene.timeline = Sequential(make(a, b), Wait(0.5))
    return scene


def _builds(scene: Scene, pld_ir: str, tmp_path) -> None:
    """`pld-ir build` of the scene succeeds."""
    wire = tmp_path / "scene.wire"
    wire.write_bytes(scene.to_wire())
    p = subprocess.run([pld_ir, "build", str(wire), "-o", str(tmp_path / "scene.pldn")], capture_output=True,
                       text=True)
    assert p.returncode == 0, p.stderr


def _refused(scene: Scene, code: str, line: int) -> str:
    """The scene's hand-over raises `code` at `line` of this file; its message."""
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert (e.value.code, e.value.file, e.value.line) == (code, __file__, line), str(e.value)
    return str(e.value)


# -- a morph's ends ---------------------------------------------------------------------------------
@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("name", ["ReplacementTransform", "ClockwiseTransform", "CounterclockwiseTransform",
                                  "TransformFromCopy"])
def test_a_morph_between_subjects_with_no_control_points_is_refused_at_its_line_and_its_form_builds(
        name, kind, pld_ir, tmp_path) -> None:
    """A container's node, or a surface's, has no control points the bake can align, which
    the build refuses late (PACKAGE_INVALID). Refused as MORPH_ENDPOINT at the author's line,
    naming the form that builds: the items morphed item by item, or, for a surface, a fade."""
    cls = getattr(palladion, name)
    line = _here() + 1
    message = _refused(_played(kind, lambda a, b: cls(a, b)), "MORPH_ENDPOINT", line)
    if kind == "surface":
        if name == "TransformFromCopy":
            assert "fade the target in instead: FadeIn(target)" in message
            form = lambda a, b: FadeIn(b)  # noqa: E731
        else:
            assert "fade from one to the other instead: AnimationGroup(FadeOut(source), FadeIn(target))" in message
            form = lambda a, b: AnimationGroup(FadeOut(a), FadeIn(b))  # noqa: E731
    else:
        assert ("morph the items instead, item by item: give VGroup(*source.submobjects) as the source and "
                "VGroup(*target.submobjects) as the target") in message
        form = lambda a, b: cls(VGroup(*a.submobjects), VGroup(*b.submobjects))  # noqa: E731
    _builds(_played(kind, form), pld_ir, tmp_path)

