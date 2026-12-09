"""Each refusal of V5 M3's morphs beside the nearest form that must still build (C3 V5
M3): the refused form raises, naming what to write, and its legitimate neighbour builds
and its package evaluates.
Refusals tested with a golden or a scene elsewhere are listed in the milestone's report
with their files."""

from __future__ import annotations

import pytest

from palladion.timeline import Scene, Sequential

from . import golden


def _wire(*items, adds=()) -> bytes:
    scene = Scene(fps=30)
    scene.add(*adds)
    scene.timeline = Sequential(*items)
    return scene.to_wire()


class _Built:
    """Builds and evaluates a scene of the items given (`golden.Evaluated`)."""

    def __init__(self, pld_ir: str, tmp_path):
        self.pld_ir, self.tmp, self.n = pld_ir, tmp_path, 0

    def __call__(self, *items, adds=()):
        scene = Scene(fps=30)
        scene.add(*adds)
        scene.timeline = Sequential(*items)
        self.n += 1
        ev = golden.Evaluated(self.pld_ir, scene, self.tmp, name=f"scene{self.n}")
        assert ev.frames, "nothing evaluated"
        return ev


@pytest.fixture
def built(pld_ir, tmp_path):
    return _Built(pld_ir, tmp_path)


def test_an_axis_that_is_not_three_numbers_is_refused_and_a_straight_path_takes_any_axis(built) -> None:
    """Manim's `path_along_arc` takes the straight path below its threshold (0.01) before it
    reads the axis, so a zero arc about an axis out of the plane is a straight morph."""
    from palladion import RIGHT, ReplacementTransform, Square

    with pytest.raises(ValueError, match="path_arc_axis is a vector of 3 numbers"):
        ReplacementTransform(Square(), Square(), path_arc=1.0, path_arc_axis=[1.0, 0.0])
    with pytest.raises(NotImplementedError, match="leaves the plane"):
        ReplacementTransform(Square(), Square(), path_arc=0.01, path_arc_axis=RIGHT)
    for arc in (0.0, 0.005, -0.009):
        a = Square()
        straight = ReplacementTransform(a, Square(), path_arc=arc, path_arc_axis=RIGHT)
        assert straight._path_arc() == 0.0
        built(straight, adds=[a])


def test_path_arc_centers_is_refused_and_path_arc_builds(built) -> None:
    from palladion import ReplacementTransform, Square

    with pytest.raises(NotImplementedError, match="path_arc_centers"):
        ReplacementTransform(Square(), Square(), path_arc_centers=[[0.0, 0.0, 0.0]])
    a = Square()
    built(ReplacementTransform(a, Square(), path_arc=1.0), adds=[a])


def test_a_target_whose_node_opacity_follows_an_expression_is_refused_and_a_number_builds(built) -> None:
    """The bake samples the target where the morph ends; a node opacity that follows an
    expression would be read at every frame."""
    from palladion import Circle, ReplacementTransform, Square, ValueTracker

    a, b = Square(), Circle()
    b.node.opacity = ValueTracker(0.5).live.get_value()
    with pytest.raises(NotImplementedError, match="node opacity of its target .* follows an expression"):
        _wire(ReplacementTransform(a, b), adds=[a])
    a, b = Square(), Circle()
    b.node.opacity = 0.5
    built(ReplacementTransform(a, b), adds=[a])


def test_a_paint_opacity_changed_before_a_faded_copy_is_refused_and_after_it_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup

    def scene(before: bool, make):
        s = Square()
        a, b = VGroup(s), VGroup(Circle(), Circle())
        edit = b[0].animate.set_fill(opacity=0.5) if not before else s.animate.set_fill(opacity=0.5)
        items = (edit, ReplacementTransform(a, b)) if before else (ReplacementTransform(a, b), edit)
        return make(*items, adds=[a])

    with pytest.raises(NotImplementedError, match="changes the fill_opacity of .*faded copy"):
        scene(True, _wire)
    scene(False, built)


def test_two_families_without_points_are_refused_and_an_empty_one_facing_members_builds(built) -> None:
    from palladion import Circle, ReplacementTransform, Square, VGroup

    with pytest.raises(ValueError, match="neither family has a member with points"):
        _wire(ReplacementTransform(VGroup(), VGroup()))
    a = VGroup()
    built(ReplacementTransform(a, VGroup(Square(), Circle())), adds=[a])


def test_fade_transforms_fixed_keywords_are_refused_and_its_defaults_build(built) -> None:
    from palladion import Circle, FadeTransform, Square

    with pytest.raises(NotImplementedError, match="path_func moves the points"):
        FadeTransform(Square(), Circle(), path_func=lambda a, b, t: a)
    with pytest.raises(NotImplementedError, match="path_arc_centers moves the points"):
        FadeTransform(Square(), Circle(), path_arc_centers=[[0.0, 0.0, 0.0]])
    with pytest.raises(TypeError, match="remover and introducer are fixed"):
        FadeTransform(Square(), Circle(), remover=True)
    a = Square()
    built(FadeTransform(a, Circle(), path_arc_axis=[1.0, 0.0, 0.0]), adds=[a])


def test_a_lag_over_a_node_that_carries_its_members_is_refused_and_over_a_group_builds(built) -> None:
    from palladion import Circle, FadeTransform, Square, VGroup

    from .golden import Owned

    a = Owned(Square(), Circle())
    with pytest.raises(NotImplementedError, match="stagger"):
        _wire(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])
    a = VGroup(Square(), Circle())
    built(FadeTransform(a, Circle(), lag_ratio=0.3), adds=[a])


def test_pieces_of_an_object_with_no_members_facing_members_are_refused_and_leaves_or_arrows_build(built) -> None:
    """Manim gives a member-less side points at its centre to ghost the other's members
    onto, which is refused; two leaves (each its family's root) and two arrows (a shaft
    with a tip) ghost member by member, the roots included."""
    from palladion import Arrow, Circle, FadeTransformPieces, Square, VGroup

    a = Square()
    with pytest.raises(NotImplementedError, match="has no members, which Manim gives points"):
        _wire(FadeTransformPieces(a, VGroup(Circle())), adds=[a])
    a = Square()
    built(FadeTransformPieces(a, Circle()), adds=[a])
    a = VGroup(Arrow())
    built(FadeTransformPieces(a, VGroup(Arrow())), adds=[a])


def test_matching_shapes_fixed_and_unknown_keywords_are_refused_and_its_members_keywords_build(built) -> None:
    from palladion import Circle, Square, TransformMatchingShapes, VGroup

    with pytest.raises(TypeError, match="remover is the group's clean-up"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), remover=True)
    with pytest.raises(TypeError, match="unexpected keyword argument"):
        TransformMatchingShapes(VGroup(Square()), VGroup(Circle()), stretch=False)
    a = VGroup(Square())
    t = TransformMatchingShapes(a, VGroup(Circle()), run_time=0.5, lag_ratio=0.2, path_arc=0.0)
    built(t, adds=[a])
