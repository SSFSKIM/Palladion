"""What the fixture vocabulary lowers to (C3 AD12)."""

from __future__ import annotations

import pytest

from palladion.core import Equation
from palladion.core import Text as CoreText
from palladion.ir import schema_fb as fb
from palladion.layout import Flex, Grid
from palladion.mobject import InWorld
from palladion.tex import MathTex
from palladion.text import Text
from palladion.theme import BLUE, BOLD, ITALIC, RED, Color
from palladion.three_d import ParametricSurface


def test_mathtex_is_one_equation_with_manims_em_and_paint() -> None:
    m = MathTex("a^2", "+", "b^2", font_size=96, color=RED)
    assert isinstance(m, Equation) and m.type_name == "MathTex" and m.source == "a^2 + b^2"
    # Manim 0.20.1 measures 9.962655 / 960 per font_size unit: 10 TeX pt in big points
    # (9.96264), to dvisvgm's printed precision.
    assert m.style.font_size == pytest.approx(96 * 9.962655 / 960, rel=1e-5)
    assert m.fill_color == m.stroke_color == pytest.approx(Color("#FC6255"))
    assert (m.fill_opacity, m.stroke_width) == (1.0, 0.0)
    assert m.engine == fb.TexEngine.Typst and MathTex("x", engine="tex").engine == fb.TexEngine.Tex


def test_text_is_one_text_node_with_manims_em() -> None:
    t = Text("hello", font_size=36, font="Inter", weight=BOLD, slant=ITALIC, key="t")
    assert isinstance(t, CoreText) and t.key == "t" and t.source == "hello"
    assert t.style.font_size == pytest.approx(0.5) and t.style.weight == 700 and t.style.italic
    with pytest.raises(ValueError):
        Text("x", weight="HEAVIEST")


def test_containers_surface_and_in_world() -> None:
    g = Grid(Flex(Text("a"), Text("b"), gap=0.25), columns=2, column_gap=0.5)
    assert g.columns == 2 and g.children[0].gap == (0.25,)
    s = ParametricSurface(lambda u, v: (u, v, u * v), color=BLUE, roughness=0.3)
    assert s.resolution == (32, 32) and s.roughness == 0.3
    assert s.base_color[0] == pytest.approx(((0x58 / 255 + 0.055) / 1.055) ** 2.4, rel=1e-12)
    assert InWorld(Text("card")).embedding == 2
