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


def test_unbounded_live_reads_of_a_transformed_source_need_a_live_drawable():
    def build(fixed):
        a, b, label = P.Square(), P.Circle().shift(2 * P.UP), P.Dot()
        play = Transform(a, b)
        label.always.next_to(play.morph if fixed else a, P.UP)
        scene(a, label, timeline=P.Sequential(play, P.Wait(1))).to_wire()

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
