"""Manim forms a translation of an owner's script meets: each builds, or is refused by name with
the form that builds today, and that form, applied as the message words it, builds."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
import palladion.expr
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.theme import LEFT, ORIGIN, RIGHT
from palladion.timeline import Scene, Sequential, Wait


def _refused(op, code: str = "MANIM_FORM_UNSUPPORTED") -> str:
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == code and (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    return str(e)


def test_transform_matching_tex_is_refused_naming_transform_matching_shapes_which_builds() -> None:
    from palladion.animation.tests import signed

    with using_measure_provider(signed.signed()):
        a, b = palladion.MathTex("x^2 + y"), palladion.MathTex("y + x^2")
        text = _refused(lambda: palladion.TransformMatchingTex(a, b))
        assert "write `TransformMatchingShapes(a, b)`" in text, text
        with pytest.raises(DiagnosticError, match="MANIM_FORM_UNSUPPORTED"):
            type("Mine", (palladion.TransformMatchingTex,), {})
        assert not isinstance(a, palladion.TransformMatchingTex)
        # the remedy, as worded
        scene = Scene(fps=30)
        scene.add(a)
        scene.timeline = Sequential(palladion.TransformMatchingShapes(a, b), Wait(1 / 30))
        assert scene.to_wire()


# -- shapes edited by a value that varies ------------------------------------------------------

class _At:
    """An expression's value with every read, runtime input and time bound to `x`."""

    def __init__(self, x: float):
        from palladion import expr as X

        class Bound(X._Eval):
            def value(self, e, frame):
                if e.op in (X.Op.Read, X.Op.RuntimeInput, X.Op.Time):
                    return np.float64(x)
                return super().value(e, frame)

        self.ev = Bound()

    def __call__(self, a) -> np.ndarray:
        from palladion import expr as X

        flat = [float(c) if not isinstance(c, X.Expr) else float(self.ev.value(c, None))
                for c in np.asarray(a, dtype=object).reshape(-1)]
        return np.array(flat).reshape(np.shape(a))


def _builds(*mobjects) -> None:
    scene = Scene()
    scene.add(*mobjects)
    scene.timeline = Wait(0.5)
    assert scene.to_wire()


def test_a_turn_by_an_expression_turns_an_expression_path_by_manims_matrix() -> None:
    t = palladion.ValueTracker(0.4)
    turned = palladion.Ellipse(width=2, height=1, expression_points=True).rotate(t.get_value(), about_point=ORIGIN)
    for a in (0.4, -1.3, 2.9):
        want = palladion.Ellipse(width=2, height=1).rotate(a, about_point=ORIGIN).points
        assert np.allclose(_At(a)(turned.points), want, atol=1e-12)
    in_place = palladion.Ellipse(width=2, height=1, expression_points=True).shift(RIGHT).rotate(t.get_value())
    assert np.allclose(_At(0.7)(in_place.points),
                       palladion.Ellipse(width=2, height=1).shift(RIGHT).rotate(0.7).points, atol=1e-12)
    assert all(not isinstance(z, palladion.expr.Expr) for z in np.asarray(turned.points)[:, 2])  # depth stays numbers
    _builds(turned, in_place)


def test_a_turn_by_an_expression_of_a_constant_path_is_refused_naming_the_expression_path_which_builds() -> None:
    t = palladion.ValueTracker(0.4)
    text = _refused(lambda: palladion.Ellipse(width=2, height=1).rotate(t.get_value()))
    assert "`Ellipse(..., expression_points=True)`" in text and "`tracker.base`" in text, text
    with pytest.raises(TypeError):  # still the refusal of a value of the wrong kind
        palladion.Circle().rotate(t.get_value())
    # the remedies, as worded
    _builds(palladion.Ellipse(width=2, height=1, expression_points=True).rotate(t.get_value()),
            palladion.Ellipse(width=2, height=1).rotate(t.base))


def test_a_scale_by_a_trackers_value_at_construction_names_the_trackers_number_and_the_expression_path() -> None:
    t = palladion.ValueTracker(1.5)
    text = _refused(lambda: palladion.Square().scale(t.get_value()))
    assert "`Square(..., expression_points=True)`" in text and "write `tracker.base` in place of each `tracker.get_value()` in the scale" in text, text
    group = palladion.VGroup(palladion.Square(), palladion.Circle())
    text = _refused(lambda: group.scale(t.get_value()))
    assert "`Square(..., expression_points=True)`" in text, text
    # the remedies, as worded: Manim's number now, or a scale that follows the tracker
    now = palladion.Square().scale(t.base)
    assert np.allclose(now.points, palladion.Square().scale(1.5).points)
    follows = palladion.Square(expression_points=True).scale(t.get_value())
    assert np.allclose(_At(2.0)(follows.points), palladion.Square().scale(2.0).points)
    _builds(now, follows)
    # a scale by an expression of time alone names no tracker
    text = _refused(lambda: palladion.Square().scale(1 + palladion.expr.time()))
    assert "tracker.base" not in text and "`Square(..., expression_points=True)`" in text, text
    # nor does one whose tracker starts from a value that varies: its base is no number either
    varying = palladion.ValueTracker(1 + palladion.expr.time())
    text = _refused(lambda: palladion.Square().scale(2 * varying.get_value()))
    assert "tracker.base" not in text and "`Square(..., expression_points=True)`" in text, text
    # where its base is a number, the sentence stands, and replacing the read as worded builds
    text = _refused(lambda: palladion.Square().scale(2 * t.get_value()))
    assert "write `tracker.base` in place of each `tracker.get_value()` in the scale" in text, text
    replaced = palladion.Square().scale(2 * t.base)
    assert np.allclose(replaced.points, palladion.Square().scale(3.0).points)
    _builds(replaced)


def test_a_shear_by_a_value_of_a_constant_path_names_the_timelines_apply_matrix_which_builds() -> None:
    # a shear has no `.animate` form (its recorder takes no off-diagonal matrix): the refusal names ApplyMatrix
    t = palladion.ValueTracker(0.5)
    text = _refused(lambda: palladion.Square().apply_matrix([[1, t.get_value()], [0, 1]]))
    assert "`ApplyMatrix(matrix, mob)`" in text and "mob.animate.apply_matrix" not in text, text
    # the remedy, as worded, with a number in place of the value
    sq = palladion.Square()
    scene = Scene(fps=30)
    scene.add(sq)
    scene.timeline = Sequential(palladion.ApplyMatrix([[1, 0.5], [0, 1]], sq), Wait(1 / 30))
    assert scene.to_wire()



# Each edit an expression path takes by a value: how it is written with the value, with a number,
# and on the timeline with a number (the form the refusal names).
_EDITS = {
    "rotate": (lambda m, v: m.rotate(v), lambda m: m.animate.rotate(0.4)),
    "scale": (lambda m, v: m.scale(v), lambda m: m.animate.scale(0.4)),
    "stretch": (lambda m, v: m.stretch(v, 0), lambda m: m.animate.stretch(0.4, 0)),
    "apply_matrix": (lambda m, v: m.apply_matrix([[1, v], [0, 1]]),
                     lambda m: palladion.ApplyMatrix([[1, 0.4], [0, 1]], m)),
}


def _refused_edit(op) -> str:
    """The refusal of an edit `_EDITS` writes: MANIM_FORM_UNSUPPORTED at the edit's own line there."""
    with pytest.raises(DiagnosticError) as info:
        op()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and e.file == __file__, str(e)
    return str(e)


@pytest.mark.parametrize("what", sorted(_EDITS))
def test_each_remedy_of_an_expression_edit_of_a_constant_path_builds_as_worded(what) -> None:
    edit, timeline = _EDITS[what]
    t = palladion.ValueTracker(0.4)
    text = _refused_edit(lambda: edit(palladion.Square(), t.get_value()))
    form = "`ApplyMatrix(matrix, mob)`" if what == "apply_matrix" else f"`mob.animate.{what}(...)`"
    assert "`Square(..., expression_points=True)`" in text and form in text, text
    # the expression path, made so when it is made: the edit follows the value
    follows = edit(palladion.Square(expression_points=True), t.get_value())
    assert np.allclose(_At(0.4)(follows.points), edit(palladion.Square(), 0.4).points, atol=1e-12)
    # the timeline's form, with a number
    sq = palladion.Square()
    scene = Scene(fps=30)
    scene.add(sq)
    scene.timeline = Sequential(timeline(sq), Wait(1 / 30))
    assert scene.to_wire()
    # the tracker's number now, in place of each `get_value()`: Manim's value there
    if what != "apply_matrix":  # a matrix is refused in words, before any tracker is read out of it
        assert "write `tracker.base` in place of each `tracker.get_value()`" in text, text
        now = edit(palladion.Square(), t.base)
        assert np.allclose(now.points, edit(palladion.Square(), 0.4).points)
        _builds(now)
    _builds(follows)


@pytest.mark.parametrize("what", sorted(_EDITS))
def test_each_remedy_of_an_expression_edit_of_a_typeset_builds_as_worded(what) -> None:
    from palladion.mobject import RecordedBoxes

    edit, timeline = _EDITS[what]
    t = palladion.ValueTracker(0.4)
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        text = _refused_edit(lambda: edit(palladion.Text("x"), t.get_value()))
        form = "`ApplyMatrix(matrix, mob)`" if what == "apply_matrix" else f"`mob.animate.{what}(...)`"
        assert "expression_points=True" not in text and form in text, text  # a typeset takes no such keyword
        # the timeline's form, with a number; the tracker's number now
        m = palladion.Text("x")
        scene = Scene(fps=30)
        scene.add(m)
        scene.timeline = Sequential(timeline(m), Wait(1 / 30))
        assert scene.to_wire()
        if what != "apply_matrix":
            _builds(edit(palladion.Text("x"), t.base))


def test_an_edit_by_a_traced_functions_parameter_names_a_number_which_builds() -> None:
    # no path takes it, an expression path included: the refusal names a number
    from palladion import expr as X

    for make in (palladion.Square, lambda: palladion.Square(expression_points=True)):
        for what in ("rotate", "scale"):
            edit = _EDITS[what][0]
            with pytest.raises(TypeError) as info:
                edit(make(), X.param(0) + 1)
            assert str(info.value).endswith(f"Give the {what} a number"), str(info.value)
            _builds(edit(make(), 1.5))  # as worded

def test_a_scale_of_a_typeset_by_a_value_names_only_the_forms_a_typeset_takes() -> None:
    from palladion.animation.tests import signed
    from palladion.mobject import RecordedBoxes

    t = palladion.ValueTracker(1.5)
    for make, provider in ((lambda: palladion.Text("x"), RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))),
                           (lambda: palladion.MathTex("x^2 + y"), signed.signed())):
        with using_measure_provider(provider):
            m = make()
            text = _refused(lambda: m.scale(t.get_value()))
            assert "expression_points=True" not in text, text  # a typeset takes no such keyword
            assert "`mob.animate.scale(...)`" in text and "write `tracker.base` in place of each `tracker.get_value()` in the scale" in text, text
            # the remedies, as worded: the tracker's number now, or the scale animated with a number
            now, later = make().scale(t.base), make()
            scene = Scene(fps=30)
            scene.add(now, later)
            scene.timeline = Sequential(later.animate.scale(2.0), Wait(1 / 30))
            assert scene.to_wire()


def test_a_rectangle_whose_width_and_height_are_expressions_builds_and_follows_them() -> None:
    t = palladion.ValueTracker(1.0)
    w = np.maximum(1e-3, 0.8 * t.get_value())
    bar = palladion.Rectangle(width=w, height=0.5 * t.get_value() + 0.1)
    for x in (1.0, 2.5):
        want = palladion.Rectangle(width=max(1e-3, 0.8 * x), height=0.5 * x + 0.1).points
        assert np.allclose(_At(x)(bar.points), want)
    # placed by its left edge, as the photoelectric scene's bar is
    left = palladion.Rectangle(width=w, height=0.3).move_to(np.array((1.0, -0.5, 0.0)), aligned_edge=LEFT)
    assert np.allclose(_At(2.0)(left.get_left()), (1.0, -0.5, 0.0))
    _builds(bar, left)


# -- a colour that follows a value ----------------------------------------------------------

def test_a_colour_that_follows_a_value_is_its_srgb_channels_where_the_colour_goes() -> None:
    t = palladion.ValueTracker(0.25)
    r = np.clip(t.get_value(), 0, 1)
    rgb = (r, 0.2, 1 - r)
    made = [palladion.Square().set_fill(color=rgb, opacity=1),
            palladion.Square(fill_color=rgb, fill_opacity=1),
            palladion.Circle(color=rgb),
            palladion.Square().set_stroke(color=rgb),
            palladion.VGroup(palladion.Square(), palladion.Circle()).set_color(rgb)]
    for m in made:
        for leaf in m.family_members_with_points():
            node_colours = [tuple(leaf.node.base(k)) for k in ("fill_color", "stroke_color")]
            assert any(c[0] is r for c in node_colours), node_colours
    fill = made[0].get_fill_color()
    assert isinstance(fill, palladion.Color) and fill[0] is r and fill[1] == 0.2 and repr(fill)
    assert made[3].get_stroke_color()[0] is r
    _builds(*made)
    with pytest.raises(ValueError, match=r"in \[0, 1\]"):
        palladion.Square().set_fill(color=(r, 2.0, 0.0))


def test_a_manim_colour_of_expressions_is_refused_naming_the_channels_form() -> None:
    t = palladion.ValueTracker(0.25)
    text = _refused(lambda: palladion.ManimColor((t.get_value(), 0.2, 0.3)))
    assert "`set_fill(color=(r, g, b))`" in text, text
    _refused(lambda: palladion.rgb_to_color((t.get_value(), 0.2, 0.3)))
    with pytest.raises(TypeError):
        palladion.ManimColor(np.array([t.get_value(), 0.2, 0.3], dtype=object))
    # the remedy, as worded
    _builds(palladion.Square().set_fill(color=(t.get_value(), 0.2, 0.3), opacity=1))


def test_a_colour_that_follows_a_value_is_kept_through_a_style_copy() -> None:
    t = palladion.ValueTracker(0.25)
    rgb = (t.get_value(), 0.2, 0.3)
    src = palladion.Square().set_fill(color=rgb, opacity=1).set_stroke(color=rgb)
    copied = palladion.Circle().match_style(src)
    restyled = palladion.Circle().set_style(**src.get_style())
    for m in (copied, restyled):
        assert m.get_fill_color()[0] is rgb[0] and m.get_stroke_color()[0] is rgb[0]
    with using_measure_provider(_per_group()):
        # a following number's slots take its paint by a style copy as they are made
        num = palladion.DecimalNumber(t.get_value(), value_range=(0, 9), color=rgb)
        _builds(num, copied, restyled)
        glyphs = _glyph_nodes(num)
        assert glyphs and all(tuple(g.base("fill_color"))[0] is rgb[0] for g in glyphs)


def test_a_constant_expression_among_a_colours_channels_is_the_number_it_is() -> None:
    from palladion import expr as X

    # a ManimColor reads it as the float it holds, beside the numbers as they are: floats in [0, 1]
    # (RGB and RGBA), or bytes where a number beside it is an integer, as for (255, 128, 0)
    assert palladion.ManimColor((X.const(1.0), 0.2, 0.3)) == palladion.ManimColor((1.0, 0.2, 0.3))
    assert palladion.ManimColor((X.const(1.0), 0.2, 0.3, X.const(0.5))) == palladion.ManimColor((1.0, 0.2, 0.3, 0.5))
    assert palladion.ManimColor(np.array([X.const(1.0), 0.2, 0.3], dtype=object)) == palladion.ManimColor((1.0, 0.2, 0.3))
    assert palladion.rgb_to_color((X.const(1.0), 0.2, 0.3)) == palladion.rgb_to_color((1.0, 0.2, 0.3))
    assert palladion.ManimColor((X.const(255), 128, 0)) == palladion.ManimColor((255, 128, 0))
    assert palladion.rgb_to_color((X.const(255), 128, 0)) == palladion.rgb_to_color((255, 128, 0))
    # a shape's colour of channels that are constant is a colour like any other, not a gradient
    sq = palladion.Square().set_fill(color=(X.const(0.5), 0.2, 0.3), opacity=1)
    assert tuple(sq.get_fill_color()) == pytest.approx((0.5, 0.2, 0.3))
    scalar = palladion.Square().set_fill(color=np.array([np.float32(0.5), X.const(0.2), 0.3], dtype=object), opacity=1)
    assert tuple(scalar.get_fill_color()) == pytest.approx((0.5, 0.2, 0.3))
    t = palladion.ValueTracker(0.25)
    ramp = np.linspace(t.get_value(), 1, 4)
    assert isinstance(ramp[-1], X.Expr) and not ramp[-1].has_time  # numpy's endpoint: a constant expression
    made = [palladion.Square().set_fill(color=(v, 0.2, 0.3), opacity=1) for v in ramp]
    assert tuple(made[-1].get_fill_color()) == pytest.approx((1.0, 0.2, 0.3))
    assert made[0].get_fill_color()[0] is ramp[0]
    _builds(sq, scalar, *made)



def test_a_bare_mobjects_colour_of_channels_with_an_expression_reads_back_and_builds() -> None:
    # `Mobject(color=(r, g, b))`, the channels' form at construction, on Manim's bare carrier: its
    # own colour, read back as given (a constant expression as the number it is), which a shape
    # takes as its colour and builds
    from palladion import expr as X

    t = palladion.ValueTracker(0.25)
    follows = palladion.Mobject(color=(t.get_value(), 0.2, 0.3))
    r, g, b = follows.color
    assert isinstance(r, X.Expr) and (g, b) == (0.2, 0.3)
    assert tuple(follows.get_color()) == tuple(follows.color)
    constant = palladion.Mobject(color=(X.const(1.0), 0.2, 0.3))
    assert constant.color == palladion.ManimColor((1.0, 0.2, 0.3))
    dot = palladion.Dot(color=follows.color)
    assert dot.get_color()[0] is r
    again = palladion.Mobject(color=follows.color)  # one carrier's colour read back, given to another
    assert again.color[0] is r and tuple(again.color)[1:] == (0.2, 0.3)
    _builds(follows, constant, dot, again, palladion.Dot(color=constant.color), palladion.Dot(color=again.color))

# -- a text's line spacing ------------------------------------------------------------------

def test_text_line_spacing_sets_the_distance_between_its_baselines() -> None:
    from palladion.mobject import RecordedBoxes

    t = palladion.ValueTracker(0.5)
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        # Manim's (1 + s) * 0.75 em, baseline to baseline: the text's line gap
        spaced = palladion.Text("a\nb", line_spacing=0.8)
        assert spaced.node.style.line_gap == pytest.approx(1.35)
        assert palladion.Text("a\nb", line_spacing=palladion.expr.const(0.8)).node.style.line_gap == pytest.approx(1.35)
        # Manim's default, given or not, and one line whatever its spacing: no gap, the face's own
        plain = [palladion.Text("a\nb"), palladion.Text("a\nb", line_spacing=-1), palladion.Text("a\nb", line_spacing=0.3),
                 palladion.Text("ab", line_spacing=0.8), palladion.Text("ab", line_spacing=t.get_value())]
        assert all(m.node.style.line_gap is None for m in plain)
        # a spacing that varies, or one below -1, is refused by name, never read
        text = _refused(lambda: palladion.Text("a\nb", line_spacing=t.get_value()))
        assert "varies" in text and "a number" in text, text
        assert "above -1" in _refused(lambda: palladion.Text("a\nb", line_spacing=-1.5))
        # the remedy, as worded
        _builds(spaced, *plain, palladion.Text("a\nb", line_spacing=t.base))


def test_a_multiline_text_without_a_spacing_writes_and_asks_the_bytes_it_always_did() -> None:
    """Unset means unchanged: a default Text of several lines writes no line gap into its package's
    TextStyle and sends none in its measure request, so both are the bytes they were before the
    field existed, whether Manim's default is given or not."""
    from palladion.client import wire_fb as w
    from palladion.client.client import encode_measure, measure_item
    from palladion.ir import container, schema_fb as fb
    from palladion.mobject import RecordedBoxes

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        made = [palladion.Text("one\ntwo"), palladion.Text("one\ntwo", line_spacing=-1),
                palladion.Text("one\ntwo", line_spacing=0.3)]
        scene = Scene()
        scene.add(*made)
        scene.timeline = Wait(0.5)
        buf = scene.to_wire()
    pkg = fb.ScenePackage.GetRootAs(container.read(buf).ir, 0)
    nodes = [pkg.Composition().Nodes(i) for i in range(pkg.Composition().NodesLength())]
    texts = [n for n in nodes if n.KindType() == fb.NodeKind.Text]
    assert len(texts) == 3
    for n in texts:
        t = fb.Text()
        t.Init(n.Kind().Bytes, n.Kind().Pos)
        assert t.Style()._tab.Offset(12) == 0  # TextStyle's field 4, line_gap: absent
    asked = [encode_measure([measure_item(m._request())]) for m in made]
    assert asked[0] == asked[1] == asked[2]
    assert w.MeasureRequest.GetRootAs(asked[0], 0).Items(0)._tab.Offset(18) == 0  # MeasureItem's line_gap: absent


def test_an_explicit_line_gap_of_zero_is_unset_at_every_boundary() -> None:
    """A direct SDK caller's `line_gap=0.0` (or -0.0) is the face's own gap: the package's TextStyle,
    the measure request and the structure cache key are the unset text's."""
    import dataclasses

    from palladion.client.client import encode_measure, measure_item
    from palladion.core import Text as CoreText
    from palladion.core.nodes import TextStyle
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.ir import container, schema_fb as fb
    from palladion.mobject import RecordedBoxes
    from palladion.mobject.typeset import TypesetRequest

    styles = [TextStyle(line_gap=g) for g in (None, 0.0, -0.0)]
    written = []
    for st in styles:
        with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
            scene = Scene()
            scene.add(palladion.Mobject(CoreText("one\ntwo", style=st)))
            scene.timeline = Wait(0.5)
            buf = scene.to_wire()
        pkg = fb.ScenePackage.GetRootAs(container.read(buf).ir, 0)
        nodes = [pkg.Composition().Nodes(i) for i in range(pkg.Composition().NodesLength())]
        t = fb.Text()
        node = next(n for n in nodes if n.KindType() == fb.NodeKind.Text)
        t.Init(node.Kind().Bytes, node.Kind().Pos)
        written.append(t.Style()._tab.Offset(12))
    assert written == [0, 0, 0]  # TextStyle's line_gap: absent for each
    requests = [TypesetRequest("text", "one\ntwo", line_gap=g) for g in (None, 0.0, -0.0)]
    assert len({encode_measure([measure_item(r)]) for r in requests}) == 1
    asked = []
    provider = TypesetToolProvider("unused")
    provider._ask = lambda item: asked.append(item) or dataclasses.make_dataclass("S", ["ink"])((0, 0, 1, 1))
    for r in requests:
        provider.structure(r)
    assert len(asked) == 1  # one cache key for the three
    # a provider keyed on the request (no default: a miss raises) answers every zero as the text without a gap,
    # from a typeset handle's request and from a wrapped core node's alike
    from palladion import expr as X
    from palladion.layout.measure import _node_request

    plain = TypesetRequest("text", "one\ntwo")
    keyed = RecordedBoxes({plain: (0.0, -0.25, 2.0, 0.75)})
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        handle = palladion.Text("one\ntwo")
    for g in (0.0, -0.0, 0, np.float32(0.0), X.const(0.0)):
        handle.node.style = TextStyle(line_gap=g)
        assert handle._request() == plain and keyed.ink_box(handle._request()) == (0.0, -0.25, 2.0, 0.75), g
        assert _node_request(CoreText("one\ntwo", style=TextStyle(line_gap=g))) == plain, g
    handle.node.style = TextStyle(line_gap=X.const(1.35))
    assert handle._request().line_gap == 1.35  # a constant gap is its number


# -- a traced path ----------------------------------------------------------------------------

def test_a_traced_path_is_manims_traced_path_over_the_native_trail() -> None:
    from palladion.ir import schema_fb as fb
    from palladion.timeline.tests.wiremodel import Model

    from palladion.plot.trail import trail

    assert palladion.TracedPath.trail is trail  # the native form, reachable from the vocabulary
    dot = palladion.Dot()
    path = palladion.TracedPath(dot.get_center, stroke_width=3, stroke_color=palladion.YELLOW, dissipating_time=0.5)
    assert isinstance(path, palladion.Mobject) and isinstance(palladion.VGroup(path), palladion.VGroup)
    assert path.node.stroke_width == pytest.approx(0.03)
    scene = Scene(fps=30)
    scene.add(dot, path)
    scene.timeline = Sequential(dot.animate.shift(2 * RIGHT), Wait(0.5))
    m = Model(scene.to_wire())
    trail = m.types.index("TracedPath")
    holder = next(i for i, p in enumerate(m.parents) if p == trail)
    assert m.clips(holder, fb.PropertyId.Value), "the holder's value is stepped to the point"


def test_a_traced_path_takes_a_style_directly_and_through_a_group() -> None:
    dot = palladion.Dot()
    path = palladion.TracedPath(dot.get_center)
    path.set_stroke(palladion.RED).set_color(palladion.BLUE).set_opacity(0.5)
    assert tuple(path.get_stroke_color()) == tuple(palladion.BLUE) and path.get_stroke_opacity() == 0.5
    group = palladion.VGroup(path, dot).set_color(palladion.GREEN).set_z_index(2)
    assert tuple(path.get_stroke_color()) == tuple(palladion.GREEN) and path.z_index == 2
    path.match_style(palladion.Square().set_stroke(palladion.YELLOW))
    copied = palladion.Square().match_style(path)  # the path's own style, as Manim's path has no members
    assert tuple(path.get_stroke_color()) == tuple(copied.get_stroke_color()) == tuple(palladion.YELLOW)
    path.fade(0.5)
    _builds(group)


def test_a_traced_paths_style_reaches_the_members_an_author_added_and_never_its_holder() -> None:
    dot = palladion.Dot()
    path = palladion.TracedPath(dot.get_center)
    before, after = palladion.Dot(), palladion.Dot()
    path.add(after)  # after the hidden holder
    path.add_to_back(before)  # before it
    path.set_color(palladion.RED).set_opacity(0.5).set_z_index(2)
    for m in (before, after):
        assert tuple(m.get_color()) == tuple(palladion.RED) and m.get_fill_opacity() == 0.5 and m.z_index == 2
    group = palladion.VGroup(path, dot).set_color(palladion.GREEN)
    assert tuple(before.get_color()) == tuple(after.get_color()) == tuple(palladion.GREEN)
    path.match_style(palladion.VGroup(palladion.Square().set_stroke(palladion.YELLOW),
                                      palladion.Circle().set_stroke(palladion.BLUE)))  # paired member by member
    assert tuple(before.get_stroke_color()) == tuple(palladion.YELLOW)
    assert tuple(after.get_stroke_color()) == tuple(palladion.BLUE)
    _builds(group)


def test_a_traced_path_under_manims_frame_clock_is_refused_as_every_updater_is() -> None:
    from palladion.animation.updaters import UpdaterRefused

    dot = palladion.Dot()
    scene = Scene(fps=30, frame_clock="manim")
    scene.add(dot, palladion.TracedPath(dot.get_center))
    scene.timeline = Sequential(dot.animate.shift(RIGHT), Wait(0.5))
    with pytest.raises(UpdaterRefused, match="frame_clock"):
        scene.to_wire()


def _per_group():
    """A provider that answers a source's structure as one inked item per top-level brace group (each a
    character's), as the coverage test's: a number that follows a value names each candidate of its
    composed source as an item of its own."""
    from palladion.tex.structure import Item, RecordedStructure, Structure

    class PerGroup(RecordedStructure):
        def structure(self, request):
            src, items, depth, start = request.source.encode(), [], 0, 0
            for i, b in enumerate(src):
                if b == ord("{"):
                    depth += 1
                    start = i + 1 if depth == 1 else start
                elif b == ord("}"):
                    depth -= 1
                    if depth == 0:
                        x = float(len(items))
                        items.append(Item((start, i), None, (x, 0.0, x + 0.5, 1.0), origin=(x, 0.0)))
            return Structure(tuple(items) or (Item((0, len(src)), None, (0.0, 0.0, 1.0, 1.0)),))

    return PerGroup({})


def _glyph_nodes(handle) -> list:
    """The core glyph nodes under a typeset handle's node."""
    from palladion.core import Glyph

    out, stack = [], [handle.node]
    while stack:
        n = stack.pop()
        if isinstance(n, Glyph):
            out.append(n)
        stack.extend(n.children)
    return out


@pytest.mark.parametrize("paint", ["set_fill", "set_color"])
def test_a_colour_that_follows_a_value_paints_every_glyph_of_a_following_number_and_an_equation(paint) -> None:
    from palladion.animation.tests import signed

    t = palladion.ValueTracker(0.25)
    rgb = (t.get_value(), 0.2, 1 - t.get_value())

    def painted(m):
        getattr(m, paint)(rgb) if paint == "set_color" else m.set_fill(color=rgb)
        return m

    with using_measure_provider(_per_group()):
        num = painted(palladion.DecimalNumber(t.get_value(), num_decimal_places=2, value_range=(0, 9)))
        _builds(num)  # the hand-over declares what it draws
        glyphs = _glyph_nodes(num)
        assert glyphs
        for g in glyphs:
            c = tuple(g.base("fill_color"))
            assert c[0] is rgb[0] and c[1] == 0.2 and c[2] is rgb[2], (g, c)
    with using_measure_provider(signed.signed()):
        lazy = painted(palladion.MathTex("x^2 + y"))  # no glyph declared: its node draws them, in its paint
        c = tuple(lazy.node.base("fill_color"))
        assert not _glyph_nodes(lazy) and c[0] is rgb[0] and c[2] is rgb[2], c
        painted_first = painted(palladion.MathTex("x^2 + y"))
        painted_first.declare_glyphs()  # its glyphs start from the paint of the whole
        declared_first = palladion.MathTex("x^2 + y")
        declared_first.declare_glyphs()
        painted(declared_first)  # the paint of the whole reaches each glyph
        for eq in (painted_first, declared_first):
            glyphs = _glyph_nodes(eq)
            assert glyphs
            for g in glyphs:
                c = tuple(g.base("fill_color"))
                assert c[0] is rgb[0] and c[1] == 0.2 and c[2] is rgb[2], (g, c)
        _builds(lazy, painted_first, declared_first)
