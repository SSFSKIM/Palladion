"""Light through a thin sheet: the words of a surface, and what the package says of it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.lighting import _mean_color, _Start
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import color, srgb_to_linear

from .gltf_maker import Maker


def picture(rgb=(200, 200, 200), alpha=255):
    return P.ImagePaint(np.full((4, 4, 4), (*rgb, alpha), np.uint8))


def test_a_number_and_the_surfaces_own_colour_unless_one_is_said():
    leaf = P.Sphere(color=P.GREEN, translucent=.6)
    assert (leaf.translucent, leaf.translucent_color) == (.6, None)
    assert leaf.node.translucency == .6 and leaf.node.own_through and leaf.node.translucent_color == (1, 1, 1)
    leaf.set(translucent_color=P.RED, translucent=.4)
    assert leaf.translucent == .4 and not leaf.node.own_through
    np.testing.assert_allclose(leaf.node.translucent_color, srgb_to_linear(color(P.RED)))
    np.testing.assert_allclose(leaf.translucent_color.to_rgb(), P.ManimColor(P.RED).to_rgb(), atol=1e-6)
    leaf.translucent_color = None
    assert leaf.translucent_color is None and leaf.node.own_through


def test_an_image_says_it_at_each_place():
    share, colour = picture((90, 90, 90)), picture((10, 200, 30))
    page = P.ParametricSurface(lambda u, v: (u, v, 0), color=P.WHITE, translucent=share, translucent_color=colour)
    kinds = {m.kind: m for m in page.node.maps}
    assert set(kinds) == {"translucency", "translucent_color"}
    assert (kinds["translucency"].paint.node.pixels[..., 3] == 90).all() and kinds["translucent_color"].paint.node.pixels is colour.pixels
    assert page.translucent is share and page.translucent_color is colour and page.node.translucency == 1 and not page.node.own_through
    page.set(translucent=.2, translucent_color=None)
    assert page.node.maps == () and page.translucent == .2 and not page.node.children


def test_everything_with_a_look_takes_the_words():
    points, faces = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    shade = P.SolidOfRevolution(P.Line((1, 0, 0), (2, 1, 0)), translucent=.5, translucent_color="#ffcc88")
    for it in (P.Mesh(points, faces, translucent=.5, translucent_color="#ffcc88"), P.Box(translucent=.5, translucent_color="#ffcc88"),
               P.Mesh.from_samples(24, np.zeros((2, 3, 3)) + points, faces, translucent=.5, translucent_color="#ffcc88"), *shade.submobjects):
        assert it.node.translucency == .5 and not it.node.own_through, it


def test_what_is_wrong_is_refused_by_name():
    with pytest.raises(DiagnosticError, match="translucent=1.5"):
        P.Sphere(translucent=1.5)
    material = P.PaintedMaterial("#c79db4")
    for word in ({"translucent": .5}, {"translucent_color": P.RED}):
        with pytest.raises(DiagnosticError, match=next(iter(word))):
            P.Sphere(material=material, **word)
    ball = P.Sphere(translucent=.5)
    ball.material = material
    assert ball.node.translucency == 0
    for it in (ball, P.Sphere(material=material)):  # nor stated, or it would be a sheet with a shader, which is refused
        assert not {"translucency", "translucent_color"} & it.node.stated_properties().keys()


def test_both_are_animated_and_written():
    lamp = P.Sphere(translucent=.2, translucent_color=P.RED)
    scene = P.Scene()
    scene.add(lamp)
    scene.play(lamp.animate.set(translucent=.8, translucent_color=P.BLUE))
    whole = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    assert {whole.Tracks(i).Property() for i in range(whole.TracksLength())} == {fb.PropertyId.Translucency, fb.PropertyId.TranslucentColor}
    held = next(n.Kind() for n in map(whole.Nodes, range(whole.NodesLength())) if n.KindType() == fb.NodeKind.Surface)
    surface = fb.Surface()
    surface.Init(held.Bytes, held.Pos)
    assert not surface.OwnThrough()
    with pytest.raises(NotImplementedError, match="translucent_color"):
        P.Sphere().animate.set(translucent_color=P.BLUE)
    with pytest.raises(NotImplementedError, match="translucent of"):
        lamp.animate.set(translucent=picture())


def test_how_widely_it_scatters_is_a_number_or_a_name():
    glass = P.Box(translucent=1, translucent_spread="stained glass")
    assert glass.translucent_spread == "stained glass" and (glass.node.translucent_straight, glass.node.translucent_roughness) == (1, 0)
    ways = []
    for v in (0, .25, .5, .75, 1):
        glass.translucent_spread = v
        ways.append((glass.node.translucent_straight, glass.node.translucent_roughness))
    assert ways[0] == (1, 0) and ways[-1] == (0, .8) and all(a[0] > b[0] and a[1] < b[1] for a, b in zip(ways, ways[1:]))
    copy = glass.copy()
    assert copy.translucent_spread == 1
    glass.set(translucent_spread=None)
    assert glass.translucent_spread is None and "translucent_straight" not in glass.node.stated_properties()
    points, faces = [(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)]
    for it in (P.Mesh(points, faces, translucent=.5, translucent_spread="leaf"), P.ParametricSurface(lambda u, v: (u, v, 0), translucent=.5, translucent_spread="leaf"),
               P.Mesh.from_samples(24, np.zeros((2, 3, 3)) + points, faces, translucent=.5, translucent_spread="leaf")):
        assert it.translucent_spread == "leaf" and 0 < it.node.translucent_straight < .5
    for wrong, says in ((1.5, "from 0, straight on"), ("wax paper", "tracing paper"), (picture(), "one number holds")):
        with pytest.raises(DiagnosticError, match=says):
            P.Sphere(translucent=.5, translucent_spread=wrong)
    with pytest.raises(DiagnosticError, match="without translucent="):
        P.Sphere(translucent_spread=.5)
    ball = P.Sphere(translucent=.5, translucent_spread=.5)
    ball.material = P.PaintedMaterial("#c79db4")
    assert ball.translucent_spread is None and "translucent_straight" not in ball.node.stated_properties()


def test_how_widely_it_scatters_is_animated():
    pane = P.Box(translucent=1, translucent_spread=0)
    scene = P.Scene()
    scene.add(pane)
    scene.play(pane.animate.set(translucent_spread="frosted glass"))
    whole = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    assert {whole.Tracks(i).Property() for i in range(whole.TracksLength())} == {fb.PropertyId.TranslucentStraight, fb.PropertyId.TranslucentRoughness}
    assert pane.translucent_spread == "frosted glass"


def test_a_files_thin_material_comes_with_it(tmp_path, monkeypatch):
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    m = Maker()
    leaf = m.add("materials", name="leaf", pbrMetallicRoughness={"baseColorFactor": [0, 1, 0, 1]}, extensions={
        "KHR_materials_diffuse_transmission": {"diffuseTransmissionFactor": .4, "diffuseTransmissionColorFactor": [.5, 1, 0]}})
    m.add("nodes", name="leaf", mesh=m.triangle(material=leaf))
    (tmp_path / "leaf.glb").write_bytes(m.glb())
    node = next(p.node for p in P.Model("leaf.glb").get_family() if p.node.KIND == fb.NodeKind.Surface)
    assert (node.translucency, tuple(node.translucent_color), node.own_through) == (.4, (.5, 1, 0), False)


def test_the_light_it_sends_on_goes_to_both_sides():
    def sent(**words):
        return np.array(_mean_color(_Start(), P.Sphere(color=P.WHITE, **words).node, {}))

    plain = sent()
    np.testing.assert_allclose(sent(translucent=.5), plain)
    np.testing.assert_allclose(sent(translucent=.5, translucent_color=P.BLACK), plain / 2)
