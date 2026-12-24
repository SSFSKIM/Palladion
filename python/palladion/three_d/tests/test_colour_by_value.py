"""What an author says of a surface's colour, what the package holds of it, and what is refused at the line."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import BLUE, RED, Mesh, ParametricSurface, Scene
from palladion import expr as X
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
    return colors_in(s)


def colors_in(s):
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
    (dict(color_by=lambda u, v: (u, v)), "one number for each"),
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


def test_a_function_of_u_and_v_is_the_number_a_surface_is_coloured_by():
    follows = P.ValueTracker(1)
    heat = P.ParametricSurface(lambda u, v: (u, v, 0), color_by=lambda u, v: u * follows.value + X.sin(v), palette="viridis")
    assert heat.node.color_by.value == "formula" and len(heat.node.components) == 4 and heat.node.lines is not None
    scene = P.Scene()
    scene.add(heat)
    scene.play(follows.animate.set_value(3))
    c = colors_in(scene)
    assert c.Value() == fb.SurfaceValue.Formula and c.Formula() != 0xFFFFFFFF and c.Automatic()
    assert P.ParametricSurface(lambda u, v: (u, v, 0), color_by=lambda u, v: u).get_center() == pytest.approx((.5, .5, 0))


def test_a_mesh_has_numbers_and_colours_at_its_vertices():
    corners, faces = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    warm = P.Mesh(corners, faces, color_by=[1, 2, 4])
    assert warm.node.color_by.value == "vertex" and warm.node.values.tolist() == [1, 2, 4]
    named, mixed = P.Mesh(corners, faces, vertex_colors=["#ffffff", P.BLACK, (1, 0, 0)]), P.Mesh(corners, faces, vertex_colors=np.eye(3, 4))
    assert named.node.colors.tolist() == [1, 1, 1, 0, 0, 0, 1, 0, 0] and mixed.node.colors.shape == (12,)
    assert named.node.base_color == (1, 1, 1)
    scene = P.Scene()
    scene.add(warm, named, mixed)
    wire = container.read(scene.to_wire())
    sizes = sorted((d.ValuesLength(), d.ColorsLength()) for d in (fb.MeshData.GetRootAs(r) for _, r in wire.resources) if d.PositionsLength() == 9)
    assert sizes == [(0, 9), (0, 12), (3, 0)]
    with pytest.raises(DiagnosticError, match="2 rows for 3 positions"):
        P.Mesh(corners, faces, color_by=[1, 2])
