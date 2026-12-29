"""`trace`: a picture as shapes, the file it writes beside the picture, and parts chosen by where they lie."""

from __future__ import annotations

import os
import struct
import warnings
import zlib
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.glyphs.structure import TypesetToolProvider
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import set_measure_provider
from palladion.mobject.trace import TraceWarning

ROOT = Path(__file__).resolve().parents[4]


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


def png(path: Path, pixels: np.ndarray) -> Path:
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    h, w = pixels.shape[:2]
    rows = b"".join(b"\0" + row.tobytes() for row in pixels.astype(np.uint8))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    return path


def discs(*all_, size=(160, 120)) -> np.ndarray:
    """Discs (x, y, radius, colour), the later over the earlier, on nothing."""
    w, h = size
    y, x = np.mgrid[:h, :w] + .5
    out = np.zeros((h, w, 4))
    for cx, cy, r, color in all_:
        cover = np.clip(r + .5 - np.hypot(x - cx, y - cy), 0, 1)[:, :, None]
        out[:, :, :3] = np.where(cover > 0, out[:, :, :3] * (1 - cover) * (out[:, :, 3:] > 0) + np.array(color) * np.maximum(cover, out[:, :, 3:] == 0),
                                 out[:, :, :3])
        out[:, :, 3:] = np.maximum(out[:, :, 3:], 255 * cover)
    return np.rint(out)


CREAM, INK, RED = (240, 225, 190), (40, 25, 20), (200, 40, 30)
HEAD = (60, 50, 40, CREAM), (45, 45, 7, INK), (75, 45, 7, INK), (60, 70, 9, RED)


@pytest.fixture
def head(tmp_path) -> Path:
    return png(tmp_path / "head.png", discs(*HEAD))


def test_a_picture_lies_where_the_image_of_it_would(head) -> None:
    traced, image = P.trace(head, height=6), P.ImageMobject(head, height=6)
    face = traced.select(".cream")
    assert image.get_center() == pytest.approx([0, 0, 0])
    # The face's middle is 20 pixels left of the picture's and 10 above it, at 20 pixels to the unit.
    assert face.get_center() == pytest.approx([-1, .5, 0], abs=.02) and face.width == pytest.approx(4, abs=.04)
    assert P.trace(head).select(".cream").width == pytest.approx(face.width * 8 * 120 / 1080 / 6)
    assert P.trace(head, width=8).select(".cream").width == pytest.approx(face.width)
    crop = P.trace(head, crop=(20, 10, 80, 80), height=4)
    assert crop.select(".cream").get_center() == pytest.approx([0, 0, 0], abs=.02)


def test_a_pixel_is_found_wherever_the_picture_goes(head) -> None:
    traced = P.trace(head, height=6)
    mouth = traced["red-1"]
    assert traced.at_pixel(80, 60) == pytest.approx([0, 0, 0]) and traced.at_pixel(60, 70) == pytest.approx(mouth.get_center(), abs=.02)
    crop = P.trace(head, height=6, crop=(20, 10, 80, 80))
    assert crop.at_pixel(60, 50) == pytest.approx([0, 0, 0]) and crop.at_pixel(20, 10) == pytest.approx([-3, 3, 0])
    traced.shift(2*P.RIGHT).rotate(.7).scale(.5)
    P.Layer(traced).shift(P.UP)
    middle = P.VGroup(*traced.select(".black")).get_center()
    for of in (traced, traced.copy()):
        assert of.at_pixel(60, 45) == pytest.approx(middle, abs=.02)
    with pytest.raises(ValueError, match="P.trace"):
        P.SVGMobject(Path(__file__).parent / "data" / "walker.svg").at_pixel(0, 0)


def test_its_family_with_points_are_its_shapes_and_each_goes_on_a_figure_by_itself(head) -> None:
    traced = P.trace(head, height=6).shift(P.RIGHT).scale(.5)
    drawn = traced.family_members_with_points()
    assert drawn == list(traced) and traced["areas"].family_members_with_points() == list(traced["areas"])
    layer = P.Layer(square := P.Square(), P.Layer(dot := P.Dot()))
    assert P.VGroup(layer).family_members_with_points() == [square, dot]
    mouth, eyes = traced["red-1"], traced.select(".black")
    man = P.Rig(joints={"low": (0, -1), "high": (0, 1)}, chains={"body": "low high"}).add(P.Square(2), on="body")
    was = [m.get_center() for m in (mouth, *eyes)]
    man.add(mouth, on="body").add(eyes, on="high")
    assert np.allclose([m.get_center() for m in (mouth, *eyes)], was) and not {id(mouth), *map(id, eyes)} & {id(m) for m in traced}
    man["low"].set_angle(P.PI / 2)
    assert np.linalg.norm(mouth.get_center() - was[0]) > .5
    face = man.add(traced, on="high") and traced["cream-1"]  # what is his already stays in its place in that, whoever names it
    man.add(P.VGroup(face), on="body")
    assert any(m is face for m in traced)


def test_its_parts_are_found_by_colour_and_by_place(head) -> None:
    traced = P.trace(head, height=6)
    assert isinstance(traced, P.SVGMobject) and [m.node.key for m in traced["areas"]][0] == "cream-1"
    eyes = traced.select(".black")
    assert len(eyes) == 2 and traced["black-1"] in list(eyes)
    left = P.Circle(.6).move_to([-1.75, .75, 0])
    assert list(traced.select(inside=left)) == [next(e for e in eyes if e.get_center()[0] < -1.5)]
    assert len(traced.select(inside=P.Circle(2.1).move_to([-1, .5, 0]))) == 4
    assert len(traced.select(".black", inside=P.Rectangle(width=9, height=6))) == 2
    # Where the picture has gone, its parts are.
    traced.shift(3*P.RIGHT).scale(.5)
    assert len(traced.select(inside=P.Circle(.4).move_to(next(iter(eyes))))) == 1
    with pytest.raises(KeyError, match="lies inside"):
        traced.select(inside=P.Dot([-6, -3, 0]))
    with pytest.raises(TypeError, match="inside=shape"):
        traced.select()
    scene = P.Scene()
    scene.play(P.FadeIn(traced))
    scene.play(traced.select(".red").animate.set_fill(P.BLUE))
    assert scene.to_wire()


def test_a_ring_holds_nothing_in_its_middle(head) -> None:
    traced = P.trace(head, height=6)
    ring = P.Difference(P.Circle(2.5).move_to([-1, .5, 0]), P.Circle(1.9).move_to([-1, .5, 0]))
    with pytest.raises(KeyError):
        traced.select(inside=ring)


def test_the_drawing_is_written_once_and_an_edited_one_kept(head) -> None:
    file = head.with_name("head.png.trace.svg")
    P.trace(head, height=6)
    first = file.read_bytes()
    assert b"traced from head.png (160 by 120 pixels)" in first
    stamp = file.stat().st_mtime_ns
    P.trace(head, height=3)  # the size is not the drawing's
    assert file.stat().st_mtime_ns == stamp
    # Told otherwise, or the picture changed: made anew.
    P.trace(head, colors=2)
    assert file.read_bytes() != first
    P.trace(head)
    assert file.read_bytes() == first
    edited = first.replace(b'id="red-1"', b'id="mouth"')
    file.write_bytes(edited)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        assert P.trace(head, height=6)["mouth"].width == pytest.approx(18 / 20, abs=.03)
    with pytest.warns(TraceWarning, match="head.png.trace.svg was edited"):
        P.trace(head, colors=2, height=6)["mouth"]
    png(head, discs(*HEAD[:2]))
    with pytest.warns(TraceWarning, match="Remove or rename"):
        P.trace(head)["mouth"]
    assert file.read_bytes() == edited
    # A drawing program that drops what it doesn't know leaves the author's own file too.
    bare = edited[edited.index(b"<svg"):]
    file.write_bytes(bare)
    with pytest.warns(TraceWarning, match="was edited"):
        P.trace(head)
    assert file.read_bytes() == bare
    file.write_bytes(bare.replace(b"data-traced", b"data-was"))
    os.utime(file, (1, 1))
    with pytest.warns(TraceWarning, match="is newer"):
        assert P.trace(head, height=6)["mouth"]


def test_line_ends_of_another_system_are_no_edit(head) -> None:
    P.trace(head)
    file = head.with_name("head.png.trace.svg")
    first = file.read_bytes()
    file.write_bytes(first.replace(b"\n", b"\r\n"))
    P.trace(head, colors=2)
    assert b"\r" not in file.read_bytes() and file.read_bytes() != first


def test_a_drawing_saved_while_the_picture_is_traced_stays(head) -> None:
    from palladion.mobject.typeset import measure_provider

    P.trace(head)
    file, provider = head.with_name("head.png.trace.svg"), measure_provider()
    mine = file.read_bytes().replace(b'id="red-1"', b'id="mouth"')

    class Slow:
        def __getattr__(self, name):
            return getattr(provider, name)

        def trace_picture(self, *args, **how):
            file.write_bytes(mine)
            return provider.trace_picture(*args, **how)

    set_measure_provider(Slow())
    with pytest.warns(TraceWarning, match="was saved while"):
        assert P.trace(head, colors=3)["mouth"]
    assert file.read_bytes() == mine


def test_two_tracings_of_one_picture_ask_for_two_files(head) -> None:
    P.trace(head)
    with pytest.warns(TraceWarning, match="name a file for each"):
        P.trace(head, colors=2)


def test_a_drawing_goes_where_it_is_told_or_nowhere(head, tmp_path) -> None:
    P.trace(head, svg=False)
    P.trace(head, svg=tmp_path / "face.svg", crop=(20, 10, 80, 80))
    assert sorted(p.name for p in tmp_path.iterdir()) == ["face.svg", "head.png"]
    P.trace(head, crop=(20, 10, 80, 80))
    assert (tmp_path / "head.png.20-10-80-80.trace.svg").exists()
    with pytest.warns(TraceWarning, match="could not be written"):
        assert P.trace(head, svg=tmp_path / "none" / "face.svg", height=6).select(".cream")


def test_parts_are_layers_of_their_own(head, tmp_path) -> None:
    traced = P.trace(head, parts={"eyes": (35, 35, 50, 20), "mouth": (45, 60, 30, 20)}, height=6, svg=False)
    assert isinstance(traced["eyes"], P.Layer) and len(traced["eyes"].select(".black")) == 2
    assert len(traced["mouth"].select("path")) == 1 and len(traced["areas"].select("path")) == 1
    labels = png(tmp_path / "labels.png", discs((60, 50, 60, (255, 0, 0)), (60, 70, 14, (0, 0, 255))))
    traced = P.trace(head, parts={"face": P.PURE_RED, "mouth": "#0000ff"}, labels=labels, height=6, svg=False)
    assert len(traced["mouth"].select(".red")) == 1 and len(traced["face"].select(".black")) == 2


@pytest.mark.parametrize("told, says", [
    ({"colors": 0}, "up to 256"), ({"tolerance": 0}, "above 0"), ({"crop": (0, 0, 0, 5)}, "crop="),
    ({"parts": {"my arm": (0, 0, 5, 5)}}, "one word"), ({"parts": {"arm": "red"}}, "labels="),
    ({"parts": {"lines": (0, 0, 5, 5)}}, "another name"), ({"crop": (150, 0, 20, 20)}, "160 by 120")])
def test_what_makes_no_sense_is_refused(head, told, says) -> None:
    with pytest.raises((ValueError, DiagnosticError), match=says):
        P.trace(head, svg=False, **told)


def test_what_is_no_picture_is_refused(head, tmp_path) -> None:
    with pytest.raises(ValueError, match="SVGMobject"):
        P.trace(Path(__file__).parent / "data" / "walker.svg")
    text = tmp_path / "note.txt"
    text.write_text("a note")
    with pytest.raises(DiagnosticError, match="PICTURE_UNREADABLE.*note.txt"):
        P.trace(text)
    with pytest.raises(DiagnosticError, match="transparent"):
        P.trace(png(tmp_path / "empty.png", np.zeros((9, 9, 4))))
    assert not list(tmp_path.glob("*.svg"))


def test_drawings_of_one_series_stay_in_register(tmp_path) -> None:
    pages = []
    for k, (x, r) in enumerate([(40, 12), (60, 20)]):
        path = tmp_path / f"{k}.svg"
        path.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 50"><circle cx="{x}" cy="25" r="{r}"/></svg>')
        pages.append(P.SVGMobject(path, height=5, page=True))
    assert [p.get_center()[0] for p in pages] == pytest.approx([-1, 1]) and [p.height for p in pages] == pytest.approx([2.4, 4])
    assert P.SVGMobject(tmp_path / "0.svg", width=20, page=True).height == pytest.approx(4.8)
