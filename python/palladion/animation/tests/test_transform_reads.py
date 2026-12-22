"""Post-transform uses must never fall back to the hidden authored node."""

import numpy as np
import pytest

import palladion as P
from palladion.animation import (Broadcast, Circumscribe, Flash, MoveAlongPath,
                                 ShowPassingFlashWithThinningStrokeWidth, SpringTo)
from palladion.animation.tests.golden import Evaluated
from palladion.morph import Transform


def scene(*handles, timeline):
    s = P.Scene(fps=10)
    s.add(*handles)
    s.timeline = timeline
    return s


@pytest.mark.parametrize("moved", ["source", "target"])
def test_a_later_box_belongs_to_the_result_not_the_endpoint(moved, pld_ir, tmp_path):
    x, target = P.Square(), P.Circle().shift(2 * P.UP)
    label = P.Dot(key="marker")
    shift = x if moved == "source" else target
    s = scene(x, label, target, timeline=P.Sequential(
        Transform(x, target), shift.animate.shift(P.RIGHT), label.animate.move_to(x)))
    ev = Evaluated(pld_ir, s, tmp_path)
    pts = ev.points("marker", 30)
    expected = 2 * P.UP + (P.RIGHT if moved == "source" else 0.)
    np.testing.assert_allclose((pts.min(0) + pts.max(0)) / 2, expected, atol=1e-6)


@pytest.mark.parametrize("effect", [Broadcast, Flash, Circumscribe, ShowPassingFlashWithThinningStrokeWidth,
                                     lambda x: SpringTo(x, P.UP, stiffness=80, damping=12)])
def test_prebuilt_consumers_require_a_replacement_target(effect):
    def make(fixed):
        x, b = P.Square(), P.Circle().shift(2 * P.RIGHT)
        first = P.ReplacementTransform(x, b) if fixed else Transform(x, b)
        return scene(x, timeline=P.Sequential(first, effect(b if fixed else x)))

    with pytest.raises(NotImplementedError, match="TRANSFORM_CONSUMER.*ReplacementTransform"):
        make(False).to_wire()
    make(True).to_wire()


def test_unordered_constructor_read_identifies_the_two_items():
    x, b = P.Circle(), P.Square()
    with pytest.raises(NotImplementedError, match="TRANSFORM_ORDER.*Sequential.*Flash first"):
        scene(x, timeline=P.Parallel(Flash(x), Transform(x, b))).to_wire()
    x, b = P.Circle(), P.Square()
    scene(x, timeline=P.Sequential(Flash(x), Transform(x, b))).to_wire()


def test_path_in_a_transformed_group_is_not_the_prepared_path():
    def build(fixed):
        a, b, dot = P.Circle(), P.Square(), P.Dot()
        first = P.ReplacementTransform if fixed else Transform
        s = scene(a, dot, timeline=P.Sequential(first(P.VGroup(a), P.VGroup(b)),
                                                MoveAlongPath(dot, b if fixed else a)))
        s.to_wire()

    with pytest.raises(NotImplementedError, match="TRANSFORM_POINTS.*ReplacementTransform"):
        build(False)
    build(True)


def test_live_box_follows_the_role_not_its_hidden_source(pld_ir, tmp_path):
    from palladion.rate import linear

    a, b = P.Square(), P.Square().shift(3 * P.UP)
    row = P.VGroup(a, P.Circle().shift(4 * P.RIGHT))
    # Bind before any transform exists, in both vocabularies. Only a raw
    # core read should stay at the original node after the transform.
    label = P.Dot(key="label")
    label.always.next_to(a, P.UP, buff=.25)
    marker = P.Dot(key="marker").move_to(a.live.get_center())
    raw = P.Dot(key="raw").move_to([a.node.read_box("anchor", 0), 0., 0.])
    s = scene(row, label, marker, raw, timeline=P.Sequential(
        a.animate(rate_func=linear).shift(P.RIGHT),
        Transform(a, b, rate_func=linear),
        row.animate(rate_func=linear).shift(2 * P.RIGHT),
        Transform(a, P.Square().shift(P.DOWN), rate_func=linear), P.Wait(.2)))
    assert s.to_wire() == s.to_wire()
    ev = Evaluated(pld_ir, s, tmp_path)

    def center(name, f):
        pts = ev.points(name, f)
        return (pts.min(0) + pts.max(0)) / 2

    for f in range(41):
        x = np.interp(f, [0, 10, 20, 30, 40], [0, 1, 0, 2, 0])
        y = np.interp(f, [0, 10, 20, 30, 40], [0, 0, 3, 3, -1])
        np.testing.assert_allclose(center("marker", f), [x, y, 0.], atol=1e-6)
        np.testing.assert_allclose(center("label", f), [x, y + 1.33, 0.], atol=1e-6)
        assert center("raw", f)[0] == pytest.approx(min(f / 10, 1.) - 1., abs=1e-6)


def test_historical_transform_still_requires_the_morph_handle():
    def build(fixed):
        a, b, label = P.Square(), P.Circle().shift(2 * P.UP), P.Dot()
        play = Transform(a, b)
        label.always.next_to(play.morph if fixed else a, P.UP)
        s = P.Scene(fps=10, frame_clock="manim")
        s.add(a, label)
        s.timeline = P.Sequential(play, P.Wait(1))
        s.to_wire()

    with pytest.raises(NotImplementedError, match=r"TRANSFORM_LIVE.*\.morph"):
        build(False)
    build(True)


def test_a_captured_box_used_before_the_transform_remains_legal():
    a, b, marker = P.Square(), P.Circle(), P.Dot()
    scene(a, marker, timeline=P.Sequential(marker.animate.next_to(a), Transform(a, b))).to_wire()


@pytest.mark.parametrize("failed", [False, True])
def test_a_following_replacement_keeps_no_transient_result_buffers(failed):
    a, b, c = P.Square(), P.Circle(), P.Triangle()
    later = P.ReplacementTransform(a, c)
    s = scene(a, timeline=P.Sequential(Transform(a, b), later))
    if failed:
        # The producer rejects this in _check, after the consumer
        # has made its pairs. Failure must roll back both preparations.
        b.node.tween("translation", to=(1, 0, 0), during=s.core.beat(1))
        with pytest.raises(NotImplementedError, match="TRANSFORM_TARGET_CLIP"):
            s.to_wire()
    else:
        assert s.to_wire() == s.to_wire()
    assert not later._nodes and not later._marked and not later._ghosts
    assert later._single is None


def test_a_prepared_replacement_can_be_reused_after_a_persistent_transform():
    from palladion.timeline.tests.wiremodel import Model

    a, b, c = P.Circle(), P.Triangle(), P.Square()
    replacement = P.ReplacementTransform(a, c, key="again")
    shell = replacement.morph.node
    ordinary = P.Sequential(replacement)
    s = scene(a, timeline=ordinary)

    def export():  # generated nodes record the export site
        return s.to_wire()

    original = export()
    prior, = shell.children
    s.timeline = P.Sequential(Transform(a, b), replacement)
    for _ in range(2):
        model = Model(export())
        assert model.keys.count("again.morph.0") == 1
        assert shell.children == [prior] and prior.parent is shell
    s.timeline = ordinary
    assert export() == original


def test_a_deliberate_hold_of_a_line_uses_the_role_at_the_cut(pld_ir, tmp_path):
    from palladion.rate import linear

    a, b = P.Square().shift(2 * P.LEFT), P.Square().shift(2 * P.RIGHT)
    start = a.live.get_center()
    line = P.Line(start, start + P.UP, key="line")
    marker = P.Dot(key="marker").move_to(start)
    s = scene(a, line, marker, timeline=P.Sequential(
        P.Parallel(Transform(a, b, rate_func=linear),
                   P.FadeIn(line, suspend_mobject_updating=True, rate_func=linear)),
        P.Wait(.2)))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in (1, 5, 9, 10, 11):
        assert ev.points("line", f)[0, 0] == pytest.approx(-2 if f < 10 else 2)
        assert ev.points("marker", f)[:, 0].max() == pytest.approx(min(2., .4*f - 2) + .08)
