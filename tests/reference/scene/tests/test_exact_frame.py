"""pld-exact-frame on packages the SDK writes: what it draws agrees with a hand's sum, what it doesn't it names.

Run by ctest (pld_exact_frame_python); PLD_IR and PLD_EXACT_FRAME name the tools."""

import functools
import itertools
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile

import numpy as np
import pytest

from palladion import InWorld, Mobject, ParametricFunction, Scene, Square, Wait
from palladion.core import Camera, ColorBy, Density, Group, ImagePaint, Light, PaintUse, Path, SoftPicture, Surface, SurfaceLines
from palladion.core.nodes import SurfaceMap
from palladion.core.tables import Copies, Lines, Table
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import cos, sin
from palladion.ir import schema_fb as fb
from palladion.theme.colors import srgb_to_linear

SHEET = dict(positions=[(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], indices=[(0, 1, 2), (0, 2, 3)])


def camera():
    c = Camera(key="camera")
    c.translation = (0, 0, 3)
    c.exposure = math.log2(1 / 1.2)  # exposure 1
    return c


def sun(lux=2.0):
    s = Light(kind="directional", key="sun", angular_size=0.0, casts_shadows=True)
    s.color, s.illuminance = (1.0, 1.0, 1.0), lux
    return s


def sheet(key="sheet", **kw):
    s = Surface(**(SHEET | kw), key=key)
    s.base_color, s.roughness = (0.5, 0.5, 0.5), 1.0
    return s


def draw(tmp_path, *content, options=(), size=(8, 4), fill_light=0):
    scene = Scene(fps=60, background=(0.0, 0.0, 0.0), fill_light=fill_light)
    scene.camera.finish = None  # the light itself
    scene.add(*(c if not isinstance(c, (Surface, Light, Camera, Copies, Lines, Table)) else Mobject(c) for c in content))
    scene.timeline = Wait(1.0, key="length")
    wire, package, out = tmp_path / "a.wire", tmp_path / "a.pldn", tmp_path / "out"
    wire.write_bytes(scene.to_wire())
    subprocess.run([os.environ["PLD_IR"], "build", wire, "-o", package], check=True)
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--size", "%dx%d" % size, "--threads", "2", "--out", out,
                          "--surface", "matte", "--look", "none", "--primaries", "srgb", *options], capture_output=True, text=True)
    if run.returncode:
        return run, None, None
    return run, np.fromfile(out / "picture.f32", "f4").reshape(-1, size[0], 3), json.loads((out / "record.json").read_text())


def encoded(x):
    return 1.055 * x ** (1 / 2.4) - 0.055


def test_a_sheet_under_a_sun(tmp_path):
    _, picture, record = draw(tmp_path, sheet(), sun(), camera())
    assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4)
    assert record["left_out"] == {"gloss": 0} and record["pixels_above_tolerance"] == 0


def test_a_surface_that_is_hidden(tmp_path):
    # As if it weren't there, neither before the eye nor in the sun's way.
    lid = sheet("lid", positions=[(-9, -9, 1), (9, -9, 1), (9, 9, 1), (-9, 9, 1)])
    lid.base_color = (0.1, 0.1, 0.1)
    _, picture, record = draw(tmp_path, sheet(), lid, sun(), camera(), options=("--hide", "lid"))
    assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4) and record["hidden"] == "lid 1"
    run, picture, _ = draw(tmp_path, sheet(), sun(), camera(), options=("--hide", "lid"))
    assert picture is None and "--hide lid" in run.stderr


def test_a_formula_and_its_grid(tmp_path):
    def flat():
        s = Surface(lambda u, v: (u, v, 0 * u), u_range=(-9, 9), v_range=(-9, 9), samples=3, key="formula")
        s.base_color = (0.5, 0.5, 0.5)
        return s

    for options in ((), ("--grid",)):
        _, picture, record = draw(tmp_path, flat(), sun(), camera(), options=options)
        assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4)
        assert record["formula_surfaces"] == 1


def test_colour_by_a_coordinate(tmp_path):
    s = Surface(**SHEET, key="sheet", color_by=ColorBy("x", (((0.0, 0.0, 0.0), 0.0), ((1.0, 1.0, 1.0), 0.5), ((1.0, 1.0, 1.0), 1.0)), (-9.0, -8.0)))
    s.roughness = 1.0
    _, picture, _ = draw(tmp_path, s, sun(1.0), camera())
    assert np.allclose(picture, encoded(1 / math.pi), atol=1e-4)


WIDE = (32, 18)


def at_x(picture, x, half):
    """The pixels of the middle row whose middle lies nearest x, of a picture `half` units wide on each side."""
    w = picture.shape[1]
    return picture[picture.shape[0] // 2, int((x / half + 1) / 2 * w)]


def test_colour_by_a_scale(tmp_path):
    from palladion.core.scales import ColorScale
    red, blue, green = (1.0, 0.0, 0.0), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0)
    scale = ColorScale(((red, 0.0), (red, 0.5), (blue, 0.5), (blue, 1.0)), ratio=True, missing=green)
    scale.value = (0.1, 10.0)  # by ratio the middle is 1
    s = Surface(**SHEET, key="sheet", color_by=ColorBy("x", scale.stops))
    s.color_scale, s.roughness, s.base_color = scale, 1.0, (0.0, 0.0, 0.0)
    c = camera()
    c.vertical_fov = 2 * math.atan(0.5)  # 3 units high, and 5.33 wide
    _, picture, _ = draw(tmp_path, Mobject(Group(scale)), s, sun(), c, size=WIDE)
    lit = encoded(2 / math.pi)
    for x, want in {-1.0: green, 0.05: red, 0.9: red, 1.1: blue, 2.5: blue}.items():
        assert np.allclose(at_x(picture, x, 8 / 3), np.array(want) * lit, atol=1e-4), x


def test_a_mesh_by_samples(tmp_path, monkeypatch):
    # A small sheet that comes up a unit in half a second, slowly at both ends, and turns from black to white.
    import palladion as P
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    square, faces = np.array([(-.5, -.5, 0), (.5, -.5, 0), (.5, .5, 0), (-.5, .5, 0)]), [(0, 1, 2), (0, 2, 3)]

    def content(sliding):  # each time anew: a thing is in one scene
        sheet = P.Mesh.from_samples(2, dict(place=np.stack([square, square + (0, 0, 1)]), velocity=np.zeros((2, 4, 3)), foam=np.array([[0.0] * 4, [1.0] * 4])), faces,
                                    sliding=sliding, exact=True, color_by="foam", palette=["#000000", "#ffffff"], color_range=(0, 1), roughness=1.0)
        c = camera()
        c.vertical_fov = 2 * math.atan(1 / 3)  # a unit above and below the middle at the sheet's first height
        return sheet, sun(), c

    for sliding, frame in itertools.product((False, True), (0, 8, 59)):
        _, picture, _ = draw(tmp_path, *content(sliding), size=(36, 36), options=("--frame", str(frame)))
        w = min(frame / 30, 1)
        z = w if sliding else w * w * (3 - 2 * w)
        white = w ** 3  # so far along in OKLab from black to white
        assert np.allclose(picture[18, 18], encoded(white * 2 / math.pi) if frame else 0, atol=1e-3), (sliding, frame)
        if frame:
            light = np.where(picture <= 0.04045, picture / 12.92, ((picture + 0.055) / 1.055) ** 2.4)
            assert math.sqrt(light[:, :, 0].sum() / (white * 2 / math.pi)) == pytest.approx(18 * 3 / (3 - z), rel=2e-3), (sliding, frame)
    run, picture, _ = draw(tmp_path, *content(False), options=("--blobs", str(tmp_path / "elsewhere")))
    assert picture is None and "--blobs" in run.stderr


def test_a_formula_over_samples_in_time(tmp_path):
    # Samples a quarter of a frame apart. Each of four steps lies half way between two of them, and each has its own.
    from palladion.core.fields import Axis, SampledField
    from palladion.core.timing import FLICKS_PER_SECOND
    steep = SampledField(Axis(2, -9, 18), step=FLICKS_PER_SECOND // 240)
    steep.sampled("h")
    for h in (0, 0, 0, 2, 2):
        steep.sample({"h": np.full(2, float(h))})
    s = Surface(lambda u, v: (u, v, u * steep.column("h").at(u)), u_range=(-9, 9), v_range=(-9, 9), samples=3, key="formula")
    s.base_color, s.roughness = (0.5, 0.5, 0.5), 1.0
    _, picture, _ = draw(tmp_path, steep, s, sun(), camera(), options=("--shutter", "4", "--unchecked"))
    middle = picture[1:3, 3:5]  # farther out the steepest ends in the picture
    assert np.allclose(middle, encoded((1 + 1 + 1 / math.sqrt(2) + 1 / math.sqrt(5)) / 4 / math.pi), atol=2e-3), middle


def test_a_flip_book(tmp_path, monkeypatch):
    # Samples a tenth of a second apart, each with faces of its own: a small square that slides along x, a larger one along y, nothing.
    import palladion as P
    if not hasattr(P.Mesh, "flip_book"):
        pytest.skip("no samples with faces of their own in this schema")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    corners = np.array([(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0.0)])
    ways = [[(1.0, 0, 0)] * 4, [(0, 1.0, 0)] * 5, [(0.0, 0, 0)] * 4]

    def content():
        book = P.Mesh.flip_book(10, [(dict(place=corners * .3, velocity=np.array(ways[0])), [(0, 1, 2), (0, 2, 3)]),
                                     (dict(place=np.vstack([corners * .5, (0, 0, 0)]), velocity=np.array(ways[1])), [(4, 0, 1), (4, 1, 2), (4, 2, 3), (4, 3, 0)]),
                                     (dict(place=corners, velocity=np.array(ways[2])), [])], exact=True, color="#ffffff", roughness=1.0)
        c = camera()
        c.vertical_fov = 2 * math.atan(1 / 3)
        return book, sun(), c

    def where(frame, *options):
        _, picture, _ = draw(tmp_path, *content(), size=(40, 40), options=("--frame", str(frame), *options))
        light = np.where(picture <= 0.04045, picture / 12.92, ((picture + 0.055) / 1.055) ** 2.4)[:, :, 0] / (2 / math.pi)
        middle = (np.arange(40) + .5) / 20 - 1
        much = light.sum()
        return math.sqrt(much) / 20, *((light @ middle).sum() / max(much, 1e-9), -(middle @ light).sum() / max(much, 1e-9))

    # Between two samples the nearer, the earlier where both are as near, as far along its way as the time is from it.
    for frame, (side, x, y) in {0: (.6, 0, 0), 2: (.6, 2 / 60, 0), 3: (.6, .05, 0), 4: (1, 0, -2 / 60), 6: (1, 0, 0), 8: (1, 0, 2 / 60)}.items():
        assert where(frame) == pytest.approx((side, x, y), abs=2e-3), frame
    assert where(10)[0] < 1e-6 and where(40)[0] < 1e-6
    # One sample for all of a shutter, by its middle.
    assert where(2, "--shutter", "exact", "--unchecked") == pytest.approx((.6, 2.5 / 60, 0), abs=2e-3)
    assert where(3, "--shutter", "exact", "--unchecked") == pytest.approx((1, 0, -2.5 / 60), abs=2e-3)


def square(color=(1.0, 0.0, 0.0), opacity=1.0, key="square"):
    s = Square(side_length=2.0, key=key)
    s.set_fill(color, opacity=opacity)
    s.set_stroke(width=0)
    return s


def test_a_drawing_alone_by_all_the_light(tmp_path):
    # Without 3D no light is there, and the word changes nothing.
    pictures = [draw(tmp_path, square(), size=WIDE, options=o)[1] for o in ((), ("--light", "all"))]
    assert np.array_equal(*pictures)


def test_an_overlay(tmp_path):
    # In encoded values over the lit sheet, one square of 2 of the frame's 8 units: 4.5 of 18 pixels.
    behind = encoded(0.5 * 2 / math.pi)
    for shutter in ((), ("--shutter", "2")):
        _, picture, record = draw(tmp_path, sheet(), square(opacity=0.5), sun(), camera(), size=WIDE, options=shutter)
        assert np.allclose(picture[9, 16], [0.5 + 0.5 * behind, 0.5 * behind, 0.5 * behind], atol=1e-4)
        assert np.allclose(picture[0, 0], behind, atol=1e-4)
        edge = 0.5 * 0.25  # of the row that the square's rim crosses, a quarter
        assert np.allclose(picture[6, 16], [edge + (1 - edge) * behind, (1 - edge) * behind, (1 - edge) * behind], atol=1e-4)
        assert record["overlay"] and not record["left_out"].keys() - {"gloss"}
    _, picture, _ = draw(tmp_path, sheet(), square(), sun(), camera(), size=WIDE)
    assert np.allclose(picture[9, 16], [1, 0, 0], atol=1e-6)


def test_cards(tmp_path):
    # An unlit one and one of paper, a metre over the sheet, 2 metres of the 2 tan(fov / 2) * 2 that the camera sees there.
    for lit in (False, True):
        card = InWorld(square((0.8, 0.5, 0.3)), key="card")
        if lit:
            card.node.domain = fb.RadiometricDomain.SceneReferred
        card.translation = (0, 0, 1)
        _, picture, record = draw(tmp_path, sheet(), card, sun(), camera(), size=WIDE)
        color = np.array([0.8, 0.5, 0.3])
        paper = encoded(((color + 0.055) / 1.055) ** 2.4 * 2 / math.pi)
        assert np.allclose(picture[9, 16], paper if lit else color, atol=1e-4)
        assert record["cards"] == 1 and 0 < record["card_chords_pixels"] <= 0.00013
        # The sheet beside it, in no shadow.
        assert np.allclose(picture[9, 0], encoded(0.5 * 2 / math.pi), atol=1e-4)


def test_2d_that_changes_within_the_shutter(tmp_path):
    # A square that fades in over the frame. Over the view it mixes in encoded values at each instant, whose light is then
    # averaged; on a card it is laid as light, and the card's drawings stay as they were at the opening unless --unheld lets them move.
    from palladion.expr import maximum, time

    def fading(**kw):
        s = square(**kw)
        s.node.fill_opacity = 60 * time()
        return s

    def decoded(x):
        return ((x + 0.055) / 1.055) ** 2.4

    color, behind = np.array([1.0, 0.3, 0.6]), 0.5 * 2 / math.pi
    options = ("--shutter", "exact", "--instants", "32")
    shares = (np.arange(32) + 0.5)[:, None] / 32
    _, picture, _ = draw(tmp_path, sheet(), fading(color=color), sun(), camera(), size=WIDE, options=options)
    want = encoded(np.mean(decoded(shares * color + (1 - shares) * encoded(behind)), axis=0))
    assert np.allclose(picture[9, 16], want, atol=1e-3)
    card = lambda: InWorld(fading(color=color), key="card")
    _, picture, _ = draw(tmp_path, sheet(), card(), sun(), camera(), size=WIDE, options=(*options, "--unheld"))
    assert np.allclose(picture[9, 16], encoded(0.5 * decoded(color) + 0.5 * behind), atol=2e-3)
    _, picture, _ = draw(tmp_path, sheet(), card(), sun(), camera(), size=WIDE, options=options)
    assert np.allclose(picture[9, 16], encoded(behind), atol=1e-4)
    # One that is gone before the frame ends is there to its end while it is held.
    gone = square(color=color)
    gone.node.fill_opacity = maximum(1 - 120 * time(), 0)
    _, picture, _ = draw(tmp_path, sheet(), InWorld(gone, key="card"), sun(), camera(), size=WIDE, options=options)
    assert np.allclose(picture[9, 16], color, atol=1e-4)


def pictured(pixels, key="image", **kw):
    return ImagePaint(np.array(pixels, np.uint8), key=key, **kw)


def test_an_image_on_a_surface(tmp_path):
    # Its left half red and its right half green at half their alpha, not smoothed, over the 18 metres of the sheet.
    image = pictured([[[255, 0, 0, 255], [0, 255, 0, 128]]], pixelated=True)
    s = Surface(None, image, **SHEET, uvs=[(0, 0), (1, 0), (1, 1), (0, 1)], key="sheet")
    s.maps = (SurfaceMap("color", PaintUse(image), alpha=True),)
    s.base_color, s.roughness = (0.5, 0.5, 0.5), 1.0
    _, picture, _ = draw(tmp_path, s, sun(), camera(), size=WIDE)
    lit = 0.5 * 2 / math.pi
    assert np.allclose(picture[:, :16], [encoded(lit), 0, 0], atol=1e-4)
    # What lets half through shows the black behind it, tone-mapped by its weight.
    assert np.allclose(picture[:, 16:], [0, encoded(lit * 128 / 255), 0], atol=1e-4)


def test_an_image_on_a_formula(tmp_path):
    for options in ((), ("--grid",)):
        image = pictured([[[255, 0, 0, 255], [0, 255, 0, 255]]], pixelated=True)
        s = Surface(lambda u, v: (u, v, 0 * u), image, u_range=(-9, 9), v_range=(-9, 9), samples=3, key="formula")
        s.maps = (SurfaceMap("color", PaintUse(image)),)
        s.base_color = (0.5, 0.5, 0.5)
        _, picture, _ = draw(tmp_path, s, sun(), camera(), size=WIDE, options=options)
        assert np.allclose(picture[:, :16], [encoded(1 / math.pi), 0, 0], atol=1e-4)
        assert np.allclose(picture[:, 16:], [0, encoded(1 / math.pi), 0], atol=1e-4)


def test_what_is_left_out_is_named(tmp_path):
    for kind, content in (("overlay", lambda: square()), ("card", lambda: InWorld(square(), key="card"))):
        _, picture, record = draw(tmp_path, sheet(), content(), sun(), camera(), size=WIDE, options=("--leave-out", kind))
        assert picture is not None and record["left_out"][kind] == 1 and record["cards"] == 0 and not record["overlay"]


def test_what_is_not_drawn_is_refused_by_name(tmp_path):
    source, shows = square(key="source"), square()
    source.set_stroke(width=0.1).node.group_part = fb.Part.Source
    wide = SoftPicture(source.node)
    wide.blur_sigma, wide.scale = (0.0, 0.0), (2.0, 1.0, 1.0)
    shows.node.fill_paint = PaintUse(wide)  # sharp, and its strokes stretched
    run, picture, _ = draw(tmp_path, sheet(), source, Mobject(wide), shows, sun(), camera(), size=WIDE)
    assert run.returncode == 3 and "overlay: " in run.stderr and picture is None


def test_an_image_in_an_overlay(tmp_path):
    # Laid from 0 to 1 of the frame's units, whose colours change at 0.5: a pixel and an eighth right of the middle.
    image = pictured([[[255, 0, 0, 255], [0, 255, 0, 255]]], pixelated=True)
    painted = square()
    painted.node.fill_paint = PaintUse(image)
    _, picture, _ = draw(tmp_path, sheet(), painted, Mobject(image), sun(), camera(), size=WIDE)
    assert np.allclose(picture[8, 16], [1, 0, 0], atol=1e-6) and np.allclose(picture[8, 17], [0.125, 0.875, 0], atol=1e-6)


def test_a_view_with_3d(tmp_path):
    """What the scene's camera sees, half as large in the middle and turned: the frame itself, drawn so large, turned."""
    from palladion.core.footage import Footage, View

    def solids():
        near = sheet("near", positions=[(-1, -.5, .8), (1.3, -.5, .8), (1, .6, 1.1), (-.7, .4, .8)])
        slanted = sun()
        slanted.rotation = (.2, .1, 0., math.sqrt(.95))
        return sheet(), near, slanted, camera()

    alone = tmp_path / "alone"
    alone.mkdir()
    _, frame, _ = draw(alone, *solids(), size=WIDE)
    assert np.ptp(frame) > .3
    for turns in (0, 1):
        view, shows = Footage(view=View()), Square(side_length=1, stroke_width=0)
        shows.set_fill("#ffffff", opacity=1).stretch_to_fit_width(64 / 9).stretch_to_fit_height(4)
        image = ImagePaint(None, footage=view)
        shows.node.fill_paint = PaintUse(image, None, "box")
        shows.node.angle = turns * math.pi / 2
        run, picture, record = draw(tmp_path, *solids(), Mobject(view), Mobject(image), shows, size=(64, 36))
        assert run.returncode == 0, run.stderr
        wanted = np.rot90(frame, turns)
        h, w = wanted.shape[:2]
        got = picture[18 - h // 2:18 + h // 2, 32 - w // 2:32 + w // 2]
        assert np.abs(got - wanted).max() < 1 / 255 and record["pixels_above_tolerance"] < 10


def test_a_view_with_3d_in_a_view(tmp_path):
    """The scene half as large in the middle, and in that, half as large again, a view of one of its sheets alone."""
    from palladion.core.footage import Footage, View

    def scene():
        near, lamp = sheet("near", positions=[(-1, -.5, .8), (1.3, -.5, .8), (1, .6, 1.1), (-.7, .4, .8)]), sun()
        lamp.rotation = (.2, .1, 0., math.sqrt(.95))
        return near, lamp, camera()

    alone = tmp_path / "alone"
    alone.mkdir()
    _, frame, _ = draw(alone, *scene(), size=(16, 9))
    near, lamp, eye = scene()
    content = [sheet(), near, lamp, eye]
    for view, up in ((View(only=(near,), lamps=True), 2 / 9), (View(), 0)):
        seen, shows = Footage(view=view), Square(side_length=1, stroke_width=0)
        image = ImagePaint(None, footage=seen)
        shows.set_fill("#ffffff", opacity=1).stretch_to_fit_width(64 / 9).stretch_to_fit_height(4).shift((0, up, 0))
        shows.node.fill_paint = PaintUse(image, None, "box")
        content += [Mobject(seen), Mobject(image), shows]
    run, picture, _ = draw(tmp_path, *content, size=(64, 36))
    assert run.returncode == 0, run.stderr
    assert np.ptp(frame) > .3 and np.abs(picture[13:22, 24:40] - frame).max() < 1 / 255


def test_a_set_beside_the_scene(tmp_path):
    """Neither has anything of the other: no sky of the one keeps an automatic fill from having its own light in the other."""
    from palladion import Stage
    from palladion.core.footage import Footage, View

    def sky():
        out = Light(kind="environment", key="sky", casts_shadows=True)
        out.color, out.illuminance = (1.0, 1.0, 1.0), 3.0
        return out

    far = np.array([.70, 1.036, 1.53]) / np.pi / 8  # for each lux of the sun
    options = ("--surface", "matte")
    beside = Stage(Mobject(sheet("other")), Mobject(sky()), background="#204060")
    _, picture, _ = draw(tmp_path, sheet(), sun(), Light(kind="fill", key="fill"), camera(), beside, options=options)
    assert np.allclose(picture, encoded(.5 * 2.0 * (1 / np.pi + far)), atol=6e-3)
    beside = Stage(Mobject(sheet("other")), Mobject(sun(1.0)), Mobject(Light(kind="fill", key="fill")), background="#204060")
    view, shows = Footage(view=View(only=(beside.node,))), Square(side_length=1, stroke_width=0)
    shows.set_fill("#ffffff", opacity=1).stretch_to_fit_width(128 / 9).stretch_to_fit_height(8)
    image = ImagePaint(None, footage=view)
    shows.node.fill_paint = PaintUse(image, None, "box")
    run, picture, _ = draw(tmp_path, sheet(), sky(), camera(), beside, Mobject(view), Mobject(image), shows, options=options, size=WIDE)
    assert run.returncode == 0, run.stderr
    assert np.allclose(picture, encoded(.5 * (1 / np.pi + far)), atol=6e-3)


@pytest.mark.skipif(shutil.which("ffmpeg") is None, reason="a video is read by ffmpeg")
def test_footage_on_a_surface(tmp_path, monkeypatch):
    """A file of one colour, worn by a floor that shows it as it is."""
    from palladion import Box, VideoPaint, files

    monkeypatch.setattr(files, "beside", lambda site: tmp_path / "home" / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    made = tmp_path / "home" / "one.mkv"
    made.parent.mkdir()
    (made.parent / "palladion.json").write_text('{"format": "palladion.project/1", "project": "p"}\n')
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "color=c=0x4080c0:s=64x64:r=2:d=1,format=gbrp", "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,setparams=colorspace=bt709:color_primaries=bt709:color_trc=bt709:range=tv", "-c:v", "ffv1", made], check=True)
    floor = Box(18, 18, .2, color=VideoPaint(str(made))).shift((0, 0, -.1))
    run, picture, _ = draw(tmp_path, floor, sun(), camera(), options=("--surface", "matte"))
    assert run.returncode == 0, run.stderr
    wanted = np.array(srgb_to_linear((0x40 / 255, 0x80 / 255, 0xc0 / 255))) * 2 / np.pi
    assert np.allclose(picture, encoded(wanted), atol=8e-3), picture[2, 4]


def test_footage_that_is_cut_out(tmp_path, monkeypatch):
    """A file with an alpha, its own or another file's brightness, before a black ground: worn by a floor and laid on the screen."""
    from palladion import Box, VideoMobject, VideoPaint, files

    monkeypatch.setattr(files, "beside", lambda site: tmp_path / "home" / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    home = tmp_path / "home"
    home.mkdir()
    (home / "palladion.json").write_text('{"format": "palladion.project/1", "project": "p"}\n')
    def made(name, source, *codec):
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", source, *codec, home / name], check=True)
        return str(home / name)
    # The left half of every picture is there by 128 of 255, the right half whole.
    own = made("own.mkv", "color=c=0x4080c0:s=64x64:r=2:d=2,format=gbrap,geq=r=64:g=128:b=192:a='if(lt(X,32),128,255)'", "-c:v", "ffv1")
    matte = made("matte.mkv", "color=c=black:s=64x64:r=5:d=2,format=gray,geq=lum='if(lt(X,32),128,255)'", "-c:v", "ffv1")
    whole = made("whole.mkv", "color=c=0x4080c0:s=64x64:r=2:d=2,format=gbrp", "-c:v", "ffv1")
    multiplied = made("multiplied.mkv", "color=c=black:s=64x64:r=2:d=2,format=gbrp,geq=r='if(lt(X,32),32,64)':g='if(lt(X,32),64,128)':b='if(lt(X,32),96,192)'", "-c:v", "ffv1")
    light, share = np.array(srgb_to_linear((0x40 / 255, 0x80 / 255, 0xc0 / 255))) * 2 / np.pi, 128 / 255
    for name, options in ((own, {}), (whole, {"matte": matte}), (multiplied, {"matte": matte, "premultiplied": True})):
        floor = Box(18, 18, .2, color=VideoPaint(name, **options)).shift((0, 0, -.1))
        run, picture, _ = draw(tmp_path, floor, sun(), camera(), options=("--surface", "matte"))
        assert run.returncode == 0, run.stderr
        shown = [picture[2, 1], picture[2, 6]]
        assert np.allclose(sorted(shown, key=sum), [encoded(light * (1 - (1 - share) ** 2)), encoded(light)], atol=8e-3), (name, shown)  # through its top its bottom shows
        run, picture, _ = draw(tmp_path, VideoMobject(name, width=8, **options), size=WIDE)
        assert run.returncode == 0, run.stderr
        assert np.allclose(picture[9, 11], np.array([64, 128, 192]) / 255 * share, atol=5e-3) and np.allclose(picture[9, 21], np.array([64, 128, 192]) / 255, atol=5e-3), (name, picture[9, 11], picture[9, 21])


def test_a_frame_without_3d(tmp_path):
    for options in ((), ("--shutter", "exact", "--instants", "2")):
        _, picture, record = draw(tmp_path, square(opacity=0.5), size=WIDE, options=options)
        assert np.allclose(picture[9, 16], [0.5, 0, 0], atol=1e-6) and np.allclose(picture[6, 16], [0.125, 0, 0], atol=1e-6)
        assert record["flat"] and record["left_out"] == {"gloss": 0}
    run, _, _ = draw(tmp_path, square(), size=WIDE, options=("--leave-out", "overlay"))
    assert run.returncode == 3


def test_a_lid_under_a_sky(tmp_path):
    def room(casts):
        sky = Light(kind="environment", key="sky", casts_shadows=casts)
        sky.color, sky.illuminance = (1.0, 1.0, 1.0), 0.4
        lid = Surface(positions=[(x, y, 5) for x, y, _ in SHEET["positions"]], indices=SHEET["indices"], key="lid")
        lid.base_color, lid.specular = (0.0, 0.0, 0.0), 0.0
        floor = sheet()
        floor.base_color, floor.metalness, floor.roughness = (1.0, 1.0, 1.0), 1.0, 0.0
        return draw(tmp_path, floor, lid, sky, camera(), options=("--surface", "defined"))

    _, picture, _ = room(False)  # everywhere, while nothing else comes from all round
    assert np.allclose(picture, encoded(0.4), atol=4e-3)
    _, picture, record = room(True)  # a black lid keeps all of it off, and what comes in from the sides brings next to nothing
    assert picture.max() < encoded(0.01) and record["fill_rule"] == "measured-3" and "sky_sent_on" not in record


def test_a_window_far_away(tmp_path):
    # Its lux on the sheet that faces it, as a sun's; and under a plate's edge, which the camera stands below, what of its width
    # is past that edge, or of its height where the edge runs the other way.
    wide, high = .3, .9
    def window():
        s = Light(kind="directional", key="window", angular_size=(wide, high), casts_shadows=True)
        s.color, s.illuminance = (1.0, 1.0, 1.0), 2.0
        return s

    _, picture, _ = draw(tmp_path, sheet(), window(), camera())
    assert np.allclose(picture, encoded(1 / math.pi), atol=2e-3)
    for corners, across in (([(0, -9, .5), (9, -9, .5), (9, 9, .5), (0, 9, .5)], wide), ([(-9, -9, .5), (9, -9, .5), (9, 0, .5), (-9, 0, .5)], high)):
        c = camera()
        c.translation, c.vertical_fov = (0, 0, .25), 2 * math.atan(1)  # a pixel in 8 is .0625 of the sheet
        plate = sheet("plate", positions=corners)
        _, picture, _ = draw(tmp_path, sheet(), plate, window(), c, size=(8, 8), options=("--tolerance", ".1"))
        row = picture[4, :, 0] if across == wide else picture[:, 4, 0]
        ends = np.tan(np.array([wide, high]) / 2)[:: 1 if across == wide else -1]
        x, y = np.meshgrid(*[(np.arange(400) + .5) / 200 * e - e for e in ends])  # places on it as if it stood a metre off
        much = 1 / (1 + x * x + y * y) ** 2
        want = np.array([np.mean([much[x < (1 - (k + part) / 4) * .25 / .5].sum() for part in (np.arange(16) + .5) / 16]) / much.sum() for k in range(8)]) / math.pi
        assert np.allclose(row, np.where(want > .0031308, encoded(np.maximum(want, 1e-9)), 12.92 * want), atol=.02), (across, row)


def test_the_daylight_of_an_automatic_fill(tmp_path):
    # In the open an even surface has it whole beside its sun: an eighth of what that gives, from all round, in a sky's colour.
    far = 2.0 / np.pi / 8 * np.array([.70, 1.036, 1.53])
    for options in ((), ("--light", "all")):
        _, picture, _ = draw(tmp_path, sheet(), sun(), Light(kind="fill", key="fill"), camera(), options=("--surface", "matte", *options))
        assert np.allclose(picture, encoded(.5 * (2.0 / np.pi + far)), atol=6e-3)
    # What each brings by itself.
    for left, gives in (("lamps", far), ("sent,fill", 2.0 / np.pi), ("lamps,sent,fill", 0.0)):
        _, picture, record = draw(tmp_path, sheet(), sun(), Light(kind="fill", key="fill"), camera(), options=("--surface", "matte", "--without", left))
        assert np.allclose(picture, np.maximum(encoded(.5 * gives), 0), atol=6e-3) and set(record["without"].split(",")) == set(left.split(","))
    run, picture, _ = draw(tmp_path, sheet(), sun(), camera(), options=("--without", "lamp:moon"))
    assert picture is None and "the scene's lamps are" in run.stderr
    stated = Light(kind="fill", key="fill", color=(1.0, 1.0, 1.0))
    stated.illuminance = .3
    _, picture, _ = draw(tmp_path, sheet(), sun(), stated, camera(), options=("--surface", "matte"))
    assert np.allclose(picture, encoded(.5 * (2.0 / np.pi + .3)), atol=4e-3)


def test_a_picture_as_the_sky(tmp_path):
    # Bright below, where the camera looks, and behind a floor that is lit by the rest of it.
    picture = np.zeros((8, 16, 3), np.float16)
    picture[:4], picture[5:] = (.5, .25, .125), (.25, .5, 1)

    def scene(*content, options=(), picture=picture, **kw):
        sky = Light(kind="environment", key="sky", picture=picture, **kw)
        sky.color, sky.illuminance = (1.0, 1.0, .5), 0.8
        return draw(tmp_path, *content, sky, camera(), options=options, size=(2, 2))

    run, seen, _ = scene()
    assert run.returncode == 0, run.stderr
    assert np.allclose(seen, encoded(np.array([.2, .4, .4])), atol=2e-3)
    _, seen, _ = scene(unseen=True)
    assert seen is None or not seen.any()  # with nothing in it, it is a flat frame

    def floor():
        s = sheet()
        s.base_color = (1.0, 1.0, 1.0)
        return s

    _, lit, _ = scene(floor(), options=("--tolerance", "0.4"))
    # Down to the equator the upper half is even; the row on it goes over into the dark below it, half a row's height each way.
    edge = [min(1, max(0, .5 + a * 8 / np.pi)) for a in (np.arange(4000) + .5) / 4000 * np.pi / 2]
    share = np.mean([e * np.sin(2 * a) for e, a in zip(edge, (np.arange(4000) + .5) / 4000 * np.pi / 2, strict=True)]) * np.pi / 2
    assert np.allclose(lit, encoded(np.array([.4, .2, .05]) * share), atol=4e-3)
    # Of twice as many rows the upper one's middles lie .098 from straight up, within the cap.
    fine = np.repeat(np.repeat(picture, 2, axis=0), 2, axis=1)
    lit, dim = (scene(floor(), picture=fine, caps=caps, options=("--tolerance", "0.4"))[1] for caps in ((), [((0, 0, 1), .17, 0.0)]))
    assert (dim < lit).all()


def test_what_a_surface_mirrors(tmp_path):
    def floor():
        s = sheet("floor")
        s.base_color, s.metalness, s.roughness = (1.0, 1.0, 1.0), 1.0, 0.0
        return s

    def ceiling():
        s = Surface(positions=[(x, y, 5) for x, y, _ in SHEET["positions"]], indices=SHEET["indices"], key="ceiling")  # its back to the camera
        s.base_color, s.emission = (0.0, 0.0, 0.0), (0.25, 0.25, 0.25)
        return s

    # What shines sends light on, as the package measured it; along its own way a mirror finds the thing itself.
    for rule, light in ((), None), (("--mirror", "sky"), None), (("--mirror", "neighbours"), 0.25):
        _, picture, record = draw(tmp_path, floor(), ceiling(), sun(), camera(), options=(*rule, "--surface", "defined"))
        if light is None:
            assert encoded(0.15) < np.mean(picture) < encoded(0.26) and record["mirror"] == "sky" and record["mirror_steps"] == 0
            continue
        assert np.allclose(picture, encoded(light), atol=0.01)  # the ceiling's own gloss sends a little on of the light that is measured there
        assert record["mirror"] == (rule[1] if rule else "sky") and record["mirror_steps"] == (light > 0)
    run, _, _ = draw(tmp_path, floor(), sun(), camera(), options=("--mirror-steps", "2"))
    assert run.returncode == 2
    _, _, record = draw(tmp_path, floor(), sun(), camera(), options=("--mirror", "neighbours", "--mirror-steps", "3"))
    assert record["mirror_steps"] == 3
    run, _, _ = draw(tmp_path, floor(), InWorld(square(), key="card"), sun(), camera(), options=("--mirror", "neighbours"))
    assert run.returncode == 3 and "mirrored-card" in run.stderr
    behind = InWorld(square(), key="card")
    behind.translation = (0, 0, 9)
    run, _, _ = draw(tmp_path, floor(), behind, sun(), camera(), options=("--mirror", "neighbours"))
    assert run.returncode == 3 and "mirrored-card" in run.stderr


def test_all_the_light(tmp_path):
    # Between a grey floor and a glowing grey ceiling 5 metres above it, wide enough to have no sides to speak of, the floor
    # sends (0.5 e) / (1 - 0.25); the fill that is stated counts for nothing, and is named.
    def ceiling():
        s = Surface(positions=[(300 * x, 300 * y, 5) for x, y, _ in SHEET["positions"]], indices=SHEET["indices"], key="ceiling")
        s.base_color, s.emission = (0.5, 0.5, 0.5), (0.25, 0.25, 0.25)
        return s

    def content():
        fill = Light(kind="fill", key="fill")
        fill.color, fill.illuminance = (1.0, 1.0, 1.0), 3.0
        return sheet(positions=[(300 * x, 300 * y, 0) for x, y, _ in SHEET["positions"]]), ceiling(), fill, camera()

    # Of light that surfaces sent on the author wants so much, as the caller says or as the strength of an automatic fill; the glow
    # that comes straight stays. A package that says nothing of it is refused.
    whole, once = 0.5 * 0.25 / 0.75, 0.5 * 0.25
    for k in (0, 0.5):
        _, picture, record = draw(tmp_path, *content(), options=("--light", "all", "--tolerance", "0.5", "--fill-light", str(k)))
        assert np.allclose(picture, encoded(once + k * (whole - once)), atol=0.012) and (record["fill_light"], record["fill_light_said_by"]) == (k, "the caller")
    by_itself = Light(kind="fill", key="fill")
    by_itself.illuminance = 0.5
    _, picture, record = draw(tmp_path, content()[0], ceiling(), by_itself, camera(), options=("--light", "all", "--tolerance", "0.5"))
    assert np.allclose(picture, encoded(once + 0.5 * (whole - once)), atol=0.012) and (record["fill_light"], record["fill_light_said_by"]) == (0.5, "the package")
    run, _, _ = draw(tmp_path, *content(), options=("--light", "all"), fill_light=None)
    assert run.returncode == 3 and "--fill-light" in run.stderr
    said = ("--light", "all", "--fill-light", "1")
    _, picture, record = draw(tmp_path, *content(), options=(*said, "--tolerance", "0.5"))
    assert np.allclose(picture, encoded(whole), atol=0.012)
    _, dark, _ = draw(tmp_path, *content(), options=(*said, "--without", "glow"))
    assert np.allclose(dark, 0, atol=1e-6)
    assert record["light"] == record["mirror"] == "all" and record["stated_fills_left_out"] == 1 and "fill_reach" not in record
    _, _, record = draw(tmp_path, *content())
    assert record["light"] == "page"
    run, _, _ = draw(tmp_path, *content(), options=("--light", "all", "--mirror", "neighbours"))
    assert run.returncode == 2
    run, _, _ = draw(tmp_path, *content(), InWorld(square(), key="card"), options=said)
    assert run.returncode == 3 and "mirrored-card" in run.stderr
    _, _, record = draw(tmp_path, *content(), InWorld(square(), key="card"), options=(*said, "--cards-mirror", "--unchecked"))
    assert record["cards"] == 1 and record["cards_mirror"]


def test_a_lamp_that_is_a_ball(tmp_path):
    # A metre above the sheet, turned down and held to a cone, in a shade that is a group of its own: that shade takes a sun's
    # light and none of the lamp's. Its size and its glow come through the group's transform.
    def lamp(**kw):
        shade = sheet("shade")
        shade.translation, shade.emission = (0, 0, 0.25), (5.0, 5.0, 5.0)
        housing = Group(shade)
        light = Light(kind="ball", key="lamp", radius=0.05, cone=0.5, softness=0.5, stands_in=housing, casts_shadows=True, **kw)
        light.color, light.power, light.translation = (1.0, 0.5, 0.25), 20.0, (0, 0, 0.5)
        group = Group(light, housing)
        group.scale = 2
        return Mobject(group)

    def seen_from_below(*content):  # the camera stands between the shade and the sheet
        c = camera()
        c.translation = (0, 0, 0.4)
        return draw(tmp_path, sheet(), *content, c, size=(8, 8), options=("--tolerance", ".2"))[1][3, 3]

    lit = np.array([1.0, .5, .25]) * 20 / (4 * math.pi) * .5 / math.pi
    assert np.allclose(seen_from_below(lamp()), [encoded(min(v, 1)) for v in lit], atol=4e-3)
    assert np.allclose(seen_from_below(lamp(), sun()), [encoded(min(v, 1)) for v in lit], atol=4e-3)


def test_a_lamp_for_some_things(tmp_path):
    # Seen from above: a small sheet over the middle of a large one, by a sun from straight over them that lights the one, the
    # other or both, whose shadows are of what it lights unless it says otherwise.
    def picture(**words):
        low, high = sheet("low"), sheet("high", positions=[(-.5, -.5, .5), (.5, -.5, .5), (.5, .5, .5), (-.5, .5, .5)])
        group = Group(high)
        words = {"casts_shadows": True} | words
        only = Light(kind="directional", key="only", angular_size=0.0, **{k: v if v is True or v == "all" else [low if n == "low" else group for n in v] for k, v in words.items()})
        only.color, only.illuminance = (1.0, 1.0, 1.0), 2.0
        c = camera()
        c.translation = (0, 0, .25)  # between the two, over the shadow
        c.vertical_fov = 2 * math.atan(4)
        under = draw(tmp_path, low, Mobject(group), only, c, size=(9, 9), options=("--unchecked",))[1]
        return under[4, 4, 0], under[0, 0, 0]

    lit = encoded(1 / math.pi)
    for words, shadow, open_ in ((dict(), 0, lit), (dict(only=["low"]), lit, lit), (dict(only=["low"], casts_shadows="all"), 0, lit), (dict(exclude=["low"]), 0, 0),
                                 (dict(exclude=["high"]), lit, lit), (dict(casts_shadows=["low"]), lit, lit), (dict(casts_shadows=["high"]), 0, lit)):
        got = picture(**words)
        assert np.allclose(got, (shadow, open_), atol=1e-3), (words, got)


def test_light_and_mist_in_the_air(tmp_path):
    # A metre of the haze lets exp(-.1) through whatever its node's size, and the camera is three above the sheet. The ball is
    # pressed flat, half as wide as the picture's corner is off, and what is behind its middle gets the whole of its light.
    def density(place=(0, 0, 0), size=1, domain=None, **kw):
        color, strength, opacity = kw.pop("color"), kw.pop("strength", 1), kw.pop("opacity", 1)
        d = Density(**kw, **({} if domain is None else {"domain": domain}))
        d.base_color, d.strength, d.opacity, d.translation, d.scale = color, strength, opacity, place, size
        return Mobject(d)

    def air():
        return (density(kind="haze", color=(0.2, 0.4, 0.1), strength=0.2, opacity=0.5, size=7),
                density(kind="ball", color=(0.3, 0.1, 0.2), strength=2, opacity=0.5, place=(0, 0, 1.5), size=(.2, .2, .01)))

    def seen(metres):
        through = math.exp(-0.1 * metres)
        return np.array([0.2, 0.4, 0.1]) * (1 - through) + 0.5 * 2 / math.pi * through

    def wide():
        c = camera()
        c.vertical_fov = 0.75
        return c

    corner = math.hypot(1, 2 ** .5 * 32 / 32.5 * math.tan(0.375))
    _, picture, record = draw(tmp_path, sheet(), sun(), *air(), wide(), size=(65, 65), options=("--unchecked",))
    assert np.allclose(picture[0, 0], encoded(seen(3 * corner)), atol=1e-3), picture[0, 0]
    assert np.allclose(picture[32, 32], encoded(seen(3) + np.array([0.3, 0.1, 0.2]) * math.exp(-0.15)), atol=3e-3), picture[32, 32]
    assert record["air"] == {"light": 1, "mist": 1, "dims": "what is seen"} and record["left_out"] == {"gloss": 0}
    _, picture, record = draw(tmp_path, sheet(), sun(), *air(), wide(), size=(65, 65), options=("--unchecked", "--leave-out", "air"))
    assert np.allclose(picture[32, 32], encoded(np.full(3, 1 / math.pi)), atol=1e-3) and record["left_out"] == {"air": 2, "gloss": 0} and "air" not in record
    # A square that is fixed to the frame lies over all of it.
    _, picture, record = draw(tmp_path, sheet(), sun(), *air(), square(opacity=0.5), wide(), size=(144, 81), options=("--unchecked",))
    behind = encoded(seen(3) + np.array([0.3, 0.1, 0.2]) * math.exp(-0.15))
    assert np.allclose(picture[40, 72], 0.5 * behind + [0.5, 0, 0], atol=4e-3) and record["overlay"], picture[40, 72]
    # A written puff that hides three quarters, and a glow over it, on nothing else.
    puff = density(kind="ball", covers=True, color=(0.8, 0.8, 0.8), opacity=0.75, domain="display", place=(0, 0, 1))
    glow = density(kind="halo", core=0.1, color=(0.5, 0.5, 0.5), domain="display", place=(0, 0, 2.2), size=.3)
    _, picture, _ = draw(tmp_path, puff, glow, camera(), size=(33, 33), options=("--unchecked",))
    assert np.allclose(picture[16, 16], encoded(1 - (1 - 0.6) * 0.5), atol=6e-3), picture[16, 16]


def test_looks_and_primaries(tmp_path):
    # Three looks of one run, each beside its record; and a colour worked out in Rec. 2020's primaries comes back as it was where
    # white light falls on it.
    def paint():
        s = sheet()
        s.base_color = (0.6, 0.1, 0.2)
        return s

    _, one, _ = draw(tmp_path, paint(), sun(), camera())
    _, picture, record = draw(tmp_path, paint(), sun(), camera(), options=("--look", "none,film,vivid", "--primaries", "rec2020"))
    assert np.allclose(picture, one, atol=1e-4) and record["primaries"] == "rec2020" and record["look"] == "none"
    for look in ("film", "vivid"):
        beside = json.loads((tmp_path / "out" / look / "record.json").read_text())
        assert beside["look"] == look and beside["look_definition"] and beside["pixels_above_tolerance"] == 0
        assert (tmp_path / "out" / look / "error.f32").stat().st_size == picture.nbytes
    alone = np.fromfile(tmp_path / "out" / "film" / "picture.f32", "f4")
    draw(tmp_path, paint(), sun(), camera(), options=("--look", "film"))
    assert np.allclose(np.fromfile(tmp_path / "out" / "picture.f32", "f4"), alone, atol=2e-4)


def test_solids_cut_open(tmp_path):
    # A ball about a smaller one, cut by the half space towards the camera: each shows its own face, the outer one the colour
    # it states, the inner one what its image's mean makes of its own. The cutter is a child of the ball, and moves with it.
    import palladion as P

    def balls(smaller_last):
        pixels = np.zeros((2, 4, 4), np.uint8)
        pixels[..., 3], pixels[:, :2, 1] = 255, 255  # half of it green, half black
        outer, inner = P.Sphere(radius=1.2, color="#ffffff", inside="#ff0000"), P.Sphere(radius=0.6, color=P.ImagePaint(pixels))
        group = P.Group(*((outer, inner) if smaller_last else (inner, outer))).shift(0.2 * P.RIGHT)
        outer.cut_by(P.HalfSpace(P.OUT))
        inner.cut_by(P.HalfSpace(P.OUT))
        return group

    lit = 2 / math.pi
    for smaller_last in (True, False):  # in either order: the two half spaces lie alike
        _, picture, record = draw(tmp_path, balls(smaller_last), sun(), camera(), size=(64, 64), options=("--leave-out", "overlay"))
        middle, ring = picture[32, 32 + 5], picture[32, 32 + 25]
        assert np.allclose(middle, [0, encoded(0.5 * lit), 0], atol=2e-3), (smaller_last, middle)
        assert np.allclose(ring, [encoded(lit), 0, 0], atol=2e-3), (smaller_last, ring)


def test_a_crop_is_part_of_the_picture(tmp_path):
    _, whole, _ = draw(tmp_path, sheet(), square(opacity=0.5), sun(), camera(), size=WIDE)
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], tmp_path / "a.pldn", "--frame", "0", "--size", "32x18", "--crop", "10,4,5x7", "--threads", "2",
                          "--surface", "matte", "--look", "none", "--out", tmp_path / "crop"], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    record = json.loads((tmp_path / "crop" / "record.json").read_text())
    assert (record["width"], record["height"], record["crop"]) == (5, 7, {"x": 10, "y": 4, "of_width": 32, "of_height": 18})
    assert np.array_equal(np.fromfile(tmp_path / "crop" / "picture.f32", "f4").reshape(7, 5, 3), whole[4:11, 10:15])


def test_every_place_counts_alike(tmp_path):
    # An edge down the middle of a pixel, at its right: of 64 places on 16 points a batch, the left ones alone would see none.
    half = lambda: sheet(positions=[(0.5, -9, 0), (9, -9, 0), (9, 9, 0), (0.5, 9, 0)])
    _, whole, _ = draw(tmp_path, half(), sun(), camera(), size=(5, 5))
    _, places, record = draw(tmp_path, half(), sun(), camera(), options=("--places", "64", "--least", "256", "--most", "1600"), size=(5, 5))
    assert record["least"] == 1024 and np.allclose(places, whole, atol=0.02) and np.ptp(whole[2]) > 0.3
    run, _, _ = draw(tmp_path, sheet(), sun(), camera(), options=("--crop", "0,0,0x3"))
    assert run.returncode == 2


def test_a_traced_curve_is_stated(tmp_path):
    from palladion.expr import sin

    def curve(key):
        c = ParametricFunction(lambda t: (t, sin(t), 0), t_range=(-3, 3), key=key)
        return c

    _, _, record = draw(tmp_path, sheet(), curve("over"), sun(), camera(), size=WIDE)
    assert record["traced_curves"] == 1 and math.isclose(record["traced_departure_pixels"], 18 / 65536)
    card = InWorld(curve("on"), key="card")
    card.translation = (0, 0, 1)
    _, _, record = draw(tmp_path, sheet(), card, sun(), camera(), size=WIDE)
    assert record["traced_curves"] == 1 and 1e-5 < record["traced_departure_pixels"] < 1e-2


def test_what_does_not_show_is_no_reason_to_refuse(tmp_path):
    hidden = Square(key="square")
    hidden.set_opacity(0)
    run, picture, record = draw(tmp_path, sheet(), hidden, sun(), camera())
    assert picture is not None, run.stderr
    assert record["left_out"] == {"gloss": 0}


@pytest.mark.parametrize("shutter", [("--shutter", "4"), ("--shutter", "exact", "--instants", "32")])
def test_a_shutter(tmp_path, shutter):
    # The sun goes from 0 to 4 lux over the first frame, and each step shows its middle: 2 over the whole.
    from palladion.expr import time

    lamp = sun()
    lamp.illuminance = 4 * 60 * time()
    _, picture, record = draw(tmp_path, sheet(), lamp, camera(), options=shutter)
    assert np.allclose(picture, encoded(0.5 * 2 / math.pi), atol=1e-4)
    assert record["shutter"] == ("exact" if shutter[1] == "exact" else {"steps": 4, "angle": 360})
    assert record["held_at_opening"] is True


def test_what_is_held_at_the_opening(tmp_path):
    # A white sheet that fades out in the first half of the frame: half of it while held, else the mean of what is left.
    from palladion.expr import maximum, time

    def fading():
        s = sheet()
        s.opacity = maximum(0.5 - 60 * time(), 0)
        return s

    lit = 0.5 * 2 / math.pi
    options = ("--shutter", "exact", "--instants", "64")
    _, picture, record = draw(tmp_path, fading(), sun(), camera(), options=options)
    assert np.allclose(picture, encoded(0.5 * lit), atol=1e-4) and record["held_at_opening"] is True
    _, picture, _ = draw(tmp_path, fading(), sun(), camera(), options=(*options, "--unheld"))
    assert np.allclose(picture, encoded(0.125 * lit), atol=2e-3)


def test_a_formula_that_grows_or_ends(tmp_path):
    # A ball from nothing to its size within the frame is as round at the end as one that stands; and a disc that ends where
    # its formula has no value says how far its rim lies.
    from palladion.expr import cos, sin, sqrt, time

    ball = Surface(lambda u, v: (sin(u) * cos(v), sin(u) * sin(v), cos(u)), u_range=(0, math.pi), v_range=(0, 2 * math.pi), samples=5, key="ball")
    grown = 60 * time()
    ball.scale = (grown, grown, grown)
    _, _, record = draw(tmp_path, ball, sun(), camera(), options=("--shutter", "4"))
    assert 0 < record["formula_departure_pixels"] <= 0.01
    disc = Surface(lambda u, v: (u, v, 0 * sqrt(1 - u * u - v * v)), u_range=(-1.5, 1.5), v_range=(-1.5, 1.5), samples=9, key="disc")
    _, _, record = draw(tmp_path, disc, sun(), camera())
    assert 0 < record["formula_departure_pixels"] < 0.02


def test_an_unknown_name_is_refused(tmp_path):
    run, _, _ = draw(tmp_path, sheet(), sun(), camera(), options=("--leave-out", "clouds"))
    assert run.returncode == 2 and "clouds" in run.stderr


def test_the_lens(tmp_path):
    # A sheet with its rim in the middle, 3 metres ahead: moved by 2 of the frame's 8 units, 4.5 of 18 pixels, and with a
    # lens focused at half its distance, evenly lit where the rim's disc is whole.
    half = lambda: sheet(positions=[(0, -9, 0), (9, -9, 0), (9, 9, 0), (0, 9, 0)])

    def lens(**kw):
        c = camera()
        c.lens_shift = (2.0, 0.0)
        for name, value in kw.items():
            setattr(c, name, value)
        return c

    lit = encoded(0.5 * 2 / math.pi)
    _, picture, record = draw(tmp_path, half(), sun(), lens(), size=WIDE)
    assert record["aperture"] == [0, 0] and record["lens_shift_x"] == [0.25, 0.25] and np.all(picture[:, :20] == 0) and np.allclose(picture[:, 21:], lit, atol=1e-4)
    assert np.allclose(picture[:, 20], encoded(0.5 * 0.5 * 2 / math.pi), atol=2e-3)
    _, picture, record = draw(tmp_path, half(), sun(), lens(aperture=0.5, focus_distance=1.5), size=WIDE)
    radius = 0.5 * (9 / math.tan(float(camera().vertical_fov) / 2)) * 1.5 / (3 * 1.5) / 2
    assert (record["aperture"], record["focus_distance"]) == ([0.5, 0.5], [1.5, 1.5]) and 1 < radius < 11
    first, last = math.floor(20.5 - radius), math.ceil(20.5 + radius)
    assert np.all(picture[:, :first] == 0) and np.allclose(picture[:, last:], lit, atol=1e-3)
    assert np.all(picture[:, first + 1:last - 1] > 0.01) and np.all(picture[:, first + 1:last - 1] < lit - 1e-3)


def test_lines_on_a_surface(tmp_path):
    from palladion.expr import time

    # The middle one of three, through the middle of the picture: black and 2 of its 18 rows wide, then red, half there and 1
    # wide over halves of two rows.
    def ruled(**kw):
        s = Surface(lambda u, v: (u, v, 0 * u), u_range=(-9, 9), v_range=(-9, 9), samples=3, key="formula", **kw)
        s.base_color, s.roughness = (0.5, 0.5, 0.5), 1.0
        return s

    lit = encoded(0.5 * 2 / math.pi)
    _, picture, _ = draw(tmp_path, ruled(lines=SurfaceLines(3, 0, (0.0, 0.0, 0.0), 1.0, 8 / 9)), sun(), camera(), size=WIDE)
    assert np.allclose(picture[:, 15:17], 0, atol=1e-3)  # 2 of 18 pixels wide
    assert np.allclose(picture[:, :15], lit, atol=1e-4) and np.allclose(picture[:, 17:], lit, atol=1e-4)
    _, picture, _ = draw(tmp_path, ruled(lines=SurfaceLines(0, 3, (1.0, 0.0, 0.0), 0.5, 8 / 18)), sun(), camera(), size=WIDE)
    ink = encoded((0.5 * 0.5 + 0.5) * 2 / math.pi), encoded(0.5 * 0.5 * 2 / math.pi)
    decoded = lambda x: ((x + 0.055) / 1.055) ** 2.4
    want = [encoded((decoded(lit) + decoded(i)) / 2) for i in ink]
    assert np.allclose(picture[8:10, :, 0], want[0], atol=1e-3) and np.allclose(picture[8:10, :, 1], want[1], atol=1e-3)
    part = ruled(lines=SurfaceLines(3, 0, (0.0, 0.0, 0.0), 1.0, 8 / 9))
    part.trim_start, part.trim_end = 0.0, 0.25  # its own end, which the picture does not show, is no line's place
    _, picture, _ = draw(tmp_path, part, sun(), camera(), size=WIDE)
    assert np.allclose(picture, lit, atol=1e-4)
    run, _, _ = draw(tmp_path, ruled(lines=SurfaceLines(3, 0, (0.0, 0.0, 0.0), 1.0, 0.1)), sun(), camera(), options=("--grid",))
    assert run.returncode == 3 and "--grid" in run.stderr
    # On a surface stated to be see-through the ink covers by itself, one that fades is refused, and a group fades both.
    clear = ruled(lines=SurfaceLines(3, 0, (0.0, 1.0, 0.0), 1.0, 8 / 9))
    clear.opacity = 0.25
    _, picture, _ = draw(tmp_path, clear, sun(), camera(), size=WIDE)
    assert np.allclose(picture[:, 15:17, 1], encoded(2 / math.pi), atol=1e-4) and np.all(picture[:, :14, 1] < 0.4)
    clear = ruled(lines=SurfaceLines(3, 0, (0.0, 1.0, 0.0), 1.0, 8 / 9))
    clear.opacity = 0.25 + time()
    run, _, _ = draw(tmp_path, clear, sun(), camera(), size=WIDE)
    assert run.returncode == 3 and "fading-lines" in run.stderr


def test_where_the_look_is_applied(tmp_path):
    # A bright sheet over three quarters of the middle one of 5 pixels, before a black one.
    def edge(rule):
        bright, black, lens = sheet(positions=[(0, -9, 0), (9, -9, 0), (9, 9, 0), (0, 9, 0)]), sheet("black", positions=[(x, y, -1) for x, y, _ in SHEET["positions"]]), camera()
        black.base_color, lens.lens_shift = (0.0, 0.0, 0.0), (-8 / 5 * 0.25, 0.0)
        _, picture, record = draw(tmp_path, bright, black, sun(200.0), lens, size=(5, 5), options=("--look", "vivid", "--look-at", rule))
        assert record["look_at"] == rule and ("look_bias" in record) == (rule == "place")
        return picture[2, 2, 0]

    neutral = lambda x: 1 - 0.24**2 / (x - 0.56)  # of grey light above 0.8
    light = 0.5 * 200 / math.pi
    by_place = edge("place")
    beside = np.fromfile(tmp_path / "out" / "picture_pixel.f32", "f4").reshape(5, 5, 3)[2, 2, 0]
    assert math.isclose(by_place, encoded(0.75 * neutral(light)), abs_tol=2e-3)
    assert math.isclose(beside, encoded(neutral(0.75 * light)), abs_tol=2e-3) and math.isclose(edge("pixel"), beside, abs_tol=2e-3)


def test_copies_by_the_rows_of_a_table(tmp_path):
    # Each row's copy is the child it names, sized, turned and put at its place in the space of the copies, with a colour of its
    # own: the same as so many sheets whose corners are worked out here.
    rng = np.random.default_rng(4)
    n, corners = 7, np.array([[-.3, -.2, 0], [.3, -.2, 0], [.3, .2, 0], [-.3, .2, 0]])
    place, size = rng.uniform(-1, 1, (n, 3)) * (.8, .5, .1), rng.uniform(.5, 1.5, (n, 3))
    turn = rng.normal(size=(n, 4)) * (.15, .15, 1, 1)
    turn /= np.linalg.norm(turn, axis=1, keepdims=True)
    color, which, shown = rng.uniform(.1, .9, (n, 3)), [0, 1, 0, 1, 1, 2, 0], [1, 1, 1, 0, 1, 1, 1]

    def turned(q, v):
        return v + 2 * np.cross(q[:3], np.cross(q[:3], v) + q[3] * v)

    dim = np.array([1, .6, 1, 1, .3, 1, 0])  # and an opacity

    def child(points, color, key, dim=1):
        s = Surface(positions=[tuple(map(float, p)) for p in points], indices=SHEET["indices"], key=key, double_sided=True)
        s.base_color, s.roughness, s.opacity = color, 1.0, dim
        return s

    table = Table(n)
    for name, values, kind in (("place", place, "place"), ("size", size, "number"), ("turn", turn, "turn"), ("color", color, "light"), ("which", which, "whole"), ("shown", shown, "whole"), ("dim", dim, "number")):
        table.constant(name, values, kind)
    own = tuple(table.cell("color", k) for k in range(3))
    copies = Copies(table, child(corners, own, "small", table.cell("dim")), child(corners * (.5, 2, 1), own, "tall", table.cell("dim")), place="place", size="size", turn="turn", which="which", shown="shown")
    copies.translation, copies.scale = (0.1, -0.1, 0.2), 1.2
    run, picture, record = draw(tmp_path, copies, sun(), camera(), size=(48, 48), options=("--tolerance", "0.5", "--unchecked"))
    assert picture is not None, run.stderr
    sheets = []
    for k in range(n):
        if which[k] < 2 and shown[k]:
            points = corners * ((.5, 2, 1) if which[k] else 1) * size[k]
            sheets.append(child([(turned(turn[k], p) + place[k]) * 1.2 + (0.1, -0.1, 0.2) for p in points], tuple(map(float, color[k])), f"row {k}", float(dim[k])))
    _, want, _ = draw(tmp_path, *sheets, sun(), camera(), size=(48, 48), options=("--tolerance", "0.5", "--unchecked"))
    assert np.count_nonzero(want.sum(2)) > 400 and np.abs(picture - want).max() < 6 / 255 and np.abs(picture - want).mean() < .2 / 255

    # At one depth a surface that comes later lies over a copy, and a copy over one that comes before it. Copies that are pressed
    # flat are refused by name.
    def one_copy(flat=1):
        single = Table(1)
        single.constant("place", np.zeros((1, 3)), "place")
        c = Copies(single, child(corners, (0.0, 1.0, 0.0), "tile"), place="place")
        c.scale = (1, 1, flat)
        return c

    def tile(color, key):
        return child(corners, color, key)

    _, over, _ = draw(tmp_path, one_copy(), tile((1.0, 0.0, 0.0), "later"), sun(), camera(), size=(9, 9), options=("--unchecked",))
    _, under, _ = draw(tmp_path, tile((1.0, 0.0, 0.0), "earlier"), one_copy(), sun(), camera(), size=(9, 9), options=("--unchecked",))
    assert over[4, 4, 0] > .5 and over[4, 4, 1] == 0 and under[4, 4, 1] > .5 and under[4, 4, 0] == 0
    run, _, _ = draw(tmp_path, one_copy(flat=0), sun(), camera(), size=(9, 9))
    assert run.returncode == 3 and "copies that are pressed flat" in run.stderr


def blake3(data):
    """The first four bytes, the lowest first, of BLAKE3 over up to 1024 bytes, by its paper."""
    iv = (0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19)
    order, m32 = (2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8), 0xFFFFFFFF
    chain, blocks = list(iv), [data[k:k + 64] for k in range(0, len(data), 64)]
    for n, block in enumerate(blocks):
        m = [int.from_bytes(block.ljust(64, b"\0")[k:k + 4], "little") for k in range(0, 64, 4)]
        v = chain + list(iv[:4]) + [0, 0, len(block), (n == 0) | ((n == len(blocks) - 1) * (2 | 8))]
        for _ in range(7):
            mixes = [(0, 4, 8, 12), (1, 5, 9, 13), (2, 6, 10, 14), (3, 7, 11, 15), (0, 5, 10, 15), (1, 6, 11, 12), (2, 7, 8, 13), (3, 4, 9, 14)]
            for i, (a, b, c, d) in enumerate(mixes):
                for word, (r, q) in zip(m[2 * i:2 * i + 2], ((16, 12), (8, 7)), strict=True):
                    v[a] = (v[a] + v[b] + word) & m32
                    x = v[d] ^ v[a]
                    v[d] = (x >> r | x << 32 - r) & m32
                    v[c] = (v[c] + v[d]) & m32
                    x = v[b] ^ v[c]
                    v[b] = (x >> q | x << 32 - q) & m32
            m = [m[k] for k in order]
        chain = [v[k] ^ v[k + 8] for k in range(8)]
    return chain[0]


def built(tmp_path, scene):
    """The package that the engine's own build makes of a scene's code."""
    tmp_path.mkdir(exist_ok=True)
    (tmp_path / "scene.py").write_text(scene)
    runtime = tempfile.mkdtemp(prefix="exact3d-")  # a socket's path is short
    env = dict(os.environ, PALLADION_DAEMON=os.environ["PLD_PALLADIOND"], PALLADION_RUNTIME_DIR=runtime, PALLADION_CACHE_DIR=str(tmp_path / "cache"))
    run = subprocess.run([sys.executable, "scene.py", "--build", "--out", "build"], cwd=tmp_path, env=env, capture_output=True, text=True)
    package = next((tmp_path / "build").glob("*.pldn"), None)
    assert package, run.stdout + run.stderr
    return package


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_a_surface_that_wears_a_shader(tmp_path):
    # Stripes along x of two colours, of which every other pair is darker. (No package of the engine's holds an opacity yet.)
    (tmp_path / "stripes.slang").write_text("""
import palladion.shader;
struct Stripes : ISurfaceMaterial {
    struct Params { [Color] float3 a, b; float wide; [Color] Tex2D cloth; Sampler way; float2x2 turn; int less; [Range(0, 1)] float held; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const int k = int(floor(at.own.x / p.wide)) - p.less;
        const float3 c = (k & 1) == 0 ? p.a * p.turn[0].y * p.held : at.base * p.b * p.cloth.SampleLevel(p.way, float2(0.75, 0.25), 0.0).x;
        return metalRough((k & 2) == 0 ? c : 0.25 * c, 0.0, 1.0);
    }
};
""")
    package = built(tmp_path, """
import math
import numpy as np
import palladion as P
from palladion.core import Light
cloth = np.full((2, 2, 4), 255, np.uint8)
cloth[0, 1, 0] = 128
stripes = P.ShaderMaterial("stripes.slang", "Stripes", a="#ff8040", b=(1.0, 1.0, 1.0), wide=0.5, cloth=cloth, way=P.ShaderSampler(smooth=False), turn=[[0, 1], [2, 3]], less=-4, held=7)
sun = Light(kind="directional", angular_size=0.0, casts_shadows=True)
sun.color, sun.illuminance = (1.0, 1.0, 1.0), 2
scene = P.Scene(fps=60, background="#000000", fill_light=0)
scene.camera.finish = None
scene.add(P.Mesh([(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], [(0, 1, 2), (0, 2, 3)], material=stripes, color=(0.5, 0.5, 0.5)), P.Mobject(sun))
scene.camera.set(look_at=(0, 0, 0), distance=3, azimuth=-90 * P.DEGREES, elevation=90 * P.DEGREES, fov=2 * math.atan(1 / 3))
scene.wait(1)
P.run(scene)
""")

    def drawn(*options):
        out = tmp_path / "out"
        run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--size", "16x4", "--threads", "2", "--out", out, "--surface", "matte", "--look", "none", "--unchecked", *options],
                             capture_output=True, text=True)
        return run, None if run.returncode else np.fromfile(out / "picture.f32", "<f4").reshape(4, 16, 3), None if run.returncode else json.loads((out / "record.json").read_text())

    run, picture, record = drawn()
    assert picture is not None, run.stderr
    lit, half = 2 / math.pi / 1.2, srgb_to_linear((0.5,) * 3)[0]
    a, b = np.array(srgb_to_linear((1.0, 128 / 255, 64 / 255))) * lit, np.full(3, half * srgb_to_linear((128 / 255,) * 3)[0] * lit)
    # Two metres high, so that a pixel is a stripe; the second bit of its number darkens it.
    want = [(b if k & 1 else a) * (0.25 if k & 2 else 1) for k in range(-4, 12)]
    assert np.allclose(picture[1], encoded(np.array(want)), atol=2e-3), picture[1]
    assert record["shaders"]["types"] == "Stripes" and record["shaders"]["compiler"].startswith("slangc ") and len(record["shaders"]["module"]) == 64
    assert record["shaders"]["shared"] == ""
    _, all_, _ = drawn("--light", "all", "--fill-light", "1", "--tolerance", "0.3")  # nothing stands beside it that could light it
    assert np.allclose(all_, picture, atol=6e-3)


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_what_a_body_is_made_of_inside(tmp_path):
    # Layers along x in metres of the body as it was made: on a cut face, on the skin of what is carved out of them, and by a
    # surface's own shader that knows where it is cut.
    (tmp_path / "ground.slang").write_text("""
import palladion.shader;
struct Ground : IMatter {
    struct Params { [Color] float3 low, high; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        return Matter(at.place.x < 0.1 ? p.low : p.high * float3(1.0, at.seconds, at.width < 0.001 ? 1.0 : 0.0));
    }
};
struct Glow : IMatter {
    struct Params { float much; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        Matter m;
        m.color = float3(0.0, 1.0, 0.0), m.light = float3(p.much, 0.0, 0.0);
        return m;
    }
};
struct Rind : IMatter {
    struct Params { [Color] float3 rind, core; float thick; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(at.depth < p.thick ? p.rind : p.core); }
};
struct Fruit : ISurfaceMaterial {
    struct Params { [Color] float3 skin; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(at.cut ? (at.own.y < 0.0 ? at.base : float3(0.0, 0.0, 1.0)) : p.skin, 0.0, 1.0);
    }
};
""")
    scene = """
import math
import palladion as P
from palladion.core import Light
ground = P.ShaderMatter("ground.slang", "Ground", low="#ff0000", high="#ffffff")
sun = Light(kind="directional", angular_size=0.0, casts_shadows=True)
sun.color, sun.illuminance = (1.0, 1.0, 1.0), 2
scene = P.Scene(fps=60, background="#000000", fill_light=0)
scene.camera.finish = None
ball = P.Sphere(radius=0.3, color="#808080", inside=ground).scale(1.5).move_to((-0.5, 0, 0))
box = P.Box(0.8, 0.4, 0.4, material=ground, roughness=1).move_to((0.5, 0.5, -0.2))
fruit = P.Sphere(radius=0.4, material=P.ShaderMaterial("ground.slang", "Fruit", skin="#ffffff"), inside="#00ff00").move_to((0.5, -0.4, 0))
lit = P.Sphere(radius=0.2, material=P.ShaderMaterial("ground.slang", "Fruit", skin="#ffffff"), inside=P.ShaderMatter("ground.slang", "Glow", much=0.3)).move_to((-0.5, 0.7, 0))
rind = P.Box(0.3, 0.2, 0.3, color="#808080", inside=P.ShaderMatter("ground.slang", "Rind", rind="#ff0000", core="#0000ff", thick=0.05)).scale(2).move_to((-0.5, -0.75, 0))
for one in (ball, fruit, lit, rind): one.cut_by(P.HalfSpace(P.OUT))
scene.add(ball, box, fruit, lit, rind, P.Mobject(sun))
scene.camera.set(look_at=(0, 0, 0), distance=3, azimuth=-90 * P.DEGREES, elevation=90 * P.DEGREES, fov=2 * math.atan(1 / 3))
scene.wait(1)
P.run(scene)
"""
    def drawn(name, scene, refused=None):
        (tmp_path / name).mkdir()
        (tmp_path / name / "ground.slang").write_text((tmp_path / "ground.slang").read_text())
        out = tmp_path / name / "out"
        run = subprocess.run([os.environ["PLD_EXACT_FRAME"], built(tmp_path / name, scene), "--frame", "30", "--size", "80x80", "--threads", "2", "--out", out, "--surface", "matte", "--look", "none", "--unchecked"],
                             capture_output=True, text=True)
        if refused:
            assert run.returncode == 3 and all(word in run.stderr for word in refused), run.stderr
            return None
        assert run.returncode == 0, run.stderr
        return np.fromfile(out / "picture.f32", "<f4").reshape(80, 80, 3)

    picture, lit = drawn("all", scene), 2 / math.pi / 1.2
    alone = drawn("alone", scene.replace("scene.add(ball, box, fruit, lit, rind,", "scene.add(ball,"))  # nothing beside it wears a shader
    # Said to be closed, and without one of its sides: how deep a place lies in it, nobody can say.
    drawn("open", scene.replace("rind = P.Box(0.3, 0.2, 0.3, ", "rind = P.Mesh([(-.2, -.2, -.2), (.2, -.2, -.2), (0, .2, -.2), (0, 0, .2)], [(0, 2, 1), (0, 1, 3), (1, 2, 3)], closed=True, key='bowl', "),
          refused=("bowl", "a body whose surfaces are not closed"))
    half = float(encoded(np.array(0.5 * lit)))
    full = float(encoded(np.array(lit)))
    shines = float(encoded(np.array(0.3 / 1.2)))  # of the inside, on top of what the surface's shader says
    # On the ball, which is drawn half as large again, the layer ends at .15 from its middle; the time is half a second.
    red, late = (full, 0, 0), (full, half, full)
    for (x, y), color in {(-0.45, 0.02): red, (-0.2, 0.02): late, (0.4, 0.5): red, (0.7, 0.5): late, (0.5, -0.5): (0, full, 0), (0.5, -0.3): (0, 0, full), (-0.5, 0.6): (shines, full, 0), (-0.5, 0.8): (shines, 0, full),
                          (-0.5, -0.75): (0, 0, full), (-0.5, -0.83): (0, 0, full), (-0.5, -0.9): red, (-0.75, -0.75): red, (-0.68, -0.83): (0, 0, full)}.items():
        got = picture[int((1 - y) * 40), int((1 + x) * 40)]
        assert np.allclose(got, color, atol=5e-3), (x, y, got, color)
        if y == 0.02:
            assert np.allclose(alone[int((1 - y) * 40), int((1 + x) * 40)], color, atol=5e-3), (x, y)


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_what_a_shader_makes_and_numbers_on_a_grid(tmp_path):
    # A strip 8 texels wide that is made in three passes, and in it a number for a shader; and a grid that moves.
    (tmp_path / "look.slang").write_text("""
import palladion.shader;
struct Steps : IDataPasses {
    struct Params { float by; Tex2D seed; };
    typealias Texel = float2;
    static int passes(Params p, int2 extent) { return 3; }
    static float2 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float2> before, uint seed) {
        return pass.first ? float2(p.by * float(xy.x), p.seed.Load(int3(0, 0, 0)).x) : before.load(int2(xy)) + float2(p.by, 0.0);
    }
};
struct Seed : IDataTexel {
    struct Params { int unused; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return random(seed, 1u, int3(0)); }
};
struct Reads : IPaintedSurface {
    struct Params { Tex2D strip; Sampler way; Field1<float> heat; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float2 s = p.strip.SampleLevel(p.way, float2(at.own.x / 8.0 + 0.5, 0.5), 0.0).xy;
        return shown(float3(s, p.heat.at(at.own.x)));
    }
};
""")
    package = built(tmp_path, """
import math
import numpy as np
import palladion as P
from palladion.core.fields import Axis, SampledField
from palladion.core.timing import FLICKS_PER_SECOND
heat = SampledField(Axis(9, -4, 1), step=FLICKS_PER_SECOND)
heat.sampled("t")
heat.sample({"t": np.zeros(9)})
heat.sample({"t": np.arange(9) / 8})
strip = P.ShaderTexture("look.slang", "Steps", size=(8, 1), by=0.0625, seed=P.ShaderTexture("look.slang", "Seed", size=(1, 1), unused=0))
look = P.ShaderMaterial("look.slang", "Reads", strip=strip, way=P.ShaderSampler(smooth=False), heat=heat.column("t"))
scene = P.Scene(fps=4, background="#000000", fill_light=0)
scene.camera.finish = None
scene.add(P.Mesh([(-9, -9, 0), (9, -9, 0), (9, 9, 0), (-9, 9, 0)], [(0, 1, 2), (0, 2, 3)], material=look))
scene.camera.set(look_at=(0, 0, 0), distance=3, azimuth=-90 * P.DEGREES, elevation=90 * P.DEGREES, fov=2 * math.atan(1 / 3))
scene.wait(1)
P.run(scene)
""")
    out = tmp_path / "out"
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "2", "--shutter", "1", "--size", "16x4", "--threads", "2", "--out", out, "--look", "none", "--unchecked"], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    picture = np.fromfile(out / "picture.f32", "<f4").reshape(4, 16, 3)
    # Two metres high, so 8 wide, over which the strip and nine samples lie. A pixel is half a texel and half a metre wide.
    x = np.arange(16) // 2
    assert np.allclose(picture[1, :, 0], encoded((x + 2) * 0.0625), atol=2e-3), picture[1, :, 0]
    assert np.allclose(picture[1, :, 2], encoded((np.arange(16) + .5) / 2 / 8 * 0.5), atol=2e-3), picture[1, :, 2]
    # And one number of a seed that is made from the type's name.
    said = b"palladion.scene.shader-seed.v2"
    seed = blake3(len(said).to_bytes(8, "little") + said + (4).to_bytes(8, "little") + b"Seed")
    v = [(k * 1664525 + 1013904223) & 0xFFFFFFFF for k in (seed, 0x9E3779B9, (seed * 0x85EBCA6B + 1) & 0xFFFFFFFF)]
    for turn in range(2):
        v = [(v[k] + v[(k + 1) % 3] * v[(k + 2) % 3]) & 0xFFFFFFFF for k in range(3)]
        v = [k ^ k >> 16 for k in v] if turn == 0 else v
    assert np.allclose(picture[..., 1], encoded((v[0] >> 8) / 2**24), atol=2e-3), (picture[0, 0, 1], v)
    assert json.loads((out / "record.json").read_text())["shaders"]["types"] == "Reads Seed Steps"


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_a_surface_moved_by_numbers_that_a_shader_makes(tmp_path):
    # Numbers half a metre apart, 0 and 1 in turn, a thousandth of a metre high and shown as they are: over two of them the mean
    # is a half everywhere, and over a quarter of a metre the tent between them with its corners cut.
    (tmp_path / "look.slang").write_text("""
import palladion.shader;
struct Turns : IDataTexel {
    struct Params { int unused; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return float(xy.x & 1u); }
};
struct Height : IPaintedSurface {
    struct Params { int unused; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(float3(1000.0 * at.own.z)); }
};
""")
    package = built(tmp_path, """
import math
import palladion as P
turns = P.ShaderField("look.slang", "Turns", x=(0, 8, "repeat"), y=(0, 2, "repeat"), cells=(16, 4), range=(0, 1), unused=0)
scene = P.Scene(fps=4, background="#000000", fill_light=0)
scene.camera.finish = None
look = P.ShaderMaterial("look.slang", "Height", unused=0)
scene.add(P.ParametricSurface(lambda u, v: (u, v, .001 * turns(u, v, width=1)), u_range=(-9, 0), v_range=(-9, 9), material=look))
scene.add(P.ParametricSurface(lambda u, v: (u, v, .001 * turns(u, v, width=.25)), u_range=(0, 9), v_range=(-9, 9), material=look))
scene.camera.set(look_at=(0, 0, 0), distance=3, azimuth=-90 * P.DEGREES, elevation=90 * P.DEGREES, fov=2 * math.atan(1 / 3))
scene.wait(1)
P.run(scene)
""")
    out = tmp_path / "out"
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--shutter", "1", "--size", "32x8", "--threads", "2", "--out", out, "--look", "none", "--unchecked"], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    picture = np.fromfile(out / "picture.f32", "<f4").reshape(8, 32, 3)[..., 0]
    assert np.allclose(picture[:, :16], encoded(0.5), atol=2e-3), picture[2]
    x = np.arange(4096) / 1024 + 1 / 2048  # of four metres, a pixel 256 of them
    tent = np.mean([1 - np.abs(1 - 2 * ((x + d) % 1)) for d in (np.arange(256) + .5) / 1024 - .125], axis=0)
    assert np.allclose(picture[:, 16:], encoded(tent.reshape(16, 256).mean(1)), atol=3e-3), picture[2]


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_a_surfaces_shader_has_the_numbers_of_the_instant(tmp_path):
    # Though the shutter's opening holds all else: a level that rises from 0 to a quarter while it is open shows the mean of that.
    (tmp_path / "look.slang").write_text("""
import palladion.shader;
struct Level : IPaintedSurface {
    struct Params { float much; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(float3(p.much)); }
};
""")
    package = built(tmp_path, """
import palladion as P
x = P.ValueTracker(0)
scene = P.Scene(fps=4, background="#000000", fill_light=0)
scene.camera.finish = None
scene.add(P.Box(9, 9, .1, material=P.ShaderMaterial("look.slang", "Level", much=x.value)))
scene.play(x.animate.set_value(1), run_time=1, rate_func=P.linear)
P.run(scene)
""")
    out = tmp_path / "out"
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--shutter", "exact", "--size", "16x9", "--threads", "2", "--out", out, "--look", "none", "--unchecked"], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    picture = np.fromfile(out / "picture.f32", "<f4").reshape(9, 16, 3)
    assert np.allclose(picture[4, 8], encoded(.125), atol=2e-3), picture[4, 8]
    # And copies each a level of its own of its row: as so many boxes.
    pictures = []
    for name, boxes in (("copies", """P.Copies(lambda r: P.Box(2, 2, .1, material=P.ShaderMaterial("../look.slang", "Level", much=r.much)),
        P.Rows(3, place=lambda r: (3 * r.number - 3, 0, 0), much=lambda r: x.value * (r.number + 1) / 3))"""), ("boxes", """*(P.Box(2, 2, .1,
        material=P.ShaderMaterial("../look.slang", "Level", much=x.value * (k + 1) / 3)).shift((3 * k - 3, 0, 0)) for k in range(3))""")):
        package = built(tmp_path / name, f"""
import palladion as P
x = P.ValueTracker(0)
scene = P.Scene(fps=4, background="#000000", fill_light=0)
scene.camera.finish = None
scene.add({boxes})
scene.play(x.animate.set_value(1), run_time=1, rate_func=P.linear)
P.run(scene)
""")
        out = tmp_path / ("of " + name)
        run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "1", "--shutter", "exact", "--size", "16x9", "--threads", "2", "--out", out, "--look", "none", "--unchecked"], capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        pictures.append(np.fromfile(out / "picture.f32", "<f4").reshape(9, 16, 3))
    assert pictures[0].max() > .5 and np.allclose(*pictures, atol=4e-3), np.abs(pictures[0] - pictures[1]).max()


@pytest.mark.skipif("PLD_PALLADIOND" not in os.environ, reason="a shader is built by the engine's own build (PLD_PALLADIOND names palladiond)")
def test_effects_of_a_packages_own_shaders(tmp_path):
    # Three on a drawing: one by a pixel's own colour and place, one that looks two pixels to the right, one that isn't visible; and a caption, which in a
    # scene without a finish lies under them, and in one with a finish at some time over them.
    (tmp_path / "look.slang").write_text("""
import palladion.shader;
struct Tint : IFrameEffect {
    struct Params { [Color] float3 ink; [Range(0, 1)] float amount; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) { return float4(lerp(colour.rgb, p.ink, p.amount * step(0.0, at.position.x)), colour.a); }
};
struct Aside : IFrameFilter {
    struct Params { int far; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) { return frame.load(int2(p.far, 0)); }
};
""")
    pictures = {}
    for name, line in dict(plain="", none="scene.camera.add_effects(tint, aside)", later="scene.camera.add_effects(tint, aside)\nscene.wait(1)\nscene.play(scene.camera.animate(run_time=1).set(exposure=1))").items():
        where = tmp_path / name
        where.mkdir()
        shutil.copy(tmp_path / "look.slang", where)
        package = built(where, f"""
import palladion as P
scene = P.Scene(fps=4, background="#204060", fill_light=0)
flat = dict(fill_opacity=1, stroke_width=0)
scene.add(P.Rectangle(width=5, height=4, fill_color=P.LinearGradient("#ff8040", "#102030"), **flat).shift(.3 * P.RIGHT))
scene.add(P.Square(2, fill_color="#ffffff", **flat).move_to((4.5, 1, 0)).fix_in_frame())
tint = P.ShaderEffect("look.slang", "Tint", ink="#ff0000", amount=.5)
aside = P.ShaderEffect("look.slang", "Aside", reach=.1, far=5)
scene.wait(1)
{line}
scene.wait(1)
P.run(scene)
""")
        def frame(out, *options):
            run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "5", "--size", "128x72", "--threads", "2", "--out", out, *options], capture_output=True, text=True)
            assert run.returncode == 0, run.stderr
            return np.fromfile(out / "picture.f32", "<f4").reshape(-1, 128, 3)
        pictures[name] = frame(where / "out")
        if name == "none":
            record = json.loads((where / "out" / "record.json").read_text())
            assert record["effects"] == ["Tint", "Aside"] and np.fromfile(where / "out" / "error.f32", "<f4").max() < .25
            # In bands, and finished afterwards by the package; not without it.
            both = where / "both" / "unfinished"
            both.mkdir(parents=True)
            for k, band in enumerate(("0,0,128x30", "0,30,128x42")):
                frame(where / f"part{k}", "--crop", band)
                for f in (where / f"part{k}" / "unfinished").iterdir():
                    (both / f.name).write_bytes(f.read_bytes() if f.name == "about.txt" or k == 0 else (both / f.name).read_bytes() + f.read_bytes())
            finish = [os.environ["PLD_EXACT_FRAME"], "--finish-of", both.parent, "--out", where / "of_parts"]
            refused = subprocess.run(finish, capture_output=True, text=True)
            assert refused.returncode == 3 and "name the package" in refused.stderr, refused.stderr
            subprocess.run([finish[0], package, *finish[1:]], check=True)
            assert np.abs(np.fromfile(where / "of_parts" / "picture.f32", "<f4").reshape(72, 128, 3) - pictures[name]).max() < 1e-3
    def effects(picture):
        light = np.where(picture <= .04045, picture / 12.92, ((np.maximum(picture, .04045) + .055) / 1.055) ** 2.4)
        ink = np.array([1.0, 0, 0])
        light[:, 64:] = light[:, 64:] * .5 + ink * .5
        x = np.minimum(np.arange(128) + 1, 127)  # .1 units are 0.9 pixels: one
        return encoded(light[:, x])
    # The caption too, and it is a box whose edges lie on no pixel's: 9 pixels a unit.
    under = effects(pictures["plain"].astype(float))
    assert np.abs(pictures["none"] - under).max() < 2e-3
    assert np.allclose(pictures["later"][20:30, 97:112], 1, atol=1e-5) and not np.allclose(pictures["none"][20:30, 97:112], 1, atol=1e-2)
    outside = np.ones(128, bool)
    outside[92:116] = False
    assert np.abs(pictures["later"] - under)[:, outside].max() < 2e-3


# ---------------------------------------------------------------- coat, brushed metal, cloth and hair, summed here by the page

def later(*words):
    """The SDK refuses these words, and pld-ir a package that states them, until the engine draws them (the 53rd)."""
    from palladion.core import nodes
    return pytest.mark.skipif(any(isinstance(vars(Surface).get(w), getattr(nodes, "_Later", ())) for w in words), reason="the SDK does not write these yet")


def quaternion(axis, angle):
    return (*(math.sin(angle / 2) * np.asarray(axis, float) / np.linalg.norm(axis)), math.cos(angle / 2))


def turned(q, v):
    axis, v = np.asarray(q[:3]), np.asarray(v, float)
    return v + 2 * np.cross(axis, np.cross(axis, v) + q[3] * v)


def over(v, l, material):
    """f (n·l) by the page, v and l in the surface's own space: n is z, its u grows along x and its v along y."""
    m = dict(dict(coat=0, coat_roughness=0, sheen=(0, 0, 0), sheen_roughness=.3, anisotropy=0, turn=0), **material)
    color, sheen = np.array(m["color"], float), np.array(m["sheen"], float)
    n = 1200
    z, p = np.meshgrid((np.arange(n) + .5) / n, (np.arange(n) + .5) / n * 2 * np.pi, indexing="ij")
    every = np.stack([np.sqrt(1 - z * z) * np.cos(p), np.sqrt(1 - z * z) * np.sin(p), z], -1)

    def lobe(l, a, b, turn):  # D V n·l, and (1 - v·h)^5
        t, s = np.array([math.cos(turn), math.sin(turn), 0]), np.array([-math.sin(turn), math.cos(turn), 0])
        h = (v + l) / np.linalg.norm(v + l, axis=-1, keepdims=True)
        d = 1 / (np.pi * a * b * ((h @ t / a) ** 2 + (h @ s / b) ** 2 + h[..., 2] ** 2) ** 2)
        root = [np.sqrt((w @ t * a) ** 2 + (w @ s * b) ** 2 + w[..., 2] ** 2) for w in (v, l)]
        return d * .5 * l[..., 2] / (l[..., 2] * root[0] + v[2] * root[1]), (1 - h @ v) ** 5

    def layer(a, b, turn, f0):  # F D V n·l B(v), and what it takes of an even light without B and with it
        shape, edge = lobe(every, a, b, turn)
        w, e = shape.mean() * 2 * np.pi, (shape * edge).mean() * 2 * np.pi
        bounces = 1 + f0 * (1 / w - 1) * math.sqrt(w) / (1 - f0 * (1 - math.sqrt(w)))
        shape, edge = lobe(l, a, b, turn)
        takes = f0 * (w - e) + e
        return (f0 + (1 - f0) * edge) * shape * bounces, takes, takes * bounces

    metal, wide = m["metalness"], max(m["roughness"] ** 2, .002)
    out, takes, _ = layer(wide + (1 - wide) * m["anisotropy"] ** 2, wide, m["turn"], .04 * (1 - metal) + color * metal)
    out = out + color * (1 - metal) * (1 - takes) * l[2] / np.pi
    narrow = max(m["coat_roughness"] ** 2, .002)
    if m["coat"]:
        top, _, takes = layer(narrow, narrow, 0, .04)
        out = m["coat"] * top + (1 - m["coat"] * takes) * out
    if sheen.any():
        r, x = m["sheen_roughness"], v[2]
        s, o = r * (.0206607 + 1.58491 * r) / (.0379424 + r * (1.32227 + r)), r * (.000654023 + r * (-.0207818 + .119681 * r)) / (1.26264 + r * (-1.92021 + r))
        middle = r * (-.193854 + r * (-1.14885 + r * (1.7932 - .95943 * r * r))) / (.046391 + r)
        back = np.clip(math.exp(-.5 * ((x - middle) / s) ** 2) / (s * math.sqrt(2 * np.pi)) + o, 0, 1)
        a = r * (2.58126 * x + .813703 * r) / (1 + .310327 * x * x + 2.60994 * x * r)
        b = math.sqrt(1 - x) * (r - 1) * r ** 3 / (.0000254053 + 1.71228 * x - 1.71506 * x * r + 1.34174 * r * r)
        side = np.array([v[0], v[1], 0]) / math.hypot(v[0], v[1])
        u = np.array([a * (l @ side) + b * l[2], a * (l @ np.cross([0, 0, 1], side)), l[2]])
        out = sheen * back * u[2] / np.pi * (a / (u @ u)) ** 2 + (1 - sheen.max() * back) * out
    return out


def seen_at(tmp_path, surface, to_light, lux, at=(0, 0, 0)):
    c, s = camera(), sun(lux)
    c.vertical_fov, c.translation = 1e-5, (at[0], at[1], 3)
    s.rotation = quaternion(np.cross((0, 0, 1), to_light), math.acos(to_light[2]))
    run, picture, _ = draw(tmp_path, surface, s, c, size=(1, 1), options=("--surface", "defined", "--unchecked"))
    assert picture is not None, run.stderr
    v = picture[0, 0]
    return np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4)


@later("coat", "sheen", "anisotropy")
@pytest.mark.parametrize("material", [
    dict(color=(.9, .6, .3), metalness=1.0, roughness=.45, anisotropy=.7, turn=.5),
    dict(color=(.7, .2, .1), metalness=0.0, roughness=.7, coat=.8, coat_roughness=.4),
    dict(color=(.3, .1, .4), metalness=0.0, roughness=.8, sheen=(.9, .7, .5), sheen_roughness=.35),
    dict(color=(.5, .6, .7), metalness=.5, roughness=.5, anisotropy=.6, turn=-.4, coat=1.0, coat_roughness=.5, sheen=(.4, .6, .3), sheen_roughness=.5)],
    ids=["brushed metal", "coat", "cloth", "all of them"])
def test_layers_by_a_sum_of_our_own(tmp_path, material):
    rng = np.random.default_rng(3)
    for _ in range(10):
        q = quaternion((*rng.normal(size=2), 0), rng.uniform(.1, 1.3))
        back = (-q[0], -q[1], -q[2], q[3])
        normal = turned(q, (0, 0, 1))
        to = normal + .8 * rng.normal(size=3)
        to /= np.linalg.norm(to)
        if to @ normal < .15:
            to = to - 2 * (to @ normal) * normal
        if to @ normal < .15:
            continue
        s = Surface(lambda u, v: (u, v, 0 * u), u_range=(-2, 2), v_range=(-2, 2), key="sheet", double_sided=True)
        s.base_color, s.metalness, s.roughness, s.rotation = material["color"], material["metalness"], material["roughness"], q
        for word, name in (("coat", "coat"), ("coat_roughness", "coat_roughness"), ("anisotropy", "anisotropy"), ("turn", "anisotropy_turn"), ("sheen", "sheen"),
                           ("sheen_roughness", "sheen_roughness")):
            if word in material:
                setattr(s, name, material[word])
        want = over(turned(back, (0, 0, 1)), turned(back, to), material)
        lux = .5 / want.max()
        assert np.allclose(seen_at(tmp_path, s, to, lux), want * lux, atol=1.5e-3), (q, to)


def thread(h, l, color, b, tilt):
    """f |cos| by the page, seen from straight across: x along the thread, z towards the eye."""
    wide = (.726 * b + .812 * b * b + 3.7 * b ** 20) ** 2
    s = math.sqrt(math.pi / 8) * (.265 * b + 1.194 * b * b + 5.372 * b ** 22)
    eta, c = 1.55, math.sqrt(1 - h * h)
    inner = math.asin(h / eta)
    t = math.sqrt(1 - (1 - c * c) / eta ** 2)
    back = (((eta * c - t) / (eta * c + t)) ** 2 + ((c - eta * t) / (c + eta * t)) ** 2) / 2
    sigma = (np.log(np.clip(color, .001, 1)) / (5.969 - .215 * b + 2.532 * b ** 2 - 10.73 * b ** 3 + 5.574 * b ** 4 + .245 * b ** 5)) ** 2
    through = np.exp(-sigma * 2 * math.cos(inner))
    shares = [back, (1 - back) ** 2 * through, (1 - back) ** 2 * through ** 2 * back, (1 - back) ** 2 * through ** 3 * back ** 2 / (1 - through * back)]
    out = 0
    for p, (share, v, lean) in enumerate(zip(shares, (wide, wide / 4, 4 * wide, 4 * wide), (-2 * tilt, tilt, 4 * tilt, 0))):
        along = math.exp(-l[0] * math.sin(lean) / v) * np.i0(math.hypot(l[1], l[2]) * math.cos(lean) / v) / (2 * v * math.sinh(1 / v))
        off = math.remainder(math.atan2(l[2], l[1]) - math.pi / 2 - (2 * p * inner - 2 * math.asin(h) + p * math.pi), 2 * math.pi)
        about = 1 / (2 * math.pi) if p == 3 else math.exp(-off / s) / (s * (1 + math.exp(-off / s)) ** 2) / math.tanh(math.pi / 2 / s)
        out = out + share * along * about
    return out


@later("strand", "scale_tilt")
def test_a_thread(tmp_path):
    color = np.array([.6, .35, .15])
    for y, to in ((.03, (.2, .5, .8)), (-.06, (-.3, -.4, .7)), (.0, (.1, .9, .2)), (.05, (.2, .1, -.9)), (.08, (.1, -.99, -.55)), (.09, (0, -.95, .35))):
        to = np.array(to) / np.linalg.norm(to)
        s = Surface(lambda u, v: (u, .1 * sin(v), .1 * cos(v)), u_range=(-2, 2), v_range=(0, 2 * math.pi), samples=(4, 200), key="thread", double_sided=True)
        s.base_color, s.roughness, s.strand, s.scale_tilt = tuple(color), .4, True, .06
        want = thread(y / .1, to, color, .4, .06)  # n · (e × t), of e = z and t = x
        lux = .5 / want.max()
        assert np.allclose(seen_at(tmp_path, s, to, lux, at=(0, y)), want * lux, atol=1.5e-3), (y, to)


def test_lines_in_space(tmp_path):
    # Eight pixels by eight over a frame 8 units high, so that a pixel is a unit of the frame, seen from straight above.
    def table(at, **more):
        t = Table(len(at))
        t.constant("at", np.array(at, np.float32), "place")
        for name, (values, kind) in more.items():
            t.constant(name, np.array(values), kind)
        return t

    def picture(node, t, *more, options=(), **said):
        for name, value in said.items():
            setattr(node, name, value)
        c = Camera(key="camera", orthographic=True)
        c.translation, c.ortho_height, c.exposure = (0, 0, 3), 8.0, math.log2(1 / 1.2)
        run, seen, record = draw(tmp_path, t, node, c, *more, options=("--tolerance", ".1", *options), size=(8, 8))
        assert run.returncode == 0, run.stderr
        assert record["lines"]["seen_by"] == "the eye alone"
        return seen, record

    def shown(light):
        return np.where(light > .0031308, encoded(np.maximum(light, 1e-9)), 12.92 * light)

    # A drawing two pixels wide, whose colour goes from red to blue as it is encoded, of which a half is there.
    t = table([(-4, 0, 0), (4, 0, 0)], tint=([(1, 0, 0), (0, 0, 1)], "color"))
    seen, _ = picture(Lines(t, place="at", color="tint", cap="butt", domain="display"), t, stroke_width=2.0, stroke_color=(1.0, 1.0, 1.0), trim_end=.5)
    want = np.zeros((8, 8, 3))
    for x in range(4):
        want[3:5, x] = shown(np.mean([srgb_to_linear(np.array([1 - s, 0, s])) for s in (np.arange(400) + .5) / 3200 + x / 8], axis=0))
    assert np.allclose(seen, want, atol=2e-3)
    # Light a quarter of a pixel wide, of two lines of one table, one twice as bright; a row that is not there parts the second.
    t = table([(-4, 1.5, 0), (4, 1.5, 0), (-4, -1.5, 0), (-2, -1.5, 0), (0, -1.5, 0), (2, -1.5, 0), (4, -1.5, 0)],
              line=([0, 0, 1, 1, 1, 1, 1], "whole"), much=([1, 1, 2, 2, 2, 2, 2], "number"), there=([1, 1, 1, 1, 0, 1, 1], "number"))
    seen, record = picture(Lines(t, place="at", line="line", light="much", shown="there", cap="butt"), t, stroke_width=.25, emission=(.8, .4, .2))
    want = np.zeros((8, 8, 3))
    want[2, :], want[5, [0, 1, 6, 7]] = encoded(np.array([.2, .1, .05])), encoded(np.array([.4, .2, .1]))
    assert np.allclose(seen, want, atol=2e-3) and record["lines"]["curves"] == 3
    # Dots three pixels across in their own space, whose node is half as large; behind one is a wall, before the other another.
    t = table([(-4, 0, 0), (4, 0, 0)])
    near = Surface(positions=[(0, -9, 1), (9, -9, 1), (9, 9, 1), (0, 9, 1)], indices=SHEET["indices"], key="near")
    near.base_color = (0.0, 0.0, 0.0)
    seen, _ = picture(Lines(t, place="at", dots=True, width_in="space"), t, near, stroke_width=6.0, emission=(.5, .5, .5), scale=(.5, .5, .5))
    light = np.zeros((8, 8))
    inside = (np.arange(1600) + .5) / 200 - 4
    disc = np.hypot(inside[None, :] + 2, inside[:, None]) < 1.5
    light = np.where(disc, 1.0, 0).reshape(8, 200, 8, 200).mean((1, 3))
    assert np.allclose(seen, shown(.5 * light)[..., None], atol=8e-3)

    # What a surface mirrors of a line no page defines yet.
    node = Lines(table([(-4, 0, 0), (4, 0, 0)]), place="at")
    node.stroke_width, node.emission = 1.0, (1.0, 1.0, 1.0)
    run, _, _ = draw(tmp_path, node, camera(), options=("--mirror", "neighbours"))
    assert run.returncode == 3 and "mirrored-line" in run.stderr
    _, _, record = draw(tmp_path, node.copy(), camera(), options=("--mirror", "neighbours", "--leave-out", "mirrored-line"))
    assert record["left_out"]["mirrored-line"]

    # A line across its way by four pixels while the shutter is open: as filmed, for half of the shutter, and held to twice its width.
    def moving(blur, smear):
        t = Table(2, step=FLICKS_PER_SECOND // 60)
        t.sampled("at", 3, "place")
        t.sample({"at": np.array([[(-9, -2, 0), (9, -2, 0)], [(-9, 2, 0), (9, 2, 0)]], np.float32)}, count=2)
        return picture(Lines(t, place="at", most_smear=smear), t, stroke_width=1.0, emission=(.5, .5, .5), motion_blur=blur,
                       options=("--shutter", "exact", "--instants", "256", "--angle", "360"))[0][:, 4, 0]

    rows = np.abs((np.arange(1600) + .5) / 200 - 4)
    for blur, smear, way in ((1.0, 0.0, 4), (.5, 0.0, 2), (1.0, 2.0, 2), (.5, 1.0, 1), (0.0, 0.0, 0)):
        share = np.clip((way / 2 + .5 - rows) / max(way, 1e-9), 0, min(1, 1 / max(way, 1e-9)))
        assert np.allclose(moving(blur, smear), shown(.5 * share.reshape(8, 200).mean(1)), atol=8e-3), (blur, smear)


def test_the_finish(tmp_path):
    # An even sheet: twice the light, and more contrast about a middle grey. What is fixed to the frame lies over it as it is.
    import palladion as P

    def drawn(caption=None, options=(), comes=None, **words):
        scene = P.Scene(fps=60, background=(0.0, 0.0, 0.0), fill_light=0)
        scene.camera.finish = None  # whatever a lit scene has where nobody says otherwise
        if words:
            scene.camera.set(**words)
        scene.add(*(P.Mobject(n) for n in (sheet(), sun(), camera())))
        if caption is not None:
            scene.add(caption())
        if comes:
            scene.play(scene.camera.animate.set(**comes))
        else:
            scene.timeline = Wait(1.0, key="length")
        wire, package, out = tmp_path / "a.wire", tmp_path / "a.pldn", tmp_path / "out"
        wire.write_bytes(scene.to_wire())
        subprocess.run([os.environ["PLD_IR"], "build", wire, "-o", package], check=True)
        run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--size", "32x18", "--threads", "2", "--out", out, "--surface", "matte", "--look", "none", *options],
                             capture_output=True, text=True)
        assert run.returncode == 0, run.stderr
        return np.fromfile(out / "picture.f32", "f4").reshape(-1, 32, 3), json.loads((out / "record.json").read_text()), out

    light = 0.5 * 2 / math.pi
    seen, record, _ = drawn(exposure=1, contrast=1.3, contrast_around=.18)
    a, z = encoded(2 * light), encoded(.18)
    odds = (a / (1 - a)) ** 1.3 * (z / (1 - z)) ** -.3
    assert np.allclose(seen, odds / (1 + odds), atol=1e-4)
    assert record["finish"]["is"] == "finish-2" and record["finish"]["exposure"] == 2 and "finish" not in record["left_out"]
    given, record, _ = drawn(saturation=0, options=("--finish", "exposure=2,contrast=1.3"))  # in place of the scene's own
    assert np.array_equal(given, seen) and record["finish"]["given"] == "--finish"
    seen, record, _ = drawn(exposure=1, contrast=1.3, options=("--leave-out", "finish"))
    assert np.allclose(seen, encoded(light), atol=1e-4) and record["finish"]["is"] == "left out"
    assert drawn()[1]["finish"]["is"] == "none"
    # One that begins within the shutter: this frame has it at rest.
    seen, record, _ = drawn(options=("--shutter", "4"), comes={"exposure": 3})
    assert np.allclose(seen, encoded(light), atol=1e-4) and record["finish"]["is"] == "finish-2" and record["finish"]["exposure"] == 1
    # On PQ what is above white bends by the page's numbers, and where no finish is said it is cut off at the peak.
    pq = ("--output", "pq")
    seen, record, out = drawn(exposure=math.log2(3 / light), options=pq)
    assert np.allclose(seen, encoded(3.013054), atol=1e-4) and record["output"] == "pq"
    nits = lambda v: (np.maximum(v ** (32 / 2523) - 107 / 128, 0) / (2413 / 128 - 2392 / 128 * v ** (32 / 2523))) ** (16384 / 2610) * 1e4
    assert np.allclose(nits(np.fromfile(out / "pq.f32", "f4")), 3.013054 * 203, rtol=2e-3)
    assert np.allclose(drawn(options=pq)[0], encoded(light), atol=1e-4)
    # A word that is said and at rest for all time is no finish, on PQ either.
    assert drawn(options=pq, bloom=0)[1]["finish"]["is"] == "none"
    # A drawing brighter than white, of which an eighth is shown; and it glows.
    lamp = lambda: square((1, 1, 1)).set_brightness(4)
    seen, _, _ = drawn(lamp, exposure=-3)
    assert np.allclose(seen[9, 16], encoded(.5), atol=1e-4) and np.allclose(seen[0, 0], encoded(light / 8), atol=1e-4)
    glow = drawn(lamp, bloom=1)[0]
    assert glow[9, 16].min() > .999 and glow[9, 19].min() > encoded(light) + .01
    caption = lambda: square((0.2, 0.6, 0.4)).fix_in_frame()
    seen, _, _ = drawn(caption, exposure=-3)
    assert np.allclose(seen[9, 16], [.2, .6, .4], atol=1e-5) and np.allclose(seen[0, 0], encoded(light / 8), atol=1e-4)
    # Half a black that is fixed to the frame, over a lamp of four times white: over the bend in a scene that has a finish at some time, also as it begins.
    dark = lambda: P.VGroup(square((1, 1, 1)).set_brightness(4), square((0, 0, 0), .5, "dark").fix_in_frame())
    assert np.allclose(drawn(dark, comes={"saturation": 1.5})[0][9, 16], .5, atol=1e-3)  # as it begins
    assert np.allclose(drawn(dark, saturation=1.0001)[0][9, 16], .5, atol=1e-3)
    # A frame in two parts, finished together: the same as whole, as far as the points of the two are the same.
    whole, _, _ = drawn(caption, bloom=1, bloom_from=.1, halation=1)
    parts = []
    for y in (0, 9):
        _, record, out = drawn(caption, bloom=1, bloom_from=.1, halation=1, options=("--crop", f"0,{y},32x9"))
        assert record["finish"]["is"].startswith("not laid")
        parts.append({f.name: f.read_bytes() for f in (out / "unfinished").iterdir()})
    both = tmp_path / "both" / "unfinished"
    both.mkdir(parents=True)
    for name, data in parts[0].items():
        (both / name).write_bytes(data if name == "about.txt" else data + parts[1][name])
    subprocess.run([os.environ["PLD_EXACT_FRAME"], "--finish-of", tmp_path / "both", "--out", tmp_path / "joined"], check=True)
    assert np.allclose(np.fromfile(tmp_path / "joined" / "picture.f32", "f4").reshape(-1, 32, 3), whole, atol=1e-3)
    # Parts whose numbers mean something else, by their form's number, are not finished.
    said = (both / "about.txt").read_text()
    for other, why in ((said.replace("parts 4", "parts 1"), "in form 1"), (said.split("\n", 1)[1], "without a form's number")):
        (both / "about.txt").write_text(other)
        run = subprocess.run([os.environ["PLD_EXACT_FRAME"], "--finish-of", tmp_path / "both", "--out", tmp_path / "joined"], capture_output=True, text=True)
        assert run.returncode == 1 and why in run.stderr and "draw them again" in run.stderr, run.stderr
    (both / "about.txt").write_text(said)
    (both / "value.f32").write_bytes(parts[0]["value.f32"])  # a part is missing
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], "--finish-of", tmp_path / "both", "--out", tmp_path / "joined"], capture_output=True)
    assert run.returncode


def beside_the_edge(shares, sums, insides):
    """What is spread, with what is missing past the frame's edge made up for: as bright as the widest finds it, as far as the narrower do."""
    far = sums[-1] / insides[-1]
    near = far.copy()
    for s, i in zip(sums[:-1], insides[:-1]):
        t = np.clip(np.divide(s / i, far, out=np.zeros_like(far), where=far != 0), 0, 1)
        near *= t * (2 - t)
    return sum(share * (s + (1 - i) * near) for share, s, i in zip(shares, sums, insides))


def finished(lights, words, size, pq=False):
    """The finish's page by itself, for even rectangles that lie apart on black: `lights` are colours as sRGB has them, times what light,
    the pixels from (x0, y0) to (x1, y1) of each, and for how much of the shutter it is there (1). No outcome of the renderer is in it."""
    w, h = size
    b, f, k = .28 * words.get("bloom", 0), words.get("bloom_from", 1), .15 * words.get("halation", 0)
    e = 2 ** words.get("exposure", 0)
    enc = lambda v: np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, .0031308) ** (1 / 2.4) - .055)
    dec = lambda v: np.where(v <= .04045, v / 12.92, ((np.maximum(v, .04045) + .055) / 1.055) ** 2.4)
    covers = lambda a, z, n: np.clip(np.minimum(np.arange(n) + 1, z) - np.maximum(np.arange(n), a), 0, 1)
    erf = np.vectorize(math.erf)
    fine = (np.arange(64) + .5) / 64

    def along(a, z, n, s):  # of the Gaussian about each place of a pixel, what lies between a and z: the mean over the pixel
        at = np.arange(n)[:, None] + fine
        return ((erf((z - at) / (s * 2 ** .5)) - erf((a - at) / (s * 2 ** .5))) / 2).mean(1)

    kBloom, kHalation = ((5, .4), (22, .33), (95, .27)), ((7, .7), (20, .3))
    spread = {widths: [np.zeros((h, w, 3)) for _ in widths] for widths in (kBloom, kHalation)}
    x = np.zeros((h, w, 3))
    for color, (x0, y0, x1, y1), *some in lights:
        there = some[0] if some else 1
        whole = dec(np.array(color)) * e  # what each place shows
        cover = covers(y0, y1, h)[:, None] * covers(x0, x1, w)[None]
        x += there * dec(cover[..., None] * np.array(color)) * e
        m = whole.max()
        g, r = there * whole * max(m - f, 0) / m, there * max(m - max(f, 1), 0)
        x -= b * cover[..., None] * g
        for much, light, widths in ((b, g, kBloom), (k, r * np.array([1, .22, .04]), kHalation)):
            came = lambda s: along(y0, y1, h, s)[:, None] * along(x0, x1, w, s)[None]
            for (wide, share), sum_ in zip(widths, spread[widths]):
                sum_ += much * came(wide / 1080 * h)[..., None] * light
    for widths, sums in spread.items():
        insides = [(along(0, h, h, wide / 1080 * h)[:, None] * along(0, w, w, wide / 1080 * h)[None])[..., None] for wide, _ in widths]
        x += beside_the_edge([share for _, share in widths], sums, insides)
    c, z = words.get("contrast", 1), words.get("contrast_around", .18)
    if c > 1:
        a, j = enc(x), float(enc(np.array(z)))
        held = np.clip(a, 1e-9, 1 - 1e-9)
        o = (held / (1 - held)) ** c * (j / (1 - j)) ** (1 - c)
        x = np.where((a > 0) & (a < 1), dec(o / (1 + o)), x)
    y = (x @ [.2126, .7152, .0722])[..., None]
    x = y + words.get("saturation", 1) * (x - y)
    return finish_alone(x, pq)


def finish_alone(x, pq=False):
    """The end of the finish: what is above white bends, and light becomes sRGB's values; on PQ over Rec. 2020's primaries, up to 1000 of 203 nits."""
    enc = lambda v: np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, .0031308) ** (1 / 2.4) - .055)
    peak = 1000 / 203 if pq else 1
    if pq:
        x = x @ np.array([[.627404, .329283, .043313], [.069097, .919540, .011362], [.016391, .088013, .895595]]).T
    late = lambda v: v / (1 + (v / (peak - 1)) ** 4) ** .25 if pq else 0 * v
    m = x.max(-1, keepdims=True)
    o = np.maximum(m - 1, 0)
    u = np.maximum(x, 0)
    keep = .5 * np.exp(-o / 3)
    a = u + .035 * o * np.exp(-o / 40)
    top = 1 + late(o)
    held = top * (1 - (1 - u / np.where(m > 0, m, 1)) * np.exp(-.35 * (np.maximum(m, 1) / top - 1)))
    bent = (1 - keep) * np.where(a <= 1, a, 1 + late(np.maximum(a - 1, 0))) + keep * held
    return enc(np.clip(np.where(m > 1, bent, x), 0, peak))


def without_3d(tmp_path, size, content, options=(), play=None, **words):
    """A picture of what lies flat, or in the world, on black, its record and errors; or the run that refused it."""
    import palladion as P

    scene = P.Scene(fps=60, background=(0.0, 0.0, 0.0), fill_light=0)
    if words:
        scene.camera.set(**words)
    scene.add(*content)
    if play:
        scene.play(*play(scene))
    else:
        scene.timeline = Wait(1.0, key="length")
    wire, package, out = tmp_path / "a.wire", tmp_path / "a.pldn", tmp_path / "out"
    wire.write_bytes(scene.to_wire())
    subprocess.run([os.environ["PLD_IR"], "build", wire, "-o", package], check=True)
    run = subprocess.run([os.environ["PLD_EXACT_FRAME"], package, "--frame", "0", "--size", "%dx%d" % size, "--threads", "4", "--out", out, *options], capture_output=True, text=True)
    if run.returncode:
        return run, None, None
    return np.fromfile(out / "picture.f32", "f4").reshape(-1, size[0], 3), json.loads((out / "record.json").read_text()), np.fromfile(out / "error.f32", "f4")


def test_the_finish_of_a_frame_without_3d(tmp_path):
    import palladion as P

    size = (96, 54)  # 6.75 pixels a unit
    drawn = functools.partial(without_3d, tmp_path, size)

    def box(color, at, key, light=1.0):
        s = square(color, key=key).move_to((*at, 0))
        return s.set_brightness(light) if light != 1 else s
    where = lambda x, y: (48 + 6.75 * (x - 1), 27 - 6.75 * (y + 1), 48 + 6.75 * (x + 1), 27 - 6.75 * (y - 1))
    lamp = float(encoded(4.0))
    lights = [((1.0, 0.6, 0.2), where(-4.2, .3)), ((lamp,) * 3, where(2.1, -1.1)), ((0.3, 0.4, 0.5), where(5.5, 2.4))]
    content = lambda: [box((1.0, 0.6, 0.2), (-4.2, .3), "a"), box((1.0, 1.0, 1.0), (2.1, -1.1), "b", 4.0), box((0.3, 0.4, 0.5), (5.5, 2.4), "c")]
    for words in (dict(bloom=1, bloom_from=.6), dict(bloom=2, bloom_from=0, halation=1, exposure=.5), dict(halation=2), dict(bloom=1, bloom_from=.6, contrast=1.175, contrast_around=.214, saturation=1.075, exposure=-1),
                  dict(exposure=-2)):
        seen, record, error = drawn(content(), **words)
        off = 255 * np.abs(seen - finished(lights, words, size))
        assert off.max() < .2, (words, off.max(), np.unravel_index(off.argmax(), off.shape))
        assert record["finish"]["is"] == "finish-2" and record["flat"] and error.max() < .5, (words, error.max())
    # A caption lies over it as it is, in a frame of several instants too.
    caption = lambda: square((0.2, 0.6, 0.4), key="caption").move_to((-4.2, .3, 0)).fix_in_frame()
    seen = drawn([*content(), caption()], bloom=1, bloom_from=.6, options=("--shutter", "4"))[0]
    expected = finished(lights, dict(bloom=1, bloom_from=.6), size)
    assert np.allclose(seen[25, 19], [.2, .6, .4], atol=1e-5) and np.allclose(seen[:, 40:], expected[:, 40:], atol=4e-4)
    # The shutter averages what is given and what is taken: a lamp that goes eight units in a frame is at two places in two steps, a quarter and three quarters of the way.
    mover = box((1.0, 1.0, 1.0), (-1, 0), "b", 4.0)
    words = dict(bloom=1, bloom_from=1, exposure=-1)
    seen = drawn([mover], options=("--shutter", "2"), play=lambda scene: [mover.animate(run_time=1 / 60, rate_func=P.linear).shift((8, 0, 0))], **words)[0]
    assert np.abs(seen - finished([((lamp,) * 3, where(1, 0), .5), ((lamp,) * 3, where(5, 0), .5)], words, size)).max() * 255 < .2
    # In two parts, finished together, it is the same as whole.
    words = dict(bloom=1, bloom_from=.6, halation=1)
    whole = drawn([*content(), caption()], **words)[0]
    both = tmp_path / "both" / "unfinished"
    both.mkdir(parents=True)
    for y in (0, 27):
        _, record, _ = drawn([*content(), caption()], options=("--crop", f"0,{y},96x27"), **words)
        assert record["finish"]["is"].startswith("not laid")
        for f in (tmp_path / "out" / "unfinished").iterdir():
            (both / f.name).write_bytes(f.read_bytes() if f.name == "about.txt" or y == 0 else (both / f.name).read_bytes() + f.read_bytes())
    subprocess.run([os.environ["PLD_EXACT_FRAME"], "--finish-of", tmp_path / "both", "--out", tmp_path / "joined"], check=True)
    assert np.allclose(np.fromfile(tmp_path / "joined" / "picture.f32", "f4").reshape(-1, 96, 3), whole, atol=1e-5)
    # What it shows of a drawing elsewhere, not blurred, is the caption's own; and one that keeps still over what moves is one picture.
    shows = square((1.0, 1.0, 1.0), key="shows").move_to((-4.2, .3, 0)).fix_in_frame()
    source = square((0.2, 0.6, 0.4), key="source").move_to((-4.2, .3, 0))
    source.node.group_part = fb.Part.Source
    soft = SoftPicture(source.node)
    soft.blur_sigma = (0.0, 0.0)
    shows.node.fill_paint = PaintUse(soft)
    seen = drawn([content()[1], source, Mobject(soft), shows], exposure=-1)
    assert seen[1] is not None, seen[0].stderr
    assert np.allclose(seen[0][25, 19], [.2, .6, .4], atol=1e-4)
    mover = box((1.0, 1.0, 1.0), (2, 0), "b")
    play = lambda scene: [mover.animate(run_time=1 / 60, rate_func=P.linear).shift((3, 0, 0))]
    part = drawn([mover, caption()], play=play, exposure=-1, options=("--shutter", "4", "--crop", "0,0,96x27"))
    assert part[1] is not None, part[0].stderr
    # One that is at rest at this moment is none, though it comes later.
    later = drawn([content()[0], content()[2]], play=lambda scene: [scene.camera.animate(run_time=1).set(exposure=1)])
    assert later[1] is not None, later[0].stderr
    assert later[1].get("finish") is None and np.allclose(later[0], finished([lights[0], lights[2]], {}, size), atol=1e-4)
    # A caption lies over a layer in the world wherever it stands among the nodes.
    hills = box((0.3, 0.4, 0.5), (-4.2, .3), "hills").at_distance(10)
    seen = drawn([caption(), hills], exposure=-1)
    assert seen[1] is not None, seen[0].stderr
    assert np.allclose(seen[0][25, 19], [.2, .6, .4], atol=1e-4)
    # Without one: only a layer in the world and what a finish lets shine may be brighter than white.
    dull = [content()[0], content()[2]]
    seen, record, _ = drawn(dull)
    assert record.get("finish") is None and np.allclose(seen, finished([lights[0], lights[2]], {}, size), atol=1e-4)


def test_a_frame_without_3d_on_pq(tmp_path):
    size = (128, 72)  # 9 pixels a unit, so that edges lie between pixels
    where = lambda x, y: (64 + 9 * (x - 1), 36 - 9 * (y + 1), 64 + 9 * (x + 1), 36 - 9 * (y - 1))
    box = lambda color, at, key: square(color, key=key).move_to((*at, 0))
    pq = lambda code: (lambda l: ((3424 / 4096 + 2413 / 128 * l) / (1 + 2392 / 128 * l)) ** (2523 / 32))(
        (np.where(code <= .04045, code / 12.92, ((np.maximum(code, .04045) + .055) / 1.055) ** 2.4) * 203 / 10000) ** (2610 / 16384))
    orange, lamp = ((1.0, 0.6, 0.2), where(-4, 0)), ((float(encoded(4.0)),) * 3, where(2, -1))
    options = ("--output", "pq")
    # Without a finish a colour is the same light over other primaries, and white is at 203 nits.
    for content, lights, words in (
            (lambda: [box((1.0, 0.6, 0.2), (-4, 0), "a"), box((1.0, 1.0, 1.0), (2, -1), "b")], [orange, ((1.0, 1.0, 1.0), where(2, -1))], {}),
            # A layer in the world may be brighter: up to 1000 nits, bent.
            (lambda: [box((1.0, 0.6, 0.2), (-4, 0), "a"), box((1.0, 1.0, 1.0), (2, -1), "b").set_brightness(4.0).at_distance(20)], [orange, lamp], {}),
            # So is what glows, and the glow; contrast goes by another curve there, which exact-3d's tests hold.
            (lambda: [box((1.0, 0.6, 0.2), (-4, 0), "a"), box((1.0, 1.0, 1.0), (2, -1), "b").set_brightness(4.0)], [orange, lamp], dict(bloom=1, bloom_from=.6, exposure=.5, saturation=1.2))):
        seen, record, error = without_3d(tmp_path, size, content(), options=options, **words)
        assert record is not None, seen.stderr
        expected = finished(lights, words, size, pq=True)
        off = 255 * np.abs(seen - expected)
        assert off.max() < .3 and error.max() < .6, (words, off.max(), np.unravel_index(off.argmax(), off.shape), error.max())
        assert record["output"] == "pq" and ("finish" in record) == bool(words)
        signal = np.fromfile(tmp_path / "out" / "pq.f32", "f4").reshape(-1, size[0], 3)
        assert np.allclose(signal, pq(expected), atol=2e-3)
    # What is fixed to the frame has the colour that it has anywhere.
    caption = square((0.2, 0.6, 0.4), key="caption").move_to((-4, 0, 0)).fix_in_frame()
    seen, record, _ = without_3d(tmp_path, size, [box((1.0, 0.6, 0.2), (-4, 0), "a"), caption], options=options, exposure=1)
    assert record is not None, seen.stderr
    assert np.allclose(seen[36, 28], finished([((.2, .6, .4), where(-4, 0))], {}, size, pq=True)[36, 28], atol=1e-4)


def test_a_caption_over_what_is_above_white(tmp_path):
    # In a scene that has a finish at some time it lies over what has been bent, in a frame where that is at rest too; in one that has none, on the light as it was, and what is still above white bends.
    size, lamp = (32, 18), float(encoded(4.0))
    later = lambda scene: [scene.camera.animate(run_time=1).set(exposure=1)]
    for pq, distance, words, play in itertools.product((False, True), (None, 20), ({}, dict(exposure=1e-6)), (None, later)):
        if distance is None and not words and not play:
            continue  # it ends at white by itself
        for cover in (.5, .1):
            shows = square((1.0, 1.0, 1.0), key="lamp").set_brightness(4.0)
            if distance:
                shows.at_distance(distance)
            seen, record, error = without_3d(tmp_path, size, [shows, square((0.0, 0.0, 0.0), cover, key="caption").fix_in_frame()], options=("--output", "pq") if pq else (), play=play, **words)
            assert record is not None, seen.stderr
            bent = tmp_path / "out" / "bent.f32"  # what a screen shows, where the picture itself goes on above white
            if bent.exists():
                seen = np.fromfile(bent, "f4").reshape(-1, size[0], 3)
                bent.unlink()
            light = lambda code: ((code + .055) / 1.055) ** 2.4 * np.ones((1, 1, 3))
            if words or play:
                below = light(np.minimum(finish_alone(light(lamp), pq), encoded(1000 / 203) if pq else 1))
                expected = encoded(light((1 - cover) * encoded(below)))
            else:
                expected = finish_alone(light((1 - cover) * lamp), pq)
            assert np.allclose(seen[9, 16], expected, atol=1e-3), (pq, distance, words, play, cover, seen[9, 16], expected)


def test_the_finish_over_layers_in_the_world(tmp_path):
    size = (128, 72)  # 9 pixels a unit, so that edges lie between pixels
    def box(color, at, key, light=1.0):
        s = square(color, key=key).move_to((*at, 0))
        return s.set_brightness(light) if light != 1 else s
    where = lambda x, y: (64 + 9 * (x - 1), 36 - 9 * (y + 1), 64 + 9 * (x + 1), 36 - 9 * (y - 1))
    lamp = float(encoded(4.0))
    words = dict(bloom=1, bloom_from=.6, halation=1, exposure=.5)
    # Sharp, a lamp in the world is as one that lies flat, beside a flat one.
    lights = [((1.0, 0.6, 0.2), where(-4, 0)), ((lamp,) * 3, where(2, -1))]
    seen, record, error = without_3d(tmp_path, size, [box((1.0, 0.6, 0.2), (-4, 0), "a"), box((1.0, 1.0, 1.0), (2, -1), "b", 4.0).at_distance(20)], **words)
    assert record is not None, seen.stderr
    off = 255 * np.abs(seen - finished(lights, words, size))
    assert off.max() < .3 and error.max() < .6, (off.max(), error.max())
    # Half as far as the focus is a lamp's light spread over a disc as wide as the aperture says, a unit, before any of it is given: held against
    # sums over small squares of the picture.
    seen, record, error = without_3d(tmp_path, size, [box((1.0, 1.0, 1.0), (2, -1), "b", 4.0).at_distance(20)], aperture=1.0, focus=10.0, **words)
    assert record is not None, seen.stderr
    n, e, b, k = 8, 2 ** .5, .28, .15
    x0, y0, x1, y1 = where(2, -1)
    x, y = (np.arange(size[0] * n) + .5) / n, (np.arange(size[1] * n) + .5) / n
    v = ((np.arange(4000) + .5) / 4000 * 2 - 1) * 4.5  # up the disc, and half its width there
    half = np.sqrt(4.5 ** 2 - v ** 2)[:, None]
    chords = np.maximum(np.minimum(x + half, x1) - np.maximum(x - half, x0), 0)
    h = 4 * e * ((y[:, None] + v > y0) & (y[:, None] + v < y1)).astype(float) @ chords / (2 * half.sum())
    mean = lambda v: v.reshape(size[1], n, size[0], n).mean((1, 3))
    def spread(v, widths):
        def came(v, s):
            def along(m):  # what comes from each square to the mean of a pixel
                table = np.array([math.erf((d + .5) / n / (s * 2 ** .5)) for d in range(-m * n, m * n)])  # by how many parts of a pixel it is away
                ends = table[np.arange(m * n)[:, None] - np.arange(m * n + 1)[None] + m * n]
                return ((ends[:, :-1] - ends[:, 1:]) / 2).reshape(m, n, -1).mean(1)
            by = [along(size[1]), along(size[0])]
            return by[0] @ v @ by[1].T, by[0].sum(1)[:, None] * by[1].sum(1)[None]
        return beside_the_edge([share for _, share in widths], *zip(*(came(v, wide / 1080 * size[1]) for wide, _ in widths)))
    g, r = np.maximum(h - .6, 0), np.maximum(h - 1, 0)
    glow = b * spread(g, ((5, .4), (22, .33), (95, .27))) + mean(h) - b * mean(g)
    halo = k * spread(r, ((7, .7), (20, .3)))
    light = np.stack([glow + halo, glow + .22 * halo, glow + .04 * halo], -1)
    expected = finish_alone(light)
    off = 255 * np.abs(seen - expected)
    assert off.max() < .2 and error.max() < .6, (off.max(), np.unravel_index(off.argmax(), off.shape), error.max())
    # Its middle keeps less than 4 times white, and the glow of all of it is less than the sharp one's.
    flat = finished([((lamp,) * 3, where(2, -1))], words, size)
    assert seen[27, 100].max() < flat[27, 100].max()
    # Glare would have its angles by the camera that sees them.
    assert without_3d(tmp_path, size, [box((1.0, 1.0, 1.0), (2, -1), "b", 4.0).at_distance(20)], options=("--crop", "0,0,128x1"), fov=.6, **words)[1] is not None
    told = dict(line.split(" ", 1) for line in (tmp_path / "out" / "unfinished" / "about.txt").read_text().splitlines()[:5])
    assert abs(float(told["half_tan"]) - math.tan(.3)) < 1e-9
