"""A surface made of an author's shader: what the package holds, what moves it, and what is refused at the line."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import srgb_to_linear

from .test_effects import NUMBERS, WALL, Wire

STONE = Path(__file__).parent / "look" / "stone.slang"
NOBODY = 2**32 - 1


def marble(**fields):
    return pl.ShaderMaterial(STONE, "Marble", **dict(grain=.4, stone=pl.WHITE, vein=pl.RED, polish=1) | fields)


def board(**fields):
    return pl.ShaderMaterial(STONE, "Board", **dict(picture=WALL, bumps=WALL, wide=pl.ShaderSampler(wrap="repeat"), rough=.5) | fields)


class Worn(Wire):
    """What the surfaces of a scene's wire are made of."""

    def __init__(self, scene, **kw):
        super().__init__(scene, **kw)
        kinds = [n.KindType() for n in self.nodes]
        self.surfaces = [i for i, k in enumerate(kinds) if k == fb.NodeKind.Surface]
        self.shaders = [i for i, k in enumerate(kinds) if k == fb.NodeKind.Shader]

    def made_of(self):
        return [self.table(i, fb.Surface).Shader() for i in self.surfaces]

    def mesh(self, i):
        t = fb.MeshResource()
        source = self.table(i, fb.Surface).Source()
        t.Init(source.Bytes, source.Pos)
        return fb.MeshData.GetRootAs(self.wire.resources[t.Data().Index()][1])


def test_surfaces_share_a_material_and_the_scene_holds_it_once():
    s, stone = pl.Scene(), marble()
    s.add(pl.Sphere(material=stone), pl.Torus(material=stone), pl.Cube(),
          pl.ParametricSurface(lambda u, v: (u, v, u * v), material=stone))
    s.wait(1)
    w = Worn(s)
    (of,) = w.shaders
    assert w.made_of() == [of, of, NOBODY, of]
    assert w.shader(of).Point() == fb.ShaderPoint.SurfaceMaterial and w.nodes[of].Parent() == 0
    assert w.fields(of)["grain", 0] == (.4,) and w.effects == []


def test_a_mesh_brings_what_a_shader_may_read_of_it_and_only_then():
    s = pl.Scene()
    s.add(pl.Sphere(material=board()), pl.Sphere(), pl.Sphere(color=pl.ImagePaint(WALL)))
    s.wait(1)
    w = Worn(s)
    worn, plain, painted = map(w.mesh, w.surfaces)
    assert worn.UvsLength() == 2 * worn.PositionsLength() // 3 == painted.UvsLength()
    assert plain.UvsLength() == 0


def test_a_field_moves_on_all_that_wear_it_and_a_copy_goes_its_own_way():
    s, stone = pl.Scene(), marble()
    other = stone.copy()
    a, b = pl.Sphere(material=stone), pl.Cube(material=other)
    s.add(a, b)
    s.play(stone.animate.set(grain=.8))
    w = Worn(s)
    assert len(w.shaders) == 2 and len(set(w.made_of())) == 2
    moved = {w.nodes[i].Parent() for i, prop in w.tracks if prop == NUMBERS}
    assert moved == {w.made_of()[0]}
    assert b.material is other and a.copy().material is stone


def test_a_surface_that_enters_later_brings_its_material():
    s, stone = pl.Scene(default_lights=False), marble()  # with lamps the first picture has it too, for the light it will send on
    ball = pl.Sphere(material=stone)
    s.wait(1)
    s.play(pl.FadeIn(ball))
    w = Worn(s)
    assert w.made_of() == w.shaders
    early = Worn(s, at=0) if "at" in pl.Scene.to_wire.__kwdefaults__ or () else None
    assert early is None or early.shaders == []


def test_the_material_set_later_takes_the_place_of_the_look_it_had():
    ball = pl.Sphere(color=pl.ImagePaint(WALL), roughness=.2)
    ball.material = stone = marble()
    assert ball.material is stone and ball.node.maps == () and not ball.node.children
    ball.material = None
    assert ball.material is None
    ball.set_color(pl.GREEN)


def test_the_light_it_throws_back_is_the_mean_of_its_colours_unless_said():
    mean = np.mean([srgb_to_linear(pl.WHITE), srgb_to_linear(pl.RED)], axis=0)
    assert np.allclose(pl.Sphere(material=marble()).node.base_color, mean)
    assert np.allclose(pl.Sphere(material=marble(), color=pl.BLUE).node.base_color, srgb_to_linear(pl.BLUE))
    assert pl.Sphere(material=board()).node.base_color == (.5, .5, .5)
    # What a solid is turned or cut out of has a colour of its own, which nobody stated for the solid.
    outline = pl.Polygon((0, 0), (1, 0), (1, 1))
    for made in (pl.SolidOfRevolution, lambda o, **k: pl.Extrusion(o, 1, **k)):
        for solid, colour in ((made(outline, material=marble()), mean), (made(outline, material=board()), (.5, .5, .5)),
                              (made(outline, material=marble(), color=pl.GREEN), srgb_to_linear(pl.GREEN))):
            worn = [m.node for m in solid.get_family() if getattr(m.node, "shader", None) is not None]
            assert worn and all(np.allclose(n.base_color, colour) for n in worn)
        plain = [m.node for m in made(outline).get_family() if hasattr(m.node, "base_color")]
        assert plain and all(np.allclose(n.base_color, srgb_to_linear(outline.get_fill_color())) for n in plain)


@pytest.mark.parametrize("beside", [dict(roughness=.1), dict(metalness=pl.ImagePaint(WALL)), dict(color=pl.ImagePaint(WALL)),
                                    dict(normal=pl.ImagePaint(WALL))])
def test_a_look_beside_a_material_is_refused(beside):
    with pytest.raises(DiagnosticError, match=f"{next(iter(beside))}= beside the material 'Marble'"):
        pl.Sphere(material=marble(), **beside)


def test_colours_by_value_beside_a_material_are_refused():
    with pytest.raises(DiagnosticError, match="color_by= beside"):
        pl.ParametricSurface(lambda u, v: (u, v, u), material=marble(), color_by="height")


def test_what_a_material_decides_is_not_set_or_animated_on_the_surface():
    ball = pl.Sphere(material=marble())
    with pytest.raises(DiagnosticError, match="roughness= beside"):
        ball.roughness = .1
    with pytest.raises(DiagnosticError, match="color= beside"):
        ball.set_color(pl.RED)
    s = pl.Scene()
    s.add(ball)
    with pytest.raises(DiagnosticError, match="color= beside"):
        s.play(ball.animate.set_color(pl.RED))
        s.to_wire()


def test_a_material_is_no_object_no_effect_and_no_texture():
    s = pl.Scene()
    with pytest.raises(TypeError, match="give it to a surface"):
        s.add(marble())
    with pytest.raises(TypeError, match="give it to a surface"):
        s.camera.add_effects(marble())
    with pytest.raises(TypeError, match="is what a surface is made of"):
        pl.ShaderEffect(STONE, "Grade", paper=marble())
    with pytest.raises(TypeError, match="a material is a P.ShaderMaterial, not ShaderEffect"):
        pl.Sphere(material=pl.ShaderEffect(STONE, "Grade"))


def test_each_copy_has_a_materials_numbers_of_its_row():
    s = pl.Scene()
    rows = pl.Rows(place=np.eye(3), grain=[.1, .2, .3], stone=[pl.RED, pl.GREEN, pl.BLUE])
    s.add(pl.Copies(lambda r: pl.Sphere(material=marble(grain=r.grain, stone=r.stone)), rows))
    s.wait(1)
    w = Worn(s)
    (of,) = w.shaders
    assert w.made_of() == [of]
    assert w.comp.ColumnReadsLength() == 4  # one of the grain, three of the colour


def test_a_mesh_gives_a_material_its_vertices_colours_and_numbers():
    corners, faces = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    s = pl.Scene()
    s.add(pl.Mesh(corners, faces, vertex_colors=[pl.WHITE, pl.BLACK, pl.WHITE], values=[1, 2, 4], material=marble()))
    s.wait(1)
    w = Worn(s)
    mesh = w.mesh(w.surfaces[0])
    assert mesh.ValuesAsNumpy().tolist() == [1, 2, 4] and mesh.ColorsLength() == 9
    with pytest.raises(TypeError, match="for a material to read"):
        pl.Mesh(corners, faces, values=[1, 2, 4])
