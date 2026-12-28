"""Clear solids: the words, what the package says of them, what is refused and what it says to write instead."""

from __future__ import annotations

import json
import re

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core.lighting import _metal, _Start
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.at_line import FilmHolds
from palladion.theme.colors import color, srgb_to_linear
from palladion.three_d.model import ModelWarning

from .gltf_maker import Maker, png
from .test_model import CUBE, FACES

PRESETS = {  # index, what white becomes over its mean thickness in linear Rec. 709, roughness: the study's table
    "glass": (1.5, (.96, .985, .97), 0), "water": (1.333, (.93, .975, .985), 0), "ice": (1.31, (.88, .95, .97), .22),
    "frosted glass": (1.5, (.93, .97, .95), .42), "diamond": (2.42, (.99, .99, .98), 0), "ruby": (1.77, (.5, .008, .03), 0),
    "sapphire": (1.77, (.015, .06, .45), 0), "emerald": (1.58, (.02, .38, .12), 0), "amber": (1.54, (.72, .26, .02), 0),
    "whisky": (1.36, (.8, .4, .07), 0), "air": (1, (1, 1, 1), 0)}


def package(*things, play=()):
    scene = P.Scene()
    scene.add(*things)
    for animation in play:
        scene.play(animation)
    return fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()


def bodies(whole) -> list:
    """Of each surface that is clear: `(index, depth, thin)`."""
    out = []
    for n in map(whole.Nodes, range(whole.NodesLength())):
        if n.KindType() == fb.NodeKind.Surface:
            s = fb.Surface()
            s.Init(n.Kind().Bytes, n.Kind().Pos)
            if (c := s.Clear()) is not None:
                assert not s.MapsLength() and s.ColorBy() is None and s.Lines() is None
                out.append((c.Ior(), c.Depth(), c.Thin()))
    return out


def tracks(whole) -> dict:
    return {t.Property(): t.ClipsLength() for t in map(whole.Tracks, range(whole.TracksLength()))}


def refused(make, code="SURFACE_CLEAR_INVALID") -> str:
    with pytest.raises(DiagnosticError) as e:
        make()
    assert e.value.code == code
    return str(e.value)


@pytest.mark.parametrize("name", PRESETS)
def test_a_name_is_enough(name):
    index, light, roughness = PRESETS[name]
    ball = P.Sphere(clear=name)
    node = ball.node
    assert bodies(package(ball)) == [(index, 0, False)]
    np.testing.assert_allclose(node.base_color, light, atol=1e-12)
    assert (node.roughness, node.metalness) == (roughness, 0) and ball.clear == P.Clear(name) and repr(ball.clear) == f'P.Clear("{name}")'


def test_one_that_is_changed_and_one_of_ones_own():
    stone = P.Clear("ruby", after=2)
    assert (stone.ior, stone.after, stone.tint, stone.thin) == (1.77, 2, P.Clear("ruby").tint, False)
    mine = P.Sphere(clear=P.Clear(ior=1.77, tint="#c8102e", after=.4, roughness=.1))
    assert bodies(package(mine)) == [(1.77, .4, False)] and mine.node.roughness == .1
    np.testing.assert_allclose(mine.node.base_color, srgb_to_linear(color("#c8102e")))
    assert P.Clear(mine.clear, tint=P.BLUE) == P.Clear(ior=1.77, tint=P.BLUE, after=.4, roughness=.1)
    assert repr(P.Clear("ice", after=2, thin=False)) == 'P.Clear("ice", after=2)'
    assert P.Clear() == P.Clear(ior=1.5, tint=P.WHITE, roughness=0)
    with pytest.raises(AttributeError):
        stone.after = 3


def test_everything_that_is_a_solid_takes_the_word():
    points = np.random.default_rng(1).normal(size=(20, 3))
    for it in (P.Dot3D(clear="ice"), P.Box(1, 2, 3, clear="ice"), P.Box(1, 2, 3, bevel=.1, clear="ice"), P.Cylinder(clear="ice"), P.Cone(clear="ice"),
               P.Torus(clear="ice"), P.Line3D(clear="ice"), P.Arrow3D(clear="ice"), P.Extrusion(P.Star(), clear="ice"),
               P.SolidOfRevolution(P.Line((1, 0, 0), (2, 1, 0)), clear="ice"), P.SolidOfRevolution(P.Line((1, 0, 0), (2, 1, 0)), angle=2, clear="ice"),
               P.Octahedron(clear="ice"), P.Dodecahedron(clear="ice"), P.ConvexHull3D(*points, clear="ice"), P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], clear="ice"),
               P.Mesh(CUBE, np.reshape(FACES, (-1, 3)), clear="ice")):
        found = bodies(package(it))
        assert found and set(found) == {(1.31, 0, False)} and it.clear == P.Clear("ice"), it
        assert it.copy().clear == P.Clear("ice")


def test_a_body_of_faces_is_one_skin_without_its_corners():
    gem = P.Octahedron(clear="diamond")
    assert len(gem.faces) == 1 and bodies(package(gem)) == [(2.42, 0, False)]
    assert all(v.node.opacity == 0 for v in gem.graph.vertices.values())
    assert P.Octahedron(clear="diamond", graph_config={"vertex_config": {"radius": .1}}).graph[0].node.opacity == 1
    gem.set(clear="ruby")
    assert gem.clear == P.Clear("ruby") and all(v.clear is None for v in gem.graph.vertices.values())
    assert "clear=\"diamond\"" in refused(lambda: P.Octahedron().set(clear="diamond"))


# -- a formula's surface ------------------------------------------------------------------------------------------------
def ball(u, v):
    return X.cos(u) * X.cos(v), X.cos(u) * X.sin(v), X.sin(u)


ROUND = dict(u_range=(-P.PI / 2, P.PI / 2), v_range=(0, P.TAU))


def test_a_closed_formula_has_a_thickness_of_its_own_as_large_as_it_stands():
    (one,), (two,) = (bodies(package(s)) for s in (P.ParametricSurface(ball, **ROUND, clear="water"), P.ParametricSurface(ball, **ROUND, clear="water").scale(2)))
    assert one[1] == pytest.approx(4 / 3, rel=.01) and two[1] == pytest.approx(2 * one[1])
    wobbles = P.ParametricSurface(lambda u, v: [c * (1 + .1 * X.sin(X.time() + u)) for c in ball(u, v)], **ROUND, clear="water")
    assert bodies(package(wobbles))[0][1] == pytest.approx(4 / 3, rel=.02)
    ring = P.Curve3D(lambda t: (X.cos(t), X.sin(t), t / 4), t_range=(0, 6), thickness=.1, clear="glass")
    assert bodies(package(ring)) == [(1.5, .2, False)]


def test_a_closed_formula_has_its_outside_out_whichever_way_its_u_runs():
    def inside_out(surface) -> bool:
        from palladion.three_d.coloring import grid_points
        from palladion.three_d.shapes import lattice

        p, faces = grid_points(surface.node), lattice(*surface.node.samples)[:, ::-1]
        a, b, c = (p[faces[:, k]] for k in range(3))
        return np.einsum("ij,ij->", a, np.cross(b, c)) < 0

    for shape in (ball, lambda u, v: ball(-u, v)):
        assert not inside_out(P.ParametricSurface(shape, **ROUND, clear="water"))
    assert inside_out(P.ParametricSurface(ball, **ROUND, color=P.BLUE))  # matte ones stay as they are written


def test_an_open_formula_says_a_length_or_that_it_is_thin():
    sheet = lambda u, v: (u, v, .1 * X.sin(6 * u))  # noqa: E731
    said = refused(lambda: P.ParametricSurface(sheet, clear="water"))
    assert "isn't closed" in said and 'clear=P.Clear("water", after=2)' in said and "thin=True" in said
    assert bodies(package(P.ParametricSurface(sheet, clear=P.Clear("water", after=2)))) == [(1.333, 2, False)]
    assert bodies(package(P.ParametricSurface(sheet, clear=P.Clear("glass", thin=True)))) == [(1.5, 0, True)]
    where = P.Sphere()
    follows = P.ParametricSurface(lambda u, v: [c + k for c, k in zip(ball(u, v), where.live.get_center(), strict=True)], **ROUND, clear=P.Clear("water", after=1))
    assert follows.clear.after == 1


def test_a_formula_goes_back_to_its_heights_colours():
    hill = P.ParametricSurface(lambda u, v: (u, v, u * v), clear=P.Clear("glass", thin=True))
    assert hill.color_by is None
    hill.clear = None
    assert hill.color_by == "height" and hill.clear is None and hill.roughness == .5


# -- refusals -----------------------------------------------------------------------------------------------------------
PICTURE = P.ImagePaint(np.full((2, 2, 3), 90, np.uint8))


@pytest.mark.parametrize("beside", [dict(color=P.RED), dict(color=PICTURE), dict(roughness=.5), dict(roughness=.1), dict(roughness=PICTURE), dict(metalness=1),
                                    dict(normal=PICTURE), dict(occlusion=PICTURE)])
def test_another_word_for_its_look_is_refused_by_name(beside):
    name, = beside
    said = refused(lambda: P.Sphere(clear="ruby", **beside))
    assert f"Sphere: {name}= beside clear=" in said
    if name in ("color", "roughness"):  # and what it says to write is right
        fix = re.search(r"clear=(P\.Clear\(.*?\))[.;]", said).group(1)
        assert P.Sphere(clear=eval(fix)).clear.ior == 1.77  # noqa: S307
    ball = P.Sphere(clear="ruby")
    if name != "color":
        with pytest.raises(DiagnosticError, match=f"{name}= beside clear="):
            ball.set(**beside)
    else:
        with pytest.raises(DiagnosticError, match="color= beside clear="):
            ball.set_color(P.RED)
    assert ball.clear == P.Clear("ruby")


def test_colours_by_value_lines_and_a_material_beside_it_are_refused():
    cube = CUBE, np.reshape(FACES, (-1, 3))
    for make, name in ((lambda: P.Mesh(*cube, clear="ice", color_by="height"), "color_by"), (lambda: P.Mesh(*cube, clear="ice", vertex_colors=[P.RED] * 8), "vertex_colors"),
                       (lambda: P.ParametricSurface(ball, **ROUND, clear="ice", lines=(3, 3)), "lines"), (lambda: P.ParametricSurface(ball, **ROUND, clear="ice", palette="viridis"), "palette"),
                       (lambda: P.Box(clear="ice", material=P.PaintedMaterial(P.RED)), "material"), (lambda: P.Dot3D(color=P.WHITE, clear="ice"), "color"),
                       (lambda: P.Extrusion(P.Square(), color=P.WHITE, clear="ice"), "color"), (lambda: P.Box(clear="ice").set(material=P.PaintedMaterial(P.RED)), "material"),
                       (lambda: setattr(P.Box(clear="ice"), "color_by", "height"), "color_by")):
        assert f"{name}= beside clear=" in refused(make)


@pytest.mark.parametrize("make, says", [
    (lambda: P.Clear("rubby"), r'\'rubby\': \'ruby\'\?.*"glass", "water", "ice", "frosted glass", "diamond", "ruby", "sapphire", "emerald", "amber", "whisky", and "air"'),
    (lambda: P.Sphere(clear="Glass"), "'glass'"), (lambda: P.Sphere(clear=P.RED), "doesn't say what"), (lambda: P.Sphere(clear=True), "clear=True"),
    (lambda: P.Clear(color=P.RED), "the word is tint="), (lambda: P.Clear("ruby", depth=2), r"the word is after="),
    (lambda: P.Clear(ior=.5), "from 1, air's, to 4"), (lambda: P.Clear(ior=5), "from 1, air's, to 4"), (lambda: P.Clear(after=0), "above 0"),
    (lambda: P.Clear(after=float("inf")), "above 0"), (lambda: P.Clear(roughness=1.5), "to 1"), (lambda: P.Clear("glass", after=1, thin=True), "no way inside"),
    (lambda: P.Clear(tint=PICTURE), "one colour"), (lambda: P.Clear(tint=[P.RED, P.BLUE]), "one colour"),
    (lambda: P.Clear(ior=P.ValueTracker(1.2).value), "one for the whole film"),
    (lambda: P.SolidOfRevolution(P.Line((1, 0, 0), (2, 1, 0)), angle=P.ValueTracker(1).value, clear="glass"), "angle as a number"),
])
def test_what_makes_no_sense_is_refused_by_name(make, says):
    assert re.search(says, refused(make))


def test_an_open_mesh_is_refused_with_its_edges_counted():
    said = refused(lambda: P.Cone(show_base=False, resolution=32, clear="glass"))
    assert "open at 32 edges, round 1 hole," in said and "thin=True" in said
    assert bodies(package(P.Cone(show_base=False, clear=P.Clear("glass", thin=True)))) == [(1.5, 0, True)]
    flat = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2), (0, 2, 1)]
    assert "no volume" in refused(lambda: P.Mesh(*flat, clear="glass"))


def test_a_mesh_with_small_holes_is_closed_with_what_lies_on_it():
    from palladion.three_d.shapes import sphere

    points, faces, normals = sphere(128)
    middle = points[faces].mean(1)
    faces = faces[np.linalg.norm(middle - (1, 0, 0), axis=1) > .04]  # the triangles round one point
    it = P.Mesh(points, faces, normals=normals, uvs=points[:, :2], clear="ruby")
    vertices = len(it.node.mesh[0]) // 3
    assert vertices > len(points) and len(it.node.uvs) == 2 * vertices and len(it.node.mesh[2]) == 3 * vertices
    it.set(clear=None).set_color(P.ImagePaint(np.zeros((2, 2, 3), np.uint8)))  # and may wear a picture afterwards
    assert package(it)


# -- later on -----------------------------------------------------------------------------------------------------------
def test_it_is_put_on_and_taken_off():
    ball = P.Sphere(color=P.ImagePaint(np.zeros((2, 2, 3), np.uint8)), roughness=.3, metalness=.2)
    ball.clear = "glass"
    assert ball.node.maps == () and not ball.node.children and ball.clear == P.Clear("glass") and ball.node.metalness == 0
    twin = ball.copy()
    ball.set(clear=None)
    assert ball.clear is None and (ball.roughness, ball.metalness) == (.3, .2) and twin.clear == P.Clear("glass")
    assert not bodies(package(ball)) and bodies(package(twin)) == [(1.5, 0, False)]
    new = P.Sphere(clear="ruby").set(clear=None)
    assert new.node.base_color == P.Sphere().node.base_color and new.roughness == .5
    stone = P.Sphere(material=P.PaintedMaterial(P.RED))
    stone.clear = "water"
    assert stone.material is None and bodies(package(stone)) == [(1.333, 0, False)]


def test_a_group_and_an_object_of_several_solids_take_it_together():
    group = P.Group(P.Sphere(), P.Arrow3D(), P.Square())
    group.set(clear="amber")
    assert group.clear == P.Clear("amber") and bodies(package(group)) == [(1.54, 0, False)] * 3
    group[0].set(clear="ice")
    assert group.clear is None and group[1].clear == P.Clear("amber")
    with pytest.raises(TypeError, match="no solid"):
        P.Group(P.Square()).clear = "ice"


def test_its_tint_its_roughness_and_its_opacity_are_animated():
    gem = P.Sphere(clear="ruby")
    scene = P.Scene()
    scene.add(gem)
    scene.play(gem.animate.set(clear="sapphire"))
    assert gem.clear == P.Clear("sapphire")
    scene.play(gem.animate.set(clear=P.Clear(gem.clear, roughness=.4)))
    gem.clear = P.Clear("ruby", roughness=.1)  # at its line
    assert gem.clear == P.Clear("ruby", roughness=.1)
    scene.play(gem.animate.set_opacity(.5))
    scene.play(P.FadeOut(gem))
    whole = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    found = tracks(whole)
    assert found.pop(fb.PropertyId.Opacity) and found.pop(fb.PropertyId.Visible, True)
    assert found == {fb.PropertyId.BaseColor: 3, fb.PropertyId.Roughness: 3} and bodies(whole) == [(1.77, 0, False)]


def test_what_holds_for_the_film_is_not_animated():
    gem, matte = P.Sphere(clear="glass"), P.Sphere()
    for change, says in ((lambda: gem.animate.set(clear="water"), "the ior.*doesn't animate yet"), (lambda: gem.animate.set(clear=P.Clear("glass", after=2)), "the after.*doesn't animate yet"),
                         (lambda: gem.animate.set(clear=P.Clear("glass", thin=True)), "the thin.*doesn't animate yet"),
                         (lambda: gem.animate.set(clear=None), "matte.*P.FadeTransform"), (lambda: matte.animate.set(clear="glass"), "clear.*P.FadeTransform")):
        with pytest.raises(FilmHolds, match=says):
            change()
    for change, name in ((lambda: gem.animate.set(roughness=.3), "roughness"), (lambda: gem.animate.set_color(P.RED), "color")):
        assert f"{name}= beside clear=" in refused(change)
    scene = P.Scene()
    scene.add(gem)
    scene.play(P.FadeTransform(gem, matte))  # as it says
    assert bodies(fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition())


def test_its_numbers_follow_values_and_the_rows_of_copies():
    dull = P.ValueTracker(.1)
    assert bodies(package(P.Sphere(clear=P.Clear("glass", roughness=dull.value))))
    rows = P.Rows(place=np.eye(3), tint=[P.RED, P.BLUE, P.GREEN], dull=[.1, .2, .3])
    assert bodies(package(P.Copies(lambda r: P.Sphere(clear=P.Clear("glass", tint=r.tint, roughness=r.dull)), rows))) == [(1.5, 0, False)]


def test_a_formulas_solid_is_drawn_on_and_a_rod_through_points_says_that_it_is_not():
    scene = P.Scene()
    scene.play(P.Create(P.ParametricSurface(ball, **ROUND, clear="water")))
    scene.play(P.Create(P.Curve3D(lambda t: (t, 0, 0), clear="glass")))
    assert scene.to_wire()
    scene = P.Scene()
    with pytest.raises(NotImplementedError, match="FadeIn"):
        scene.play(P.Create(P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 0)], clear="glass")))
        scene.to_wire()


def test_the_light_from_all_round_does_not_take_it_for_white():
    assert _metal(_Start(), P.Sphere(clear="glass").node) == 1 and _metal(_Start(), P.Sphere().node) == 0


# -- from a file --------------------------------------------------------------------------------------------------------
@pytest.fixture
def cup(tmp_path, monkeypatch):
    """A cube of half a metre in one material, which `ext` makes clear."""
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project-1", "project": "test"}))

    def make(transmission=None, volume=None, ior=None, faces=FACES, uvs=None, pictures=(), change=lambda m, material: None, **kw):
        m = Maker()
        ext = {f"KHR_materials_{k}": v for k, v in (("transmission", transmission), ("volume", volume), ("ior", ior)) if v is not None}
        for pixels in pictures:
            m.add("textures", source=m.add("images", bufferView=m.view(png(pixels)), mimeType="image/png"))
        glass = m.add("materials", name="glass", pbrMetallicRoughness={"baseColorFactor": [1, 1, 1, 1], "metallicFactor": 0, "roughnessFactor": 0}, extensions=ext)
        change(m, m.doc["materials"][glass])
        attributes = {"POSITION": m.rows(CUBE), **({} if uvs is None else {"TEXCOORD_0": m.rows(uvs)})}
        m.add("nodes", name="cup", mesh=m.add("meshes", primitives=[{"attributes": attributes, "indices": m.rows(faces, np.uint16), "material": glass}]), scale=[.5] * 3)
        (tmp_path / "cup.glb").write_bytes(m.glb())
        return P.Model("cup.glb", **kw)
    return make


def test_a_files_glass_comes_with_it(cup):
    model = cup({"transmissionFactor": 1}, {"thicknessFactor": .2, "attenuationColor": [.25, .5, 1], "attenuationDistance": 1 / 6}, {"ior": 1.77}, height=4)
    part = model["cup"]
    assert bodies(package(model)) == [(1.77, 0, False)] and part.roughness == 0 and part.material_name == "glass"
    # A cube of half a metre is a third thick in the mean: twice the way that the file's colour is said for.
    np.testing.assert_allclose(part.node.base_color, (.0625, .25, 1), rtol=1e-6)
    assert cup({"transmissionFactor": 1}, {"thicknessFactor": .2})["cup"].clear == P.Clear(ior=1.5)


def test_one_without_a_volume_is_a_thin_sheet_in_its_base_colour(cup):
    def green(m, material):
        material["pbrMetallicRoughness"].update(baseColorFactor=[.2, .8, .4, 1], roughnessFactor=.3)
    for volume in (None, {"thicknessFactor": 0}, {"attenuationColor": [0, 0, 0], "attenuationDistance": .1}):
        part = cup({"transmissionFactor": 1}, volume, change=green)["cup"]
        assert part.clear.thin and part.roughness == .3
        np.testing.assert_allclose(part.node.base_color, (.2, .8, .4), rtol=1e-6)


def test_what_a_clear_solid_has_not_is_said_and_the_file_still_comes(cup):
    grey = np.full((2, 2, 4), 255, np.uint8)
    grey[..., :3] = 188  # half the light
    with pytest.warns(ModelWarning, match=r"partly clear materials \(glass\), drawn as wholly clear"):
        assert cup({"transmissionFactor": .8})["cup"].clear is not None
    with pytest.warns(ModelWarning, match=r"slightly clear materials \(glass\), drawn as matte"):
        assert cup({"transmissionFactor": .3})["cup"].clear is None
    with pytest.warns(ModelWarning, match="slightly clear"):  # its image lets a quarter through
        assert cup({"transmissionFactor": 1, "transmissionTexture": {"index": 0}}, pictures=[grey // 3], uvs=CUBE[:, :2])["cup"].clear is None

    def painted(m, material):
        material["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
    with pytest.warns(ModelWarning, match=r"images and light of their own on clear materials \(glass\), whose mean colour and roughness"):
        part = cup({"transmissionFactor": 1}, change=painted, pictures=[grey], uvs=CUBE[:, :2])["cup"]
    np.testing.assert_allclose(part.node.base_color, [srgb_to_linear((188 / 255,) * 3)[0]] * 3, rtol=1e-6)
    assert part.node.maps == ()
    with pytest.warns(ModelWarning, match=r"open clear parts \(cup\), drawn as thin sheets"):
        assert cup({"transmissionFactor": 1}, {"thicknessFactor": .1}, faces=FACES[6:])["cup"].clear.thin


def test_light_goes_into_no_metal_and_a_volume_alone_is_not_seen(cup):
    def metal(m, material):
        material["pbrMetallicRoughness"]["metallicFactor"] = 1
    assert cup({"transmissionFactor": 1}, change=metal)["cup"].clear is None
    assert cup(None, {"thicknessFactor": 1})["cup"].clear is None
    assert cup({"transmissionFactor": 1}, without="transmission")["cup"].clear is None
    assert "attenuationDistance is 0" in refused(lambda: cup({"transmissionFactor": 1}, {"thicknessFactor": 1, "attenuationDistance": 0}), "MODEL_INVALID")


def test_a_model_is_made_clear_whole_or_by_its_material(cup):
    assert bodies(package(cup(clear="ruby"))) == [(1.77, 0, False)]
    model = cup()
    model.made_of("glass").set(clear=P.Clear("emerald", roughness=.2))
    assert model.clear == P.Clear("emerald", roughness=.2)
    model.set(clear=None)
    assert model.clear is None
    assert "the model's part 'cup': its mesh is open at 4 edges" in refused(lambda: cup(faces=FACES[6:], clear="ruby"))


def test_a_bent_group_leaves_what_is_clear_out_or_says_so():
    def wave(x, y, z):
        return x, y, z + .2 * X.sin(x)

    ball, pane = P.Sphere(clear="glass"), P.Box(2, .1, 2, clear=P.Clear("glass", thin=True))
    s = P.Scene()
    s.add(all_ := P.Group(ball, pane, P.Box()))
    all_.bent_by(wave, stiff=[ball])
    s.to_wire()  # it goes along, and a thin one bends
    s = P.Scene()
    s.add(other := P.Group(P.Sphere(clear="glass")))
    other.bent_by(wave)
    with pytest.raises(DiagnosticError, match="is a clear solid .* can't be bent yet"):
        s.to_wire()
