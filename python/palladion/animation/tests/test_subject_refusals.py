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
from palladion import (RIGHT, UP, AnimationGroup, Circle, FadeIn, FadeOut, ParametricSurface, Square, ValueTracker,
                       VGroup)
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex, Grid
from palladion.mobject import InWorld, Mobject
from palladion.timeline import Scene, Sequential, Wait

KINDS = ("flex", "grid", "surface")
NO = "SUBJECT_GEOMETRY_UNAVAILABLE"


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
    the build refuses late (PACKAGE_INVALID). Refused at the author's line,
    naming the form that builds: the items morphed item by item, or, for a surface, a fade."""
    cls = getattr(palladion, name)
    line = _here() + 1
    message = _refused(_played(kind, lambda a, b: cls(a, b)), "SUBJECT_GEOMETRY_UNAVAILABLE", line)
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


# -- a warp's drawn members -------------------------------------------------------------------------
_WARPS = {  # each class's arguments before its subject, as the grid writes them
    "ApplyMatrix": ([[1, 1], [0, 1]],),
    "ApplyWave": (),
    "ComplexHomotopy": (lambda z, t: z + t,),
    "Homotopy": (lambda x, y, z, t: (x + t, y, z),),
}


def _warp_subject(kind: str):
    if kind == "world":
        return InWorld(Square(), Circle().shift(2 * RIGHT)), _camera()
    return _subject(kind)


@pytest.mark.parametrize("kind", [*KINDS, "world"])
@pytest.mark.parametrize("name", sorted(_WARPS))
def test_a_warp_of_a_subject_with_no_points_of_its_own_is_refused_at_its_line_and_its_form_builds(
        name, kind, pld_ir, tmp_path) -> None:
    """A container's node, an in-world card's or a surface's has no geometry a warp maps,
    which the compile met as a bare TypeError. Refused at the author's line, naming the
    form that builds: the members warped instead, or, for a surface, the map written into
    its function with a tracker for its progress."""
    def played(make) -> Scene:
        s, shown = _warp_subject(kind)
        scene = Scene(fps=30)
        scene.add(*shown, s)
        scene.timeline = Sequential(make(s), Wait(0.5))
        return scene

    cls, first = getattr(palladion, name), _WARPS[name]
    line = _here() + 1
    message = _refused(played(lambda s: cls(*first, s)), "SUBJECT_GEOMETRY_UNAVAILABLE", line)
    if kind == "surface":
        assert ("write the map into that function instead, its progress a ValueTracker's value "
                "(ParametricSurface(lambda u, v: ... t.live.get_value() ...)), and animate the tracker "
                "(t.animate.set_value(1))") in message
        t = ValueTracker(0.0)
        shear = ParametricSurface(lambda u, v: (u + t.live.get_value() * v, v, 0.0), u_range=(-1, 1),
                                  v_range=(-1, 1), resolution=(4, 4))
        scene = Scene(fps=30)
        scene.add(*_camera(), shear)
        scene.timeline = Sequential(t.animate.set_value(1), Wait(0.5))
    else:
        assert "warp the members instead: give VGroup(*subject.submobjects) as the subject" in message
        scene = played(lambda s: cls(*first, VGroup(*s.submobjects)))
    _builds(scene, pld_ir, tmp_path)


# -- a fade that fits one box onto the other -------------------------------------------------------
@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("name", ["FadeTransform", "FadeTransformPieces"])
def test_a_fade_transform_of_a_subject_whose_box_python_cannot_read_is_refused_at_its_line_and_its_form_builds(
        name, kind, pld_ir, tmp_path) -> None:
    """A surface's box is the build's, and a laid-out row's is the layout's, which no measure
    of this run answers: Python raised a bare TypeError reading it. Refused at the author's
    line, naming the form that builds: the two faded by a shift given as numbers."""
    cls = getattr(palladion, name)
    line = _here() + 1
    message = _refused(_played(kind, lambda a, b: cls(a, b)), "SUBJECT_GEOMETRY_UNAVAILABLE", line)
    assert ("fade out the source and in the target by a shift given as numbers instead: "
            "AnimationGroup(FadeOut(source, shift=v), FadeIn(target, shift=v)), v the vector from the source's place "
            "to the target's") in message
    form = _played(kind, lambda a, b: AnimationGroup(FadeOut(a, shift=2 * UP), FadeIn(b, shift=2 * UP)))
    _builds(form, pld_ir, tmp_path)


# -- the forms named for other subjects of these kinds --------------------------------------------
def _nested(up: bool = False):
    """A row holding a row of a square (a layout container whose member is one too)."""
    s = Flex(Flex(Square(), gap=0.5), gap=0.5)
    return s.shift(2 * UP) if up else s


def _leaves(h) -> VGroup:
    """The form the refusals name for a container whose members are containers: its leaves."""
    return VGroup(*[m for m in h.get_family() if not m.submobjects])


def test_a_warp_of_a_nested_layout_names_its_leaves_and_that_form_builds(pld_ir, tmp_path) -> None:
    """`VGroup(*row.submobjects)` of a row whose member is a row raises; the form named for it
    is the leaves of its family."""
    def played(make) -> Scene:
        s = _nested()
        scene = Scene(fps=30)
        scene.add(s)
        scene.timeline = Sequential(make(s), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], s)), "SUBJECT_GEOMETRY_UNAVAILABLE",
                       line)
    assert ("warp the shapes it holds instead: give VGroup(*[m for m in subject.get_family() if not m.submobjects]) "
            "as the subject") in message
    _builds(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], _leaves(s))), pld_ir, tmp_path)


def test_a_morph_between_nested_layouts_names_their_leaves_and_that_form_builds(pld_ir, tmp_path) -> None:
    def played(make) -> Scene:
        a, b = _nested(), _nested(up=True)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(make(a, b), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda a, b: palladion.ReplacementTransform(a, b)), "SUBJECT_GEOMETRY_UNAVAILABLE", line)
    assert ("give VGroup(*[m for m in source.get_family() if not m.submobjects]) as the source and "
            "VGroup(*[m for m in target.get_family() if not m.submobjects]) as the target") in message
    _builds(played(lambda a, b: palladion.ReplacementTransform(_leaves(a), _leaves(b))), pld_ir, tmp_path)


def test_a_warp_of_a_value_tracker_names_the_value_animation_and_that_form_builds(pld_ir, tmp_path) -> None:
    """A tracker holds a value, not a surface: the form named is its value animated."""
    def played(make) -> Scene:
        t = ValueTracker(0.0)
        scene = Scene(fps=30)
        scene.add(t)
        scene.timeline = Sequential(make(t), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda t: palladion.ApplyMatrix([[1, 1], [0, 1]], t)), "SUBJECT_GEOMETRY_UNAVAILABLE",
                       line)
    assert "ParametricSurface" not in message
    assert "animate its value instead: t.animate.set_value(v)" in message
    _builds(played(lambda t: t.animate.set_value(1.0)), pld_ir, tmp_path)


def test_a_morph_of_a_value_tracker_names_the_value_animation_and_that_form_builds(pld_ir, tmp_path) -> None:
    def played(make) -> Scene:
        t = ValueTracker(0.0)
        scene = Scene(fps=30)
        scene.add(t)
        scene.timeline = Sequential(make(t, ValueTracker(1.0)), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda t, u: palladion.ReplacementTransform(t, u)), "SUBJECT_GEOMETRY_UNAVAILABLE", line)
    assert "FadeOut" not in message
    assert "animate its value instead: t.animate.set_value(v)" in message
    _builds(played(lambda t, u: t.animate.set_value(1.0)), pld_ir, tmp_path)


def test_a_fade_transform_of_a_group_holding_a_row_builds_as_before(pld_ir, tmp_path) -> None:
    """The animation reads the group's box through its view, which needs no layout measure:
    no refusal reads it beforehand by another route."""
    from palladion import FadeTransform, Group

    a, b = Group(Flex(Square())), Group(Flex(Square())).shift(2 * UP)
    scene = Scene(fps=30)
    scene.add(a)
    scene.timeline = Sequential(FadeTransform(a, b), Wait(0.5))
    _builds(scene, pld_ir, tmp_path)


def test_a_fade_transform_of_an_item_out_of_the_flow_keeps_the_layout_reason_and_a_move_builds(
        pld_ir, tmp_path) -> None:
    """An item out of the flow is read through the animation's view, which needs no layout
    measure: nothing says the measure does not answer. The layout's own reason stands (a
    laid-out item takes only a move), and a fade by a shift, a move, builds."""
    from palladion import FadeTransform

    def played(make) -> Scene:
        square = Square(0.5)
        row = Flex(square, Circle(0.3), gap=0.25)
        row.layout(square, in_flow=False)
        scene = Scene(fps=30)
        scene.add(row)
        scene.timeline = Sequential(make(square, Circle().shift(2 * UP)), Wait(0.5))
        return scene

    with pytest.raises(NotImplementedError) as e:
        played(lambda a, b: FadeTransform(a, b)).to_wire()
    assert "an item of a layout container: only a move is available" in str(e.value)
    assert "does not answer" not in str(e.value)
    _builds(played(lambda a, b: AnimationGroup(FadeOut(a, shift=2 * UP), FadeIn(b, shift=2 * UP))), pld_ir, tmp_path)


@pytest.mark.parametrize("kind", ["flex", "grid"])
def test_the_pieces_of_a_laid_out_row_name_their_second_blocker_and_the_whole_does_not(kind) -> None:
    """A measure that answers the layout would let FadeTransform fit the row's box; the pieces
    would still stretch each item, which a laid-out item takes only as a translation."""
    line = _here() + 1
    pieces = _refused(_played(kind, lambda a, b: palladion.FadeTransformPieces(a, b)), NO, line)
    line = _here() + 1
    whole = _refused(_played(kind, lambda a, b: palladion.FadeTransform(a, b)), NO, line)
    blocker = ("and where a measure answers the layout, the pieces would still stretch each item, which a laid-out "
               "item takes only as a translation")
    assert blocker in pieces and blocker not in whole
