"""Manim forms a translation of an owner's script meets: each builds, or is refused by name with
the form that builds today, and that form, applied as the message words it, builds."""

from __future__ import annotations

import numpy as np
import pytest

import palladion
import palladion.expr
from palladion.compat.tests.remedy import AUTHOR, builds, refusal, remedy, rewrite, run, span
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider
from palladion.theme import LEFT, ORIGIN, RIGHT
from palladion.timeline import Scene, Sequential, Wait


def test_transform_matching_tex_is_refused_naming_transform_matching_shapes_which_builds() -> None:
    from palladion.animation.tests import signed

    with using_measure_provider(signed.signed()):
        a, b = palladion.MathTex("x^2 + y"), palladion.MathTex("y + x^2")
        text = refusal(lambda: palladion.TransformMatchingTex(a, b))
        with pytest.raises(DiagnosticError, match="MANIM_FORM_UNSUPPORTED"):
            type("Mine", (palladion.TransformMatchingTex,), {})
        assert not isinstance(a, palladion.TransformMatchingTex)
        # the remedy, as worded
        builds(a, timeline=Sequential(remedy(text, "TransformMatchingShapes(", a=a, b=b), Wait(1 / 30)))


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
    tracker = palladion.ValueTracker(0.4)
    line = "Ellipse(width=2, height=1).rotate(tracker.get_value())"
    text = refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1))
    with pytest.raises(TypeError):  # still the refusal of a value of the wrong kind
        palladion.Circle().rotate(tracker.get_value())
    # the remedies, as worded: a path made an expression path when it is made, and the tracker's number now
    follows = remedy(text, "Ellipse(", args="width=2, height=1").rotate(tracker.get_value())
    assert np.allclose(_At(0.7)(follows.points), palladion.Ellipse(width=2, height=1).rotate(0.7).points, atol=1e-12)
    now = run(rewrite(text, line), tracker=tracker)
    assert np.allclose(now.points, palladion.Ellipse(width=2, height=1).rotate(0.4).points)
    builds(follows, now)


def _points(m) -> np.ndarray:
    """Every point of `m`'s family, in order (a group's members' too): numbers, or an object array where
    an expression is among them."""
    return np.concatenate([np.asarray(x.points) for x in m.family_members_with_points()])


def _repaired(text: str, shape: str):
    """`shape`, the author's source of a shape or a group of shapes, made again as the refusal
    `text` says: each class it names made an expression path when it is made."""
    made = {c: remedy(text, f"{c}(", args="") for c in _CLASSES[shape]}
    return made[_CLASSES[shape][0]] if len(made) == 1 else run(shape.replace("Square()", "a").replace("Circle()", "b"),
                                                               a=made["Square"], b=made["Circle"])


# What a remedy's wording covers: a lone shape and a group of two classes; a tracker's value read alone
# (`tracker.base` in place of the read gives Manim's number) and beside time (it does not: no tracker's
# number is named). Each read is (source, the value bound to every read and time, the value it then has).
_SHAPES = {"a lone shape": "Square()", "a group": "VGroup(Square(), Circle())"}
_CLASSES = {"Square()": ["Square"], "VGroup(Square(), Circle())": ["Square", "Circle"]}
_READS = {"a tracker's value": ("tracker.get_value()", 0.4, 0.4),
          "a tracker's value and time": ("tracker.get_value() + time()", 0.2, 0.4)}


def test_a_scale_by_a_trackers_value_at_construction_names_the_trackers_number_and_the_expression_path() -> None:
    tracker = palladion.ValueTracker(1.5)
    line = "Square().scale(tracker.get_value())"
    text = refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1))
    # the remedies, as worded: Manim's number now, or a scale that follows the tracker
    now = run(rewrite(text, line), tracker=tracker)
    assert np.allclose(now.points, palladion.Square().scale(1.5).points)
    follows = remedy(text, "Square(", args="").scale(tracker.get_value())
    assert np.allclose(_At(2.0)(follows.points), palladion.Square().scale(2.0).points)
    builds(now, follows)
    # a group names each class of it, and the group made of them again, as worded, follows the tracker
    line = "VGroup(Square(), Circle()).scale(tracker.get_value())"
    text = refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1))
    group = _repaired(text, "VGroup(Square(), Circle())").scale(tracker.get_value())
    assert np.allclose(_At(2.0)(_points(group)), _points(palladion.VGroup(palladion.Square(), palladion.Circle()).scale(2.0)))
    builds(group, run(rewrite(text, line), tracker=tracker))
    # where the tracker's base in place of each read leaves an expression, no tracker's number is named: a
    # scale by time alone, by a tracker's value and time together, by a tracker's value and another property
    # of it, or by a tracker whose own value varies
    varying = palladion.ValueTracker(1 + palladion.expr.time())
    for by in ("1 + time()", "tracker.get_value() + time()", "tracker.get_value() + tracker.node.read('opacity')",
               "2 * varying.get_value()"):
        line = f"Square().scale({by})"
        text = refusal(lambda: run(line, tracker=tracker, varying=varying, time=palladion.expr.time),
                       site=(AUTHOR, 1))
        assert "tracker.base" not in text, text
        follows = remedy(text, "Square(", args="")  # the expression path still builds, and follows the value
        builds(run(f"mob.scale({by})", mob=follows, tracker=tracker, varying=varying, time=palladion.expr.time))
    # where its base is a number, the sentence stands, and replacing the read as worded builds
    line = "Square().scale(2 * tracker.get_value())"
    replaced = run(rewrite(refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1)), line), tracker=tracker)
    assert np.allclose(replaced.points, palladion.Square().scale(3.0).points)
    builds(replaced)


def test_a_group_with_a_member_that_cannot_be_an_expression_path_is_not_offered_one() -> None:
    from palladion.mobject import RecordedBoxes

    tracker = palladion.ValueTracker(1.5)
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        line = "VGroup(Square(), Text('x')).scale(tracker.get_value())"
        text = refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1))
        assert "expression_points=True" not in text and "a Text is not made as an expression path" in text, text
        builds(run(rewrite(text, line), tracker=tracker))  # the tracker's number now, as worded


# Each edit an expression path takes by a value, as an author writes its arguments: `{v}` the value.
_EDITS = {"rotate": "{v}", "scale": "{v}", "stretch": "{v}, 0", "apply_matrix": "[[1, {v}], [0, 1]]"}


def _numbers(text: str, what: str, read: str, value: float) -> str:
    """The edit's arguments with the numbers the refusal `text` names: the tracker's number now in place of
    each read where it names one, else (the message saying only "with numbers") the value as a number."""
    if "tracker.base" in text:
        return rewrite(text, _EDITS[what].format(v=read))
    return _EDITS[what].format(v=repr(value))


def _on_the_timeline(text: str, what: str, mob, tracker, numbers: str):
    """The timeline's form `text` names for the edit `what` of `mob`, with `numbers` as its arguments."""
    if what == "apply_matrix":  # a shear has no `.animate` form (its recorder takes no off-diagonal matrix)
        assert "mob.animate.apply_matrix" not in text, text
        return remedy(text, "ApplyMatrix(", mob=mob, matrix=run(numbers, tracker=tracker))
    return remedy(text, f"mob.animate.{what}(", args=numbers, mob=mob, tracker=tracker)


@pytest.mark.parametrize("read", sorted(_READS))
@pytest.mark.parametrize("shape", sorted(_SHAPES))
@pytest.mark.parametrize("what", sorted(_EDITS))
def test_each_remedy_of_an_expression_edit_of_a_constant_path_builds_as_worded(what, shape, read) -> None:
    tracker = palladion.ValueTracker(0.4)
    (src, at, value), shape = _READS[read], _SHAPES[shape]
    names = {"tracker": tracker, "time": palladion.expr.time}
    line = f"mob.{what}({_EDITS[what].format(v=src)})"
    text = refusal(lambda: run(line, mob=run(shape), **names), site=(AUTHOR, 1))
    assert ("tracker.base" in text) == (read == "a tracker's value"), text
    manims = _points(run(f"mob.{what}({_EDITS[what].format(v=repr(value))})", mob=run(shape)))  # the value there
    # the expression path, each class made so when it is made: the edit follows the value
    follows = run(line, mob=_repaired(text, shape), **names)
    assert np.allclose(_At(at)(_points(follows)), manims, atol=1e-12)
    numbers = _numbers(text, what, src, value)
    if "tracker.base" in text:  # the tracker's number now, in place of each read: Manim's value there
        now = run(f"mob.{what}({numbers})", mob=run(shape), **names)
        assert np.allclose(_points(now), manims)
        builds(now)
    # the timeline's form, with those numbers
    mob = run(shape)
    builds(follows, mob, timeline=Sequential(_on_the_timeline(text, what, mob, tracker, numbers), Wait(1 / 30)))


@pytest.mark.parametrize("read", sorted(_READS))
@pytest.mark.parametrize("shape", ["Text('x')", "VGroup(Square(), Text('x'))"], ids=["a typeset", "a group with one"])
@pytest.mark.parametrize("what", sorted(_EDITS))
def test_each_remedy_of_an_expression_edit_of_a_typeset_builds_as_worded(what, shape, read) -> None:
    from palladion.mobject import RecordedBoxes

    tracker = palladion.ValueTracker(0.4)
    src, _, value = _READS[read]
    names = {"tracker": tracker, "time": palladion.expr.time}
    line = f"mob.{what}({_EDITS[what].format(v=src)})"
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        text = refusal(lambda: run(line, mob=run(shape), **names), site=(AUTHOR, 1))
        assert "expression_points=True" not in text, text  # a typeset takes no such keyword
        numbers = _numbers(text, what, src, value)
        mob = run(shape)
        play = _on_the_timeline(text, what, mob, tracker, numbers)  # the timeline's form, with those numbers
        if what == "apply_matrix":
            # a shear is no matrix that turns and scales a typeset: as the message says, it applies on the timeline
            # only, and an edit of the base by those numbers is refused
            assert "a matrix that turns and scales it (its node's transform holds no shear)" in text, text
            with pytest.raises(TypeError, match="shear"):
                run(f"mob.{what}({numbers})", mob=run(shape), **names)
            builds(mob, timeline=Sequential(play, Wait(1 / 30)))
            return
        now = run(f"mob.{what}({numbers})", mob=run(shape), **names)  # the numbers, as an edit of the base
        builds(now, mob, timeline=Sequential(play, Wait(1 / 30)))


@pytest.mark.parametrize("read", sorted(_READS))
@pytest.mark.parametrize("shape", ["Square()", "Square(expression_points=True)", "VGroup(Square(), Circle())"],
                         ids=["a constant path", "an expression path", "a group"])
@pytest.mark.parametrize("axis", ["OUT", "RIGHT"])
def test_a_turn_under_animate_by_a_value_names_the_form_that_builds_with_its_axis(axis, shape, read) -> None:
    # under `.animate` a turn is by a number on any path; about another axis than OUT it is Rotate's, a play
    tracker = palladion.ValueTracker(0.4)
    src, _, value = _READS[read]
    names = {"tracker": tracker, "time": palladion.expr.time}
    line = f"mob.animate.rotate({src}, axis={axis})"
    text = refusal(lambda: run(line, mob=run(shape), **names), site=(AUTHOR, 1))
    assert ("tracker.base" in text) == (read == "a tracker's value"), text
    angle = rewrite(text, src) if "tracker.base" in text else repr(value)  # the number the message names
    mob = run(shape)
    if axis == "OUT":
        assert "Give the rotate a number." in text, text
        play = run(f"mob.animate.rotate({angle}, axis={axis})", mob=mob, **names)
    else:
        assert "about an axis other than OUT" in text and "give the angle a number" in text, text
        play = remedy(text, "Rotate(", mob=mob, angle=run(angle, **names), axis=run(axis))
    builds(mob, timeline=Sequential(play, Wait(1 / 30)))


@pytest.mark.parametrize("shape", ["Square()", "Square(expression_points=True)", "VGroup(Square(), Circle())"],
                         ids=["a constant path", "an expression path", "a group"])
def test_an_edit_by_a_traced_functions_parameter_or_a_loops_state_names_a_number_which_builds(shape) -> None:
    # no path takes it, an expression path included: the refusal names a number, at the author's line
    from palladion import expr as X

    for what in ("rotate", "scale"):
        line, mob = f"mob.{what}(v + 1)", run(shape)
        for by in (lambda: run(line, mob=mob, v=X.param(0)),
                   lambda: X.loop(3, 0.0, lambda k, s: run(line, mob=mob, v=s))):
            text = refusal(by, site=(AUTHOR, 1))
            assert f"Give the {what} a number." in text, text
        builds(run(f"mob.{what}(1.5)", mob=run(shape)))  # as worded


def test_a_scale_of_a_typeset_by_a_value_names_only_the_forms_a_typeset_takes() -> None:
    from palladion.animation.tests import signed
    from palladion.mobject import RecordedBoxes

    tracker = palladion.ValueTracker(1.5)
    for make, provider in (("Text('x')", RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))),
                           ("MathTex('x^2 + y')", signed.signed())):
        with using_measure_provider(provider):
            line = f"{make}.scale(tracker.get_value())"
            text = refusal(lambda: run(line, tracker=tracker), site=(AUTHOR, 1))
            assert "expression_points=True" not in text, text  # a typeset takes no such keyword
            # the remedies, as worded: the tracker's number now, or the scale animated with it
            now, mob = run(rewrite(text, line), tracker=tracker), run(make)
            play = remedy(text, "mob.animate.scale(", args=rewrite(text, "tracker.get_value()"), mob=mob, tracker=tracker)
            builds(now, mob, timeline=Sequential(play, Wait(1 / 30)))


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
    text = refusal(lambda: palladion.ManimColor((t.get_value(), 0.2, 0.3)))
    refusal(lambda: palladion.rgb_to_color((t.get_value(), 0.2, 0.3)))
    with pytest.raises(TypeError):
        palladion.ManimColor(np.array([t.get_value(), 0.2, 0.3], dtype=object))
    # each remedy, as worded: the channels where the colour goes, which the colour then follows
    r, g, b = t.get_value(), 0.2, 0.3
    fill, stroke, color = (run(f"mob.{span(text, form)}", mob=palladion.Square(), r=r, g=g, b=b)
                           for form in ("set_fill(", "set_stroke(", "set_color("))
    made = run(f"Square({span(text, 'color=')})", r=r, g=g, b=b)
    assert fill.get_fill_color()[0] is r and stroke.get_stroke_color()[0] is r, (fill, stroke)
    assert color.get_color()[0] is r and made.get_color()[0] is r, (color, made)
    builds(fill, stroke, color, made)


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
        text = refusal(lambda: palladion.Text("a\nb", line_spacing=t.get_value()))
        assert "varies" in text and "a number" in text, text
        assert "above -1" in refusal(lambda: palladion.Text("a\nb", line_spacing=-1.5))
        # the remedy, as worded: the tracker's number now
        now = run(f"Text('a\\nb', line_spacing={span(text, 'tracker.')})", tracker=t)
        assert now.node.style.line_gap == pytest.approx(1.125)
        builds(spaced, *plain, now)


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


def _written_gap(style):
    """The line gap the package writes for a text of `style`: None where the field is absent."""
    from palladion.core import Text as CoreText
    from palladion.ir import container, schema_fb as fb
    from palladion.mobject import RecordedBoxes

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        scene = Scene()
        scene.add(palladion.Mobject(CoreText("one\ntwo", style=style)))
        scene.timeline = Wait(0.5)
        buf = scene.to_wire()
    pkg = fb.ScenePackage.GetRootAs(container.read(buf).ir, 0)
    nodes = [pkg.Composition().Nodes(i) for i in range(pkg.Composition().NodesLength())]
    t = fb.Text()
    node = next(n for n in nodes if n.KindType() == fb.NodeKind.Text)
    t.Init(node.Kind().Bytes, node.Kind().Pos)
    return None if t.Style()._tab.Offset(12) == 0 else t.Style().LineGap()  # TextStyle's field 4, line_gap


def _gaps():
    """A line gap in each form a direct SDK caller may give one: (zeros, the forms of 1.5)."""
    from decimal import Decimal
    from fractions import Fraction

    from palladion import expr as X

    zeros = (0.0, -0.0, 0, np.float32(0.0), X.const(0.0), np.array(0.0), np.array(0), Fraction(0, 1), Decimal("0"))
    gaps = (1.5, np.float32(1.5), X.const(1.5), np.array(1.5), Fraction(3, 2), Decimal("1.5"))
    return zeros, gaps


def test_an_explicit_line_gap_of_zero_is_unset_at_every_boundary() -> None:
    """A direct SDK caller's zero gap, in any form (0.0, -0.0, a NumPy zero, a constant expression of
    zero, a 0-d array, a `Fraction` or a `Decimal`), is the face's own gap: the package's TextStyle, the
    measure request and the structure cache key are the unset text's. Any other real number is that
    number, a float, at each."""
    import dataclasses

    from palladion.client.client import encode_measure, measure_item
    from palladion.core import Text as CoreText
    from palladion.core.nodes import TextStyle
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.layout.measure import _node_request
    from palladion.mobject import RecordedBoxes
    from palladion.mobject.typeset import TypesetRequest

    zeros, gaps = _gaps()
    assert [_written_gap(TextStyle(line_gap=g)) for g in (None, *zeros)] == [None] * (1 + len(zeros))
    assert [_written_gap(TextStyle(line_gap=g)) for g in gaps] == [1.5] * len(gaps)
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
    plain = TypesetRequest("text", "one\ntwo")
    keyed = RecordedBoxes({plain: (0.0, -0.25, 2.0, 0.75)})
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        handle = palladion.Text("one\ntwo")
    for g in zeros:
        handle.node.style = TextStyle(line_gap=g)
        assert handle._request() == plain and keyed.ink_box(handle._request()) == (0.0, -0.25, 2.0, 0.75), g
        node_request = _node_request(CoreText("one\ntwo", style=TextStyle(line_gap=g)))
        assert node_request == plain and keyed.ink_box(node_request) == (0.0, -0.25, 2.0, 0.75), g
    # a gap that is a number is that number (a float) in either request, which a provider keyed on it answers
    gapped = TypesetRequest("text", "one\ntwo", line_gap=1.5)
    keyed = RecordedBoxes({gapped: (0.0, -0.25, 3.0, 0.75)})
    for g in gaps:
        handle.node.style = TextStyle(line_gap=g)
        node_request = _node_request(CoreText("one\ntwo", style=TextStyle(line_gap=g)))
        for request in (handle._request(), node_request):
            assert request == gapped and type(request.line_gap) is float, (g, request)
            assert keyed.ink_box(request) == (0.0, -0.25, 3.0, 0.75), g


def test_a_line_gap_that_is_no_number_is_refused_by_name_at_every_boundary() -> None:
    """A gap that is no real number is no distance: a Boolean (Python's, NumPy's, a Boolean constant
    expression or a comparison of constants) holds a 1 or a 0, and a complex number, a string or a 0-d
    array of either is no length. The measure request (a typeset handle's and a wrapped core node's) and
    the package refuse each alike, by name, where a Boolean would otherwise be a one-em gap or none."""
    from palladion import expr as X
    from palladion.core import Text as CoreText
    from palladion.core.nodes import LineGapRefused, TextStyle
    from palladion.layout.measure import _node_request
    from palladion.mobject import RecordedBoxes

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        handle = palladion.Text("one\ntwo")
    refused = [(g, "is a Boolean") for g in (True, False, np.bool_(True), np.array(True), X.const(True),
                                            X.const(False), X.const(1.0) < 2.0)]
    refused += [(1 + 2j, "is a complex"), (np.array(1 + 2j), "is a complex"), ("1.5", "is a str"),
                (np.array("wide"), "is a str")]
    for g, what in refused:
        handle.node.style = TextStyle(line_gap=g)
        texts = []
        for boundary in (handle._request, lambda: _node_request(CoreText("one\ntwo", style=TextStyle(line_gap=g))),
                         lambda: _written_gap(TextStyle(line_gap=g))):
            with pytest.raises(LineGapRefused) as info:
                boundary()
            assert info.value.code == "TYPESET_INVALID", str(info.value)
            texts.append(str(info.value))
        for text in texts:
            assert what in text and "give `line_gap` a real number" in text, (g, text)
        assert len({t.split(": TYPESET_INVALID: ")[-1] for t in texts}) == 1, texts  # one refusal, at each boundary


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
