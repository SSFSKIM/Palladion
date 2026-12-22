"""What an author says of a surface's colour, what the package holds of it, and what is refused at the line."""

from __future__ import annotations

import pytest

from palladion import BLUE, RED, Mesh, ParametricSurface, Scene, ValueTracker
from palladion.expr import time
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.palettes import PALETTES, palette_stops

TRIANGLE = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]


def dome(u, v):
    return (u, v, u * v * time())


def color_by(*mobjects):
    s = Scene()
    s.add(*mobjects)
    s.wait(1)
    c = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir).Composition()
    for n in (c.Nodes(i) for i in range(c.NodesLength())):
        if n.KindType() == fb.NodeKind.Surface:
            surface = fb.Surface()
            surface.Init(n.Kind().Bytes, n.Kind().Pos)
            return surface.ColorBy()


def test_a_formulas_surface_says_its_height_and_a_mesh_is_blue():
    c = color_by(ParametricSurface(dome))
    assert (c.Value(), c.Automatic(), c.Interpolation()) == (fb.SurfaceValue.Z, True, fb.Interpolation.OkLab)
    assert [c.Palette(i).Place() for i in range(c.PaletteLength())] == [p for _, p in PALETTES["lagoon"]]
    assert color_by(ParametricSurface(dome, color=BLUE)) is None
    assert color_by(Mesh(*TRIANGLE)) is None and Mesh(*TRIANGLE).get_fill_color() == BLUE


def test_a_range_and_pairs_place_the_colours():
    c = color_by(ParametricSurface(dome, palette="viridis", color_range=(5, -5)))
    assert (c.Automatic(), c.Low(), c.High()) == (False, 5, -5)
    c = color_by(Mesh(*TRIANGLE, color_by="x", palette=[(BLUE, 0), (RED, 1), (BLUE, 4)]))
    assert (c.Value(), c.Low(), c.High()) == (fb.SurfaceValue.X, 0, 4)
    assert [c.Palette(i).Place() for i in range(3)] == [0, 0.25, 1]
    c = color_by(ParametricSurface(dome, palette=[(BLUE, 0), (RED, 1)], color_range=(0, 10)))
    assert [c.Palette(i).Place() for i in range(2)] == [0, 0.1]


def test_a_formula_takes_the_parameters_or_the_point():
    t = ValueTracker(1)
    for f, *held in ((lambda u, v: u * t.live.get_value(), t), (lambda x, y, z: x + z,)):
        c = color_by(ParametricSurface(dome, color_by=f), *held)
        assert c.Value() == fb.SurfaceValue.Formula and c.Formula() != 0xFFFFFFFF


def test_one_colour_set_later_replaces_the_values():
    s = ParametricSurface(dome)
    s.set_fill(RED)
    assert color_by(s) is None and s.get_fill_color() == RED
    scene, s = Scene(), ParametricSurface(dome)
    scene.add(s)
    scene.play(s.animate.set_fill(RED))
    c = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    assert fb.PropertyId.ColorByShare in [c.Tracks(i).Property() for i in range(c.TracksLength())]


@pytest.mark.parametrize("kw, says", [
    (dict(color=RED, palette="viridis"), "write one of the two"),
    (dict(palette="plasma"), "'viridis'"),
    (dict(palette=[]), "a colour at least"),
    (dict(palette=[RED, (BLUE, 1)]), "not some of each"),
    (dict(palette=[(RED, 2), (BLUE, 1)]), "1 comes after 2"),
    (dict(palette=[(RED, 0), (BLUE, 5)], color_range=(0, 3)), "widen the range"),
    (dict(color_range=(1, 1)), "not the same one"),
    (dict(color_range=3), "two numbers"),
    (dict(color_by="depth"), '"height"'),
    (dict(color_by=lambda a: a), "(u, v)"),
    (dict(color_by=lambda u, v: (u, v)), "gives 2 numbers"),
])
def test_what_cannot_be_read_is_refused_at_the_line(kw, says):
    with pytest.raises(DiagnosticError) as e:
        ParametricSurface(dome, **kw)
    assert e.value.code == "SURFACE_COLOR_INVALID" and e.value.file == __file__ and says in str(e.value)


def test_every_palette_runs_from_0_to_1():
    for name in PALETTES:
        stops, pairs = palette_stops(name)
        places = [p for _, p in stops]
        assert not pairs and places[0] == 0 and places[-1] == 1 and places == sorted(places)
