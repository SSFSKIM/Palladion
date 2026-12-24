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
    h = MathTex("a^2", "+", "b^2", font_size=96, color=RED)
    m = h.node
    assert isinstance(m, Equation) and m.type_name == "MathTex" and m.source == "a^2 + b^2"
    # Manim 0.20.1 measures 9.962655 / 960 per font_size unit: 10 TeX pt in big points
    # (9.96264), to dvisvgm's printed precision.
    assert m.style.font_size == pytest.approx(96 * 9.962655 / 960, rel=1e-5)
    assert m.fill_color == m.stroke_color == pytest.approx(Color("#FC6255"))
    assert (m.fill_opacity, m.stroke_width) == (1.0, 0.0)
    assert m.engine == fb.TexEngine.Typst and MathTex("x", engine="tex").node.engine == fb.TexEngine.Tex


def test_text_is_one_text_node_with_manims_em() -> None:
    t = Text("hello", font_size=36, font="Palladion Text", weight=BOLD, slant=ITALIC, key="t").node
    assert isinstance(t, CoreText) and t.key == "t" and t.source == "hello"
    assert t.style.font_size == pytest.approx(0.5) and t.style.weight == 700 and t.style.italic
    with pytest.raises(ValueError):
        Text("x", weight="HEAVIEST")


def test_containers_surface_and_in_world() -> None:
    g = Grid(Flex(Text("a"), Text("b"), gap=0.25), columns=2, column_gap=0.5).node
    assert g.columns == 2 and g.children[0].gap == (0.25,) and g.children[0].children[1].source == "b"
    s = ParametricSurface(lambda u, v: (u, v, u * v), color=BLUE, roughness=0.3).node
    assert s.samples == (33, 33) and s.roughness == 0.3  # Manim's 32 faces
    assert s.base_color[0] == pytest.approx(((0x58 / 255 + 0.055) / 1.055) ** 2.4, rel=1e-12)
    assert InWorld(Text("card")).node.embedding == 2


def test_vocabulary_takes_handles_not_core_nodes() -> None:
    from palladion.core import Group
    from palladion.mobject import Mobject
    from palladion.timeline import Scene

    with pytest.raises(TypeError, match="wrap it as Mobject"):
        Flex(Group())
    with pytest.raises(TypeError, match="wrap it as Mobject"):
        Scene().add(Group())
    Scene().add(Mobject(Group()))


def test_linear_is_clamped_to_the_unit_interval() -> None:
    from palladion.rate import linear

    assert (linear(-0.5), linear(0.25), linear(2.0)) == (0.0, 0.25, 1.0)


def test_a_star_import_gives_exactly_the_export_list() -> None:
    import subprocess
    import sys

    code = ("import palladion.text, palladion.plot; ns = {}; exec('from palladion import *', ns); "
            "import palladion.vocabulary as v; print(sorted(set(ns) - {'__builtins__'}) == sorted([*v.__all__, 'run']))")
    out = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, check=True)
    assert out.stdout.strip() == "True"


def test_the_core_imports_without_the_materializer() -> None:
    import os
    import subprocess
    import sys
    from pathlib import Path

    env = {**os.environ, "PYTHONPATH": str(Path(__file__).resolve().parents[3])}
    # python/ alone on the path, and the materializer unimportable: a scene with no narration
    # builds to its wire form without it (the engine's Python tests run this way).
    code = ("import sys; sys.modules['palladion_materializer'] = None; import palladion.core; import palladion\n"
            "from palladion import *\n"
            "from palladion.mobject import RecordedBoxes, set_measure_provider\n"
            "set_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75)))\n"
            "s = Scene(fps=30); t = Text('x', key='t'); s.add(t, MathTex('y'))\n"
            "s.timeline = Sequential(FadeIn(Text('z')), Wait(1)); assert s.to_wire()[:4] == b'PLDN'")
    subprocess.run([sys.executable, "-c", code], env=env, check=True)


def test_constructor_paint_reaches_the_members_generate_points_made() -> None:
    # Manim's init_colors runs after generate_points, with family=True.
    from palladion.mobject import VMobject
    from palladion.theme import ORIGIN, RIGHT

    class Shape(VMobject):
        def generate_points(self) -> None:
            self.add(VMobject().set_points_as_corners([ORIGIN, RIGHT]))

    s = Shape(color="#FC6255", fill_opacity=0.75, stroke_width=8)
    child = s.submobjects[0]
    assert (child.get_color().hex, child.get_fill_opacity(), child.get_stroke_width()) == ("#FC6255", 0.75, 8)


def test_the_paint_generate_points_leaves_reaches_its_members() -> None:
    # Manim CE 0.20.1: parent and child finish with the paint the hook left on the parent
    # (fill opacity 0.4, width 2; a colour the hook set; a member's own paint replaced).
    from palladion.mobject import VMobject
    from palladion.theme import ORIGIN, RIGHT

    def line():
        return VMobject().set_points_as_corners([ORIGIN, RIGHT])

    class S(VMobject):
        def generate_points(self) -> None:
            self.add(line())
            self.set_fill(opacity=0.4)
            self.set_stroke(width=2)

    class T(VMobject):
        def generate_points(self) -> None:
            self.add(line().set_stroke(width=7).set_fill("#83C167", opacity=1))
            self.set_color("#FC6255")

    s = S()
    for m in (s, s.submobjects[0]):
        assert (m.get_fill_opacity(), m.get_stroke_width()) == (0.4, 2)
    t = T(color="#58C4DD", stroke_width=3)
    for m in (t, t.submobjects[0]):
        assert (m.get_stroke_color().hex, m.get_fill_color().hex, m.get_stroke_width(), m.get_fill_opacity()) \
            == ("#FC6255", "#FC6255", 3, 0)
