"""Public Transform and its builders, measured against Manim CE 0.20.1."""

import numpy as np
import pytest

import palladion as P

from . import golden
from .morph_golden import compare_paint


@pytest.mark.parametrize("flag, value, extra, loss", [
    ("introducer", True, {}, "add a to the scene first"),
    ("path_func", lambda start, end, alpha: start, {}, "straight instead of following the custom path"),
    ("path_arc_centers", [P.ORIGIN], {"path_arc": 1}, "straight instead of circling"),
    ("path_arc_axis", P.RIGHT, {"path_arc": 1}, "straight instead of swinging out of the plane"),
    ("_on_finish", lambda _: None, {}, "no Python callback"),
    ("use_override", False, {}, "unchanged for objects without a custom Transform override"),
])
def test_unavailable_transform_options_name_the_difference_and_a_plain_play(flag, value, extra, loss):
    from palladion.ir.diagnostics import DiagnosticError

    a, b = P.Square(), P.Circle()
    with pytest.raises(DiagnosticError, match="MANIM_FORM_UNSUPPORTED") as error:
        P.Transform(a, b, **{flag: value}, **extra)
    assert all(text in str(error.value) for text in (flag, "Transform(a, b)", loss))
    scene = P.Scene(fps=10)
    scene.add(a)
    scene.timeline = P.Sequential(P.Transform(a, b))
    assert scene.to_wire()


@pytest.mark.parametrize("name", ["mobject", "target_mobject"])
def test_an_empty_endpoint_names_the_drawable_alternative(name):
    from palladion.ir.diagnostics import DiagnosticError

    a, b = P.Square(), P.Circle()
    with pytest.raises(DiagnosticError, match=f"{name}=None.*two drawable objects"):
        P.Transform(None, b) if name == "mobject" else P.Transform(a)
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(P.Transform(a, b))
    assert s.to_wire()


@pytest.mark.parametrize("flag", ["match_height", "match_width", "match_depth", "match_center", "stretch"])
def test_become_names_unsupported_adjustments_and_the_plain_morph(flag):
    a, b = P.Square(), P.Circle()
    with pytest.raises(NotImplementedError, match=rf"become.*{flag}.*Transform\(a, b\).*without"):
        a.animate.become(b, **{flag: True})
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(P.Transform(a, b))
    assert s.to_wire()


@pytest.mark.parametrize("positional", [False, True])
def test_transform_with_replacement_puts_the_target_in_the_sources_slot(positional):
    a, b = P.Square(), P.Circle()
    scene = P.Scene(fps=10)
    scene.add(a)
    play = (P.Transform(a, b, None, 0.7, P.OUT, None, True) if positional else
            P.Transform(a, b, replace_mobject_with_target_in_scene=True, path_arc=0.7))
    assert isinstance(play, P.ReplacementTransform) and play.path_arc == 0.7
    scene.timeline = P.Sequential(play, P.FadeOut(b))
    assert scene.to_wire()


@pytest.mark.parametrize("kind,attr", [("MoveToTarget", "target"), ("Restore", "saved_state")])
def test_pose_replacement_names_which_handle_to_animate_afterwards(kind, attr, pld_ir, tmp_path):
    from palladion.ir.diagnostics import DiagnosticError

    a = P.Square()
    if kind == "MoveToTarget":
        a.generate_target().shift(P.RIGHT)
    else:
        a.save_state().shift(P.RIGHT)
    pose = getattr(a, attr)
    pose.node.key = "pose"
    with pytest.raises(DiagnosticError, match=kind + ".*replace_mobject_with_target_in_scene") as error:
        getattr(P, kind)(a, replace_mobject_with_target_in_scene=True)
    assert f"ReplacementTransform(a, a.{attr})" in str(error.value)
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(P.ReplacementTransform(a, pose), P.Wait(0.1), P.FadeOut(pose), P.Wait(0.1))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.visible("pose", 10) and not ev.visible("pose", 21)


def test_become_keeps_the_builders_start_and_elastic_end(pld_ir, tmp_path):
    a, b = P.Square(), P.Square().shift(4 * P.RIGHT)
    a.node.key = "source"
    move = a.animate(run_time=(1, 3), rate_func=P.linear, key="play").at(1).until(3).become(b)
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Parallel(P.Wait(4), move)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.visible("source", 9) and ev.visible("play.morph", 10)
    for frame, x in ((10, 0), (20, 2), (30, 4)):
        np.testing.assert_allclose(ev.points("play.morph", frame)[:, 0].mean(), x, atol=golden.TOL)


@pytest.mark.parametrize("layout", ["flex", "grid"])
@pytest.mark.parametrize("kind", ["Transform", "MoveToTarget", "Restore"])
def test_layout_morph_remedy_uses_fresh_shapes_without_the_layout(layout, kind, pld_ir, tmp_path):
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.layout import Flex, Grid

    def play(a):
        if kind == "Transform":
            return P.Transform(a, P.Circle())
        if kind == "MoveToTarget":
            a.generate_target().shift(P.RIGHT)
            return P.MoveToTarget(a)
        a.save_state()
        a.shift(P.RIGHT)
        return P.Restore(a)

    a = (Flex(P.Square(), P.Circle(), gap=0.5) if layout == "flex" else
         Grid(P.Square(), P.Circle(), columns=2, column_gap=0.5))
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(play(a))
    with pytest.raises(DiagnosticError, match=r"SUBJECT_GEOMETRY_UNAVAILABLE.*without.*placement.*fresh.*VGroup"):
        s.to_wire()
    a = P.VGroup(P.Square(), P.Circle())
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(play(a))
    assert golden.Evaluated(pld_ir, s, tmp_path).frames


def _check(ev, key, frame, points, paint):
    assert ev.visible(key, frame)
    np.testing.assert_allclose(ev.points(key, frame), points, rtol=0, atol=golden.TOL, err_msg=f"frame {frame}")
    compare_paint(ev.style(key, frame), paint, f"frame {frame}")


@pytest.mark.parametrize("name", ["move_to_target", "Restore"])
def test_saved_and_target_copies(name, pld_ir, tmp_path):
    # v5_transform_general originally verified rewrites. Use the very
    # same frames for the public forms themselves, including cleanup.
    case = next(c for c in golden.load("v5_transform_general") if c["name"] == name)
    a = P.Square(side_length=1.2, fill_opacity=0.5).shift([-1.0, 0.5, 0.0])
    if name == "move_to_target":
        assert a.generate_target() is a.target
        a.target.shift([1.0, 1.0, 0.0]).scale(0.5).set_color("#FC6255")
        play = P.MoveToTarget(a)
    else:
        assert a.save_state() is a
        a.shift([1.5, -1.0, 0.0]).scale(0.5).set_color("#FC6255")
        play = P.Restore(a)
    play.key = "play"
    s = P.Scene(fps=30)
    s.add(a)
    s.timeline = P.Sequential(play, P.Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    points = golden.decode(case["points"][0])
    paint = golden.decode(case["style"])
    for f in range(case["frames"] + 1):
        _check(ev, "play.morph", f, points[f], paint[f, 0])


def test_regenerating_a_target_keeps_the_previous_plays_copy():
    a = P.Square()
    first = a.generate_target(use_deepcopy=True)
    first.shift(P.UP)
    move = P.MoveToTarget(a)
    second = a.generate_target()
    second.shift(P.RIGHT)
    assert first is move.target_mobject and first is not second
    assert first.node is not a.node and second.node is not a.node
    assert vars(second).get("target") is None
    scene = P.Scene(fps=10)
    scene.add(a)
    scene.timeline = P.Sequential(move, P.MoveToTarget(a))
    assert scene.to_wire() == scene.to_wire()


@pytest.mark.parametrize("name, make", [("MoveToTarget", "generate_target"), ("Restore", "save_state")])
def test_missing_snapshot_names_a_setup_that_builds(name, make):
    from palladion.ir.diagnostics import DiagnosticError

    a = P.Square()
    cls = getattr(P, name)
    with pytest.raises(DiagnosticError, match=f"{name}.*{make}"):
        cls(a)
    getattr(a, make)()
    if name == "MoveToTarget":
        a.target.shift(P.RIGHT)
    else:
        a.shift(P.RIGHT)
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(cls(a))
    assert s.to_wire()


@pytest.mark.parametrize("kind", ["MoveToTarget", "Restore"])
def test_play_form_snapshot_uses_the_played_pose_on_the_original_handle(kind, pld_ir, tmp_path):
    from palladion.ir.diagnostics import DiagnosticError

    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    s.play(a.animate.shift(2 * P.RIGHT))
    np.testing.assert_allclose(a.copy().get_center(), 2 * P.RIGHT)
    np.testing.assert_allclose(a.base.get_center(), P.ORIGIN)
    np.testing.assert_allclose(a.base.copy().get_center(), P.ORIGIN)
    if kind == "MoveToTarget":
        pose = a.generate_target()
        assert pose is a.target
        pose.shift(P.RIGHT)
        start, x0, x1 = 10, 2, 3
    else:
        assert a.save_state() is a
        pose = a.saved_state
        s.play(a.animate.shift(P.RIGHT))
        start, x0, x1 = 20, 3, 2
    np.testing.assert_allclose(pose.get_center(), x1 * P.RIGHT)
    s.play(getattr(P, kind)(a, key="play", rate_func=P.linear))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        pose.shift(P.UP)
    s.wait(0.2)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for offset, x in ((0, x0), (5, 2.5), (10, x1)):
        points = ev.points("play.morph", start + offset)
        np.testing.assert_allclose(points[:, 0].mean(), x, atol=golden.TOL)


@pytest.mark.parametrize("method", ["copy", "generate_target", "save_state"])
@pytest.mark.parametrize("prior", [False, True])
def test_play_form_does_not_snapshot_the_base_when_the_played_pose_is_unknown(method, prior):
    from palladion.ir.diagnostics import DiagnosticError

    s = P.Scene(fps=10)
    a, b = P.Square(), P.Circle()
    if prior:
        a.save_state()
        a.generate_target()
    saved, target = a.saved_state, a.target
    s.add(a, b)
    s.play(P.TransformFromCopy(b, a))  # the target's aligned points are not known
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        getattr(a, method)()
    assert a.saved_state is saved and a.target is target
    if prior:
        assert P.Restore(a).target_mobject is saved
    np.testing.assert_allclose(a.base.copy().get_center(), P.ORIGIN)
    assert s.to_wire()


def test_before_play_the_copy_keeps_its_own_poses():
    a = P.Square().save_state()
    a.animate.shift(P.LEFT)  # superseded, but no play has been run
    a.generate_target().shift(P.UP)
    assert a.target.target is None
    b = a.copy()
    assert b.saved_state is not a.saved_state and b.target is not a.target
    np.testing.assert_allclose(b.target.get_center(), P.UP)
    assert P.Restore(b).target_mobject is b.saved_state
    assert P.MoveToTarget(b).target_mobject is b.target


@pytest.mark.parametrize("case", ["slot_only", "separate_plays", "shared_member", "saved_member", "after_save"])
def test_post_play_copies_do_not_claim_inherited_pose_slots(case):
    from palladion.ir.diagnostics import DiagnosticError

    s = P.Scene(fps=10)
    a = P.Square().save_state()
    t = a.generate_target()
    if case == "slot_only":
        s.add(a.saved_state)
        s.play(a.saved_state.animate.shift(P.RIGHT))
        b = a.copy()
    elif case == "separate_plays":
        s.add(a, t)
        s.play(P.Rotate(a, angle=P.PI / 2))
        s.play(t.animate.shift(P.UP))
        assert a.target is t
        b = P.VGroup(a, t).copy()[0]
    elif case == "after_save":
        s.add(a)
        s.play(a.animate.shift(P.RIGHT))
        a.save_state()
        b = a.copy()
    else:
        g = P.VGroup(a, t)
        s.add(g)
        s.play(g.animate.shift(P.RIGHT))
        if case == "saved_member":
            a.save_state()
        b = g.copy()[0]
    for read in (lambda: b.target, lambda: b.saved_state, lambda: P.MoveToTarget(b), lambda: P.Restore(b)):
        with pytest.raises(DiagnosticError, match=r"PLAY_READ_UNKNOWN.*copy.*play") as err:
            read()
        assert err.value.file == __file__
    # A new explicit snapshot uses the copy's own pose, not a slot it inherited.
    b.save_state()
    target = b.generate_target()
    assert P.Restore(b).target_mobject is b.saved_state
    assert P.MoveToTarget(b).target_mobject is target
    assert s.to_wire()


def test_playing_the_original_does_not_freeze_its_offscreen_saved_pose():
    s = P.Scene(fps=10)
    a = P.Square().save_state()
    s.add(a)
    s.play(a.animate.shift(P.RIGHT))
    a.saved_state.shift(P.UP)
    dot = P.Dot(a.saved_state.get_center())
    s.play(P.FadeIn(dot))
    np.testing.assert_allclose(dot.get_center(), P.UP)
    assert s.to_wire()


@pytest.mark.parametrize("kind", ["FadeToColor", "FadeTransform", "FadeTransformPieces", "SpringTo"])
def test_internal_recording_keeps_the_explicit_target_through_export(kind):
    s = P.Scene(fps=10)
    a = P.VGroup(P.Square(), P.Circle()) if kind == "SpringTo" else P.Square()
    target = a.generate_target().shift(P.UP)
    if kind == "SpringTo":
        from palladion.animation import SpringTo

        s.add(a)
        s.timeline = P.Sequential(SpringTo(a, P.RIGHT, stiffness=60, damping=6, run_time=1.5))
    elif kind == "FadeTransformPieces":
        group = P.VGroup(a)
        s.add(group)
        s.play(P.FadeTransformPieces(group, P.VGroup(P.Circle())))
    else:
        s.add(a)
        s.play(P.FadeToColor(a, P.RED) if kind == "FadeToColor" else P.FadeTransform(a, P.Circle()))
    assert s.to_wire()
    assert a.target is target
    assert P.MoveToTarget(a).target_mobject is target


def test_animate_supersedes_the_target_until_generate_target(pld_ir, tmp_path):
    from palladion.ir.diagnostics import DiagnosticError

    a = P.Square()
    a.generate_target().shift(P.UP)
    s = P.Scene(fps=10)
    s.add(a)
    move = a.animate.shift(P.RIGHT)
    with pytest.raises(DiagnosticError, match=r"PLAY_READ_UNKNOWN.*animate.*generate_target"):
        _ = a.target
    s.play(move)
    with pytest.raises(DiagnosticError, match=r"PLAY_READ_UNKNOWN.*animate.*generate_target"):
        P.MoveToTarget(a)
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        P.MoveToTarget(a.copy())
    a.generate_target().shift(P.RIGHT)
    s.play(P.MoveToTarget(a, key="move"))
    s.wait(0.1)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    np.testing.assert_allclose(ev.points("move.morph", 20)[:, :2].mean(axis=0), [2, 0], atol=golden.TOL)


@pytest.mark.parametrize("kind", ["MoveToTarget", "Restore"])
def test_a_played_pose_is_read_at_its_new_place_by_the_original(kind, pld_ir, tmp_path):
    a = P.Square()
    pose = a.generate_target() if kind == "MoveToTarget" else a.save_state().saved_state
    s = P.Scene(fps=10)
    s.add(a, pose)
    s.play(pose.animate.shift(P.RIGHT))
    s.play(getattr(P, kind)(a, key="move", rate_func=P.linear))
    s.wait(0.1)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    for frame, x in ((10, 0), (15, 0.5), (20, 1)):
        np.testing.assert_allclose(ev.points("move.morph", frame)[:, 0].mean(), x, atol=golden.TOL)


def test_the_public_transform_holds_the_result_for_a_later_fade():
    a = P.Circle()
    scene = P.Scene(fps=10)
    scene.add(a)
    scene.timeline = P.Sequential(P.Transform(a, P.Triangle()), a.animate.become(P.Square()), P.FadeOut(a))
    assert scene.to_wire() == scene.to_wire()


def test_restore_after_resaving_names_the_order_that_restores_the_fresh_pose():
    from palladion.ir.diagnostics import DiagnosticError

    a = P.Square().save_state()
    old = P.Restore(a)
    a.shift(P.UP).save_state()
    s = P.Scene(fps=10)
    s.add(a)
    s.timeline = P.Sequential(old)
    with pytest.raises(DiagnosticError, match=r"Restore.*save_state.*after the last"):
        s.to_wire()
    s.timeline = P.Sequential(P.Restore(a))
    assert s.to_wire()


@pytest.mark.filterwarnings("error::palladion.mobject.edits.BaseEditWarning")
@pytest.mark.parametrize("kind", ["Transform", "ReplacementTransform", "TransformFromCopy", "become",
                                  "move_to", "change_shape", "MoveToTarget", "Restore"])
def test_public_forms_follow_manims_points_and_paint(kind, pld_ir, tmp_path):
    cases = [c for c in golden.load("v12_transform_public") if c["kind"] == kind]
    assert cases
    for i, case in enumerate(cases):
        a = P.Square(side_length=1.2, fill_opacity=0.4).shift(2 * P.LEFT)
        b = P.Square(side_length=0.8, fill_opacity=0.9).shift(2 * P.RIGHT + P.UP).set_color(P.YELLOW)
        a.node.key, b.node.key = "source", "target"
        opts = dict(path_arc=case["angle"], rate_func=P.linear)
        if kind == "move_to":
            play = a.animate(**opts).move_to(b.get_center()).set_color(P.YELLOW)
        elif kind == "become":
            play = a.animate(**opts).become(b)
        elif kind == "change_shape":
            play = a.animate(**opts).become(P.Circle(radius=0.75).shift(P.UP))
        elif kind in ("MoveToTarget", "Restore"):
            if kind == "MoveToTarget":
                a.generate_target()
                play, target = P.MoveToTarget(a, **opts), a.target
            else:
                a.save_state()
                play, target = P.Restore(a, **opts), a.saved_state
            target.shift(3 * P.RIGHT).set_fill(opacity=0.8)
        else:
            play = getattr(P, kind)(a, b, **opts)
        play.key = "play"
        fps = case["fps"]
        s = P.Scene(fps=fps)
        s.add(a)
        s.timeline = P.Sequential(play, P.Wait(1 / fps))
        ev = golden.Evaluated(pld_ir, s, tmp_path, name=f"case{i}")
        points, paint = golden.decode(case["points"]), golden.decode(case["paint"])
        for f in range(fps + 1):
            key = "source" if kind == "move_to" else "play.morph"
            if f == fps and kind in ("ReplacementTransform", "TransformFromCopy"):
                key = "target"
            _check(ev, key, f, points[f], paint[f])
            assert ev.visible("source", f) == (kind in ("TransformFromCopy", "move_to"))
