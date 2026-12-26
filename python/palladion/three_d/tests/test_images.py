"""Images on surfaces: where they lie, what each names, and what is refused."""

import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.core import meshes
from palladion.core.lighting import mean_light
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import shapes
from palladion.three_d.images import uncover

from .gltf_maker import png


def picture(w=4, h=2, a=255):
    p = np.arange(w * h * 4).reshape(h, w, 4).astype(np.uint8)
    p[..., 3] = a
    return p


def test_an_image_file_beside_the_script_is_a_solids_colour(tmp_path, monkeypatch):
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    (tmp_path / "earth.png").write_bytes(png(picture()))
    ball = P.Sphere(color=P.ImagePaint("earth.png"))
    (m,) = ball.node.maps
    assert m.kind == "color" and not m.alpha and ball.node.base_color == (1, 1, 1)
    assert (m.paint.node.pixels == picture()).all() and m.paint.node.parent is ball.node
    assert m.paint.node.wrap == (fb.Spread.Repeat, fb.Spread.Pad)  # closed round it, and not from pole to pole
    with pytest.raises(FileNotFoundError, match="moon.png"):
        P.ImagePaint("moon.png")
    (tmp_path / "text.png").write_text("no picture")
    with pytest.raises(ValueError, match="not a picture"):
        P.ImagePaint("text.png")


def test_roughness_is_read_from_the_green_and_metalness_from_the_blue():
    rough, metal = picture(), picture()[::-1]
    both = P.Box(roughness=P.ImagePaint(rough), metalness=P.ImagePaint(metal)).node
    (m,) = both.maps
    got = m.paint.node.pixels
    assert m.kind == "metal_rough" and (got[..., 1] == rough[..., 1]).all() and (got[..., 2] == metal[..., 2]).all()
    assert both.roughness == 1 and both.metalness == 1
    one = P.Box(roughness=P.ImagePaint(rough), metalness=.25).node
    assert (one.maps[0].paint.node.pixels[..., 2] == 255).all() and one.metalness == .25
    packed = P.ImagePaint(rough)
    assert P.Box(roughness=packed, metalness=packed).node.maps[0].paint.node.pixels is packed.pixels
    with pytest.raises(DiagnosticError, match="one size"):
        P.Box(roughness=P.ImagePaint(rough), metalness=P.ImagePaint(picture(3, 3)))
    with pytest.raises(DiagnosticError, match="one size"):
        P.Box(roughness=P.ImagePaint(rough), metalness=P.ImagePaint(metal, repeat=2))


def test_an_image_repeats_slides_and_turns_about_the_middle():
    node = P.Box(color=P.ImagePaint(picture(), repeat=(4, 2), offset=(.25, 0), angle=np.pi / 2)).node.maps[0].paint.node
    assert node.wrap == (fb.Spread.Repeat, fb.Spread.Repeat)
    assert np.allclose(node.scale[:2], (.25, .5)) and np.isclose(node.angle, np.pi / 2)
    c, s = 0, 1
    middle = np.array([[c, -s], [s, c]]) @ (np.array([2, 1]) * (.25, .5)) + node.translation[:2]  # two images along, one up
    assert np.allclose(middle, (.5, .5625))  # a quarter of its own width, which the turn points up
    t = P.ValueTracker(0)
    live = P.Box(color=P.ImagePaint(picture(), offset=(t.get_value(), 0))).node.maps[0].paint.node
    assert live.wrap[0] == fb.Spread.Repeat and not isinstance(live.translation[0], float)
    assert P.Box(color=P.ImagePaint(picture())).node.maps[0].paint.node.wrap == (fb.Spread.Pad, fb.Spread.Pad)
    assert P.Box(color=P.ImagePaint(picture(), spread="reflect")).node.maps[0].paint.node.wrap == (fb.Spread.Reflect,) * 2


def test_an_image_that_lets_light_through_and_one_colour_after_it():
    glass = P.Sphere(color=P.ImagePaint(picture(a=90)))
    assert glass.node.maps[0].alpha and glass.node.double_sided
    twin = glass.copy()
    assert twin.node.maps[0].paint.node is not glass.node.maps[0].paint.node
    assert twin.node.maps[0].paint.node.parent is twin.node
    glass.set_color(P.RED)
    assert glass.node.maps == () and twin.node.maps


def test_what_has_no_place_for_an_image_says_so():
    for make in (lambda i: P.Box(bevel=.1, color=i), lambda i: P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], color=i)):
        with pytest.raises(DiagnosticError, match="no place"):
            make(P.ImagePaint(picture()))
    for wrong in ({"repeat": 0}, {"repeat": (1, 2, 3)}, {"spread": "tile"}):
        with pytest.raises(ValueError):
            P.ImagePaint(picture(), **wrong)
    for flat in ({"width": 2}, {"at": P.UP}, {"across": P.Square()}, {"color": P.RED}):
        with pytest.raises(DiagnosticError, match="flat shape"):
            P.Sphere(color=P.ImagePaint(picture(), **flat))
    with pytest.raises(DiagnosticError, match="strength"):
        P.Sphere(occlusion=P.ImagePaint(picture(), strength=2))
    with pytest.raises(DiagnosticError, match="normal"):
        P.Sphere(normal=.5)


def places(shape):
    return shape[0], shape[1], shape[2], shape.uvs.reshape(-1, 2)


@pytest.mark.parametrize("shape", [shapes.sphere(24), shapes.box(), shapes.cylinder(24), shapes.cone(24), shapes.torus(24, 12, .3)])
def test_a_solids_image_is_upright_and_not_mirrored(shape):
    points, triangles, normals, uv = places(shape)
    p, q = points[triangles], uv[triangles]
    d1, d2 = q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]
    area = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
    assert (area >= -1e-12).all() and (area > 1e-9).mean() > .9  # as seen from outside, u to the right and v upwards
    assert uv.min() >= 0 and uv.max() <= 1
    if shape.closes[1]:  # inside its ring a torus goes down
        return
    steep = np.abs(normals[triangles][:, :, 2]).max(1) < .7
    up = (d1[:, :1] * (p[:, 2] - p[:, 0]) - d2[:, :1] * (p[:, 1] - p[:, 0]))[steep & (area > 1e-9)]
    assert (up[:, 2] >= -1e-9).all()


def test_tangents_follow_the_image_and_a_mirrored_half_has_its_own():
    # Two triangles over one edge, whose image is mirrored in it.
    points = np.array([(0, 0, 0), (0, 1, 0), (1, 0, 0), (-1, 0, 0)], float)
    triangles = np.array([(0, 2, 1), (0, 1, 3)], np.uint32)
    mesh = points.reshape(-1), triangles.reshape(-1), np.tile((0.0, 0, 1), 4)
    uv = np.array([(0, 0), (0, 1), (1, 0), (1, 0)], float).reshape(-1)
    p, corners, n, uvs, uvs2, t = meshes.with_tangents(mesh, (uv, None, None), 0)
    assert len(p) == 6 * 3 and uvs2 is None and len(n) == len(p)  # the edge's two ends stand twice
    p, t = p.reshape(-1, 3)[corners], t.reshape(-1, 4)[corners]
    assert np.allclose(t[:3], (1, 0, 0, 1)) and np.allclose(t[3:], (-1, 0, 0, -1))
    assert np.allclose(p.reshape(2, 3, 3), points[triangles])
    # A flat mesh, and one whose image is a point.
    p, corners, n, uvs, _, t = meshes.with_tangents((mesh[0], mesh[1], np.zeros(0)), (np.zeros(8), None, None), 0)
    t = t.reshape(-1, 4)
    assert not n.size and len(t) == 6 and np.allclose(np.linalg.norm(t[:, :3], axis=1), 1) and np.allclose(t[:, 2], 0)


def test_the_mean_light_of_an_image():
    p = np.zeros((1, 2, 4), np.uint8)
    p[0, 0], p[0, 1] = (255, 0, 0, 255), (0, 0, 255, 51)
    assert np.allclose(mean_light(p, False), (.5, 0, .5))
    assert np.allclose(mean_light(p, True), (.5, 0, .1))


def test_a_surface_that_wears_a_video_counts_as_grey_in_the_light_of_the_scene():
    from palladion.core import Footage, PaintUse
    from palladion.core import ImagePaint as Node
    from palladion.core.nodes import SurfaceMap

    def mean(kinds):
        ball = P.Sphere(color=P.WHITE)
        for kind in kinds:
            paint = Node(None, footage=(video := Footage(clip="gen/clip")))
            ball.node.add(paint.add(video))
            ball.node.maps += (SurfaceMap(kind, PaintUse(paint)),)
        from palladion.core.lighting import _mean_color, _metal, _Start

        return _mean_color(_Start(), ball.node, {}), _metal(_Start(), ball.node)

    assert np.allclose(mean(["color", "metal_rough"])[0], .18 * mean([])[0]) and mean(["metal_rough"])[1] == mean([])[1]


def test_a_scene_with_images_builds():
    class Shown(P.Scene):
        def construct(self):
            t = P.ValueTracker(0)
            wood = P.ImagePaint(picture(), repeat=3, offset=(t.get_value(), 0))
            self.add(P.Box(color=wood, roughness=wood, normal=P.ImagePaint(picture(), strength=.5), occlusion=wood))
            self.add(P.ParametricSurface(lambda u, v: (u, v, u * v), color=P.ImagePaint(picture()), normal=P.ImagePaint(picture())))
            self.add(P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)], uvs=[(0, 0), (1, 0), (0, 1)], color=wood))
            self.play(t.animate.set_value(1))

    wire = Shown().to_wire()
    assert wire


def shine_of(thing):
    return {m.kind: tuple(int(v) for v in m.paint.node.pixels[0, 0, :3]) for m in thing.node.maps}


def test_what_a_surface_is_made_of_is_said_and_read_afterwards_by_the_words_it_was_made_with():
    a, b = P.ImagePaint(np.full((4, 4, 3), 100, np.uint8)), P.ImagePaint(np.full((4, 4, 3), 50, np.uint8))
    ball = P.Sphere(roughness=.3)
    assert (ball.roughness, ball.metalness, ball.normal) == (.3, 0, None)
    ball.set(roughness=a)
    ball.metalness = b
    assert ball.roughness is a and ball.metalness is b and shine_of(ball) == {"metal_rough": (255, 100, 50)}
    twin = ball.copy()
    twin.roughness = .25
    assert twin.roughness == .25 and shine_of(twin) == {"metal_rough": (255, 255, 50)} and shine_of(ball) == {"metal_rough": (255, 100, 50)}
    twin.set(metalness=0, normal=a, occlusion=b).set_color(a)
    assert shine_of(twin) == {"color": (100,) * 3, "normal": (100,) * 3, "occlusion": (50,) * 3} and twin.normal is a
    twin.set(normal=None, occlusion=None).set_color(P.RED)
    assert not twin.node.maps and not twin.node.children  # and no image is left behind in the package
    both = P.Group(P.Sphere(), P.Box()).set_color(a)
    assert [shine_of(m) for m in both] == [{"color": (100,) * 3}] * 2
    flat = P.Square()
    P.Group(ball, flat).set_color(a)  # each wears it in its own way
    assert shine_of(ball)["color"] == (100,) * 3 and flat.get_fill_color() is not None and flat.node.fill_paint.node.pixels is a.pixels
    ball.set_fill(b)
    assert shine_of(ball)["color"] == (50,) * 3
    with pytest.raises(ValueError, match="strength"):
        P.Square(fill_color=P.ImagePaint(picture(), strength=.5))


def test_roughness_and_metalness_are_animated_as_numbers():
    ball, worn = P.Sphere(roughness=.2), P.Sphere(roughness=P.ImagePaint(picture()))
    scene = P.Scene()
    scene.add(ball)
    scene.play(ball.animate.set(roughness=.8, metalness=1))
    scene.play(ball.animate.set(roughness=0))
    whole = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    tracks = {t.Property(): t.ClipsLength() for t in map(whole.Tracks, range(whole.TracksLength()))}
    assert tracks == {fb.PropertyId.Roughness: 2, fb.PropertyId.Metalness: 1}
    for animated in (lambda: worn.animate.set(roughness=.5), lambda: ball.animate.set(roughness=P.ImagePaint(picture())),
                     lambda: ball.animate.set(normal=P.ImagePaint(picture())), lambda: ball.animate.set_color(P.ImagePaint(picture()))):
        with pytest.raises(NotImplementedError, match="image"):
            animated()


def test_how_much_white_gloss_a_surface_has_is_a_number_or_an_image():
    grey = np.stack([np.full((2, 3), v, np.uint8) for v in (10, 20, 30)], -1)
    plain, told, worn = P.Sphere(), P.Box(specular=.25), P.Sphere(specular=P.ImagePaint(grey), roughness=P.ImagePaint(picture()))
    assert (plain.specular, told.specular) == (1, .25) and "specular" not in plain.node.stated_properties()
    gloss = {m.kind: m for m in worn.node.maps}["specular"].paint.node.pixels
    assert (gloss[..., :3] == 255).all() and (gloss[..., 3] == 20).all() and worn.specular.pixels.shape == (2, 3, 4)
    alpha = P.ImagePaint(picture(a=90))
    assert P.Box(specular=alpha).node.maps[0].paint.node.pixels is alpha.pixels  # as glTF has it
    worn.specular = 0
    assert worn.specular == 0 and [m.kind for m in worn.node.maps] == ["metal_rough"]
    told.set(specular=4)
    for made in (P.Mesh([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]], specular=.5), P.ParametricSurface(lambda u, v: (u, v, 0), specular=.5),
                 P.Curve3D(lambda t: (t, 0, t), specular=.5), told.set(specular=.5)):
        assert made.specular == .5
    ball, scene = P.Sphere(), P.Scene()
    scene.add(ball)
    scene.play(ball.animate.set(specular=0))
    whole = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    assert [whole.Tracks(i).Property() for i in range(whole.TracksLength())] == [fb.PropertyId.Specular]


def test_an_image_stays_in_place_as_create_uncovers_the_surface():
    def sheet(**given):
        return P.ParametricSurface(lambda u, v: (u, v, 0), color=P.ImagePaint(picture(), **given), resolution=(4, 4))

    node = sheet(repeat=(2, 1), offset=(.5, 0)).node
    uncover(node, "it", .25, .75)
    paint = node.maps[0].paint.node  # from its own unit square to the shown half's
    for x in (0, 1):
        assert np.isclose(.25 + .5 * (paint.translation[0] + x * paint.scale[0]), (x + .5) / 2)
    scene = P.Scene()
    scene.play(P.Create(sheet()))
    assert scene.to_wire()
    turned = P.Scene()
    with pytest.raises(DiagnosticError, match="turned"):
        turned.play(P.Create(sheet(angle=1)))
        turned.to_wire()


@pytest.mark.parametrize("ending", ["tga", "tiff", "exr", "png"])
def test_a_file_of_a_kind_that_only_its_name_tells(tmp_path, monkeypatch, ending):
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    (tmp_path / "it.png").write_bytes(png(picture()))
    made = tmp_path / f"it2.{ending}"
    subprocess.run(["ffmpeg", "-v", "error", "-i", tmp_path / "it.png", made], check=True)
    assert P.ImagePaint(made.name).pixels.shape == (2, 4, 4)


def test_an_image_with_holes():
    leaf = picture()
    leaf[0, 0, 3] = 0
    fence = P.ParametricSurface(lambda u, v: (u, v, 0), color=P.ImagePaint(leaf, alpha_cutoff=.5), normal=P.ImagePaint(picture()))
    node = fence.node
    assert {m.kind for m in node.maps} == {"color", "cut", "normal"}
    color, cut = (next(m for m in node.maps if m.kind == k) for k in ("color", "cut"))
    assert node.cut == .5 and node.double_sided and not color.alpha and cut.paint.node is color.paint.node
    scene = P.Scene()
    scene.add(fence)
    assert scene.to_wire()
    fence.set_color(P.RED)  # its holes stay
    assert {m.kind for m in node.maps} == {"cut", "normal"} and node.cut == .5
    fence.set_color(P.ImagePaint(picture()))
    assert {m.kind for m in node.maps} == {"color", "normal"} and node.cut == 0
    # What is a hole gives no light to the mean.
    assert np.allclose(mean_light(leaf, False, .5), mean_light(leaf, True))
    for wrong in (0, 1.5):
        with pytest.raises(ValueError, match="over 0"):
            P.ImagePaint(leaf, alpha_cutoff=wrong)
    with pytest.raises(ValueError, match="cuts holes in a 3D surface"):
        P.Square(fill_color=P.ImagePaint(leaf, alpha_cutoff=.5))
    with pytest.raises(DiagnosticError, match="holes are cut"):
        P.Box(roughness=P.ImagePaint(leaf, alpha_cutoff=.5))


def test_what_lies_over_a_surface_is_said_by_numbers_colours_and_images():
    plain = P.Sphere()
    assert (plain.coat, plain.anisotropy, plain.sheen_roughness, tuple(plain.sheen)) == (0, 0, .3, (0, 0, 0))
    assert not {"coat", "anisotropy", "sheen"} & plain.node.stated_properties().keys()
    red = np.stack([np.full((2, 3), v, np.uint8) for v in (10, 20, 30)], -1)
    car = P.Sphere(coat=P.ImagePaint(red), coat_roughness=.1, coat_normal=P.ImagePaint(picture(), strength=.5))
    maps = {m.kind: m for m in car.node.maps}
    assert set(maps) == {"coat", "coat_normal"} and maps["coat_normal"].strength == .5
    assert (maps["coat"].paint.node.pixels[..., 0] == 10).all() and (maps["coat"].paint.node.pixels[..., 1] == 255).all()
    assert (car.node.coat, car.coat_roughness) == (1, .1)
    car.coat, car.coat_normal = .5, None
    assert car.coat == .5 and not car.node.maps
    cloth = P.Box(sheen="#ffffff", sheen_roughness=P.ImagePaint(red))
    (m,) = cloth.node.maps
    assert m.kind == "sheen" and (m.paint.node.pixels[..., :3] == 255).all() and (m.paint.node.pixels[..., 3] == 20).all()
    assert tuple(P.Box(sheen=.25).sheen) == (.25,) * 3 and tuple(cloth.sheen) == (1, 1, 1)
    metal = P.Cylinder(anisotropy=P.ImagePaint(picture()), anisotropy_turn=.5)
    assert [m.kind for m in metal.node.maps] == ["anisotropy"] and (metal.node.anisotropy, metal.anisotropy_turn) == (1, .5)
    with pytest.raises(DiagnosticError, match="drawn out"):
        P.Mesh([[0, 0, 0], [1, 0, 0], [0, 1, 0]], [[0, 1, 2]], anisotropy=.5)
    with pytest.raises(TypeError, match="varnish"):
        P.Sphere(varnish=1)


def test_a_gloss_drawn_out_has_its_mesh_with_tangents_and_what_lies_over_is_animated():
    scene, ball, bowl = P.Scene(), P.Sphere(), P.SolidOfRevolution(P.Polygon([0, 0, 0], [1, 0, 0], [1, 1, 0]), P.OUT, anisotropy=.5)
    scene.add(ball, bowl, P.Sphere())
    scene.play(ball.animate.set(coat=1, sheen="#ff0000"), run_time=1)
    wire = container.read(scene.to_wire())
    comp = fb.ScenePackage.GetRootAs(wire.ir).Composition()
    assert {comp.Tracks(i).Property() for i in range(comp.TracksLength())} == {fb.PropertyId.Coat, fb.PropertyId.Sheen}
    ways = [d.TangentsAsNumpy().reshape(-1, 4) for d in (fb.MeshData.GetRootAs(r) for _, r in wire.resources) if d.TangentsLength()]
    assert len(ways) == 1
    size = np.linalg.norm(ways[0][:, :3], axis=1)
    assert (np.isclose(size, 1) | (size == 0)).all() and (size > 0).any() and (size == 0).any()  # on the axis there is no way


def test_a_solid_of_several_parts_hands_its_words_on():
    bowl = P.SolidOfRevolution(P.Polygon([0, 0, 0], [1, 0, 0], [1, 1, 0]), P.OUT)
    bowl.anisotropy, bowl.roughness, bowl.coat = .8, .2, .5
    assert len(bowl) > 1 and all((part.node.anisotropy, part.node.roughness, part.node.coat) == (.8, .2, .5) for part in bowl)
    assert (bowl.anisotropy, bowl.coat) == (.8, .5)
