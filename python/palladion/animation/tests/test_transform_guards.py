"""Cases where the animation must see the aligned family, not the old path."""

import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.morph import Transform
from palladion.timeline.tests.wiremodel import Model


def _scene(source, *items):
    scene = P.Scene(fps=30)
    scene.add(source)
    scene.timeline = P.Sequential(*items)
    return scene


def test_counted_defaults_are_refused_only_when_the_value_changes():
    def write(n, **kwargs):
        a = P.Circle()
        b = P.VGroup(*(P.Square() for _ in range(n)))
        return _scene(a, Transform(a, b, key="grow"), P.Write(a, **kwargs)).to_wire()

    # Three members still give a one-second write and 0.2 lag.
    assert write(3)
    with pytest.raises(NotImplementedError, match=r"TRANSFORM_DEFAULT.*run_time=2.*lag_ratio=0.2"):
        write(15)
    model = Model(write(15, run_time=2, lag_ratio=0.2))
    for i in range(15):
        assert model.clips(model.node(f"grow.morph.{i}"), fb.PropertyId.TrimEnd)


def test_a_glyph_moved_under_a_target_is_not_hidden_by_its_owner():
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        for order in (P.Parallel, P.Sequential):
            a, b = P.VGroup(P.Circle(), P.Square()), P.MathTex("a", "b")
            scene = _scene(a, order(b[0].animate.shift(P.RIGHT), Transform(a, b)))
            if order is P.Parallel:
                with pytest.raises(NotImplementedError, match="TRANSFORM_TARGET_MOVES.*Sequential"):
                    scene.to_wire()
            else:
                scene.to_wire()


def test_a_raw_clip_is_not_proved_ordered_by_the_absence_of_a_writer():
    a, b = P.Square(), P.Circle()
    scene = _scene(a, Transform(a, b))
    b.node.tween("translation", to=(1, 0, 0), during=scene.core.beat(1))
    with pytest.raises(NotImplementedError, match="TRANSFORM_TARGET_CLIP.*Sequential"):
        scene.to_wire()
    a, b = P.Square(), P.Circle()
    _scene(a, b.animate.shift(P.RIGHT), Transform(a, b)).to_wire()


def test_a_trimmed_target_cannot_be_repeated_as_an_untrimmed_padding_copy():
    a, b = P.VGroup(P.Square(), P.Circle()), P.Triangle()
    b.node.trim_end = 0.5
    with pytest.raises(NotImplementedError, match="trim_end.*as many members"):
        _scene(a, Transform(a, b)).to_wire()
    a, b = P.VGroup(P.Square(), P.Circle()), P.Triangle()
    b.node.trim_end = 0.5
    _scene(a, Transform(a, P.VGroup(b, P.Circle()))).to_wire()


def test_a_failed_second_alignment_leaves_no_projection_on_the_source():
    a = P.Circle()
    b, c = P.VGroup(P.Square(), P.Circle()), P.Triangle()
    c.node.trim_end = 0.5
    first, second = Transform(a, b, key="first"), Transform(a, c, key="second")
    scene = _scene(a, first, second)

    def export():
        return scene.to_wire()

    with pytest.raises(NotImplementedError, match="trim_end"):
        export()
    assert not a.submobjects and c.node.parent is None
    c.node.trim_end = 1
    wire = export()
    assert export() == wire
    assert not a.submobjects and c.node.parent is None


def test_a_plot_that_follows_a_tracker_is_refused_as_a_source_and_the_named_form_builds():
    """A traced plot whose function reads a tracker follows it as Manim's redrawn plot does:
    Manim redraws it from its function when the morph ends, where a result keeps the target's
    shape. The refusal names ReplacementTransform, which builds."""
    from palladion.mobject import RecordedBoxes
    from palladion.plot import Axes

    def scene(cls):
        with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
            ax, a = Axes(), P.ValueTracker(1.0)
            g = ax.plot(lambda x: a.get_value() * x ** 2 / 4, key="g")
            s = _scene(g, cls(g, P.Square()))
            s.add(ax, a)
            return s.to_wire()

    with pytest.raises(NotImplementedError, match=r"MANIM_FORM_UNSUPPORTED: Transform: g, of its source <ParametricFunction key='g'>, "
                                                  r"follows something \(its function: .*Write ReplacementTransform\(a, b\)"):
        scene(Transform)
    assert scene(P.ReplacementTransform)


@pytest.mark.parametrize("follows", ["source", "target", "both"])
def test_a_label_that_follows_is_refused_at_the_line_and_the_named_form_builds(follows):
    """Of `TransformMatchingTex` too: `ReplacementTransform` ends with the target itself on
    screen, which follows from there on."""
    from palladion.tex.tests.conftest import FakeStructures

    def scene(cls):
        dot, a, b = P.Dot(key="dot"), P.MathTex("x", "=", "1", key="a"), P.MathTex("x", "=", "2", key="b")
        for name, label in (("source", a), ("target", b)):
            if follows in (name, "both"):
                label.always.next_to(dot, P.UP)
        s = _scene(dot, cls(a, b), dot.animate.shift(P.RIGHT))
        s.add(a)
        return s.to_wire()

    with using_measure_provider(FakeStructures()):
        with pytest.raises(DiagnosticError, match=r"test_transform_guards.py:\d+: .*follows something.*"
                                                  r"Write ReplacementTransform\(a, b\)"):
            scene(P.TransformMatchingTex)
        assert scene(P.ReplacementTransform)
