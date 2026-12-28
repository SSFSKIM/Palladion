"""`SVGMobject`: a file's parts as objects, found by what the file calls them."""

from __future__ import annotations

import base64
import hashlib
import os
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.glyphs.structure import TypesetToolProvider
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import set_measure_provider
from palladion.mobject.picture import _File, _found, _read, _size
from palladion.mobject.svg import SvgWarning, cubics
from palladion.shader.tests.test_effects import Wire
from palladion.three_d.tests.gltf_maker import png

ROOT = Path(__file__).resolve().parents[4]
WALKER = Path(__file__).parent / "data" / "walker.svg"


@pytest.fixture(autouse=True)
def tool():
    tool = next((p for p in (ROOT / "build" / d / "bin" / "pld-measure" for d in ("release", "debug")) if p.exists()), None)
    if tool is None:
        if os.environ.get("PALLADION_REQUIRE_TYPESET_TOOL"):
            pytest.fail("pld-measure is not built")
        pytest.skip("pld-measure is not built")
    previous = set_measure_provider(TypesetToolProvider(tool))
    yield
    set_measure_provider(previous)


@pytest.fixture
def fox(tool):
    return P.SVGMobject(WALKER, height=4)


def svg(tmp_path, body: str) -> Path:
    path = tmp_path / "art.svg"
    path.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">{body}</svg>')
    return path


def test_an_outline_becomes_manims_curves() -> None:
    points = np.array([[0, 0], [3, 0], [3, 3], [9, 9], [10, 12], [13, 9]], float)
    got, breaks = cubics(np.array([0, 1, 1, 4, 0, 2]), points)
    assert breaks == (12,) and np.allclose(got[8:12], [[3, 3, 0], [2, 2, 0], [1, 1, 0], [0, 0, 0]])
    assert np.allclose(got[12:], [[9, 9, 0], [9 + 2 / 3, 11, 0], [11, 11, 0], [13, 9, 0]])


def test_parts_are_found_by_what_the_file_calls_them(fox) -> None:
    arm = fox["arm"]
    assert fox["left arm"] is arm and isinstance(arm, P.Layer) and arm["hand"] is fox["hand"]
    assert fox["upper"].node.parent is arm.node and fox["torso"].get_fill_color().radial is False
    fur = fox.select(".fur")
    assert isinstance(fur, P.VGroup) and fox["torso"] in list(fur) and len(fur) == 3
    assert list(fox.select("#arm circle")) == [fox["hand"][0]] and list(fox.select("g > g")) == [arm, fox["hand"]]
    assert list(fox.select("rect.main, #box")) == [fox["torso"], fox["box"]]
    with pytest.raises(KeyError, match="near it: 'smile'"):
        fox["smil"]
    with pytest.raises(KeyError, match="select"):
        fox["main"]
    with pytest.raises(KeyError):
        fox.select(".nothing")
    with pytest.raises(ValueError, match="selector"):
        fox.select("a:hover")
    assert fox[0] is fox["torso"] and fox["smile"] not in list(fox)
    tree = str(fox.parts())
    assert "g #arm layer 'left arm'" in tree and "path #smile  " not in tree and "hidden" in tree


def test_the_tree_says_the_sizes_the_parts_say_themselves(fox) -> None:
    fox["arm"].rotate(.5), fox["hand"].scale(1.3), fox.shift(P.RIGHT)
    turn = P.ValueTracker(0)
    fox["box"].add_updater(lambda m: m.move_to([turn.get_value(), 0, 0]))
    tree = fox.parts()
    lines = str(tree).splitlines()
    for m, line in zip([fox, *tree], lines, strict=True):
        try:
            x, y = (float(v) for v in m.get_center()[:2])
            assert line.endswith(f"  {float(m.width):.3g} x {float(m.height):.3g} at ({x:.3g}, {y:.3g})"), line
        except (TypeError, ValueError):
            assert line.endswith("  ")


def test_a_part_moves_with_what_holds_it_and_alone(fox) -> None:
    assert 4 <= fox.height < 4.1  # a clip cuts what is seen, and no box
    arm, hand = fox["arm"], fox["hand"]
    shoulder, at = arm["upper"].get_corner(P.UL), hand.get_center()
    fox.shift(P.RIGHT)
    assert np.allclose(hand.get_center(), at + P.RIGHT)
    arm.rotate(90 * P.DEGREES, about_point=shoulder + P.RIGHT)
    turned = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) @ (at - shoulder)
    assert np.allclose(hand.get_center(), shoulder + P.RIGHT + turned)
    torso = fox["torso"]
    place = torso.node.fill_paint.place
    torso.shift(P.UP)
    moved = np.array(torso.node.fill_paint.place) - np.array(place)
    assert np.allclose(moved[:4], 0) and np.hypot(*moved[4:]) > .1
    other = fox.copy()
    assert other["arm"] is not arm and np.allclose(other["hand"].get_center(), hand.get_center())
    assert other["torso"].node.fill_paint.node.parent is other["torso"].node


def test_what_is_drawn_beside_a_part_goes_with_it(fox) -> None:
    def shadow(box):
        """The shadow in the box's own layer, and what it is of."""
        (soft,), (graphic,) = box[0]._laid_under, box.submobjects
        assert isinstance(soft, N.WholePicture) and box.node.children == [soft, graphic.node]
        assert soft.fill_paint.node.source is graphic.node
        return soft

    box = fox["box"]
    a, b, c = shadow(box), shadow(fox.copy()["box"]), shadow(box.copy())
    assert a is not b and b is not c and c is not a


def test_a_film_of_its_parts(fox) -> None:
    scene = P.Scene()
    head, arm = fox["head"], fox["arm"]
    assert head.clip is not None and head.clip.node.group_part == fb.Part.Clip
    scene.play(P.FadeIn(fox))
    scene.play(P.Rotate(arm, 40 * P.DEGREES, about_point=arm["upper"].get_left()), fox.animate.shift(2 * P.RIGHT))
    scene.play(fox.select(".fur").animate.set_fill("#7a8ba8"), P.FadeOut(fox["mouth"]), P.FadeIn(fox["smile"]))
    scene.play(head.clip.animate.scale(1.5))
    scene.play(P.FadeOut(fox["box"]), fox.animate.set_opacity(.5))
    assert scene.to_wire() and scene.to_wire(at=2.5)


def test_the_whole_file_painted_and_what_could_not_be_carried(tmp_path) -> None:
    flat = P.SVGMobject(WALKER, fill_color=P.BLUE, stroke_width=0)
    assert all(s.get_fill_color() == P.BLUE for s in flat)
    odd = svg(tmp_path, '<rect id="r" width="40" height="40"/><foreignObject width="9" height="9"/>')
    with pytest.warns(SvgWarning, match="foreignObject"):
        P.SVGMobject(odd)
    with pytest.raises(ValueError, match="foreignObject"):
        P.SVGMobject(odd, strict=True)
    with pytest.raises(FileNotFoundError, match="beside the script"):
        P.SVGMobject("no-such.svg")


def test_a_picture_file_and_an_array_of_pixels(tmp_path) -> None:
    pixels = np.arange(5 * 7 * 4, dtype=np.uint8).reshape(5, 7, 4) | 1
    pixels[:, :, 3] = 255
    path = tmp_path / "small.png"
    path.write_bytes(png(pixels))
    a = P.ImageMobject(path, height=2.5)
    assert np.array_equal(a.get_pixel_array(), pixels) and (a.width, a.height) == (3.5, 2.5)
    b = P.ImageMobject(pixels[:, :, :3] / 255., width=7)
    assert np.array_equal(b.get_pixel_array(), pixels) and b.height == 5
    assert b.copy().get_pixel_array() is b.get_pixel_array() and b.copy().node.fill_paint.node.parent is not b.node
    scene = P.Scene()
    b.set_color(P.RED).set_shadow()
    scene.play(P.FadeIn(P.Layer(a, clip=P.Circle(1))), P.FadeIn(b))
    scene.play(b.animate.rotate(1).set_opacity(.5))
    assert scene.to_wire() and scene.to_wire(at=1.5)
    with pytest.raises(ValueError, match="SVGMobject"):
        P.ImageMobject(WALKER)
    with pytest.raises(ValueError, match="shape"):
        P.ImageMobject(np.zeros((2, 2, 2)))


def test_a_picture_is_as_large_as_its_file_says(tmp_path) -> None:
    ffmpeg = shutil.which("ffmpeg") or pytest.skip("no ffmpeg")
    (tmp_path / "a.png").write_bytes(png(np.arange(37 * 60 * 4, dtype=np.uint32).astype(np.uint8).reshape(37, 60, 4)))
    for name in ("a.png", "a.gif", "a.jpg"):
        if name != "a.png":
            subprocess.run([ffmpeg, "-v", "error", "-i", tmp_path / "a.png", tmp_path / name], check=True)
        file = _found(tmp_path / name)
        assert _size(file) == (60, 37) and _read([file])[0].shape == (37, 60, 4)
    riff = b"RIFF....WEBP"
    for data in (riff + b"VP8X" + bytes(8) + bytes([59, 0, 0, 36, 0, 0]),
                 riff + b"VP8L" + bytes(4) + b"\x2f" + (59 | 36 << 14).to_bytes(4, "little") + bytes(9),
                 riff + b"VP8 " + bytes(7) + b"\x9d\x01\x2a" + struct.pack("<HH", 60, 37 | 1 << 14)):
        assert _size(_File("a.webp", data, "webp", ("", 0))) == (60, 37)
        assert _size(_File("a.webp", data[:25], "webp", ("", 0))) is None


def test_the_pixels_of_a_file_are_read_when_they_are_asked_for_and_once(tmp_path, monkeypatch) -> None:
    rng, asked = np.random.default_rng(3), []
    many = [rng.integers(0, 256, (6, 9, 4), np.uint8) for _ in range(5)]
    for k, a in enumerate(many):
        (tmp_path / f"{k}.png").write_bytes(png(a))
    vector = TypesetToolProvider._vector
    monkeypatch.setattr(TypesetToolProvider, "_vector", lambda self, name, *a: (asked.append(name), vector(self, name, *a))[1])
    whole = [P.ImageMobject(tmp_path / f"{k}.png", height=1) for k in range(5)]
    again = P.ImageMobject(tmp_path / "0.png", height=1)  # the same file, some of it, and its colours turned over
    part, other = P.ImageMobject(tmp_path / "0.png", crop=(2, 1, 4, 3)), P.ImageMobject(tmp_path / "0.png", invert=True)
    with pytest.raises(ValueError, match="9 by 6"):
        P.ImageMobject(tmp_path / "0.png", crop=(6, 1, 4, 3))
    assert (whole[0].width, part._whole) == (1.5, (2, 1, 4, 3)) and not asked
    unseen = whole.pop()
    scene = P.Scene()
    scene.add(*whole, again, part, other, whole[1].copy())
    wire = scene.to_wire()
    assert len(asked) == 4 and scene.to_wire() == wire and len(asked) == 4
    for a, m in zip(many, whole):
        assert np.array_equal(m.get_pixel_array(), a) and not m.get_pixel_array().flags.writeable and a.tobytes() in wire
    assert np.array_equal(part.get_pixel_array(), many[0][1:4, 2:6])
    strip = P.ImageMobject(tmp_path / "0.png", crop=(0, 1, 9, 2)).get_pixel_array()  # it doesn't hold the whole sheet
    assert np.array_equal(strip, many[0][1:3]) and strip.flags.owndata and len(asked) == 5
    assert P.ImageMobject(many[0], crop=(0, 1, 9, 2)).get_pixel_array().flags.owndata
    assert np.array_equal(other.get_pixel_array(), np.dstack([255 - many[0][:, :, :3], many[0][:, :, 3]]))
    assert len(asked) == 5 and np.array_equal(unseen.get_pixel_array(), many[4]) and len(asked) == 6


def pictures_of(scene) -> tuple[Wire, list, list]:
    """A scene's wire, its images that are files, as (digest, width, height, left, top, opaque), and those that are pixels."""
    w = Wire(scene)
    held = sorted({w.table(i, fb.ImagePaint).Data().Index() for i, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.ImagePaint})
    images = [fb.ImageData.GetRootAs(w.wire.resources[k][1]) for k in held]
    files = [(i.File().BytesAsNumpy().tobytes().hex(), i.Width(), i.Height(), i.Left(), i.Top(), i.Opaque()) for i in images if i.File() is not None]
    return w, files, [i for i in images if i.File() is None]


def test_the_package_names_a_pictures_file_where_that_is_smaller(tmp_path, monkeypatch) -> None:
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "store"))
    asked = []
    vector = TypesetToolProvider._vector
    monkeypatch.setattr(TypesetToolProvider, "_vector", lambda self, name, *a: (asked.append(name), vector(self, name, *a))[1])
    whole = np.zeros((300, 400, 4), np.uint8)
    whole[150:250, 100:180] = 200, 90, 30, 255
    (tmp_path / "one.png").write_bytes(file := png(whole))
    (tmp_path / "full.png").write_bytes(full := png(np.full((64, 64, 4), 255, np.uint8)))
    one, filled = P.ImageMobject(tmp_path / "one.png", height=3), P.ImageMobject(tmp_path / "full.png")
    crop, turned = P.ImageMobject(tmp_path / "one.png", crop=(90, 140, 128, 128)), P.ImageMobject(tmp_path / "one.png", invert=True)
    scene = P.Scene()
    scene.add(one, filled, crop, turned, one.copy().fade_to(P.RED, .5))
    w, files, raw = pictures_of(scene)
    names = {hashlib.sha256(d).hexdigest(): (d, n) for d, n in ((file, "one.png"), (full, "full.png"))}
    of_one, of_full = names
    # Only what is painted, and a little about it, in whole blocks; where it lies in the file.
    assert sorted(files) == sorted([(of_one, 160, 160, 64, 128, False), (of_full, 64, 64, 0, 0, True), (of_one, 96, 128, 90, 140, False)])
    (raw,) = raw  # no file has its colours turned over
    assert raw.PixelsLength() == 4 * raw.Width() * raw.Height()
    before = len(asked)
    assert np.array_equal(one.get_pixel_array(), whole) and len(asked) <= before + 1
    # Each file once in the package's table and in the store, whole, and named as the script names it.
    package = fb.ScenePackage.GetRootAs(w.wire.ir)
    blobs = [package.Blobs(i) for i in range(package.BlobsLength())]
    said = {b.Digest().BytesAsNumpy().tobytes().hex(): b for b in blobs if b.Role() == b"picture"}
    assert said.keys() == names.keys()
    for digest, (data, name) in names.items():
        assert said[digest].Size() == len(data) and said[digest].Name().decode().endswith(name)
        blob = tmp_path / "store" / "sha256" / digest[:2] / digest
        assert blob.read_bytes() == data and blob.stat().st_mode & 0o777 == 0o444
    # What is written to the script's file later is another picture; the package keeps the one that it was made of.
    (tmp_path / "one.png").write_bytes(b"\0" * len(file))
    assert (tmp_path / "store" / "sha256" / of_one[:2] / of_one).read_bytes() == file


def test_a_picture_within_a_drawing_is_a_file_too(tmp_path, monkeypatch) -> None:
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "store"))
    whole = np.zeros((128, 128, 4), np.uint8)
    whole[:, :64] = 200, 90, 30, 255
    of = f"data:image/png;base64,{base64.b64encode(file := png(whole)).decode()}"
    (tmp_path / "two.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 10">' + "".join(
        f'<image x="{x}" width="10" height="10" href="{of}"/>' for x in (0, 10)) + "</svg>")
    drawing, scene = P.SVGMobject(tmp_path / "two.svg", height=3), P.Scene()
    scene.add(drawing, drawing.copy())
    w, files, raw = pictures_of(scene)
    digest = hashlib.sha256(file).hexdigest()
    assert files == [(digest, 128, 128, 0, 0, False)] and not raw
    package = fb.ScenePackage.GetRootAs(w.wire.ir)
    said = [b for b in map(package.Blobs, range(package.BlobsLength())) if b.Role() == b"picture"]
    assert len(said) == 1 and said[0].Size() == len(file) and said[0].Name().decode().startswith("a picture in ") and said[0].Name().endswith(b"two.svg")
    assert (tmp_path / "store" / "sha256" / digest[:2] / digest).read_bytes() == file


def test_the_parts_of_a_sheet_have_one_file(tmp_path, monkeypatch) -> None:
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "store"))
    sheet = np.random.default_rng(3).integers(0, 256, (128, 256, 4), np.uint8)  # what no compression makes smaller
    sheet[:, :, 3] = 255
    (tmp_path / "sheet.png").write_bytes(png(sheet))
    scene = P.Scene()  # one part of it, shown twice: its pixels are less than the file
    scene.add(*[P.ImageMobject(tmp_path / "sheet.png", crop=(0, 0, 64, 64)) for _ in range(2)])
    _, files, raw = pictures_of(scene)
    assert not files and all(i.PixelsAsNumpy().tobytes() == sheet[:64, :64].tobytes() for i in raw)
    sheet[64:] = 9, 9, 9, 255
    (tmp_path / "sheet.png").write_bytes(data := png(sheet))
    asked = []
    vector = TypesetToolProvider._vector
    monkeypatch.setattr(TypesetToolProvider, "_vector", lambda self, name, *a: (asked.append(name), vector(self, name, *a))[1])
    monkeypatch.setattr("palladion.results._AT_ONCE", 1)
    scene = P.Scene()  # all of them are more
    scene.add(*[P.ImageMobject(tmp_path / "sheet.png", crop=(64 * (k % 4), 64 * (k // 4), 64, 64)) for k in range(8)])
    _, files, raw = pictures_of(scene)
    assert len(asked) == 1  # though what may be decoded at a time is less than the sheet
    assert not raw and {f[3:5] for f in files} == {(64 * (k % 4), 64 * (k // 4)) for k in range(8)} and {f[0] for f in files} == {hashlib.sha256(data).hexdigest()}


def test_several_threads_may_ask_for_the_same_pixels(tmp_path) -> None:
    pictures = []
    for k in range(6):
        (tmp_path / f"{k}.png").write_bytes(png(np.full((40, 40, 4), k, np.uint8)))
        pictures.append(P.ImageMobject(tmp_path / f"{k}.png"))
    with ThreadPoolExecutor(12) as pool:
        got = list(pool.map(lambda k: pictures[k % 6].copy().get_pixel_array(), range(48)))
    assert all(a is got[k % 6] and a[0, 0, 0] == k % 6 for k, a in enumerate(got))


def test_a_picture_that_cannot_be_read_is_refused_at_its_line(tmp_path) -> None:
    whole = png(np.zeros((6, 9, 4), np.uint8))
    (tmp_path / "head.png").write_bytes(whole[:14])
    with pytest.raises(DiagnosticError, match="PICTURE_UNREADABLE.*head.png"):
        P.ImageMobject(tmp_path / "head.png")
    (tmp_path / "cut.png").write_bytes(whole[:45])
    scene = P.Scene()
    scene.add(P.ImageMobject(tmp_path / "cut.png"))
    line = sys._getframe().f_lineno - 1
    with pytest.raises(DiagnosticError, match="PICTURE_UNREADABLE.*cut.png") as e:
        scene.to_wire()
    assert (Path(e.value.file).name, e.value.line) == ("test_svg.py", line)


def test_a_picture_turns_and_mirrors_with_its_points() -> None:
    a = P.ImageMobject(np.zeros((2, 4, 3), np.uint8), height=2)
    assert a.node.fill_paint.place == (4, 0, 0, 2, -2, -1)
    a.rotate(P.PI/2)
    assert a.node.fill_paint.place == pytest.approx((0, 4, -2, 0, 1, -2))
    a.flip()
    assert a.node.fill_paint.place == pytest.approx((0, 4, 2, 0, -1, -2))
    scene = P.Scene()
    scene.add(a)
    scene.play(P.Indicate(a))
    scene.play(P.VGroup(a).animate.set_fill(P.RED, .5))
    scene.play(P.Transform(a, P.Square(fill_color=P.BLUE, fill_opacity=1)))  # as one shape, for a picture has no parts
    scene.to_wire()


def test_a_line_keeps_its_gradient_where_it_goes() -> None:
    from palladion.paint.node import affine

    line = np.array([[0, 0], [2., 2], [1, 1]])
    assert affine(line, line + [0, 1]) == pytest.approx((1, 0, 0, 1, 0, 1))
    assert affine(line, line @ np.array([[0, 1], [-1, 0]])) == pytest.approx((0, 1, -1, 0, 0, 0))


def test_a_picture_takes_a_layers_words() -> None:
    clip, mask = P.Circle(), P.Square()
    fox = P.SVGMobject(WALKER, clip=clip, mask=mask, blend="screen", opacity=.5)
    assert fox.clip is clip and fox.mask is mask and fox.get_opacity() == .5 and fox.node.blend == fb.BlendMode.Screen


def test_a_line_keeps_its_widths_with_its_points(tmp_path) -> None:
    art = svg(tmp_path, '<path id="line" fill="none" stroke="#000" stroke-width="4" data-widths="0 .5 1 1.5 .25" '
                        'd="M10 10C20 10 30 20 40 20L60 20"/><path id="even" stroke="#000" d="M10 50L60 50"/>')
    drawing = P.SVGMobject(art, height=4)
    line = drawing["line"]
    assert np.allclose(line.node.widths, [0, .5, 1, 1.5, .25]) and drawing["even"].node.widths is None
    copy = line.copy()  # out of the drawing's frame, so its points are written, all of them cubics
    line.rotate(.5).scale(2)
    for one in (line, copy):
        assert one.node.widths.size == one.node.points.size // 2
        assert np.allclose(one.node.widths, [0, .5, 1, 1.5, 1.5 - 1.25 / 3, .25 + 1.25 / 3, .25])
    line.reverse_points()
    assert np.allclose(line.node.widths, one.node.widths[::-1])
    line.insert_n_curves(2)
    assert np.allclose(line.node.widths[::3], [.25, .875, 1.5, .75, 0])
    with pytest.warns(SvgWarning, match="is even"):
        copy = copy.get_subcurve(.2, .6)
    assert copy.node.widths is None


def test_light_goes_with_a_shape_whose_curves_are_written_anew(tmp_path) -> None:
    """A shape's node has the file's own curves until an edit writes its points, all of them cubics."""
    drawing = P.SVGMobject(svg(tmp_path, '<path id="leaf" fill="#4a8" d="M10 10Q30 5 30 20L25 30Q5 30 10 10Z"/>'
                                         '<rect id="box" x="60" y="20" width="5" height="9"/>'), height=4)
    drawing.set_light(P.Lamp((3, 3)))
    for name in ("leaf", "box"):
        one = drawing[name]
        two = one.copy().shift(P.UP).scale(2)
        assert two.node.points.size != one.node.points.size and two.node.lit.body is one.node.lit.body
        a, b, c, d, e, f = two.node.lit.now(two.node)  # to the drawing as it was lit
        x, y = np.subtract(two.get_critical_point(P.UR), two.node.base("translation"))[:2]
        assert np.allclose((a * x + c * y + e, b * x + d * y + f), one.get_critical_point(P.UR)[:2], atol=1e-5)


def test_a_part_is_found_beside_a_formula(tmp_path) -> None:
    drawing = P.SVGMobject(svg(tmp_path, '<rect id="box" x="60" y="20" width="5" height="9"/>'), height=4)
    formula = P.MathTex("a", "+", "b")
    drawing.add(formula)
    assert drawing["box"] is drawing[0] and formula in drawing.submobjects
