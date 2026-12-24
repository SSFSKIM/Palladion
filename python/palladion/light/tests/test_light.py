"""Light on a drawing: the form an outline is swelled to, the colours a lamp makes, and what the package has of them."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.light import form as F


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
    z = F.swelled(grid, grid.inside([disc()], False))
    x, y = grid.middles()
    x, y = np.meshgrid(x, y)
    r = np.hypot(x, y)
    assert np.abs(z - np.sqrt(np.maximum(1 - r * r, 0)))[r < .9].max() < .03
    assert (z[r > 1.02] < 0).all()


def test_what_holds_a_place_follows_the_fill_rule() -> None:
    grid = F.Grid((-1, -1, 1, 1), 40, 1)
    rings = [disc(), .5 * disc()]
    middle = grid.rows // 2, grid.cols // 2
    assert grid.inside(rings, False)[middle] and not grid.inside(rings, True)[middle]
    assert grid.inside([disc(), .5 * disc()[::-1]], False)[middle] == False  # noqa: E712


def test_small_parts_have_no_relief_of_their_own() -> None:
    assert F.share(.05, 1) == 0 and F.share(.3, 1) == F.share(1, 1) == F.OWN and 0 < F.share(.15, 1) < F.OWN


def test_the_colours_are_the_painters() -> None:
    """Those he laid on skin and on a dark cloak, from their flat colours alone."""
    rgb = lambda h: tuple(int(h[k:k + 2], 16) / 255 for k in (1, 3, 5))  # noqa: E731
    his = {"#e8935f": ("#46263f", "#b23f1e", "#ea8a42", "#ffc684"), "#333f7b": ("#1d1946", "#40264f", "#63456f", "#a07078")}
    for flat, four in his.items():
        got = F.colours(rgb(flat), rgb("#ffcebe"), rgb(F.SHADE))
        for name, one in zip(("shade", "seam", "light", "hot"), four, strict=True):
            assert np.abs(np.subtract(got[name], rgb(one))).max() < .13, (flat, name)
    eye = F.colours(rgb("#2a1c22"), rgb(F.LAMP), rgb(F.SHADE))
    assert max(max(eye[k]) for k in ("shade", "light")) < .19


def test_strokes_lead_to_the_middle_of_their_marks() -> None:
    grid = F.Grid((-1, -1, 1, 1), 64, 3)
    image, reach = F.strokes(grid, F.swelled(grid, grid.inside([disc()], False)), pixels=256)
    assert image.shape == (256, 256, 4) and (image[..., 3] == 255).all()
    assert .02 < reach < .2 and image[..., 2].std() > 20 and (image[..., :2] != 128).mean() > .8


def test_a_lit_drawing_in_the_package() -> None:
    scene, candle = P.Scene(), P.Dot((2, 1, 0))
    lamp, moon = P.Lamp(candle, front=1, reach=3), P.Lamp(direction=(-1, .5, .3), color="#5989ff")
    man = P.VGroup(P.Circle(1, color=P.RED, fill_opacity=1), P.Square(.5, color=P.BLUE, fill_opacity=1), P.Line())
    man.set_light(lamp, moon)
    scene.add(man, candle)
    scene.play(candle.animate.shift(P.LEFT), man.light.more.animate.set_value(.3), man[0].animate.set_color(P.GREEN))
    got = written(scene)
    K = fb.NodeKind
    assert [len(got[k]) for k in (K.FormLamp, K.Form, K.FormPaint, K.FormLight)] == [2, 2, 2, 8]
    assert man[0].node.fill_paint is None and lamp.node.parent is None  # what is written is not the script's
    assert scene.to_wire() == scene.to_wire()
    dark = P.VGroup(P.Circle(1, color=P.RED, fill_opacity=1)).set_light(lamp).set_light(None)
    scene = P.Scene()
    scene.add(dark)
    assert K.FormPaint not in written(scene)


def test_a_form_said_by_hand_follows_what_it_names() -> None:
    face, eye = P.Circle(1, color=P.RED, fill_opacity=1).shift(P.RIGHT), P.Dot((1, .2, 0))
    face.set_light(P.Lamp((2, 2)), form=P.Form(P.Ball((1, 0), 1), P.Capsule((1, 0), eye, (1, .1), height=(0, .5)), P.Dent(eye, .1, .05)),
                   palette=P.Palette("#111111", "#222222", "#333333", "#444444"))
    form = next(c for c in face.node.children if isinstance(c, N.Form))
    assert [p.ends for p in form.pieces] == [(0, 0), (0, 1), (2, 2)]
    assert [form.components[k].value for k in (0, 1, 2, 3)] == [0 if face.node.base("translation")[0] else 1, 0, 0, 1]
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
    with pytest.raises(NotImplementedError, match="no filled shapes"):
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
    scene.add(two.set_light(lamp))
    with pytest.warns(UserWarning, match="keep their gradient"):
        scene.to_wire()


def test_a_copy_stands_under_the_same_lamp() -> None:
    lamp, a = P.Lamp((0, 0)), P.Square(fill_opacity=1)
    b = a.set_light(lamp).copy().shift(P.UP)
    scene = P.Scene()
    scene.add(a, b)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        got = written(scene)
    assert len(got[fb.NodeKind.FormLamp]) == 1 and len(got[fb.NodeKind.FormPaint]) == 2
