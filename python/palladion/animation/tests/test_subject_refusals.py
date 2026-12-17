"""Subjects drawn by a node with none of the points an animation reads (a layout container,
whose items are the shapes; a surface, whose geometry the build makes), refused by name at
the author's line, each beside the form its refusal names, written as worded, which builds
(`pld-ir build`). V10's authoring grid meets these subjects; without the refusal the build
refuses the package late, or Python raises a bare error away from any diagnostic."""

from __future__ import annotations

import subprocess
import sys

import numpy as np
import pytest

import palladion
from palladion import (RIGHT, UP, AnimationGroup, Circle, FadeIn, FadeOut, Group, ParametricSurface, Square,
                       ValueTracker, VGroup, VMobject)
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
    naming the form that builds: the items morphed item by item, or, for a surface, a fade. A
    container replaced in place (every class here but TransformFromCopy) names no form: its
    items morphed in a VGroup are added to Manim's scene apart from the container, a use of
    the replaced source this build refuses (REPLACED_SOURCE_REUSED)."""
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
        form = lambda a, b: cls(VGroup(*a.submobjects), VGroup(*b.submobjects))  # noqa: E731
        if name != "TransformFromCopy":
            assert ("A morph of their items instead, item by item, adds the source's items to Manim's scene apart "
                    f"from the {kind.capitalize()}, and this build cannot tell what Manim draws of them after the "
                    "play. No form of this builds yet.") in message, message
            with pytest.raises(DiagnosticError, match="REPLACED_SOURCE_REUSED"):
                _played(kind, form).to_wire()
            return
        assert ("morph the items instead, item by item: give VGroup(*source.submobjects) as the source and "
                "VGroup(*target.submobjects) as the target") in message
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
_SHAPES = "VGroup(*[m for m in {} if isinstance(m, VMobject)])"


def _nested(up: bool = False, kind: str = "row"):
    """A layout container whose members a VGroup does not take: a row holding a row of a square
    and an empty row ("row"), or a row holding a plain Group of two shapes ("group")."""
    if kind == "row":
        s = Flex(Flex(Square(), Flex(), gap=0.5), gap=0.5)
    else:
        s = Flex(Group(Square(), Circle().shift(2 * RIGHT)), gap=0.5)
    return s.shift(2 * UP) if up else s


def _shapes(h) -> VGroup:
    """The form the refusals name for such a container, as worded."""
    return VGroup(*[m for m in h.family_members_with_points() if isinstance(m, VMobject)])


@pytest.mark.parametrize("kind", ["row", "group"])
def test_a_warp_of_a_layout_whose_members_a_vgroup_does_not_take_names_its_shapes_and_that_form_builds(
        kind, pld_ir, tmp_path) -> None:
    """`VGroup(*row.submobjects)` of a row whose member is a row or a plain Group raises, and so
    does a VGroup of its family's leaves where one is an empty row: the form named is the
    VMobjects of its family with points."""
    def played(make) -> Scene:
        s = _nested(kind=kind)
        scene = Scene(fps=30)
        scene.add(s)
        scene.timeline = Sequential(make(s), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], s)), NO, line)
    form = _SHAPES.format("subject.family_members_with_points()")
    assert f"warp the shapes it holds instead: give {form} as the subject" in message
    _builds(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], _shapes(s))), pld_ir, tmp_path)


@pytest.mark.parametrize("kind", ["row", "group"])
def test_a_morph_between_layouts_whose_members_a_vgroup_does_not_take_names_no_form(
        kind, pld_ir, tmp_path) -> None:
    """The shapes form of a nested layout, replaced in place, would be added to Manim's scene
    apart from the layout (refused as a use of the replaced source): the refusal names no form."""
    def played(make) -> Scene:
        a, b = _nested(kind=kind), _nested(up=True, kind=kind)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(make(a, b), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda a, b: palladion.ReplacementTransform(a, b)), NO, line)
    assert ("A morph of the shapes they hold instead, shape by shape, adds the source's shapes to Manim's scene "
            "apart from the Flex, and this build cannot tell what Manim draws of them after the play. No form of "
            "this builds yet.") in message, message
    with pytest.raises(DiagnosticError, match="REPLACED_SOURCE_REUSED"):
        played(lambda a, b: palladion.ReplacementTransform(_shapes(a), _shapes(b))).to_wire()


def test_a_warp_of_a_layout_that_holds_no_shapes_says_so_and_warping_a_shape_builds(pld_ir, tmp_path) -> None:
    def played(make) -> Scene:
        s = Flex(Flex(), gap=0.5)
        scene = Scene(fps=30)
        scene.add(s)
        scene.timeline = Sequential(make(s), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], s)), NO, line)
    assert "it holds no shapes for a warp to map; warp a shape instead" in message
    assert "VGroup" not in message
    square = Square()
    scene = played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], square))
    scene.add(square)
    _builds(scene, pld_ir, tmp_path)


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


@pytest.mark.parametrize("name", ["ApplyMatrix", "ReplacementTransform"])
def test_a_tracker_node_that_is_no_value_tracker_is_told_to_make_one_and_that_builds(name, pld_ir, tmp_path) -> None:
    """`t.animate.set_value` is a ValueTracker's: a handle of a bare tracker node is told to hold
    its value in a ValueTracker, and animating one builds."""
    from palladion.core import Tracker

    t, u = Mobject(Tracker()), Mobject(Tracker())
    scene = Scene(fps=30)
    scene.add(t)
    if name == "ApplyMatrix":
        animation, line = palladion.ApplyMatrix([[1, 1], [0, 1]], t), _here()
    else:
        animation, line = palladion.ReplacementTransform(t, u), _here()
    scene.timeline = Sequential(animation, Wait(0.5))
    message = _refused(scene, NO, line)
    assert "set_value" not in message.split("instead")[0]
    assert "hold the value in a ValueTracker instead, and animate that: ValueTracker(v).animate.set_value(w)" in message
    v = ValueTracker(0.0)
    scene = Scene(fps=30)
    scene.add(v)
    scene.timeline = Sequential(v.animate.set_value(1.0), Wait(0.5))
    _builds(scene, pld_ir, tmp_path)


def _mesh(positions):
    from palladion.core import Surface

    return Mobject(Surface(positions=positions, indices=np.array([[0, 1, 2], [0, 2, 3]])))


def test_a_warp_of_a_mesh_surface_is_told_to_transform_its_vertices_and_that_builds(pld_ir, tmp_path) -> None:
    """A mesh's points are its vertices, given when it is made: no function to write a map into.
    Applying the matrix to its positions, as the message says, builds."""
    positions = np.array([[-1.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, 1.0, 0.0], [-1.0, 1.0, 0.0]])
    m = palladion.ApplyMatrix([[1, 1], [0, 1]], _mesh(positions)).initialize_matrix([[1, 1], [0, 1]])

    def played(make) -> Scene:
        s = _mesh(positions)
        scene = Scene(fps=30)
        scene.add(*_camera(), s)
        scene.timeline = Sequential(make(s), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda s: palladion.ApplyMatrix([[1, 1], [0, 1]], s)), NO, line)
    assert "ParametricSurface" not in message
    assert ("transform its vertices instead and make the surface from them (for an affine map, apply the matrix to "
            "positions)") in message
    scene = Scene(fps=30)
    scene.add(*_camera(), _mesh(positions @ m.T))
    scene.timeline = Sequential(Wait(0.5))
    _builds(scene, pld_ir, tmp_path)


def test_a_fade_transform_of_a_group_holding_a_row_builds_as_before(pld_ir, tmp_path) -> None:
    """The animation reads the group's box through its view, which needs no layout measure:
    no refusal reads it beforehand by another route."""
    from palladion import FadeTransform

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


def test_a_fade_transform_names_the_end_whose_box_could_not_be_read(pld_ir, tmp_path) -> None:
    """The source, a group holding a row, is read through the view; the target's row is the read
    that fails, and the message names it, not the source's."""
    from palladion import FadeTransform

    def played(make) -> Scene:
        a, b = Group(Flex(Square(), key="left")), Flex(Square(), key="right").shift(2 * UP)
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(make(a, b), Wait(0.5))
        return scene

    line = _here() + 1
    message = _refused(played(lambda a, b: FadeTransform(a, b)), NO, line)
    assert "'right'" in message and "'left'" not in message
    _builds(played(lambda a, b: AnimationGroup(FadeOut(a, shift=2 * UP), FadeIn(b, shift=2 * UP))), pld_ir, tmp_path)
