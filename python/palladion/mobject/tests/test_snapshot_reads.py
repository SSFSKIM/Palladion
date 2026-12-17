"""A timeline snapshot records the pose at authoring, not the result of an earlier item."""

import sys

import pytest

import palladion as P

from .test_plain_reads import named


def _scene(a, *plays):
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(*plays)
    return s


@pytest.mark.parametrize("method", ["copy", "generate_target", "save_state"])
def test_a_snapshot_after_a_move_is_named_once_at_the_authors_line(method):
    a = P.Square()
    move = a.animate.shift(P.RIGHT)
    line = sys._getframe().f_lineno + 1
    getattr(a, method)()
    warning, = named(_scene(a, move))
    assert (warning.filename, warning.lineno) == (__file__, line)
    assert warning.message.code == "PLAIN_READ_IS_BASE"
    assert f".base.{method}()" in str(warning.message)
    assert "may move" in str(warning.message)
    assert "before constructing" in str(warning.message)


@pytest.mark.parametrize("method", ["copy", "generate_target", "save_state"])
def test_the_explicit_base_snapshot_preserves_the_pose_without_a_warning(method):
    a = P.Square()
    move = a.animate.shift(P.RIGHT)
    result = getattr(a.base, method)()
    pose = a.saved_state if method == "save_state" else result
    assert pose.node is not a.node
    assert not named(_scene(a, move))


@pytest.mark.parametrize("method", ["copy", "generate_target", "save_state"])
def test_a_snapshot_before_constructing_the_move_is_not_named(method):
    a = P.Square()
    getattr(a, method)()
    assert not named(_scene(a, a.animate.shift(P.RIGHT)))


def test_a_snapshot_before_the_move_or_after_an_immaterial_move_is_not_named():
    a = P.Square()
    a.generate_target()
    tiny = a.animate.shift(0.001 * P.RIGHT)
    a.save_state()
    a.copy()
    assert not named(_scene(a, tiny, a.animate.shift(P.UP)))


def test_a_snapshot_tracks_paint_changes_without_warning_a_geometry_read():
    a = P.Square()
    play = a.animate.set_fill(opacity=0.75)
    a.get_center()
    a.copy()
    warning, = named(_scene(a, play))
    assert ".base.copy()" in str(warning.message)
    assert "paint" in str(warning.message)


def test_a_snapshot_sees_a_prior_persistent_morph_as_a_possible_change():
    a = P.Square()
    play = P.Transform(a, P.Circle().shift(2 * P.RIGHT))
    a.save_state()
    warning, = named(_scene(a, play))
    assert "Transform" in str(warning.message)
    assert ".base.save_state()" in str(warning.message)


@pytest.mark.parametrize("method", ["copy", "generate_target", "save_state"])
def test_a_snapshot_of_a_group_sees_a_replacement_written_into_it(method):
    """Manim's clean-up writes the target into the group's member list (`compiler.owners`), so
    `group.copy()` after the replacement copies it while the SDK copies the authored member."""
    a, b, c = P.Square(), P.Circle().shift(2 * P.RIGHT), P.Triangle()
    group = P.VGroup(a, c)
    replace = P.Transform(a, b, replace_mobject_with_target_in_scene=True)
    line = sys._getframe().f_lineno + 1
    getattr(group, method)()
    warning, = named(_scene(group, replace))
    assert (warning.filename, warning.lineno) == (__file__, line)
    assert "replace a member" in str(warning.message) and f".base.{method}()" in str(warning.message)


def test_a_group_snapshot_made_before_the_replacement_or_stated_as_base_is_not_named():
    a, b, c = P.Square(), P.Circle().shift(2 * P.RIGHT), P.Triangle()
    group = P.VGroup(a, c)
    group.copy()  # made before the replacement is constructed
    replace = P.Transform(a, b, replace_mobject_with_target_in_scene=True)
    group.base.copy()  # stated: the authored pose, on purpose
    assert not named(_scene(group, replace))
