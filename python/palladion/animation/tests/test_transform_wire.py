"""A Transform's second link must reference the first baked path, never its target."""

import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.timeline.tests.wiremodel import Model

from .test_transform_typeset import _end


def _transform(*args, **kwargs):
    from palladion.morph.transform import Transform

    return Transform(*args, **kwargs)


@pytest.mark.parametrize("sequence", [P.Sequential, P.Succession])
def test_second_link_starts_from_first_result_and_export_does_not_change_the_source(sequence):
    scene = P.Scene(fps=30)
    a, b, c = P.Circle(), P.Triangle(), P.Square()
    a.node.key, b.node.key, c.node.key = "original", "triangle", "square"
    node = a.node
    scene.add(a)
    scene.timeline = sequence(_transform(a, b, key="first"), _transform(a, c, key="second"))
    def export():  # nodes created in a plan record this site in the wire
        return scene.to_wire()

    wire = export()
    assert a.node is node and a.family_nodes() == [node]
    assert b.node.parent is None and c.node.parent is None
    assert export() == wire
    model = Model(wire)
    first, second = model.node("first.morph"), model.node("second.morph")
    assert _end(model, first) == (model.node("original"), model.node("triangle"))
    assert _end(model, second) == (first, model.node("square"))


def test_a_source_used_as_a_later_target_is_the_same_result():
    scene = P.Scene(fps=30)
    a = P.Square()
    scene.add(a)
    scene.timeline = P.Sequential(_transform(a, P.Circle(), key="one"), _transform(a, a, key="two"))
    model = Model(scene.to_wire())
    assert _end(model, model.node("two.morph")) == (model.node("one.morph"),) * 2


@pytest.mark.parametrize("after, prop", [
    (lambda a: P.FadeOut(a), fb.PropertyId.Opacity),
    (lambda a: P.Indicate(a), fb.PropertyId.StrokeColor),
    (lambda a: a.animate.shift(P.RIGHT), fb.PropertyId.Translation),
])
def test_an_item_after_the_transform_writes_the_result_not_the_authored_path(after, prop):
    scene = P.Scene(fps=30)
    a = P.Square()
    a.node.key = "original"
    scene.add(a)
    scene.timeline = P.Sequential(_transform(a, P.Circle(), key="m"), after(a))
    model = Model(scene.to_wire())
    assert model.clips(model.node("m.morph"), prop)
    assert not model.clips(model.node("original"), prop)


def test_a_target_moved_during_the_play_is_refused_and_the_named_order_builds():
    for order in (P.Parallel, P.Sequential):
        scene = P.Scene(fps=30)
        a, b = P.Circle(), P.Square()
        scene.add(a, b)
        scene.timeline = order(b.animate.shift(P.RIGHT), _transform(a, b))
        if order is P.Parallel:
            with pytest.raises(NotImplementedError, match="target.*Sequential"):
                scene.to_wire()
        else:
            scene.to_wire()
