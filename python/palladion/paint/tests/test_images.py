"""Pictures as colours: where one lies on a shape, how it moves there, and what does not turn into one."""

from __future__ import annotations

import math
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.mobject.svg import _file
from palladion.mobject.trace import _place
from palladion.paint import node as on
from palladion.paint.images import corner, slid
from palladion.rig.drawn import _pictures
from palladion.shader.tests.test_effects import Wire
from palladion.three_d.tests.gltf_maker import png


def picture(high: int = 2, wide: int = 4, alpha: int | None = None) -> np.ndarray:
    out = np.random.default_rng(3).integers(0, 200, (high, wide, 3 if alpha is None else 4), np.uint8)
    if alpha is not None:
        out[:, :, 3] = alpha
    return out


def corners(shape, part: str = "fill") -> np.ndarray:
    """Where the picture's lower left, lower right and upper left corners are, in the shape's own coordinates."""
    use = getattr(shape.node, f"{part}_paint")
    n, (a, b, c, d, e, f) = use.node, use.placed(shape.node)
    t, s, r = n.base("translation"), n.base("scale"), n.base("angle")
    r = r[0] if isinstance(r, tuple) else r
    own = np.array([[0, 0], [1, 0], [0, 1]]) * np.array(s[:2])
    own = own @ np.array([[math.cos(r), math.sin(r)], [-math.sin(r), math.cos(r)]]) + np.array(t[:2])
    return own @ np.array([[a, b], [c, d]]) + (e, f)


def test_it_covers_its_shape_in_its_own_proportions() -> None:
    paint = P.ImagePaint(picture())
    ball = P.Circle(1, fill_color=paint, fill_opacity=1).shift(P.RIGHT).scale(2)
    assert np.allclose(corners(ball), [[-3, -2], [5, -2], [-3, 2]])  # twice as wide as high, about the middle
    assert ball.get_fill_color() == paint and ball.node.fill_paint.node.wrap == (fb.Spread.Reflect,) * 2
    assert P.ImagePaint(picture(), width=2).spread == ("repeat", "repeat")
    tall = P.Rectangle(width=1, height=3, stroke_color=P.ImagePaint(picture(), repeat=2))
    assert np.allclose(corners(tall, "stroke"), [[-1.5, -.75], [1.5, -.75], [-1.5, .75]])
    assert np.allclose(corners(P.Rectangle(width=1, height=3, fill_color=P.ImagePaint(picture(), repeat=(2, 3)))), [[-.25, -.5], [.25, -.5], [-.25, .5]])


def test_paper_has_a_size_and_lies_across_a_group_or_at_a_point() -> None:
    a, b = P.Square(2).shift(3 * P.LEFT), P.Square(2).shift(3 * P.RIGHT + P.UP)
    both = P.VGroup(a, b)
    both.set_fill(P.ImagePaint(picture(), width=3, offset=(.5, 0), across=both), 1)
    for s in both:
        assert np.allclose(corners(s), np.array([[0, -.75], [3, -.75], [0, .75]]) + (0, .5))
    turned = P.Square(2, fill_color=P.ImagePaint(picture(), height=1, angle=math.pi / 2, at=P.UP))
    assert np.allclose(corners(turned), [[.5, 0], [.5, 2], [-.5, 0]])
    got = turned.get_fill_color()
    assert got.at == (0.0, 1.0) and got.angle == math.pi / 2 and got == turned.copy().get_fill_color()
    assert np.allclose(corners(P.Square(2, fill_color=P.ImagePaint(picture(), width=3, height=3))), [[-1.5, -1.5], [1.5, -1.5], [-1.5, 1.5]])


def test_a_part_of_a_picture_is_taken_as_if_it_were_the_whole(tmp_path, monkeypatch) -> None:
    from palladion.three_d.tests.gltf_maker import png

    sheet = np.dstack([picture(30, 40), np.full((30, 40), 255, np.uint8)])
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    (tmp_path / "sheet.png").write_bytes(png(sheet))
    one = P.ImagePaint("sheet.png", crop=(10, 4, 20, 10), width=3)
    assert (one.pixels == sheet[4:14, 10:30]).all() and one.ratio == 2 and one.scale == (3, 1.5)  # from the upper left
    assert not one.pixels.flags.writeable and one.pixels.base is None  # nothing of the rest is kept
    assert one == P.ImagePaint(sheet, crop=(10.2, 3.8, 20, 10), width=3) != P.ImagePaint(sheet, crop=(11, 4, 20, 10), width=3)
    shape = P.Square(2, fill_color=P.ImagePaint(sheet, crop=(0, 0, 40, 20)), fill_opacity=1)
    assert np.allclose(corners(shape), [[-2, -1], [2, -1], [-2, 1]])
    assert P.ImagePaint(picture(4, 4, 255), crop=(0, 0, 2, 4), color=P.RED).pixels.shape == (4, 2, 4)
    ball = P.Sphere(color=P.ImagePaint(sheet, crop=(10, 4, 20, 10)))
    assert (ball.node.maps[0].paint.node.pixels == sheet[4:14, 10:30]).all()
    for wrong in ((0, 0, 4), (0, 0, 0, 4), (-1, 0, 4, 4), 3, "a"):
        with pytest.raises(ValueError, match="x, y, width and height in pixels"):
            P.ImagePaint(sheet, crop=wrong)
    with pytest.raises(ValueError, match="40 pixels wide and 30 high"):
        P.ImagePaint("sheet.png", crop=(30, 0, 20, 10))


def test_a_picture_in_one_colour() -> None:
    dark = np.zeros((2, 2, 3), np.uint8)
    dark[0] = 255
    ink = P.ImagePaint(dark, color=P.RED)
    assert ink.pixels[:, :, 3].tolist() == [[0, 0], [255, 255]]  # it paints where the picture is dark
    s = P.Square(fill_color=ink, fill_opacity=1)
    assert s.node.fill_paint.node.tinted and tuple(s.node.base("fill_color")) == tuple(P.color(P.RED))
    assert s.get_fill_color().color == P.RED
    assert P.ImagePaint(picture(alpha=90), color=P.RED).pixels[0, 0, 3] == 90


def test_it_moves_turns_and_grows_where_it_is_and_a_getter_says_so() -> None:
    paper = picture()

    class Slide(P.Scene):
        def construct(self):
            s = P.Square(2, fill_color=P.ImagePaint(paper, width=2, color=P.RED), fill_opacity=1)
            self.add(s)
            self.play(s.animate.shift(P.UP))
            to = P.ImagePaint(paper, width=3, offset=(1, .5), angle=P.PI / 2, color=P.BLUE)
            self.play(s.animate.set_fill(to))
            self.got = s.get_fill_color(), s.copy().get_fill_color()
            self.play(s.animate.set_fill(P.ImagePaint(paper, width=3, color=P.BLUE)), run_time=2)
            self.copy = s.copy().shift(P.RIGHT)
            self.play(P.FadeIn(self.copy))
            self.plain = s.copy().set_fill(P.GREEN)

    scene = Slide()
    scene.construct()
    for got in scene.got:
        assert np.allclose(got.offset, (1, .5)) and np.allclose((got.angle, *got.scale), (math.pi / 2, 3, 1.5))
        assert got.color == P.BLUE
    assert np.allclose(corners(scene.copy), np.array([[-1.5, -.75], [1.5, -.75], [-1.5, .75]]) + scene.copy.node.points.reshape(-1, 2)[:-1].mean(0), atol=1e-6)
    assert scene.plain.get_fill_color() == P.GREEN and scene.plain.node.fill_paint is None
    scene.to_wire()


def test_a_turn_is_about_its_middle() -> None:
    paper = picture()
    s = P.Square(2, fill_color=P.ImagePaint(paper, width=2), fill_opacity=1)
    anim = s.animate.set_fill(P.ImagePaint(paper, width=2, angle=P.PI))
    scene = P.Scene()
    scene.add(s)
    scene.play(anim)
    scene.to_wire()
    assert on.turning(s.node, "fill", P.ImagePaint(paper, width=4, angle=1), lambda p: p) is not None
    rng = np.random.default_rng(1)
    for _ in range(20):
        offset, angle, scale = rng.uniform(-2, 2, 2), rng.uniform(-7, 7), rng.uniform(.1, 3, 2)
        at = corner(offset, angle, scale)
        assert np.allclose(slid(at, angle, scale), offset)
        c, s = math.cos(angle), math.sin(angle)
        x, y = corner((0, 0), angle, scale)[:2]
        assert np.allclose((x + c * scale[0] / 2 - s * scale[1] / 2, y + s * scale[0] / 2 + c * scale[1] / 2), 0)


def test_numbers_that_follow_the_time() -> None:
    sea = P.Square(2, fill_color=P.ImagePaint(picture(), width=1, offset=(.1 * X.time(), 0), angle=.2 * X.time()), fill_opacity=1)
    scene = P.Scene()
    scene.add(sea)
    scene.play(sea.animate.shift(P.UP))
    assert sea.get_fill_color().sized == "units"
    scene.to_wire()
    turn = P.ValueTracker(0)
    for first, then in ((.2 * X.time(), .5), (0, turn.value), (turn.value, turn.value)):
        scene, s = P.Scene(), P.Square(fill_color=P.ImagePaint(picture(), width=1, angle=first), fill_opacity=1)
        scene.add(s)
        scene.play(s.animate.set_fill(P.ImagePaint(picture(), width=2, offset=(1, 0), angle=then)))
        scene.to_wire()


def test_it_lies_on_a_shape_that_a_layout_or_a_value_places() -> None:
    def card(**kw):
        return P.Rectangle(width=2, height=1, fill_color=P.ImagePaint(picture(), **kw), fill_opacity=1)

    row = P.Flex(card(), card(width=1))
    lone, dot = card(), P.Dot()
    lone.always.next_to(dot, P.RIGHT)
    turning = card(width=1)
    turning.node.angle = .2 * X.time()
    scene = P.Scene()
    scene.add(row, dot, lone, turning)
    scene.play(dot.animate.shift(P.UP))
    scene.to_wire()
    for c in (row[0], lone):
        middle = c.node.points.reshape(-1, 2)[:-1].mean(0)
        assert np.allclose(corners(c) - middle, [[-1, -.5], [1, -.5], [-1, .5]], atol=1e-6)
    P.Scene().add(P.Flex(card(at=P.ORIGIN))).to_wire()  # laid on the card before the row had it
    with pytest.raises(NotImplementedError, match="leave them out"):
        scene, row = P.Scene(), P.Flex(card())
        row[0].set_fill(P.ImagePaint(picture(), at=P.ORIGIN))
        scene.add(row)
        scene.to_wire()


def test_indicate_leaves_it_its_colours() -> None:
    a, b = P.Square(fill_color=P.ImagePaint(picture()), fill_opacity=1), P.Circle()
    scene = P.Scene()
    scene.add(P.VGroup(a, b))
    scene.play(P.Indicate(P.VGroup(a, b)))
    scene.play(P.Indicate(a, color=P.RED))
    scene.play(P.GrowFromCenter(P.Square(fill_color=P.ImagePaint(picture())), point_color=P.RED))
    scene.to_wire()


def test_what_does_not_turn_into_a_picture_says_so() -> None:
    a, b = P.ImagePaint(picture()), P.ImagePaint(picture(3, 3))
    s = P.Square(fill_color=a, fill_opacity=1)
    for wrong in (b, P.ImagePaint(picture(), width=2), P.ImagePaint(picture(), spread="pad"), P.RED, P.LinearGradient(P.RED, P.BLUE)):
        with pytest.raises(NotImplementedError, match="fade in a copy"):
            s.animate.set_fill(wrong)
    with pytest.raises(NotImplementedError, match="fade in a copy"):
        P.Square().animate.set_fill(a)
    with pytest.raises(NotImplementedError, match="mask=words"):
        from palladion.mobject.style import _drawn_gradient

        class Letters:
            node, _glyphs = object(), ()
            _owns_members = _paints = lambda self: True
            _material = lambda self: False

        _drawn_gradient(a, Letters())
    for wrong in ({"width": 0}, {"spread": "wrap"}, {"width": 2, "repeat": 2}, {"offset": 1}):
        with pytest.raises((ValueError, TypeError)):
            P.ImagePaint(picture(), **wrong)
    with pytest.raises(ValueError, match="cannot turn"):
        P.Square(fill_color=P.ImagePaint(picture(), repeat=(1, 2), angle=1))


def test_what_draws_a_shape_in_its_place_has_its_picture() -> None:
    def shown():
        scene, a = P.Scene(), P.Square(2, fill_color=P.ImagePaint(picture(), width=1), fill_opacity=1)
        scene.add(a)
        return scene, a

    for play in (lambda a: P.FadeTransform(a, P.Circle()), P.Create, P.FadeOut, lambda a: P.Rotate(a, 1)):
        scene, a = shown()
        scene.play(play(a))
        scene.to_wire()
    with pytest.raises(NotImplementedError, match="P.FadeTransform"):
        scene, a = shown()
        scene.play(P.Transform(a, P.Circle()))
        scene.to_wire()


def test_an_image_from_a_file_can_be_given_another_paint() -> None:
    photo = P.ImageMobject(picture(), height=1)
    photo.set_color(P.RED)
    assert photo.get_pixel_array().shape == (2, 4, 4)  # under any colour it is itself
    photo.set_fill(P.ImagePaint(picture(3, 3), width=1))
    assert photo.node.fill_paint.node.pixels.shape == (3, 3, 4)


def test_every_picture_is_looked_for_in_the_same_places(tmp_path, monkeypatch) -> None:
    """Beside the file that names it, beside the scene's script, and where the program runs, wherever the project ends."""
    lib, main, run = (tmp_path / d for d in ("lib", "main", "run"))
    each = [png(picture(alpha=255) + np.uint8(k)) for k in range(3)]
    for d, data in zip((lib, main, run), each):
        d.mkdir()
        for name in ("own.png", f"{d.name}.png"):
            (d / name).write_bytes(data)
    monkeypatch.setattr("palladion.files.beside", lambda site: main / "scene.py")
    monkeypatch.chdir(run)
    said = {"P": P, "file": _file}  # what an `ImageMobject` and an `SVGMobject` read
    exec(compile("def look(name): return P.ImagePaint(name).pixels, file(name)[1]", str(lib / "figures.py"), "exec"), said)
    for name, k in (("own.png", 0), ("lib.png", 0), ("main.png", 1), ("run.png", 2), (run / "own.png", 2)):
        pixels, data = said["look"](name)
        assert data == each[k] and (pixels == picture(alpha=255) + np.uint8(k)).all(), name
    with pytest.raises(FileNotFoundError, match="lib/no-such.png.*main/no-such.png.*run/no-such.png"):
        said["look"]("no-such.png")


def test_drawings_and_a_tracings_file_are_looked_for_there_too(tmp_path, monkeypatch) -> None:
    lib, main, run = folders = [tmp_path / d for d in ("lib [1]", "main", "run")]
    for k, d in enumerate(folders):
        d.mkdir()
        for name in [f"step-{n}.png" for n in range(2 + k)] + [f"{d.name[:3]}-{n}.png" for n in range(3)]:
            (d / name).write_bytes(png(picture(alpha=255) + np.uint8(k)))
        (d / f"{d.name[:3]}.svg").write_text("<svg/>")
    monkeypatch.setattr("palladion.files.beside", lambda site: main / "scene.py")
    monkeypatch.chdir(run)
    seen = []
    monkeypatch.setattr("palladion.mobject.picture.ImageMobject", lambda f, **size: seen.append(f))
    said = {"pictures": _pictures, "place": _place}
    exec(compile("def look(name): return pictures(name, False, {})\ndef to(name): return place(name)", str(lib / "figures.py"), "exec"), said)
    for pattern, d, many in (("step-*.png", lib, 2), ("lib-*.png", lib, 3), ("mai-*.png", main, 3), ("run-*.png", run, 3), (str(run / "step-*.png"), run, 4)):
        seen.clear()
        said["look"](pattern)
        assert [Path(f).parent for f in seen] == [d] * many, pattern  # whole paths, all from one folder
    with pytest.raises(FileNotFoundError, match=r"lib \[1\]/no-\*.png.*main/no-\*.png.*run/no-\*.png"):
        said["look"]("no-*.png")
    assert [said["to"](f"{d.name[:3]}.svg") for d in folders] == [d / f"{d.name[:3]}.svg" for d in folders]
    assert said["to"]("new.svg") == lib / "new.svg"


def _in_the_middle() -> np.ndarray:
    out = np.zeros((900, 900, 4), np.uint8)
    out[300:600, 350:500] = 200, 120, 60, 255
    return out


def packaged(photo) -> tuple[np.ndarray, list[float]]:
    """The pixels the package has of a picture alone in a scene, and where they lie."""
    s = P.Scene()
    s.add(photo)
    w = Wire(s)
    i, = (i for i, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.ImagePaint)
    image = fb.ImageData.GetRootAs(w.wire.resources[w.table(i, fb.ImagePaint).Data().Index()][1])
    use = w.table(w.nodes[i].Parent(), fb.Path2D).FillPaint()
    return image.PixelsAsNumpy().reshape(image.Height(), image.Width(), 4), list(use.Place().M())


def test_what_is_empty_about_a_painting_is_not_in_the_package() -> None:
    whole = _in_the_middle()
    photo = P.ImageMobject(whole, height=3)
    kept, (a, b, c, d, x, y) = packaged(photo)
    assert kept.size < .25 * whole.size and kept[..., 3].sum() == whole[..., 3].sum()
    assert not any(e.any() for e in (kept[:30, :, 3], kept[-30:, :, 3], kept[:, :30, 3], kept[:, -30:, 3]))  # and empty about it in its small sizes too
    assert np.array_equal(photo.get_pixel_array(), whole) and np.allclose((photo.width, photo.height), 3)
    # Each pixel is where it was: the corners of what is left are the whole picture's own there.
    h, w = kept.shape[:2]
    top, left = 300 - np.argmax(kept[..., 3].any(1)), 350 - np.argmax(kept[..., 3].any(0))
    assert (b, c) == (0, 0) and np.allclose((x, y + d), photo.at_pixel(left, top)[:2]) and np.allclose((x + a, y), photo.at_pixel(left + w, top + h)[:2])
    # One that is painted to its edges and one that has little about it stay as they are; of nothing one pixel is enough.
    for some in (picture(30, 40), np.pad(picture(400, 400, 255), ((9, 9), (9, 9), (0, 0)))):
        assert packaged(P.ImageMobject(some))[0].shape[:2] == some.shape[:2]
    none = P.ImageMobject(np.zeros((300, 200, 4), np.uint8), height=3)
    assert packaged(none)[0].shape == (1, 1, 4) and np.allclose((none.width, none.height), (2, 3))


def test_a_shape_painted_with_a_picture_fades_to_a_colour_as_the_picture_does() -> None:
    pixels = picture(6, 9)
    near = P.VGroup(P.Square(2, fill_opacity=.8, fill_color=P.ImagePaint(pixels, width=1)), P.Square(1, fill_opacity=1, color=P.WHITE))
    far = near.copy().fade_to("#3b2145", .4)
    of = lambda m: m.node.fill_paint.node.pixels.astype(float)  # noqa: E731
    assert np.array_equal(of(near[0])[..., 3], of(far[0])[..., 3]) and far[0].get_fill_opacity() == .8
    assert np.allclose(of(far[0])[..., :3], of(near[0])[..., :3] * .6 + np.array([0x3b, 0x21, 0x45]) * .4, atol=.51)
    ink = P.Square(fill_opacity=1, fill_color=P.ImagePaint(pixels, color=P.WHITE)).fade_to(P.BLACK, .5)
    assert ink.get_fill_color().color.to_hex().lower() in ("#808080", "#7f7f7f")
    arm = P.Rig(joints={"a": (0, 0), "b": (0, -1), "c": (0, -2)}, chains={"arm": "a b c"}).add(P.Rectangle(width=.4, height=2.2, fill_opacity=1, stroke_width=0).move_to((0, -1, 0)).set_fill(P.ImagePaint(pixels)), on="arm")
    s = P.Scene()
    s.add(arm.fade_to(P.BLACK, .3))
    s.play(arm.animate.set_pose({"arm": 1}))
    s.to_wire()


def test_a_picture_goes_part_of_the_way_to_a_colour_on_its_own_pixels() -> None:
    near = P.ImageMobject(_in_the_middle(), height=3).set_opacity(.8)
    far = near.copy().fade_to("#3b2145", .42).shift((1, 0, 0)).move_to((1, 2, 0)).rotate(.3)
    plain = near.copy().move_to((1, 2, 0)).rotate(.3)
    film, = far.submobjects
    assert film.node.fill_paint.node.pixels is far.node.fill_paint.node.pixels is near.node.fill_paint.node.pixels
    assert film.node.fill_paint.node.tinted and film.node.fill_paint.place == far.node.fill_paint.place == pytest.approx(plain.node.fill_paint.place)
    assert (film.node.base("opacity"), film.node.base("fill_opacity")) == (.42, .8) and np.allclose(far.get_center(), plain.get_center())
    # It fades with the picture and has its colour under any other, as the picture has.
    far.set_opacity(1).set_color(P.RED)
    assert np.allclose(film.node.base("fill_color"), np.array([0x3b, 0x21, 0x45]) / 255) and film.node.base("fill_opacity") == 1
    assert len(far.fade_to(P.BLACK, .2).get_family()) == 3  # once more, over both
    s = P.Scene()
    s.add(near, far)
    s.play(P.FadeOut(far))
    assert len(s.to_wire()) < 1.4 * packaged(near.copy())[0].size
