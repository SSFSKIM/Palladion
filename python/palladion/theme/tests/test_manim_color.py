"""Manim's colour type and its conversions (V3-helpers): `ManimColor` over Palladion's
sRGB-encoded colour tuple, with Manim CE 0.20.1's parsing and numbers (the pinned
release's output for the same calls, recorded here). Interpolation is in encoded sRGB,
as Manim's is."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion
from palladion import (BLACK, BLUE, GREEN, RED, WHITE, YELLOW, Circle, ManimColor, ParsableManimColor, Square,
                       color_gradient, color_to_int_rgb, color_to_int_rgba, color_to_rgb, color_to_rgba, hex_to_rgb,
                       interpolate_color, random_bright_color, rgb_to_color, rgb_to_hex, rgba_to_color)
from palladion.theme.colors import COLORS, Color, color

R = [0.9882352941176471, 0.3843137254901961, 0.3333333333333333]  # RED, #FC6255


def rgba(c) -> list:
    return [float(x) for x in c.to_rgba()]


def test_constants_are_manim_colours_and_still_colour_tuples() -> None:
    assert isinstance(RED, ManimColor) and isinstance(RED, Color) and isinstance(RED, tuple)
    assert list(RED) == R and len(RED) == 3
    assert all(isinstance(v, ManimColor) for v in COLORS.values())
    assert repr(RED) == "ManimColor('#FC6255')" and str(RED) == "#FC6255"


@pytest.mark.parametrize("value, hex_, alpha", [
    ("#FC6255", "#FC6255", 1.0), ("#ABC", "#AABBCC", 1.0), ("0xFC6255", "#FC6255", 1.0), (0xFC6255, "#FC6255", 1.0),
    ("#FC625580", "#FC6255", 0.5019607843137255), ("red", "#FC6255", 1.0), ("white", "#FFFFFF", 1.0),
    ("orange", "#FF862F", 1.0), ((255, 0, 0), "#FF0000", 1.0), ([10, 20, 30, 255], "#0A141E", 1.0),
    # Manim's rule: a sequence is floats only when every item is a float; else 0-255 integers
    ((1, 0, 0), "#010000", 1.0), ((1.0, 0, 0), "#010000", 1.0), ((1.0, 0.0, 0.5), "#FF007F", 1.0),
    ((0.1, 0.2, 0.3), "#19334C", 1.0), ((0.1, 0.2, 0.3, 0.4), "#19334C", 0.4),
    (np.array([0.1, 0.2, 0.3]), "#19334C", 1.0), (None, "#000000", 1.0),
])
def test_construction(value, hex_, alpha) -> None:
    c = ManimColor(value)
    assert c.to_hex() == hex_ and c.to_rgba()[3] == alpha


def test_alpha() -> None:
    assert rgba(ManimColor("#FC6255", 0.5)) == [*R, 0.5]
    assert rgba(ManimColor("#FC6255", alpha=0.25)) == [*R, 0.25]
    assert rgba(ManimColor(RED, 0.5)) == [*R, 1.0]  # a colour is copied, its alpha with it (Manim's)
    assert rgba(ManimColor.from_hex("#FC6255", 0.5)) == [*R, 0.5]
    assert rgba(ManimColor.from_rgb((0.1, 0.2, 0.3), 0.5)) == [0.1, 0.2, 0.3, 0.5]
    assert rgba(ManimColor.from_rgba((0.1, 0.2, 0.3, 0.5))) == [0.1, 0.2, 0.3, 0.5]
    assert ManimColor("#FC6255", 0.5).to_hex(with_alpha=True) == "#FC62557F"
    assert RED.opacity(0.3).to_rgba()[3] == 0.3 and RED.to_rgba()[3] == 1.0


def test_refusals() -> None:
    with pytest.raises(ValueError):
        ManimColor("navy")  # only Manim's own colour names, as Manim's lookup
    with pytest.raises(ValueError):
        ManimColor("#12345")
    with pytest.raises(ValueError):
        ManimColor((1.0, 2.0))
    with pytest.raises(TypeError):
        ManimColor(object())


def test_conversions() -> None:
    assert RED.to_rgb().tolist() == R
    assert RED.to_int_rgb().tolist() == [252, 98, 85] and RED.to_int_rgba().tolist() == [252, 98, 85, 255]
    assert RED.to_rgba_with_alpha(0.5).tolist() == [*R, 0.5]
    assert RED.to_int_rgba_with_alpha(0.5).tolist() == [252, 98, 85, 127]
    assert RED.to_integer() == 16540245 == int(RED)
    assert RED.to_hsv().tolist() == [0.012974051896207595, 0.6626984126984128, 0.9882352941176471]
    assert RED.to_hsl().tolist() == [0.012974051896207595, 0.9653179190751446, 0.6607843137254902]
    assert ManimColor.from_hsv((0.5, 0.5, 0.5)).to_hex() == "#3F7F7F"
    assert ManimColor.from_hsl((0.5, 0.5, 0.5)).to_hex() == "#3FBFBF"
    assert ManimColor.parse([RED, "#FFFFFF"]) == [RED, WHITE]
    assert rgba(ManimColor.parse(RED, 0.5)) == [*R, 1.0]


def test_methods_the_corpus_calls() -> None:
    assert RED.invert().to_hex() == "#029DAA"
    assert RED.darker().to_rgb().tolist() == [0.7905882352941177, 0.3074509803921569, 0.26666666666666666]
    assert RED.darker().to_hex() == "#C94E44" and RED.lighter(0.5).to_hex() == "#FDB0AA"
    assert RED.contrasting() == BLACK and YELLOW.contrasting() == BLACK and palladion.BLUE_E.contrasting() == WHITE
    assert RED.contrasting(light=YELLOW, dark=BLUE) == BLUE
    assert rgba(RED.interpolate(BLUE, 0.3)) == [0.7952941176470588, 0.4996078431372549, 0.4933333333333333, 1.0]
    assert RED.into(ManimColor) == RED


def test_arithmetic_is_manims_over_rgba() -> None:
    assert rgba(RED + BLUE) == [1.3333333333333335, 1.1529411764705884, 1.2, 2.0]
    assert (RED - 0.1).to_hex() == "#E2483B"
    assert rgba(RED * 0.5) == [0.49411764705882355, 0.19215686274509805, 0.16666666666666666, 0.5]
    assert rgba(0.5 * RED) == rgba(RED * 0.5) == rgba(RED / 2)
    assert rgba(BLUE - RED) == [-0.6431372549019608, 0.3843137254901961, 0.5333333333333334, 0.0]
    assert RED == ManimColor("#FC6255") and RED != BLUE and RED != ManimColor("#FC6255", 0.5)
    assert RED[0] == R[0] and RED[3] == 1.0


def test_functions() -> None:
    assert color_to_rgb(RED).tolist() == R and color_to_rgb("#FC6255").tolist() == R
    assert color_to_rgba(RED, 0.5).tolist() == [*R, 0.5]
    assert color_to_int_rgb(RED).tolist() == [252, 98, 85] and color_to_int_rgba(RED, 0.5).tolist() == [252, 98, 85, 127]
    assert rgb_to_color((0.1, 0.2, 0.3)) == ManimColor("#19334C").__class__.from_rgb((0.1, 0.2, 0.3))
    assert rgb_to_color((0.1, 0.2, 0.3)).to_hex() == "#19334C"
    assert rgba(rgba_to_color((0.1, 0.2, 0.3, 0.4))) == [0.1, 0.2, 0.3, 0.4]
    assert rgb_to_hex((0.1, 0.2, 0.3)) == "#19334C" and hex_to_rgb("#FC6255").tolist() == R
    got = interpolate_color(RED, BLUE, 0.3)
    assert isinstance(got, ManimColor) and rgba(got) == [0.7952941176470588, 0.4996078431372549, 0.4933333333333333, 1.0]
    grad = color_gradient([RED, BLUE, GREEN], 4)
    assert [c.to_hex() for c in grad] == ["#FC6255", "#8EA3AF", "#66C3B5", "#83C167"]
    assert grad[1].to_rgb().tolist() == [0.5594771241830065, 0.6405228758169934, 0.6888888888888889]
    assert color_gradient([RED], 3) == [RED, RED, RED] and color_gradient([RED, BLUE], 0) == []


def test_random_bright_color_is_manims_draw() -> None:
    state = random.getstate()
    try:
        random.seed(7)
        c = random_bright_color()
        assert isinstance(c, ManimColor)
        # the pinned release's draw for seed 7
        assert c.to_hex() == "#E3F0D6"
        assert c.to_rgb().tolist() == [0.8941176470588235, 0.9431372549019608, 0.8411764705882353]
    finally:
        random.setstate(state)


def test_a_manim_colour_is_accepted_wherever_a_colour_is() -> None:
    sq = Square(color=ManimColor("#FC6255"), fill_color=interpolate_color(RED, BLUE, 0.5), fill_opacity=1)
    assert sq.get_stroke_color() == RED
    assert sq.get_fill_color() == interpolate_color(RED, BLUE, 0.5)
    c = Circle().set_color(ManimColor((255, 0, 0)))
    assert c.get_color().to_hex() == "#FF0000"
    assert color("red") == RED and color("#FC6255") == RED


def test_getters_and_coercion_give_manim_colours() -> None:
    sq = Square(color="#FC6255")
    assert isinstance(sq.get_color(), ManimColor) and sq.get_color().to_hex() == "#FC6255"
    assert isinstance(color((0.1, 0.2, 0.3)), ManimColor)


def test_a_method_manim_has_and_palladion_does_not_names_the_tuple_form() -> None:
    with pytest.raises(AttributeError, match="tuple"):
        RED._internal_value  # noqa: B018
    with pytest.raises(NotImplementedError):
        ManimColor.gradient([RED, BLUE], 3)  # Manim's own refusal
    with pytest.raises(TypeError, match="to_rgba"):
        RED // 2


def test_parsable_is_a_type_alias() -> None:
    assert isinstance(RED, ParsableManimColor) and isinstance("#FFFFFF", ParsableManimColor)


def test_interpolation_by_a_varying_alpha_gives_a_colour_that_varies() -> None:
    from palladion.expr import Expr
    from palladion.ir.diagnostics import DiagnosticError

    mixed = interpolate_color(RED, BLUE, palladion.ValueTracker(0.5).value)
    assert len(mixed) == 3 and all(isinstance(c, Expr) for c in mixed)
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        mixed.to_hex()


# -- the HIGH review's cases and C3's ruling on number tuples -------------------------------

def test_equality_and_hash_agree() -> None:
    """Exact equality over red, green, blue and alpha (a plain colour or tuple is opaque),
    with the tuple's hash: equal colours hash alike, and equality is transitive. Manim
    compares within numpy's allclose, which no hash can agree with: a named difference."""
    near = ManimColor((RED[0] + 1e-12, RED[1], RED[2]))
    assert near != RED and near not in {RED}
    assert ManimColor("#FC6255") in {RED} and {RED: 1}[Color("#FC6255")] == 1 and {Color("#FC6255"): 1}[RED] == 1
    faded = RED.opacity(0.3)
    assert faded != tuple(RED) and tuple(RED) != faded and faded != RED and Color("#FC6255") != faded
    assert tuple(RED) == RED == Color("#FC6255")
    assert len({RED, Color("#FC6255"), tuple(RED), ManimColor("#FC6255")}) == 1


def test_the_coercion_keeps_a_bare_six_digit_hex() -> None:
    assert color("FC6255") == RED and color("#FC6255") == RED


def test_getters_give_opaque_manim_colours() -> None:
    from palladion import VGroup
    from palladion.theme import DEFAULT_THEME, set_theme
    from palladion.theme.default import current_theme

    g = VGroup().set_color(RED.opacity(0.2))
    assert g.get_color() == RED and g.get_color().to_rgba()[3] == 1.0
    sq = Square().set_stroke(RED.opacity(0.2), background=True)
    assert sq.get_stroke_color(background=True).to_rgba()[3] == 1.0
    import dataclasses

    before = current_theme()
    try:
        set_theme(dataclasses.replace(DEFAULT_THEME, color=Color("#FC6255")))
        got = VGroup().get_color()
        assert isinstance(got, ManimColor) and got == RED
    finally:
        set_theme(before)


def test_a_theme_converts_to_a_dict() -> None:
    import dataclasses

    from palladion.theme import DEFAULT_THEME

    d = dataclasses.asdict(DEFAULT_THEME)
    assert d["color"] == DEFAULT_THEME.color


def test_the_material_decode_takes_an_rgb_triple() -> None:
    from palladion.theme.colors import linear_to_srgb

    with pytest.raises(ValueError):
        linear_to_srgb((0.1, 0.2))
    with pytest.raises(ValueError):
        linear_to_srgb((0.1, 0.2, 0.3, 0.4))


def test_a_plain_colour_takes_the_alpha_given() -> None:
    assert rgba(ManimColor(Color("#FFFFFF"), 0.4)) == [1.0, 1.0, 1.0, 0.4]


@pytest.mark.parametrize("value", [(255, 128, 0), [1.0, 0.5, 2.0], np.array([0.5, -0.1, 0.0])])
def test_a_number_tuple_outside_0_1_is_refused(value) -> None:
    for make in (Color, color, lambda v: Square(color=v), lambda v: Square().set_fill(v)):
        with pytest.raises(ValueError) as e:
            make(value)
        msg = str(e.value)
        assert '"#FF8000"' in msg and "[0, 1]" in msg and "ManimColor((255, 128, 0))" in msg


def test_manim_colour_reads_a_tuple_as_manim_does() -> None:
    assert ManimColor((255, 128, 0)).to_hex() == "#FF8000"
    assert Square(color=ManimColor((255, 128, 0))).get_color().to_hex() == "#FF8000"
    assert color((1, 0, 0)) == ManimColor("#FF0000")  # floats in [0, 1]: Palladion's form


def test_what_the_sdk_computes_is_never_refused() -> None:
    from palladion.theme.colors import linear_to_srgb

    sq = Square(color=RED).fade_to(BLUE, 1.5)  # Manim's unclamped blend
    want = (np.array(RED) * -0.5 + np.array(BLUE) * 1.5).tolist()
    assert list(sq.get_color()) == want and max(want) > 1
    sq = Square()
    sq.node.fill_color = (2.0, 0.5, 0.0)  # a core paint outside [0, 1], set on the node
    assert list(sq.get_fill_color()) == [2.0, 0.5, 0.0]
    decoded = linear_to_srgb((2.0, 0.5, 0.0))  # a material's linear value above 1
    assert decoded[0] > 1 and isinstance(decoded, ManimColor)


def test_a_getter_keeps_an_animation_views_recorded_expressions() -> None:
    from palladion.expr import Expr

    builder = Square(color=BLUE).animate.fade_to(RED, 0.5)
    builder.get_fill_color()  # a read in the chain, as a custom animation's: it used to raise TIME_VARYING_READ
    view = builder._views.view(builder.mobjects[0])  # the chain's view, which that read reached
    got = view.get_fill_color()
    assert len(got) == 3 and all(isinstance(c, Expr) for c in got)
    assert isinstance(view.get_fill_color()[0], Expr) and isinstance(view.get_stroke_color()[1], Expr)
    assert isinstance(Square(color=BLUE).get_fill_color(), ManimColor)  # concrete paint: an opaque ManimColor


@pytest.mark.parametrize("field", ["color", "background"])
def test_an_authors_theme_paint_is_checked_as_a_style_keyword(field) -> None:
    import dataclasses

    from palladion.theme import DEFAULT_THEME, Theme

    with pytest.raises(ValueError, match="ManimColor\\(\\(255, 128, 0\\)\\)"):
        Theme(**{field: (255, 128, 0)})
    with pytest.raises(ValueError, match='"#FF8000"'):
        dataclasses.replace(DEFAULT_THEME, **{field: (255, 128, 0)})
    t = Theme(**{field: (1.0, 0.0, 0.0)})
    assert getattr(t, field) == ManimColor("#FF0000") and isinstance(getattr(t, field), ManimColor)
