"""What a body is made of by an author's shader: what the package holds, how it is worn, and what is refused at the line."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import srgb_to_linear

from .test_effects import NUMBERS
from .test_materials import STONE, Worn

INSIDE = Path(__file__).parent / "look" / "inside.slang"


def rust(**fields):
    return pl.ShaderMatter(INSIDE, "Rust", **dict(deep=.03, iron="#8d9299", rust="#8a4a26") | fields)


def named(w: Worn, shader: int) -> list[bytes]:
    """The fields that the scene gives under `shader`."""
    return [w.table(k, fb.ShaderValue).Field() for k, n in enumerate(w.nodes) if n.Parent() == shader]


def test_a_thing_is_carved_out_of_it_and_keeps_its_own_polish():
    s, of = pl.Scene(), rust()
    ball = pl.Sphere(material=of, roughness=.2)
    s.add(ball, pl.Cube(material=of, color=pl.RED))
    s.play(of.animate.set(deep=.2))
    w = Worn(s)
    (shader,) = w.shaders
    assert w.made_of() == [shader, shader] and w.shader(shader).Point() == fb.ShaderPoint.Matter
    assert {w.nodes[i].Parent() for i, prop in w.tracks if prop == NUMBERS} == {shader}
    assert ball.node.base("roughness") == .2 and ball.material is of
    fresh = pl.Sphere(material=of)
    fresh.roughness = .7  # beside a ShaderMaterial it is refused
    assert fresh.node.base("roughness") == .7


def test_the_time_is_given_to_a_type_that_looks_at_it_alone():
    s = pl.Scene()
    pulse = pl.ShaderMatter(INSIDE, "Pulse", glow=pl.RED)
    s.add(pl.Sphere(material=pulse), pl.Cube(material=pulse.copy()))
    s.wait(1)
    w = Worn(s)
    assert len(w.shaders) == 2 and all(named(w, i) == [b"glow", b"at.seconds"] for i in w.shaders)
    assert "at.seconds" not in pulse.fields  # the engine's, and none of the author's to set
    plain = Worn(_with(pl.ShaderMatter(STILL, "Still", tone=.5)))
    assert named(plain, plain.shaders[0]) == [b"tone"]


STILL = Path(__file__).parent / "look" / "still.slang"


def _with(material):
    s = pl.Scene()
    s.add(pl.Sphere(material=material))
    s.wait(1)
    return s


def test_the_light_it_throws_back_has_the_mean_of_its_colours():
    ball = pl.Sphere(material=rust())
    want = [sum(c) / 2 for c in zip(srgb_to_linear(pl.color("#8d9299")), srgb_to_linear(pl.color("#8a4a26")), strict=True)]
    assert ball.node.base("base_color") == pytest.approx(want)


def test_the_colour_stays_the_bodys_own_where_the_type_may_leave_it_unsaid():
    s = pl.Scene()
    ball = pl.Sphere(color=pl.BLUE, material=pl.ShaderMatter(INSIDE, "Pulse", glow=pl.RED))
    s.add(ball)
    assert ball.node.base("base_color") == pytest.approx(srgb_to_linear(pl.color(pl.BLUE)))
    ball.set_color(pl.GREEN)
    assert ball.node.base("base_color") == pytest.approx(srgb_to_linear(pl.color(pl.GREEN)))
    with pytest.raises((ValueError, TypeError, DiagnosticError), match="color"):  # a type that always says its own
        pl.Sphere(material=pl.ShaderMatter(STILL, "Still", tone=.5)).set_color(pl.GREEN)


@pytest.mark.parametrize("make, says", [
    (lambda: rust(finest=0), "finest=0"),
    (lambda: pl.Sphere(material=rust(), color_by="height"), "color_by"),
    (lambda: pl.ShaderEffect(STONE, "Marble", picture=rust()), "what a body is made of"),
])
def test_what_makes_no_sense_is_refused_by_name(make, says):
    with pytest.raises((ValueError, TypeError, DiagnosticError), match=says):
        make()


def test_the_finest_way_is_kept_for_who_marches():
    assert rust(finest=.002).finest == .002 and rust().finest is None


def test_a_copy_is_named_by_what_is_made_of_it_and_a_field_goes_before_the_engines_word(tmp_path):
    a, b = pl.Sphere(inside=(of := rust(finest=.01))), pl.Sphere()
    other = of.copy()
    b.inside = other
    assert a.inside is of and b.inside is other and b.node.inside.finest == .01
    (tmp_path / "own.slang").write_text("import palladion.shader;\nstruct Own : IMatter {\n    struct Params { float finest; };\n"
                                        "    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(p.finest); }\n};\n")
    own = pl.ShaderMatter(tmp_path / "own.slang", "Own", finest=.15)
    said = lambda: own.fields["finest"][0].node.base("value")[0]  # noqa: E731
    assert said() == .15
    own.finest = .26
    assert said() == .26 and pl.Sphere(inside=own).node.inside.finest == 0
    both = pl.ShaderMatter(tmp_path / "own.slang", "Own", values={"finest": .15}, finest=.002)
    assert pl.Sphere(inside=both).node.inside.finest == .002 and both.fields["finest"][0].node.base("value")[0] == .15


@pytest.mark.parametrize("body, own", [
    ("Matter m; m.color = p.tint; return m;", False),
    ("Matter m; m.light = p.tint; return m;", True),
    ("Matter m; if (m.color == p.tint) m.light = 1.0; return m;", True),
    ("Matter m; if (at.depth > 0.0) m.color = p.tint; return m;", True),
    ("Matter m; if (at.depth > 0.0) { m.color = p.tint; } return m;", True),
    ("Matter m; if (at.depth > 0.0) return m; m.color = p.tint; return m;", True),
    ("Matter m; if (at.depth > 0.0) { m.light = 1.0; } m.color = p.tint; return m;", False),
    ("Matter m = {}; m.light = p.tint; m.color = p.tint; return m;", False),
    ("Matter m; if (at.depth > (0.0)) m.color = p.tint; else m.color = 0.5; return m;", False),
    ("Matter m; if (at.depth > 0.0) { m.color = p.tint; } else if (at.width > 0.0) { m.color = 0.5; } else m.color = 0.1; return m;", False),
    ("Matter m; if (at.depth > 0.0) { m.color = p.tint; } else if (at.width > 0.0) { m.color = 0.5; } return m;", True),
    ("Matter m; for (int k = 0; k < 3; ++k) { m.color = p.tint; } return m;", True),
    ("Matter m; if (at.depth > 0.0) { m.color = p.tint; return m; } m.color = 0.5; return m;", False),
    ("return Matter(p.tint);", False),
    ("return Matter();", True),
])
def test_whether_the_colour_is_the_bodys_follows_what_the_type_says(tmp_path, body, own):
    (tmp_path / "it.slang").write_text("import palladion.shader;\nstruct It : IMatter {\n    struct Params { float3 tint; };\n"
                                       f"    static Matter at(Params p, InsidePoint at, uint seed) {{ {body} }}\n}};\n")
    ball = pl.Sphere(color=pl.BLUE, material=pl.ShaderMatter(tmp_path / "it.slang", "It", tint="#ff0000"))
    assert ball.material._own is own
    if own:
        ball.set_color(pl.GREEN)
        assert ball.node.base("base_color") == pytest.approx(srgb_to_linear(pl.color(pl.GREEN)))


def test_its_polish_may_follow_a_value_and_its_glow_is_the_bodys():
    level = pl.ValueTracker(.2)
    ball = pl.Sphere(material=rust(), roughness=level.value, metalness=level.value, glow=pl.Glow(white=1))
    s = pl.Scene()
    s.add(ball)
    s.play(level.animate.set_value(.9))
    w = Worn(s)
    (at,) = [k for k, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.Surface and w.table(k, fb.Surface).Shader() != 0xFFFFFFFF]
    said = {w.nodes[at].Properties(k).Id() for k in range(w.nodes[at].PropertiesLength())}
    assert {fb.PropertyId.Roughness, fb.PropertyId.Metalness, fb.PropertyId.Emission} <= said
    with pytest.raises(DiagnosticError, match="roughness"):
        ball.roughness = pl.ImagePaint(np.zeros((2, 2, 3), np.uint8))


def surfaces(w: Worn) -> list:
    return [w.table(k, fb.Surface) for k, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.Surface]


def lies(of) -> list[float]:
    return [of.AtRest(k) for k in range(of.AtRestLength())]


def test_a_body_names_what_it_is_made_of_inside_and_how_it_lies_in_its_metres():
    s, of, level = pl.Scene(), rust(finest=.01), pl.ValueTracker(2)
    block, ball = pl.Box(4, 2, 1, inside=of), pl.Sphere(radius=2, inside=of)
    wax = pl.Cylinder(radius=1, height=level.value, inside=of)
    sheet = pl.Sphere(inside="#a33a3a")
    s.add(block.scale(3), ball, wax, sheet)
    block.cut_by(pl.HalfSpace(pl.RIGHT))
    s.play(level.animate.set_value(1))
    w = Worn(s)
    inside = [k for k, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.Inside]
    (one,), (shader,) = inside, w.shaders
    made = w.table(one, fb.Inside)
    assert made.Shader() == shader and made.Finest() == .01
    found = surfaces(w)
    assert [f.Inside() for f in found] == [one, one, one, 0xFFFFFFFF] and all(f.Body() for f in found)
    assert lies(found[0]) == [4, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0]  # as it was made: scaling it stretches what it is made of
    assert lies(found[1]) == [2, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0]
    assert not lies(found[2]) and not lies(found[3])  # its height follows a value, and so do its metres
    sized = [any(n.Properties(k).Id() == fb.PropertyId.RestSize for k in range(n.PropertiesLength())) for n in w.nodes if n.KindType() == fb.NodeKind.Surface]
    assert sized == [False, False, True, False]
    assert block.inside is of and sheet.inside == pl.color("#a33a3a")
    block.copy().inside = "#ffffff"
    assert block.inside is of


def test_what_it_is_made_of_is_said_once_and_no_colour_changes_into_it():
    ball = pl.Sphere(inside=pl.RED)
    ball.inside = of = rust()
    assert ball.inside is of and "cut_color" not in ball.node.stated_properties()
    ball.inside = pl.BLUE
    assert ball.inside == pl.color(pl.BLUE) and ball.node.inside is None
    with pytest.raises(NotImplementedError, match="where the solid is made"):
        ball.animate.set(inside=of)
    with pytest.raises(NotImplementedError, match="ShaderMatter"):
        pl.Sphere(inside=of).animate.set(inside=pl.RED)
