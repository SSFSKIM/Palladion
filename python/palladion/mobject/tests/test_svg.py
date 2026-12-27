"""`SVGMobject`: a file's parts as objects, found by what the file calls them."""

from __future__ import annotations

import os
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.glyphs.structure import TypesetToolProvider
from palladion.ir import schema_fb as fb
from palladion.mobject import set_measure_provider
from palladion.mobject.svg import SvgWarning, cubics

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
    import struct
    import zlib

    pixels = np.arange(5 * 7 * 4, dtype=np.uint8).reshape(5, 7, 4) | 1
    pixels[:, :, 3] = 255
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))  # noqa: E731
    path = tmp_path / "small.png"
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 7, 5, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(b"".join(b"\0" + row.tobytes() for row in pixels))) + chunk(b"IEND", b""))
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
