"""Light on a drawing: the form an outline is swelled to, the colours a lamp makes, and what the package has of them."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion import light
from palladion.core import nodes as N
from palladion.expr import Expr
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.light import _made
from palladion.light import form as F
from palladion.mobject.frame import linear_of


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


def test_strokes_lead_to_the_middle_of_their_marks() -> None:
    grid = F.Grid((-1, -1, 1, 1), 64, 3)
    image, reach = F.strokes(grid, F.swelled(grid, grid.inside([disc()], False), [([disc()], False)]), pixels=256)
    assert image.shape == (256, 256, 4) and (image[..., 3] == 255).all()
    assert .02 < reach < .2 and image[..., 2].std() > 20 and (image[..., :2] != 128).mean() > .8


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
    assert [len(got[k]) for k in (K.FormLamp, K.Form, K.FormPaint, K.FormLight)] == [2, 2, 2, 8]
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

    def seen(core) -> None:  # the nodes as they are written
        settle(core)
        for m in (face, turns):
            other = m.node.fill_paint.node.children[0]
            made.append((other.on_base, other.children[0].children[0].base("fill_color")))

    settle = light.settle
    monkeypatch.setattr(light, "settle", seen)
    scene.to_wire()
    (_, still), (_, moves) = made
    assert [round(255 * v) for v in still] == [85, 104, 175] and made[0][0] is None
    assert not isinstance(still[0], Expr) and isinstance(moves[0], Expr)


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
        comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
        paints = []
        for i in range(comp.NodesLength()):
            if comp.Nodes(i).KindType() == fb.NodeKind.FormPaint:
                t = comp.Nodes(i).Kind()
                paints.append(fb.FormPaint())
                paints[-1].Init(t.Bytes, t.Pos)
        return sorted(p.CastersLength() for p in paints), max(p.ShadowReach() for p in paints)

    figure = drawn().set_light(*lamps, shadow=.9)
    limbs = figure[0].node.lit.body.limbs((0, 1, 2, 3))
    assert [bool(v) for v in limbs] == [True, False, True, True]  # the spot lies on the body: it is a marking
    assert all(z > 0 for way in limbs[2] for _, _, z, _ in way)  # they stand on the drawing's swell
    counts, reach = cast(figure)
    assert counts == [0, 0, 2, 2] and reach == pytest.approx(3 * .35, abs=.2)
    assert cast(figure, figure)[0] == [0, 0, 0, 0, 2, 2, 2, 2]  # each copy's own parts
    assert cast(figure[0])[0] == [0]
    figure = drawn()
    assert cast(figure.set_light(*lamps, shadow=.9, casts=figure[1]))[0] == [0, 0, 0, 1]
    assert cast(figure.set_light(*lamps))[0] == [0, 0, 2, 2]
    assert cast(figure.set_light(*lamps, shadow=0)) == ([0, 0, 0, 0], 0)
    with pytest.raises(ValueError, match="is none"):
        figure.set_light(*lamps, shadow=1, casts=[P.Circle()])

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
    assert next(n for n in c.node.children if isinstance(n, N.ImagePaint)).pixels is a.node.lit.body.image[0]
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
