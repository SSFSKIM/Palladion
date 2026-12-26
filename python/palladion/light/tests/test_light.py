"""Light on a drawing: the form an outline is swelled to, the colours a lamp makes, and what the package has of them."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion import light as module
from palladion.core import nodes as N
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.expr import Expr
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.light import STUFFS, Stuff
from palladion.light import form as F
from palladion.mobject.frame import linear_of
from palladion.rig.reads import as_it_begins


def disc(n: int = 200) -> np.ndarray:
    t = np.linspace(0, 2 * np.pi, n, endpoint=False)
    return np.stack([np.cos(t), np.sin(t)], 1)


def written(scene) -> dict:
    """The package's nodes by kind."""
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    out = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        out.setdefault(n.KindType(), []).append(n)
    return out


def test_a_disc_swells_to_a_ball() -> None:
    grid = F.Grid((-1, -1, 1, 1), 96, 3)
    z = F.swelled(grid, grid.inside([disc()], False), [([disc()], False)])
    x, y = grid.middles()
    x, y = np.meshgrid(x, y)
    r = np.hypot(x, y)
    assert np.abs(z - np.sqrt(np.maximum(1 - r * r, 0)))[r < .9].max() < .03
    assert (z[r > 1.02] < 0).all()


def test_a_leaning_edge_shows_no_cells() -> None:
    way = np.array([np.cos(1.45), np.sin(1.45)])  # its long sides cross the columns slowly
    over = np.array([-way[1], way[0]])
    box = [np.array([a * way + b * over for a, b in ((-1, -.3), (1, -.3), (1, .3), (-1, .3))])]
    grid = F.Grid((*box[0].min(0), *box[0].max(0)), 64, 3)
    z = F.swelled(grid, grid.inside(box, False), [(box, False)])
    for deep in (.4, 1, 2):
        at = np.linspace(-.6, .6, 200)[:, None] * way + (.3 - deep * grid.cell) * over
        seen = grid.seen(z, at[:, 0], at[:, 1])
        assert np.ptp(seen) < (.2 if deep < 1 else .1) * seen.mean(), deep


def test_what_holds_a_place_follows_the_fill_rule() -> None:
    grid = F.Grid((-1, -1, 1, 1), 40, 1)
    rings = [disc(), .5 * disc()]
    middle = grid.rows // 2, grid.cols // 2
    assert grid.inside(rings, False)[middle] and not grid.inside(rings, True)[middle]
    assert grid.inside([disc(), .5 * disc()[::-1]], False)[middle] == False  # noqa: E712


def test_small_parts_have_no_relief_of_their_own() -> None:
    assert F.share(.05, 1) == 0 and F.share(.3, 1) == F.share(1, 1) == F.OWN and 0 < F.share(.15, 1) < F.OWN


def colours(base, lamp, shade) -> dict:
    """What the engine makes of one colour (package.fbs FormPaint)."""
    linear = lambda c: np.where(np.array(c) <= .04045, np.array(c) / 12.92, ((np.array(c) + .055) / 1.055) ** 2.4)  # noqa: E731
    encoded = lambda v: np.where(v <= .0031308, 12.92 * v, 1.055 * np.maximum(v, 1e-9) ** (1 / 2.4) - .055)  # noqa: E731
    b, e, a = map(linear, (base, lamp, shade))
    s = min(1, 20 * b @ (.2126, .7152, .0722)) ** 2
    out = {name: much * e ** power * (b + sheen * s) for name, (much, power, sheen) in F.ON_BASE.items()}
    return {k: encoded(np.minimum(v, 1)) for k, v in {"shade": a * (b + F.SHADE_SHEEN * s), **out}.items()}


def test_a_few_capsules_fill_an_outline() -> None:
    def of(points) -> tuple:
        p = np.array(points, float)
        grid = F.Grid((*p.min(0), *p.max(0)), 64, 3)
        inside = grid.inside([p], False)
        x, y = np.meshgrid(*grid.middles())
        filled, limbs = np.zeros(inside.shape, bool), F.limbs(grid, inside)
        for a, b in np.array(limbs):
            d = b - a
            t = np.clip(((x - a[0]) * d[0] + (y - a[1]) * d[1]) / max(d[:2] @ d[:2], 1e-30), 0, 1)
            filled |= np.hypot(x - a[0] - t * d[0], y - a[1] - t * d[1]) < a[2] + t * d[2]
        return limbs, (filled & inside).sum() / inside.sum(), (filled & ~inside).sum() / inside.sum()

    turn = np.linspace(-np.pi / 2, np.pi / 2, 40)
    ends = [np.stack([sign * (1.5 + .3 * np.cos(turn)), sign * .3 * np.sin(turn)], 1) for sign in (1, -1)]
    (first, *more), held, over = of(np.vstack(ends))
    assert not more and held > .9 and over < .02
    assert all(abs(abs(p[0]) - 1.5) < .25 and abs(p[1]) < .05 and abs(p[2] - .3) < .03 for p in first)

    limbs, held, over = of([(0, 0), (3, 0), (3, .6), (.6, .6), (.6, 3), (0, 3)])  # two limbs, and nothing across the corner
    assert 2 <= len(limbs) <= 4 and held > .82 and over < .06
    assert len(of([(0, 0), (3, 0), (3, 1), (0, 1)])[0]) == 1  # the corners of a bar throw no fingers
    assert F.limbs(F.Grid((0, 0, 1, 1), 8, 1), np.zeros((10, 10), bool)) == []
    assert len(of([(0, 0), (1, 0), (1, .02), (0, .02)])[0]) >= 1  # thinner than a cell or two


def test_the_colours_are_the_painters() -> None:
    """Those he laid on skin and on a dark cloak, from their flat colours alone."""
    rgb = lambda h: tuple(int(h[k:k + 2], 16) / 255 for k in (1, 3, 5))  # noqa: E731
    his = {"#e8935f": ("#46263f", "#b23f1e", "#ea8a42", "#ffc684"), "#333f7b": ("#1d1946", "#40264f", "#63456f", "#a07078")}
    for flat, four in his.items():
        got = colours(rgb(flat), rgb("#ffcebe"), rgb(F.SHADE))
        for name, one in zip(("shade", "seam", "light", "hot"), four, strict=True):
            assert np.abs(np.subtract(got[name], rgb(one))).max() < .13, (flat, name)
    eye = colours(rgb("#2a1c22"), rgb(F.LAMP), rgb(F.SHADE))
    assert max(max(eye[k]) for k in ("shade", "light")) < .19


def test_brush_marks_run_along_the_outlines_each_of_one_tone() -> None:
    c, d = np.cos(.5), np.sin(.5)
    line = np.array([(-1, -.4), (1, -.4), (1, .4), (-1, .4)]) @ [(c, d), (-d, c)]
    grid = F.Grid((*line.min(0), *line.max(0)), 64, 3)
    inside = grid.inside([line], False)
    x, y = F.way(grid, [[line]])
    assert np.median(np.abs(x * c + y * d)[inside]) > .95
    image, reach = F.strokes(grid, [[line]], inside, 2, 400)
    size = 2 / 400  # of a pixel
    assert image.shape == (round(grid.size[1] / size), round(grid.size[0] / size), 4) and (image[..., 3] == 255).all()
    assert .5 < reach / (2 * F.MARKS[0][0] / 2) < 1.4
    v, u = np.mgrid[:image.shape[0], :image.shape[1]]
    to = (image[..., :2].astype(float) - 128) / 127 * reach / size
    middles = np.rint(np.dstack([u + to[..., 0], v - to[..., 1]]) / 2).astype(int).reshape(-1, 2)  # of the marks, each its pixels'
    _, of, many = np.unique(middles, axis=0, return_inverse=True, return_counts=True)
    tone, along, over = image[..., 2].ravel().astype(float), (to @ (c, d)).ravel(), (to @ (-d, c)).ravel()
    marks = [np.flatnonzero(of.ravel() == k) for k in np.flatnonzero(many > 60)]
    assert len(marks) > 100
    assert np.mean([tone[m].std() for m in marks]) < .6 * np.std([tone[m].mean() for m in marks])
    assert np.median([np.abs(along[m]).mean() / np.abs(over[m]).mean() for m in marks]) > 1.8  # longer than wide, along the outline


def test_no_mark_is_left_as_a_sliver(monkeypatch) -> None:
    """A mark that later ones leave a hair's width of would draw a line there of the light at its far middle."""
    line = np.array([(-1, -.4), (1, -.4), (1, .4), (-1, .4)])
    grid = F.Grid((*line.min(0), *line.max(0)), 64, 3)
    lonely, bare = [], []
    for thin in (F.THIN, 0):
        monkeypatch.setattr(F, "THIN", thin)
        image, reach = F.strokes(grid, [[line]], grid.inside([line], False), 2, 900)
        v, u = np.mgrid[:image.shape[0], :image.shape[1]]
        to = (image[..., :2].astype(float) - 128) / 127 * reach / (2 / 900)
        x, y = u + to[..., 0], v - to[..., 1]  # each pixel's middle
        across, down = (np.hypot(np.diff(x, axis=k), np.diff(y, axis=k)) > 3 for k in (1, 0))  # not the next pixel's
        lonely.append(((across[1:-1, 1:] & across[1:-1, :-1]) | (down[1:, 1:-1] & down[:-1, 1:-1])).mean())
        assert across.mean() > .02
        bare.append((image[30:-30, 30:-30, :3] == 128).all(2).mean())
    assert lonely[0] < .25 * lonely[1], lonely
    assert bare[0] < 1e-4 < bare[1]  # and every place is of a mark: its very middle leads nowhere too


def _made(node) -> None:
    """The nodes of its light, with their marks, of a shape in no film."""
    module._made(node)
    module._brushed(next(c for c in node.children if isinstance(c, N.FormPaint)))


def pictures(*roots, made: bool = True) -> list:
    """The pictures of brush marks that the light of what is lit has, one of each."""
    out = {}
    for m in (m for h in roots for m in h.get_family() if m.node is not None and m.node.__dict__.get("lit") is not None):
        if made:
            _made(m.node)
        out |= {id(c.pixels): c.pixels for c in m.node.children if isinstance(c, N.ImagePaint)}
    return list(out.values())


def lights(h) -> dict:
    """The lights on a shape by what they are, in their order."""
    paint, others = next(c for c in h.node.children if isinstance(c, N.FormPaint)), len(h.node.lit.lamps) - 1
    names = [*["other"] * others, "seam", "light", "hot", *["rim"] * others]
    return dict(zip(names, (c for c in paint.children if isinstance(c, N.FormLight)), strict=False))


def test_a_picture_of_marks_is_as_large_as_a_frame_shows_it() -> None:
    lamp, disc = P.Lamp((0, 0)), lambda r: P.Circle(r, fill_opacity=1)  # noqa: E731
    small, large, huge = (max(pictures(disc(r).set_light(lamp))[0].shape) for r in (.1, .5, 40))
    assert .9 < small / (.2 * 270) < 1.3 and 4.5 < large / small < 5.5 and 1400 <= huge < 1600
    man = lambda **how: P.VGroup(disc(1), disc(.4), P.Square(.5, fill_opacity=1)).set_light(lamp, **how)  # noqa: E731
    one = man()
    assert len(pictures(one, one.copy())) == 1 and len(pictures(man(), man())) == 2 and not pictures(man(grain=0, brush=0))


def test_a_lit_drawing_in_the_package() -> None:
    scene, candle = P.Scene(), P.Dot((2, 1, 0))
    lamp, moon = P.Lamp(candle, front=1, reach=3), P.Lamp(direction=(-1, .5, .3), color="#5989ff")
    man = P.VGroup(P.Circle(1, color=P.RED, fill_opacity=1), P.Square(.5, color=P.BLUE, fill_opacity=1), P.Line())
    man.set_light(lamp, moon)
    dark = P.Scene()
    dark.add(man.copy().set_light(None))
    assert fb.NodeKind.FormPaint not in written(dark)
    scene.add(man, candle)
    scene.play(candle.animate.shift(P.LEFT), man.light.more.animate.set_value(.3), man[0].animate.set_color(P.GREEN))
    got = written(scene)
    K = fb.NodeKind
    assert [len(got[k]) for k in (K.FormLamp, K.Form, K.FormPaint, K.FormLight)] == [2, 2, 2, 10]
    assert man[0].node.fill_paint is None and lamp.node.parent is None  # what is written is not the script's
    assert scene.to_wire() == scene.to_wire()


def test_a_form_said_by_hand_follows_what_it_names() -> None:
    face, eye = P.Circle(1, color=P.RED, fill_opacity=1).shift(P.RIGHT), P.Dot((1, .2, 0))
    face.set_light(P.Lamp((2, 2)), form=P.Form(P.Ball((1, 0), 1), P.Capsule((1, 0), eye, (1, .1), height=(0, .5)), P.Dent(eye, .1, .05)),
                   palette=P.Palette("#111111", "#222222", "#333333", "#444444"))
    (twin := face.copy()).shift(P.UP)
    _made(twin.node)
    form = next(c for c in twin.node.children if isinstance(c, N.Form))
    assert [p.ends for p in form.pieces] == [(0, 0), (0, 1), (2, 2)]
    x, y = np.subtract(twin.get_center(), twin.node.base("translation"))[:2]
    assert np.allclose([form.components[k].value for k in (0, 1, 2, 3)], [x, y, 0, 1])
    scene = P.Scene()
    scene.add(face, eye)
    scene.play(eye.animate.shift(P.UP))
    assert scene.to_wire()


def test_a_tiny_shape_has_a_small_picture_of_few_marks() -> None:
    """Of two pixels it had more marks than any other, the smaller it was."""
    lamp = P.Lamp((0, 0))
    for r in (1e-3, 1e-4, 1e-6):
        one, = pictures(P.Circle(1, fill_opacity=1).scale(r).set_light(lamp))
        assert 16 <= max(one.shape) < 20


def seen_as(play, make, light: bool = True) -> list[int]:
    """How large the pictures of marks are in the package of a film that begins with what is made and lit."""
    s, h, out = P.Scene(), make(), []
    if light:
        h.set_light(P.Lamp((2, 2)))
    s.add(h)
    play(s, h)
    with pytest.MonkeyPatch.context() as at:
        settle = module.settle
        at.setattr(module, "settle", lambda *a: (settle(*a), out.extend(max(p.shape) for p in pictures(h, made=False))))
        for how in ({}, {"at": 0}):  # one frame has the picture that the film has
            s.to_wire(**how)
    assert len(out) == 2 and out[0] == out[1]
    return out[0]


def test_a_picture_of_marks_is_as_fine_as_the_film_shows_it() -> None:
    still, small, v = lambda s, h: s.wait(1), lambda: P.Circle(.1, fill_opacity=1), P.ValueTracker(1)  # noqa: E731
    first = seen_as(still, small)
    assert 50 < first < 60
    for play in (lambda s, h: s.play(h.animate.scale(4)), lambda s, h: (s.play(h.animate.scale(4)), s.play(P.FadeOut(h))),
                 lambda s, h: (s.play(s.camera.frame.animate.scale(.25)), s.play(s.camera.frame.animate.scale(4)))):
        assert seen_as(play, small) == pytest.approx(4 * first, abs=2)
    assert seen_as(still, lambda: small().set_light(P.Lamp((2, 2))).scale(4), light=False) == pytest.approx(4 * first, abs=2)
    assert seen_as(lambda s, h: s.play(v.animate.set_value(4)), lambda: small().scale(v.value)) == pytest.approx(4 * first, abs=2)
    assert 1400 <= seen_as(lambda s, h: s.play(h.animate.scale(100)), small) < 1600


def close(s, h) -> None:
    """The camera goes close within one play, and back."""
    s.play(s.camera.frame.animate(rate_func=P.there_and_back).scale(.25))


def by_a_value(s, h) -> None:
    v = P.ValueTracker(1)
    h.scale(v.value)
    s.play(v.animate(rate_func=P.there_and_back).set_value(4))


@pytest.mark.parametrize("play, larger", [
    (close, 4),
    (lambda s, h: s.play(h.animate(rate_func=P.there_and_back).scale(4)), 4),
    (lambda s, h: (s.play(h.animate.scale(4)), s.play(h.animate.scale(.25))), 4),
    (by_a_value, 4),
    (lambda s, h: (h.scale(1 + 3 * X.sin(P.time())), s.wait(4)), 4),
    (lambda s, h: (s.play(h.animate.scale(4)), s.play(h.animate.scale(.25)), close(s, h)), 4),  # neither is large in the other's time
    (lambda s, h: (h.scale(2), close(s, h), s.play(h.animate.scale(.5))), 8),
    (lambda s, h: (h.fix_in_frame(), s.add(P.Dot()), close(s, h)), 1),
])
def test_marks_are_as_fine_as_what_is_large_in_between_shows_them(play, larger, pld_ir) -> None:  # noqa: F811
    small = lambda: P.Circle(.1, fill_opacity=1)  # noqa: E731
    first = seen_as(lambda s, h: s.wait(1), small)
    assert seen_as(play, small) == pytest.approx(larger * first, abs=3)


def test_marks_are_as_fine_as_a_camera_that_follows_a_value_comes_near(pld_ir) -> None:  # noqa: F811
    def play(s, h, value):
        near = P.ValueTracker(1)
        try:
            s.camera.frame.set(height=8 / near.value)
        except (TypeError, NotImplementedError) as e:  # a camera of before C4's goes by its own animations alone
            pytest.skip(str(e))
        s.play(near.animate(rate_func=value).set_value(4))

    small = lambda: P.Circle(.1, fill_opacity=1)  # noqa: E731
    first = seen_as(lambda s, h: s.wait(1), small)
    for rate in (P.smooth, P.there_and_back):
        assert seen_as(lambda s, h, rate=rate: play(s, h, rate), small) == pytest.approx(4 * first, abs=3)


def window(size: float) -> P.Rectangle:
    return P.Rectangle(width=2 * size, height=size)


@pytest.mark.parametrize("play, larger", [
    (lambda s, h: s.add(P.View(window(1), width=6).to_corner(P.UR)), 3),  # what lies in the window, three times as large
    (lambda s, h: s.add(P.View(window(.5), width=6), window(1)), 6),
    (lambda s, h: s.add(P.View(window(1), width=6).scale(2).fix_in_frame()), 6),
    (lambda s, h: (s.add(w := window(4), P.View(w, width=8)), s.play(w.animate(rate_func=P.there_and_back).scale(.25))), 4),
    (lambda s, h: (s.add(v := P.View(window(1), width=2)), s.play(v.animate.scale(5)), s.play(v.animate.scale(.2))), 5),
    (lambda s, h: (s.add(P.View(window(1), width=6)), close(s, h)), 12),  # with the view the camera comes near the picture in it
    (lambda s, h: (s.add(P.View(window(1), width=6).fix_in_frame()), close(s, h)), 4),  # nearer than the view shows it, which stays as it is
    (lambda s, h: (s.add(P.View(width=4).fix_in_frame()), close(s, h)), 4),  # all of the picture, smaller
    (lambda s, h: s.add(P.View(window(1), width=6, exclude=[h])), 1),
    (lambda s, h: s.add(d := P.Dot(), P.View(window(1), width=6, only=[d])), 1),
    (lambda s, h: s.add(P.View(window(1), width=6, only=[h])), 3),
    (lambda s, h: (h.fix_in_frame(), s.add(P.View(window(1), width=6))), 1),
    (lambda s, h: (s.add(P.View(window(1), width=6, time=1, speed=0)), s.play(h.animate(rate_func=P.there_and_back).scale(2))), 6),  # as it was at another moment
])
def test_marks_are_as_fine_as_a_view_that_enlarges_them_shows_them(play, larger, pld_ir) -> None:  # noqa: F811
    small = lambda: P.Circle(.1, fill_opacity=1)  # noqa: E731
    first = seen_as(lambda s, h: s.wait(1), small)
    assert seen_as(lambda s, h: (play(s, h), s.wait(1)), small) == pytest.approx(larger * first, abs=max(3, .5 * larger + 1))


def test_marks_are_as_the_script_leaves_a_thing_where_its_size_is_not_known_between(pld_ir, monkeypatch) -> None:  # noqa: F811
    small = lambda: P.Circle(.1, fill_opacity=1)  # noqa: E731
    first = seen_as(lambda s, h: s.wait(1), small)

    def with_a_box(s, h):
        s.add(box := P.Rectangle(width=2, height=1))
        h.scale(box.live.get_width())
        s.wait(1)

    assert seen_as(with_a_box, small) == pytest.approx(2 * first, abs=3)
    assert seen_as(lambda s, h: (with_a_box(s, h), close(s, h)), small) == pytest.approx(8 * first, abs=3)  # and the camera's is
    monkeypatch.setattr("palladion.timeline.solve.tool", lambda: None)
    assert seen_as(close, small) == first


@pytest.mark.parametrize("grown, each_in_its_place", [
    (lambda v: v, True), (lambda v: v + .01, True), (lambda v: v / 3, True), (lambda v: X.minimum(P.time() / 2, 1), True), (lambda v: X.sin(np.pi * v), False)])
def test_what_grows_out_of_nothing_is_lit_as_what_it_grows_to(grown, each_in_its_place) -> None:
    def two():
        return P.VGroup(bar(), P.Circle(.5, fill_opacity=1).shift(2 * P.LEFT))

    lamp = P.Lamp((2, 2))
    whole, grows = two().set_light(lamp), two().scale(grown(P.ValueTracker(0).value)).set_light(lamp)
    scene = P.Scene()
    scene.add(grows)
    assert len(written(scene)[fb.NodeKind.FormPaint]) == 2
    if each_in_its_place:
        assert np.allclose(grows[0].node.lit.body.grid.size, whole[0].node.lit.body.grid.size)
        assert [max(p.shape) for p in pictures(grows)] == [max(p.shape) for p in pictures(whole)]


def test_each_colour_of_a_body_is_of_a_stuff_of_its_own() -> None:
    lamp, skin, robe = P.Lamp((2, 2)), "#c98a5a", P.Color("#8a3030")
    man = P.VGroup(P.Circle(1, color=skin, fill_opacity=1), P.Square(.5, color="#8b3131", fill_opacity=1), P.Dot(color="#efe7d6"))
    night = P.Palette("#111111", "#222222", "#333333", "#444444")
    man.set_light(lamp, stuff={skin: "skin", robe: "fur"}, palette={skin: night}, form={robe: P.Form(P.Ball((0, 0), 1))}, brush=.5)
    assert len(pictures(man)) == 2 and len({id(m.node.lit.body) for m in man}) == 1  # fur has one of its own
    face, coat, eye = (m.node.lit for m in man)
    assert [m.stuff for m in (face, coat, eye)] == [STUFFS["skin"], STUFFS["fur"], Stuff()] and face.brush == .5 * STUFFS["skin"].brush
    assert np.allclose(face.palette.hot[:3], 4 / 15)
    assert coat.palette is eye.palette is None and coat.form is not None and face.form is eye.form is None
    soft, _, usual = (as_it_begins(lights(m)["light"].softness) for m in man)
    assert soft == pytest.approx(STUFFS["skin"].edge * usual)
    scene = P.Scene()
    scene.add(man.copy())
    assert scene.to_wire()
    for wrong, match in (({"stuff": "silk"}, "'skin', 'hair', 'cloth', 'fur'"), ({"stuff": {"#00ff00": "skin"}}, "#00ff00, and nothing here .* #8b3131"),
                         ({"stuff": {skin: 3}}, "stuff= is one of")):
        with pytest.raises(ValueError, match=match):
            man.copy().set_light(lamp, **wrong)
    with pytest.warns(UserWarning, match="stuff= is said of #00ff00, and nothing here .* #8b3131"):  # the others are taken
        assert man.copy().set_light(lamp, stuff={skin: "skin", "#00ff00": "hair"})[0].node.lit.stuff == STUFFS["skin"]
    for wrong in ({"palette": {skin: "#111111"}}, {"form": {skin: P.Ball((0, 0), 1)}}):
        with pytest.raises(TypeError, match="one for each colour"):
            man.copy().set_light(lamp, **wrong)


def test_borders_are_torn_as_much_as_each_stuff_has_them() -> None:
    lamp, moon = P.Lamp((2, 2)), P.Lamp(direction=(-1, .5, .3), color="#5989ff")
    assert STUFFS["skin"].torn < STUFFS["cloth"].torn == STUFFS["hair"].torn == STUFFS["fur"].torn < 1 and STUFFS["skin"].seam > STUFFS["cloth"].seam
    paint = lambda a: next(c for c in a.node.children if isinstance(c, N.FormPaint))  # noqa: E731
    for stuff in (None, *STUFFS):
        of, a, twice, smooth = Stuff() if stuff is None else STUFFS[stuff], *(bar().set_light(lamp, moon, stuff=stuff, **how) for how in ({}, {"torn": 2}, {"torn": 0}))
        for m in (a, twice, smooth):
            _made(m.node)
        assert [paint(m).torn for m in (a, twice, smooth)] == [of.torn, min(2 * of.torn, 1), 0]
        rough = lights(a)["light"].grain / lights(smooth)["light"].grain
        assert rough == pytest.approx(1 + module._TEARS * of.torn)
        for m in (a, smooth):  # the seam shows between where it begins and where the light over it does
            at = {name: as_it_begins(lights(m)[name].at) for name in ("seam", "light", "hot")}
            assert at["light"] - at["seam"] == pytest.approx(of.seam) and at["light"] < at["hot"]
    clean = bar().set_light(lamp, torn=1, grain=0, brush=0)
    _made(clean.node)
    assert paint(clean).torn == 0 and paint(clean).strokes is None  # no marks, so nothing to end in
    for wrong in ({"torn": -.1}, {"torn": "much"}, {"torn": float("nan")}):
        with pytest.raises((ValueError, TypeError), match="torn"):
            bar().set_light(lamp, **wrong)


def test_torn_borders_are_in_the_package() -> None:
    def film(**how):
        a, scene = bar().set_light(P.Lamp((2, 2)), stuff="cloth", **how), P.Scene()
        b = a.copy().shift(3 * P.LEFT)
        scene.add(a, b)
        scene.play(a.animate.shift(P.UP), a.light.edge.animate.set_value(2))
        return scene

    def torn(scene, **how) -> list[float]:
        comp, out = fb.ScenePackage.GetRootAs(container.read(scene.to_wire(**how)).ir, 0).Composition(), []
        for i in range(comp.NodesLength()):
            if (n := comp.Nodes(i)).KindType() == fb.NodeKind.FormPaint:
                paint = fb.FormPaint()
                paint.Init(n.Kind().Bytes, n.Kind().Pos)
                out.append(paint.Torn())
        return out

    assert torn(film()) == torn(film(), at=.5) == [STUFFS["cloth"].torn] * 2  # a copy's too, and a frame's of its own
    assert torn(film(torn=0)) == [0, 0] and film(torn=0).to_wire() == film(torn=0).to_wire() != film().to_wire()


def test_folds_take_the_marks_of_what_they_lie_on() -> None:
    lamp = P.Lamp((2, 2))
    coat, fold = P.Rectangle(width=2, height=3, color="#f8e1c0", fill_opacity=1), P.Triangle(color="#cdb48c", fill_opacity=1).scale(.3)
    man = P.VGroup(coat, fold).set_light(lamp, stuff={"#f8e1c0": "cloth", "#cdb48c": "cloth"})
    assert len(pictures(man)) == 1
    one, other = (next(c for c in m.node.children if isinstance(c, N.FormPaint)) for m in man)
    assert one.torn == other.torn == STUFFS["cloth"].torn and one.reach == other.reach


def test_marks_turn_round_the_end_of_a_limb() -> None:
    """From half the limb's width on they run with its end, and before that along its sides, on a body as large as you like."""
    t = np.linspace(0, np.pi, 60)
    limb = np.vstack([np.stack([np.cos(t), 4 + np.sin(t)], 1), np.stack([-np.cos(t), -np.sin(t)], 1)])
    body = np.array([(-6., -6), (6, -6), (6, 8), (-6, 8)])
    for outlines in ([[limb]], [[limb], [body]]):
        p = np.vstack([line for lines in outlines for line in lines])
        grid = F.Grid((*p.min(0), *p.max(0)), 128, 4)
        c, s = F.way(grid, outlines)
        up = lambda y: float(grid.seen(np.abs(s), np.array(0.), np.array(y)))  # noqa: E731
        for deep in (.15, .3, .45):
            assert up(5 - deep) < .5 and up(-1 + deep) < .5, deep
        for y in (1, 2, 3):
            assert up(y) > .95


def test_a_second_lamp_that_is_far_gives_a_cold_edge() -> None:
    near, moon = P.Lamp((2, 2)), P.Lamp(direction=(-1, .5, .3), color="#5989ff")
    for lamps, has in (((near, moon), True), ((moon, near), False), ((moon,), False)):
        a = bar().set_light(*lamps)
        _made(a.node)
        assert ("rim" in lights(a)) == has and "seam" in lights(a)
    blue = np.array([89, 137, 255]) / 255
    for base in ("#e8935f", "#333f7b", "#2a1c22"):  # a little brighter than the lamp's other light
        got = colours([int(base[k:k + 2], 16) / 255 for k in (1, 3, 5)], blue, (1, 1, 1))
        assert .01 < (got["rim"] - got["other"]).min() and (got["rim"] - got["other"]).max() < .15
    one, two = (bar().set_light(near, moon, palette=P.Palette("#111111", "#222222", "#333333", "#444444", other)) for other in ("#404040", None))
    for a in (one, two):
        _made(a.node)
    assert lights(one)["rim"].on_base is None and lights(one)["rim"].children[0].children[0].fill_color == pytest.approx([1.12 * 64 / 255 + .05] * 3)
    assert lights(two)["rim"].on_base == F.ON_BASE["rim"]  # the shape's own colour, as the package is written


def test_what_has_no_light_is_said() -> None:
    lamp = P.Lamp((0, 0))
    for wrong, match in (({}, "say one of the two"), ({"at": (0, 0), "direction": (1, 0, 0)}, "say one of the two")):
        with pytest.raises(ValueError, match=match):
            P.Lamp(**wrong)
    with pytest.raises(TypeError, match="P.Lamp"):
        P.Square().set_light(P.Dot())
    with pytest.raises(NotImplementedError, match="no shapes"):
        P.Text("a").set_light(lamp)
    with pytest.raises(NotImplementedError, match="fox.light.more"):
        P.Square().animate.set_light(lamp)
    for turn in (P.Transform, P.ReplacementTransform):
        scene, a = P.Scene(), P.Square(fill_opacity=1).set_light(lamp)
        scene.add(a)
        scene.play(turn(a, P.Circle(1)))
        with pytest.raises(Exception, match="does not turn into another yet"):
            scene.to_wire()
    scene, two = P.Scene(), P.Square(fill_opacity=1, fill_color=P.LinearGradient(P.RED, P.BLUE))
    scene.add(two.set_light(lamp, palette=P.Palette("#111111", "#222222", "#333333", "#444444")))
    with pytest.warns(UserWarning, match="keep their gradient"):
        scene.to_wire()


def test_a_painted_surface_is_lit_as_it_is_painted() -> None:
    lamp, moon = P.Lamp((2, 1), color=P.GOLD), P.Lamp(direction=(-1, .5, .3), color="#5989ff")
    sky = P.Square(fill_opacity=1, fill_color=P.LinearGradient(P.RED, P.BLUE, grain=.5))
    card, plain = P.Circle(1, fill_opacity=1), P.Circle(1, color=P.GREEN, fill_opacity=1)
    card.set_fill(P.ImagePaint(np.full((4, 4, 4), 200, np.uint8)))
    P.VGroup(sky, card, plain).set_light(lamp, moon)
    scene = P.Scene()
    scene.add(sky, card, plain)
    scene.play(sky.animate.set_fill(P.LinearGradient(P.GREEN, P.YELLOW)), lamp.animate.set_color(P.RED), plain.animate.set_color(P.BLUE))
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        wire = scene.to_wire()
    comp = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).Composition()
    K, kinds, nodes = fb.NodeKind, [], [comp.Nodes(i) for i in range(comp.NodesLength())]

    def of(n, cls):
        t = n.Kind()
        got = cls()
        got.Init(t.Bytes, t.Pos)
        return got

    for n in nodes:
        if n.KindType() == K.FormPaint:
            base = of(n, fb.FormPaint).Base()
            kinds.append(None if base is None else nodes[base.Node()].KindType())
            assert of(n, fb.FormPaint).ShadeSheen() == F.SHADE_SHEEN
        if n.KindType() == K.FormLight:
            assert of(n, fb.FormLight).OnBase()
    assert sorted(kinds, key=str) == sorted([K.LinearGradient, K.ImagePaint, None], key=str)
    assert sky.node.fill_paint.node.KIND == K.LinearGradient and scene.to_wire() == scene.to_wire()


def test_another_lamp_shines_on_the_shapes_own_colour_under_a_palette(monkeypatch) -> None:
    lamps = P.Lamp((1, 1)), P.Lamp(direction=(.8, .5, .3), color="#5989ff")
    face, turns = (P.Circle(fill_color="#e8935f", fill_opacity=1, stroke_width=0) for _ in range(2))
    for m in (face, turns):
        m.set_light(*lamps, palette=P.Palette("#46263f", "#b23f1e", "#ea8a42", "#ffc684"))
    scene, made = P.Scene(), []
    scene.add(face, turns)
    scene.play(turns.animate.set_color(P.BLUE))

    def seen(core, nets) -> None:  # the nodes as they are written
        settle(core, nets)
        for m in (face, turns):
            other = lights(m)["other"]
            made.append((other.on_base, other.children[0].children[0].base("fill_color")))

    settle = module.settle
    monkeypatch.setattr(module, "settle", seen)
    scene.to_wire()
    (_, still), (_, moves) = made
    assert [round(255 * v) for v in still] == [85, 104, 175] and made[0][0] is None
    assert not isinstance(still[0], Expr) and isinstance(moves[0], Expr)


def form_paints(scene) -> list:
    out = []
    for node in written(scene)[fb.NodeKind.FormPaint]:
        out.append(fb.FormPaint())
        out[-1].Init(node.Kind().Bytes, node.Kind().Pos)
    return out


def test_the_parts_of_a_drawing_take_the_lamp_from_one_another() -> None:
    lamps = P.Lamp((3, 3)), P.Lamp(direction=(-1, .5, .3))

    def drawn() -> P.VGroup:
        plain = dict(fill_opacity=1, stroke_width=0)
        arm = P.VGroup(P.Rectangle(width=2, height=.5, **plain), P.Circle(.35, **plain).shift(P.RIGHT))
        return P.VGroup(P.Ellipse(3, 4, **plain), P.Circle(.5, **plain).shift(P.DOWN), arm)

    def cast(*shown) -> tuple:
        """How many throw a shadow on each part, and how far the farthest reaches."""
        scene = P.Scene()
        scene.add(*(m.copy() for m in shown))
        paints = form_paints(scene)
        return sorted(p.CastersLength() for p in paints), max(p.ShadowReach() for p in paints)

    figure = drawn().set_light(*lamps, shadow=.9)
    limbs = figure[0].node.lit.body.limbs((0, 1, 2, 3))
    assert [bool(v) for v in limbs] == [True, False, True, True]  # the spot lies on the body: it is a marking
    assert all(on > 0 < up for way in limbs[2] for _, _, on, up, _ in way)  # they stand on the drawing's swell
    counts, reach = cast(figure)
    assert counts == [0, 0, 2, 2] and reach == pytest.approx(3 * .35, abs=.2)
    assert cast(figure, figure)[0] == [0, 0, 0, 0, 2, 2, 2, 2]  # each copy's own parts
    assert cast(figure[0])[0] == [0]
    figure = drawn()
    assert cast(figure.set_light(*lamps, shadow=.9, casts=figure[1]))[0] == [0, 0, 0, 1]
    assert cast(figure.set_light(*lamps))[0] == [0, 0, 2, 2]
    assert cast(figure.set_light(*lamps, shadow=0)) == ([0, 0, 0, 0], 0)
    with pytest.raises(ValueError, match="has no shapes"):
        figure.set_light(*lamps, shadow=1, casts=[P.VGroup()])
    before, behind = (P.Circle(.4, fill_opacity=1) for _ in "ab")  # what isn't lit with it throws one on what stands behind it
    figure.set_light(*lamps, shadow=1, casts=[before, behind])
    assert cast(P.VGroup(behind, figure, before))[0] == [1, 1, 1, 1] and cast(figure)[0] == [0, 0, 0, 0]

    assert cast(drawn().set_light(lamps[1])) == ([0, 0, 0, 0], 0)  # a lamp far away throws none
    far = P.VGroup(*(P.Circle(.2, fill_opacity=1).shift(3*k*P.RIGHT) for k in range(4)))
    assert cast(far.set_light(*lamps))[0] == [0, 0, 0, 0]  # out of one another's reach
    back = drawn()
    back[1].set_z_index(1), back[0].set_z_index(-1)
    assert cast(back.set_light(*lamps))[0] == [0, 0, 0, 2]  # as painted, not as listed: the spot lies over the arm now
    late, scene = drawn().set_light(*lamps, shadow=0), P.Scene()
    scene.add(late)
    scene.play(late.light.shadow.animate.set_value(.9))
    assert any(n.PropertiesLength() for n in written(scene)[fb.NodeKind.FormLight])
    t, scene = P.ValueTracker(1.0), P.Scene()
    dots = [P.ParametricFunction(lambda u, k=k: (k + t.value * np.cos(u), t.value * np.sin(u), 0), t_range=(0, 6.28, .5), fill_opacity=1) for k in (0, 1)]
    scene.add(t, P.VGroup(*dots).set_light(*lamps, form=P.Form(P.Ball((0, 0, 0), 1))))
    scene.to_wire()  # no outline to find a body in


def test_a_part_takes_the_lamp_from_what_comes_near_it_and_no_other() -> None:
    def shaded(change=lambda s, h: None, far=8) -> int:
        two, scene = P.VGroup(P.Circle(1, fill_opacity=1), P.Rectangle(width=.4, height=2, fill_opacity=1).shift(far * P.RIGHT)), P.Scene()
        scene.add(two.set_light(P.Lamp((2, 2))))
        change(scene, two)
        return sum(p.CastersLength() for p in form_paints(scene))

    assert shaded(far=.5) == 1 and shaded() == 0
    for change in (lambda s, h: s.play(h[1].animate.shift(8 * P.LEFT)), lambda s, h: s.play(P.Rotate(h[1], P.PI, about_point=4.5 * P.RIGHT)),
                   lambda s, h: h[1].shift(7.5 * P.LEFT), lambda s, h: s.play(h[0].animate.scale(9))):
        assert shaded(change) == 1
    assert shaded(lambda s, h: h[1].shift(20 * P.RIGHT), far=.5) == 0


def test_what_all_shapes_say_alike_is_in_the_package_once() -> None:
    def nodes(count: int, **how) -> dict:
        scene = P.Scene()
        scene.add(P.VGroup(*(P.Circle(.5, fill_opacity=1).shift(k * P.RIGHT) for k in range(count))).set_light(P.Lamp((2, 2)), P.Lamp(direction=(-1, .5, .3)), **how))
        return {k: len(v) for k, v in written(scene).items()}

    few, many = nodes(2), nodes(9)
    for kind in (fb.NodeKind.StopList, fb.NodeKind.GradientStop, fb.NodeKind.ImagePaint):
        assert few[kind] == many[kind], kind
    assert many[fb.NodeKind.FormLight] == 9 / 2 * few[fb.NodeKind.FormLight] and many[fb.NodeKind.Form] > 9  # each swells by itself
    assert nodes(9, form=P.Form(P.Ball((4, 0), 5)), shadow=0)[fb.NodeKind.Form] == 1


def spread(h) -> np.ndarray:
    """Where the middle, the right side and the top of the picture that is a shape's form come to lie in the scene."""
    _made(h.node)
    form = next(c for c in h.node.children if isinstance(c, N.Form))
    (piece,), node = form.pieces, h.node
    a, b, c, d, e, f = piece.place
    w, t = piece.size
    p = np.array([(a * x + c * y + e, b * x + d * y + f, 0) for x, y in ((w / 2, t / 2), (w, t / 2), (w / 2, t))])
    while node is not None:
        p = p @ np.array(linear_of(node), float).T + np.array(node.base("translation"), float)
        node = node.parent
    return p[:, :2]


def bar():
    return P.Rectangle(width=2, height=1, fill_opacity=1, stroke_width=0).shift(P.RIGHT)


@pytest.mark.parametrize("edit", [
    lambda m: m.shift(2 * P.UP), lambda m: m.scale(2), lambda m: m.rotate(.7), lambda m: m.stretch(3, 0), lambda m: m.flip(P.UP),
    lambda m: m.scale(.5).shift(P.LEFT).rotate(-1.2), lambda m: P.VGroup(m, P.Dot((3, 3, 0))).scale(2).shift(P.DOWN)])
def test_a_form_goes_where_its_shape_does(edit) -> None:
    lamp, before, after = P.Lamp((0, 0)), bar(), bar()
    before.set_light(lamp)
    edit(before)
    edit(after)
    grown = np.array(spread(before))
    middle = np.array(after.get_center()[:2], float)
    assert np.allclose(grown[0], middle, atol=1e-6)
    v = np.array(after.get_vertices())[:, :2]  # the picture is the bar with a margin: 70 cells of 64 across, 38 of 32 up
    right, top = (v[0] + v[3]) / 2, (v[0] + v[1]) / 2
    assert np.allclose(grown[1] - middle, (right - middle) * 70 / 64, atol=1e-6)
    assert np.allclose(grown[2] - middle, (top - middle) * 38 / 32, atol=1e-6)


def test_brush_marks_turn_with_the_shape() -> None:
    lamp, a = P.Lamp((0, 0)), bar()
    pixels = lambda m: next(c for c in m.node.children if isinstance(c, N.ImagePaint)).pixels.astype(float)  # noqa: E731
    b = a.set_light(lamp).copy().rotate(P.PI / 2)
    c = a.copy().scale(3)
    for m in (a, b, c):
        _made(m.node)
    assert next(n for n in c.node.children if isinstance(n, N.ImagePaint)).pixels is a.node.lit.body.image()[0]
    ways, turned = pixels(a)[..., :2] - 128, pixels(b)[..., :2] - 128  # a quarter turn: (x, y) is (-y, x)
    assert np.abs(turned[..., 0] + ways[..., 1]).max() <= 1 and np.abs(turned[..., 1] - ways[..., 0]).max() <= 1


def test_an_outline_made_another_is_lit_again() -> None:
    a = bar().set_light(P.Lamp((0, 0)))
    a.apply_function(lambda p: (p[0], p[1] * p[0], p[2]))
    scene = P.Scene()
    scene.add(a)
    with pytest.raises(Exception, match="say `set_light` after the edit"):
        scene.to_wire()
    a.set_light(P.Lamp((0, 0)))
    assert scene.to_wire()


def test_a_shape_that_is_filled_later_is_a_body_of_its_own() -> None:
    lamp, ring, late, ball = P.Lamp((0, 0)), P.Circle(3), P.Square(1), P.Circle(1, fill_opacity=1)
    P.VGroup(ring, late, ball).set_light(lamp)
    scene = P.Scene()
    scene.add(ring, late, ball)
    scene.play(late.animate.set_fill(P.RED, 1))
    assert len(written(scene)[fb.NodeKind.FormPaint]) == 2  # the ring's never has one
    body = ball.node.lit.body
    assert body.filled == [False, False, True] and body.part(2) == (body, 2) and body.part(1)[0].nodes == [late.node]
    assert body.grid.size[0] < 2.5
    scene = P.Scene()
    scene.add(P.Circle(1).set_light(lamp))
    with pytest.warns(UserWarning, match="never has a fill"):
        scene.to_wire()


@pytest.mark.parametrize("at", [(0, 0, 0), (-3.42818519, -.88488889, 0)])
def test_what_draws_nothing_takes_no_light(at) -> None:
    lamp, man, point = P.Lamp((2, 2)), bar(), P.VectorizedPoint(at)
    P.VGroup(man, point).set_light(lamp)
    P.VGroup(dot := P.Dot(at, radius=1e-3), P.Rectangle(width=9, height=.2, fill_opacity=1)).set_light(lamp)
    scene = P.Scene()
    scene.add(man, point, dot)
    assert len(written(scene)[fb.NodeKind.FormPaint]) == 2 and "lit" not in vars(point.node)


def test_what_follows_a_value_is_lit_as_that_begins() -> None:
    lamp, still, by = P.Lamp((2, 2)), bar().scale(2), P.ValueTracker(2)
    still.set_light(lamp)
    goes = bar()
    goes.scale(by.value).shift(by.value * P.UP)
    goes.set_light(lamp)
    assert np.allclose(goes.node.lit.body.grid.size, still.node.lit.body.grid.size)
    scene = P.Scene()
    scene.add(by, goes)
    scene.play(by.animate.set_value(1))
    assert scene.to_wire()


def test_what_holds_a_lamp_comes_on_as_ever() -> None:
    """Neither an animation that is prepared late nor what holds a lamp is touched for the light of something else."""
    def timeline(lit: bool, play) -> P.Scene:
        scene, stand, lamp = P.Scene(), bar(), P.Lamp((2, 2))
        if lit:
            stand.set_light(lamp)
        scene.add(stand)
        play(scene, lamp)
        return scene

    def late(scene, lamp) -> None:
        a, b = P.Square(fill_opacity=1), P.Circle(fill_opacity=1)
        scene.add(a)
        scene.play(P.Transform(a, P.Triangle(fill_opacity=1)))
        scene.play(P.FadeTransform(a, b))

    def held(scene, lamp) -> None:
        scene.wait(.5)
        scene.play(P.FadeIn(P.Layer(P.Square(key="man", fill_opacity=1), lamp, key="room")))

    def last(scene, lamp) -> None:
        title = P.Square()
        scene.add(title)
        scene.play(P.FadeTransform(title, P.Layer(P.Square(key="man", fill_opacity=1), lamp, key="room")))

    def seen(scene) -> list:
        comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
        room = next(k for k in range(comp.NodesLength()) if comp.Nodes(k).Key() == b"room")
        n, tracks = comp.Nodes(room), [comp.Tracks(k) for k in range(comp.TracksLength())]
        said = {n.Properties(k).Id(): n.Properties(k).ValueType() for k in range(n.PropertiesLength())}
        return [said, sorted((t.Property(), t.ClipsLength()) for t in tracks if t.Node() == room)]

    for lit in (False, True):  # refused by what it is, not for being asked too early
        with pytest.raises(Exception, match="SUBJECT_GEOMETRY_UNAVAILABLE"):
            timeline(lit, late).to_wire()
    for play in (held, last):
        assert seen(timeline(True, play)) == seen(timeline(False, play))


def test_a_lamp_needs_not_be_put_on_the_scene() -> None:
    K = fb.NodeKind
    for how in ("still", "moved", "shadow", "brought", "grouped"):
        scene, marker, front = P.Scene(), P.Dot((2, 2, 0)), P.ValueTracker(1.0)
        lamp, man = P.Lamp(marker, front=front.value), bar()
        man.set_light(lamp)
        scene.add(man)
        if how == "shadow":
            scene.add(P.CastShadow(man, lamp))
        if how == "grouped":
            other = P.VGroup(P.Square(9), lamp)
        if how == "moved":
            scene.play(front.animate.set_value(2), lamp.strength.animate.set_value(.5))
        if how == "brought":
            scene.play(P.FadeIn(lamp))
        got = written(scene)
        assert len(got[K.FormLamp]) == 1, how
        assert lamp.node.parent is (other.node if how == "grouped" and lamp.node.parent is not None else None)
    scene, lamp = P.Scene(), P.Lamp((2, 2))
    scene.add(bar().set_light(lamp))
    scene.play(lamp.animate.shift(P.LEFT))
    scene.play(lamp.animate.set_opacity(.2))
    assert len(written(scene)[K.FormLamp]) == 1


def test_a_lamp_goes_out_as_a_thing_fades() -> None:
    lamp = P.Lamp((0, 0), strength=2)
    assert lamp.node.base("stroke_opacity") == 1 and lamp.node.base("stroke_width") == 0
    lamp.set_opacity(.25)
    assert lamp.node.base("stroke_opacity") == .25
    lamp.fade(.5)
    assert lamp.node.base("stroke_opacity") == .125


def test_a_copy_stands_under_the_same_lamp() -> None:
    lamp, a = P.Lamp((0, 0)), P.Square(fill_opacity=1)
    b = a.set_light(lamp).copy().shift(P.UP)
    scene = P.Scene()
    scene.add(a, b)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        got = written(scene)
    assert len(got[fb.NodeKind.FormLamp]) == 1 and len(got[fb.NodeKind.FormPaint]) == 2


def test_less_light_reaches_what_lies_in_a_hollow(monkeypatch) -> None:
    lamp, moon, opens = P.Lamp((0, 3)), P.Lamp(direction=(1, 0, .3)), P.ValueTracker(.5)
    face, mouth, teeth, cave = (P.Square(s, fill_opacity=1) for s in (3, 1, .5, 1))
    girl = P.VGroup(*(P.Square(fill_opacity=1) for _ in range(2)))
    girl[1].set_light(share=.5)
    girl.set_light(lamp, share=.6, palette=P.Palette("#102030", "#203040", "#304050", "#405060"))  # on all of her, times what a part has
    man = P.VGroup(face, mouth, teeth, cave.shift(4 * P.RIGHT))
    assert mouth.set_light(share=.4) is mouth and "lit" not in vars(mouth.node)
    teeth.set_light(share=.4)
    man.set_light(lamp, moon)
    teeth.set_light(share=2)  # after it, and in place of what was said before
    cave.set_light(share=opens.value)
    twin = mouth.copy()
    scene = P.Scene()
    scene.add(man, twin, opens, girl)
    scene.play(opens.animate.set_value(1))
    seen, settle = [], module.settle
    monkeypatch.setattr(module, "settle", lambda *a: (settle(*a), seen.extend((lights(h), h.node.fill_paint.node.shade) for h in (face, mouth, teeth, cave, twin, *girl))))
    scene.to_wire()
    (whole, shade), (dim, dark), (more, same), (follows, _), (copied, _), (her, _), (hers, _) = seen
    for name, light in whole.items():
        assert dim[name].gain == copied[name].gain == .4 * light.gain and more[name].gain == 2 * light.gain and isinstance(follows[name].gain, Expr)
    assert her["seam"].gain == .6 * whole["seam"].gain and hers["seam"].gain == .3 * whole["seam"].gain
    assert same == shade and np.allclose(dark, np.array(shade) * (module.HOLLOW + .4 * (1 - module.HOLLOW)))
    with pytest.raises(ValueError, match="torn= is of a light, so name its lamps too"):
        P.Square().set_light(share=.4, torn=.5)
    with pytest.raises(ValueError, match="share of the light that reaches it is a number from 0"):
        P.Square().set_light(share=-1)
    with pytest.raises(NotImplementedError, match="has no shapes"):
        P.VGroup().set_light(share=.4)


def test_a_copied_room_has_a_lamp_of_its_own() -> None:
    lamp, man = P.Lamp((3, 1)), bar()
    man.set_light(lamp)
    room = P.VGroup(man, lamp)
    twin = room.copy().shift(3 * P.UP)
    assert man.node.lit.lamps == (lamp,) and twin[0].node.lit.lamps == (twin[1],)
    assert man.copy().node.lit.lamps == (lamp,)
    scene = P.Scene()
    scene.add(room, twin)
    assert len(written(scene)[fb.NodeKind.FormLamp]) == 2
    assert np.allclose(spread(twin[0])[0], twin[0].get_center()[:2])
