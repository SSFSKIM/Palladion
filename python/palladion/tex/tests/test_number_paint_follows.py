"""A whole-number animation (`Indicate(num)`) of a number whose value follows an expression,
its glyphs painted by a colour that itself follows a value (sweep: a number's colour blended
by a tracker). Every slot (a glyph some value shows) must end the animation alike, so that a
glyph another value shows later looks like the ones drawn: one expression on every glyph
does, and builds; glyphs painted apart are refused by name, and the remedy, one paint for
every glyph that follows the same values (`num.set_color((r, g, b))`), builds."""

from __future__ import annotations

import pytest

from palladion import Indicate, ValueTracker
from palladion.ir.diagnostics import DiagnosticError
from palladion.tex import DecimalNumber
from palladion.timeline import Scene, Sequential


def _following():
    h, settle = ValueTracker(1.0), ValueTracker(0.0)
    num = DecimalNumber(25.0, num_decimal_places=2)
    num.set_value((1 - settle.get_value()) * (10 + 5 * h.get_value()) + settle.get_value() * 20.0)
    s = settle.get_value()
    colour = (1.0 - 0.76 * s, 0.62 + 0.24 * s, 0.11 + 0.41 * s)  # orange to green, sRGB
    return num, h, settle, colour


def _glyph_nodes(num) -> list:
    return [m.node for m in num.get_family() if m is not num and m.node is not None]


def test_one_expression_paint_on_every_glyph_is_served_by_indicate(fake) -> None:
    num, h, settle, colour = _following()
    nodes = _glyph_nodes(num)
    assert len(nodes) > 3
    for n in nodes:
        n.fill_color = colour
    scene = Scene(fps=30)
    scene.add(num)
    scene.timeline = Sequential(Indicate(num), h.animate.set_value(0.1), Indicate(num), settle.animate.set_value(1.0),
                                Indicate(num))
    scene.to_wire()


def test_glyphs_painted_apart_are_refused_by_name_and_one_paint_builds(fake) -> None:
    num, h, settle, colour = _following()
    nodes = _glyph_nodes(num)
    nodes[0].fill_color = colour
    for n in nodes[1:]:
        n.fill_color = tuple(1.0 - c for c in colour)
    scene = Scene(fps=30)
    scene.add(num)
    scene.timeline = Sequential(Indicate(num), h.animate.set_value(0.1))
    with pytest.raises(DiagnosticError) as info:
        scene.to_wire()
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and isinstance(e, NotImplementedError), str(e)
    assert "`num.set_color(c)`" in str(e) and "`num.set_color((r, g, b))`" in str(e) and e.file == __file__, str(e)
    for one in ("#3DDC84", "varying"):  # the remedy's two forms, as worded: one colour, and the varying one
        num, h, settle, colour = _following()
        nodes = _glyph_nodes(num)
        nodes[0].fill_color = colour
        for n in nodes[1:]:
            n.fill_color = tuple(1.0 - c for c in colour)
        num.set_color(one if one != "varying" else colour)
        if one == "varying":  # every glyph holds the channels themselves
            assert all(all(a is b for a, b in zip(n.fill_color, colour)) for n in _glyph_nodes(num))
        scene = Scene(fps=30)
        scene.add(num)
        scene.timeline = Sequential(Indicate(num), h.animate.set_value(0.1), settle.animate.set_value(1.0),
                                    Indicate(num))
        scene.to_wire()


RATES = {"a number at its end": lambda h: (lambda p: p / 2),
         "one that follows a value": lambda h: (lambda p: p * h.get_value() / 2),
         "a one-output tuple that follows a value": lambda h: (lambda p: (p * h.get_value() / 2,))}


@pytest.mark.parametrize("rate", sorted(RATES))
def test_glyphs_whose_opacities_end_apart_name_set_opacity_and_it_builds(fake, rate) -> None:
    def made():
        num, h, _settle, _colour = _following()
        _glyph_nodes(num)[0].fill_opacity = 0.4  # one glyph fainter than the rest
        return num, h

    def played(num, h):
        scene = Scene(fps=30)
        scene.add(num)
        # A second whole-number paint, stopping half way, ends where the first left each glyph: the
        # compile reads that from the first's rate as emitted (an expression where the rate follows a value).
        scene.timeline = Sequential(num.animate(rate_func=RATES[rate](h)).set_opacity(0.5), h.animate.set_value(0.1),
                                    num.animate(rate_func=lambda p: p / 2).set_opacity(0.9))
        return scene

    with pytest.raises(DiagnosticError) as info:
        played(*made()).to_wire()  # part way to 0.5 from where each glyph starts: apart
    e = info.value
    assert e.code == "MANIM_FORM_UNSUPPORTED" and "`num.set_opacity(a)`" in str(e), str(e)
    assert "`num.set_color(" not in str(e) and "not known at compile" not in str(e), str(e)
    num, h = made()
    num.set_opacity(0.8)  # the remedy, as worded, before the animation: the same start, target and rate on each
    played(num, h).to_wire()


def test_a_rate_that_is_a_number_at_its_end_only_once_folded_ends_alike(fake) -> None:
    """`minimum(1, 2 p)` is 1 at its end, read from the rate the tween emitted: glyphs at 0.4 and
    1.0 tweened to 0.5 both end on 0.5, and the scene builds as it is."""
    from palladion import expr as X

    num, h, _settle, _colour = _following()
    _glyph_nodes(num)[0].fill_opacity = 0.4
    scene = Scene(fps=30)
    scene.add(num)
    scene.timeline = Sequential(num.animate(rate_func=lambda p: X.minimum(1.0, 2.0 * p)).set_opacity(0.5),
                                h.animate.set_value(0.1), num.animate(rate_func=lambda p: p / 2).set_opacity(0.9))
    scene.to_wire()


def test_writers_the_timeline_does_not_order_name_a_sequential_and_it_builds(fake) -> None:
    from palladion.timeline import Parallel, Wait

    def played(ordered: bool, painted: bool = False):
        num, h, _settle, _colour = _following()
        if painted:
            num.set_opacity(0.8)
        first, second = num.animate.set_opacity(0.5), num.animate.set_opacity(0.9)
        scene = Scene(fps=30)
        scene.add(num)
        plays = Sequential(first, Wait(0.5), second) if ordered else Parallel(first.at(0.0), second.at(1.5))
        scene.timeline = Sequential(plays, h.animate.set_value(0.1))
        return scene

    for painted in (False, True):  # a setter before them does not order them: the same refusal
        with pytest.raises(DiagnosticError) as info:
            played(ordered=False, painted=painted).to_wire()
        e = info.value
        assert e.code == "MANIM_FORM_UNSUPPORTED" and "`Sequential`" in str(e) and "`Wait`" in str(e), str(e)
        assert "`num.set_opacity(a)`" not in str(e), str(e)  # no setter is named
    played(ordered=True).to_wire()  # the remedy, as worded: one after the other, the gap a Wait


def test_a_format_of_a_value_that_varies_names_a_following_decimal_number_and_it_builds(fake) -> None:
    from palladion.expr import time

    h = ValueTracker(1.0)
    value = 10 + 5 * h.get_value()
    for op in (lambda: format(value, ".2f"), lambda: round(value, 2), lambda: format(time(), ".1f")):
        with pytest.raises(DiagnosticError) as info:
            op()
        assert "`DecimalNumber(value)` following the value" in str(info.value), str(info.value)
    num = DecimalNumber(value, num_decimal_places=2)  # the remedy, as worded
    scene = Scene(fps=30)
    scene.add(num)
    scene.timeline = Sequential(h.animate.set_value(0.1))
    scene.to_wire()
