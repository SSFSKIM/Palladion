"""Choose against the sweep, not just the endpoints; revisit on the solved clock."""

import json

import numpy as np
import pytest

import palladion as P
from palladion import runner
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401


def square(key):
    return P.Square(side_length=.4, stroke_width=0, fill_opacity=1, key=key)


def setup(height):
    scene = P.Scene(fps=30)
    obstacle = square("train")
    obstacle.node.translation = (-3., height, 0.)
    label = P.avoid(square("sign"), obstacle, candidates=[(.5, .7), (.5, -.7)], clearance=.1)
    scene.add(obstacle, label)
    return scene, obstacle, label


@pytest.mark.parametrize("play", [False, True])
@pytest.mark.parametrize("track", [.7, -.7])
def test_a_crossing_only_midway_changes_the_initial_slot_not_the_return(track, play, release, pld_ir, tmp_path):
    scene, obstacle, label = setup(track)
    move = obstacle.animate(run_time=1, rate_func=P.linear).shift((6., 0., 0.))
    slide = P.Rechoose(label, run_time=.6, rate_func=lambda p: p*p, key="return")
    if play:
        scene.play(move)
        scene.play(slide)
        scene.wait(.2)
    else:
        scene.timeline = P.Sequential(move, slide, P.Wait(.2))

    ev = _run(scene, tmp_path, pld_ir)
    assert ev.spans["return"] == (30, 48)
    for f in range(55):
        p = min(1., max(0., (f - 30)/18))
        expected = .7 if track < 0 else -.7 + 1.4*p*p
        center = ev.points("sign", f).mean(0)
        np.testing.assert_allclose(center, [.5, expected, 0.], atol=1.e-6)
        other = ev.points("train", f).mean(0)
        assert max(abs(center - other)) >= .5 - 1.e-6
    # Another hand-over must not accumulate poses on the scene.
    assert scene.to_wire() == scene.to_wire()


def test_a_spring_is_not_a_proven_sweep(release, tmp_path):
    scene, obstacle, _ = setup(.7)
    scene.timeline = P.SpringTo(obstacle, (3., .7, 0.), stiffness=40, damping=6, run_time=1)
    out = tmp_path / "out"
    assert runner.run(scene, ["--build", "--out", str(out)], script=tmp_path / "sample.py") != runner.EXIT_OK
    report = json.loads((out / "report.json").read_text())
    assert any(d["code"] == "BAKE_INPUT_UNAVAILABLE" and
               all(word in d["message"] for word in ("Spring", "train", "sign"))
               for job in report["jobs"] for d in job["diagnostics"]), report


def test_an_updater_may_not_move_a_label_from_the_start_of_the_score():
    from palladion.ir.diagnostics import DiagnosticError

    scene, obstacle, label = setup(.7)
    before = label.node.avoid

    def rewrite(m, dt):
        P.avoid(label, obstacle, candidates=[(0, 2)], clearance=.1)
        m.shift(P.RIGHT * dt)

    dot = P.Dot()
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        dot.add_updater(rewrite)
        scene.add(dot)
        scene.timeline = P.Wait(.2)
        scene.to_wire()
    assert label.node.avoid is before


def test_missing_candidates_cannot_clear_a_declared_placement():
    _, obstacle, label = setup(.7)
    with pytest.raises(ValueError, match="candidate"):
        P.avoid(label, obstacle, candidates=None, clearance=.1)
    P.Rechoose(label)


# -- the play form's reads: the build places a label, so the script's line cannot ----------------
def placed_scene():
    """A label whose one candidate is far from its base, an obstacle, and a bystander."""
    scene = P.Scene(fps=30)
    obstacle = square("train")
    label = P.avoid(square("sign"), obstacle, candidates=[(4., 2.)], clearance=.1)
    other = square("other")
    scene.add(obstacle, label, other)
    return scene, obstacle, label, other


def unknown(read):
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match=r"PLAY_READ_UNKNOWN.*avoid.*\.live") as e:
        read()
    return str(e.value)


@pytest.mark.parametrize("step", ["wait", "obstacle", "label"])
def test_a_read_of_where_a_placed_label_stands_after_a_play_is_unknown(step):
    scene, obstacle, label, _ = placed_scene()
    if step == "wait":
        scene.wait()
    elif step == "obstacle":
        scene.play(obstacle.animate.shift(P.RIGHT))
    else:  # an ordinary shift of the label itself still plays: it is added to the placement
        scene.play(label.animate.shift(P.RIGHT))
    message = unknown(label.get_center)
    assert "sign" in message and "next_to" in message
    for read in (label.get_top, lambda: label.get_corner(P.UR), label.get_x, lambda: label.points,
                 label.get_bounding_box):
        unknown(read)
    # What placement leaves alone still answers: its size and paint, and the obstacle.
    assert label.width == pytest.approx(.4) and label.get_height() == pytest.approx(.4)
    assert label.get_fill_opacity() == pytest.approx(1)
    shift = 1. if step == "obstacle" else 0.
    np.testing.assert_allclose(obstacle.get_center(), [shift, 0., 0.], atol=1e-9)
    # The engine's read is the remedy, and the score still builds.
    assert label.live.get_center() is not None
    scene.play(label.animate.shift(P.RIGHT))
    scene.to_wire()


def test_a_read_through_a_group_or_an_owner_that_holds_a_placed_label_is_unknown():
    scene = P.Scene(fps=30)
    obstacle = square("train")
    axes = P.Axes(x_range=[-1, 1], y_range=[-1, 1], x_length=2, y_length=2)
    P.avoid(axes, obstacle, candidates=[(3., 1.)], clearance=.1)
    label, loose = P.avoid(square("sign"), obstacle, candidates=[(4., 2.)], clearance=.1), square("loose")
    group = P.VGroup(label, loose)
    scene.add(obstacle, axes, group)
    scene.play(obstacle.animate.shift(P.RIGHT))
    unknown(group.get_center)  # a group's box holds the label's
    unknown(group.get_width)  # and its extent spans the label's place
    unknown(axes.x_axis.get_center)  # a member moves with the owner placed above it
    unknown(lambda: axes.c2p(0, 0))
    assert axes.x_axis.get_length() == pytest.approx(2.)  # its own length does not move
    np.testing.assert_allclose(loose.get_center(), [0., 0., 0.], atol=1e-9)
    scene.to_wire()


def test_an_animation_that_reads_a_placed_label_leaves_its_subject_unknown():
    """The capture form places `other` by the engine's state, which the script's line does
    not hold: a later plain read of where `other` stands is unknown, and its paint is not."""
    scene, _, label, other = placed_scene()
    scene.play(other.animate(run_time=0).next_to(label, P.UP))
    message = unknown(other.get_center)
    assert "sign" in message
    assert other.get_fill_opacity() == pytest.approx(1)
    scene.play(label.animate.shift(P.RIGHT))  # a shadow of the label read later is no better
    scene.play(other.animate(run_time=0).next_to(label, P.DOWN))
    unknown(other.get_center)
    scene.to_wire()


def test_a_base_edit_that_reads_a_placed_label_after_a_play_is_refused():
    scene, _, label, _ = placed_scene()
    scene.wait()
    unknown(lambda: P.Dot().next_to(label, P.UP))
    scene.to_wire()


def test_a_read_before_any_play_is_unchanged():
    _, _, label, _ = placed_scene()
    label.shift(P.RIGHT)
    np.testing.assert_allclose(label.get_center(), [1., 0., 0.], atol=1e-9)


@pytest.mark.parametrize("form", ["play", "timeline"])
def test_a_late_avoid_names_its_candidates_before_the_timeline_and_rechoose(form):
    from palladion.ir.diagnostics import DiagnosticError

    scene, obstacle, label, _ = placed_scene()
    if form == "play":
        scene.play(obstacle.animate.shift(P.RIGHT))
    else:
        scene.timeline = label.animate.shift(P.RIGHT)
        scene.to_wire()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        P.avoid(label, obstacle, candidates=[(1., 1.)], clearance=.1)
    message = str(e.value)
    assert "Rechoose(" in message and "candidate" in message
    assert "animate(run_time=0).avoid" not in message and "animate.avoid" not in message
    assert ("before the first play" if form == "play" else "before the timeline") in message
    scene.to_wire()


def test_a_scale_and_a_rechoice_leave_a_placed_labels_size_and_paint_known():
    scene, _, label, _ = placed_scene()
    scene.play(label.animate.scale(2))  # about a centre the script's line does not hold: its size still answers
    assert label.width == pytest.approx(.8)
    scene.play(P.Rechoose(label))
    assert label.get_width() == pytest.approx(.8) and label.get_fill_opacity() == pytest.approx(1)
    unknown(label.get_center)
    scene.to_wire()


def test_capture_and_live_read_both_include_the_solved_placement(release, pld_ir, tmp_path):
    scene, _, label, other = placed_scene()
    marker = square("live")
    marker.always.next_to(label, P.DOWN, buff=.1)
    scene.add(marker)
    scene.play(label.animate(run_time=1, rate_func=P.linear).shift(P.RIGHT))
    scene.play(other.animate(run_time=0).next_to(label, P.UP, buff=.1))
    scene.play(label.animate(run_time=1, rate_func=P.linear).shift(P.LEFT))
    scene.wait(.1)
    ev = _run(scene, tmp_path, pld_ir)
    for f in range(61):
        x = 5. - abs(f - 30) / 30
        np.testing.assert_allclose(ev.points("sign", f).mean(0), [x, 2., 0.], atol=1e-6)
        np.testing.assert_allclose(ev.points("live", f).mean(0), [x, 1.5, 0.], atol=1e-6)
        if f >= 30:
            np.testing.assert_allclose(ev.points("other", f).mean(0), [5., 2.5, 0.], atol=1e-6)


@pytest.mark.parametrize("owned", [False, True])
def test_move_along_path_follows_the_placed_line_not_its_unplaced_points(owned, release, pld_ir, tmp_path):
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    scene = P.Scene(fps=10)
    obstacle = square("train")
    line = P.Line(P.LEFT, P.RIGHT, key="rail")
    path = Owner(Group(key="carriage"), line) if owned else line
    P.avoid(path, obstacle, candidates=[(3., 2.)], clearance=.1)
    marker = square("marker")
    scene.add(obstacle, path, marker)
    scene.play(P.MoveAlongPath(marker, line, run_time=1, rate_func=P.linear))
    scene.wait(.2)
    ev = _run(scene, tmp_path, pld_ir)
    for f in range(11):
        np.testing.assert_allclose(ev.points("rail", f)[[0, -1]], [[2., 2., 0.], [4., 2., 0.]], atol=1e-6)
        np.testing.assert_allclose(ev.points("marker", f).mean(0), [2 + f/5, 2., 0.], atol=1e-6)


def test_a_capture_that_also_repaints_does_not_return_the_pre_play_paint():
    scene, _, label, other = placed_scene()
    other.set_fill(opacity=.8)
    scene.play(other.animate.next_to(label, P.UP).set_fill(opacity=.25))
    assert other.get_fill_opacity() == pytest.approx(.25)
    unknown(other.get_center)
    scene.to_wire()


def test_an_edit_about_a_point_a_placement_moves_leaves_what_it_moves_unknown():
    """A scale about a group's centre reads where the build places one member, so the other
    member's place is unknown too; a translation and paint read no placement and answer."""
    scene = P.Scene(fps=30)
    obstacle = square("train")
    placed, loose = P.avoid(square("sign"), obstacle, candidates=[(5., 0.)], clearance=.1), square("loose")
    group = P.VGroup(placed, loose)
    scene.add(obstacle, group)
    scene.play(group.animate.shift(P.RIGHT).set_fill(opacity=.5))
    np.testing.assert_allclose(loose.get_center(), [1., 0., 0.], atol=1e-9)
    assert loose.get_fill_opacity() == pytest.approx(.5)
    scene.play(group.animate.scale(2).set_fill(opacity=.25))
    assert "sign" in unknown(loose.get_center)
    unknown(group.get_center)
    assert loose.get_fill_opacity() == pytest.approx(.25)
    scene.to_wire()


def test_a_copy_of_a_member_its_placed_owner_moves_is_refused():
    """A member's copy leaves its owner, and with it the placement; the owner's copy keeps it."""
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    scene = P.Scene(fps=30)
    obstacle = square("train")
    member = square("sign")
    owner = P.avoid(Owner(Group(key="carriage"), member), obstacle, candidates=[(5., 0.)], clearance=.1)
    scene.add(obstacle, owner)
    scene.wait()
    assert "copy" in unknown(member.copy)
    owner.copy()
    assert member.width == pytest.approx(.4)
    scene.to_wire()


def test_a_read_of_a_placed_label_not_yet_played_does_not_hold_its_state():
    """A label not yet taken by a play is still the author's to edit: a read of it after
    another play answers what it holds when read, never a state kept from an earlier read."""
    scene = P.Scene(fps=30)
    obstacle = square("train")
    scene.add(obstacle)
    scene.play(obstacle.animate.shift(P.LEFT))
    label = P.avoid(square("sign"), obstacle, candidates=[(4., 2.)], clearance=.1)
    assert label.width == pytest.approx(.4) and label.get_fill_opacity() == pytest.approx(1)
    label.set_fill(opacity=.5)
    label.scale(2, about_point=P.ORIGIN)
    scene.play(P.Add(label))
    scene.wait()
    assert label.width == pytest.approx(.8) and label.get_fill_opacity() == pytest.approx(.5)
    unknown(label.get_center)
    scene.to_wire()


def test_declaring_avoid_after_a_read_refuses_the_next_read():
    """A read kept before the declaration is not answered again: through the object, the
    group that holds it, and the member of an owner that avoids."""
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    scene = P.Scene(fps=30)
    obstacle = square("train")
    scene.add(obstacle)
    scene.wait()
    label, held, member = square("sign"), square("held"), square("member")
    group, owner = P.VGroup(held), Owner(Group(key="carriage"), member)
    for read in (label.get_center, group.get_center, member.get_center):
        np.testing.assert_allclose(read(), [0., 0., 0.], atol=1e-9)
    for target in (label, held, owner):
        P.avoid(target, obstacle, candidates=[(4., 2.)], clearance=.1)
    for read in (label.get_center, group.get_center, member.get_center):
        unknown(read)
    scene.to_wire()
