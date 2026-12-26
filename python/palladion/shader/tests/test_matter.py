"""What a body is made of by an author's shader: what the package holds, how it is worn, and what is refused at the line."""

from __future__ import annotations

from pathlib import Path

import pytest

import palladion as pl
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import srgb_to_linear

from .test_effects import NUMBERS
from .test_materials import STONE, Worn

INSIDE = Path(__file__).parent / "look" / "inside.slang"


@pytest.fixture
def carved(monkeypatch):
    """A surface may wear one, as it will once it says where it lies in its body."""
    monkeypatch.setattr("palladion.three_d.materials.CARVED", True)


def test_a_surface_does_not_wear_it_yet():
    with pytest.raises(DiagnosticError, match="metres of the body") as e:
        pl.Box(4, 2, 1, material=rust())
    assert e.value.code == "NOT_DRAWN_YET"


def rust(**fields):
    return pl.ShaderMatter(INSIDE, "Rust", **dict(deep=.03, iron="#8d9299", rust="#8a4a26") | fields)


def named(w: Worn, shader: int) -> list[bytes]:
    """The fields that the scene gives under `shader`."""
    return [w.table(k, fb.ShaderValue).Field() for k, n in enumerate(w.nodes) if n.Parent() == shader]


def test_a_thing_is_carved_out_of_it_and_keeps_its_own_polish(carved):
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


def test_the_time_is_given_to_a_type_that_looks_at_it_alone(carved):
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


def test_the_light_it_throws_back_has_the_mean_of_its_colours(carved):
    ball = pl.Sphere(material=rust())
    want = [sum(c) / 2 for c in zip(srgb_to_linear(pl.color("#8d9299")), srgb_to_linear(pl.color("#8a4a26")), strict=True)]
    assert ball.node.base("base_color") == pytest.approx(want)


def test_the_colour_stays_the_bodys_own_where_the_type_may_leave_it_unsaid(carved):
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
def test_what_makes_no_sense_is_refused_by_name(make, says, carved):
    with pytest.raises((ValueError, TypeError, DiagnosticError), match=says):
        make()


def test_the_finest_way_is_kept_for_who_marches():
    assert rust(finest=.002).finest == .002 and rust().finest is None
