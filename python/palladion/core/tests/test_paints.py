"""Gradients, blurred pictures and images as paint, and nodes drawn as one picture: what a wire says of them, what a copy
keeps, what one frame needs."""

from __future__ import annotations

import subprocess

import numpy as np
import pytest

from palladion.core import Scene
from palladion.core import nodes as N
from palladion.core.scene import SceneInvalid
from palladion.core.tests.test_lights import package
from palladion.core.tests.test_one_frame import PLD_IR
from palladion.core.tests.test_reach import _box, _kept, _reached, _scene
from palladion.ir import schema_fb as fb


def gradient(*colors, kind=N.LinearGradient, **kw) -> N._Gradient:
    stops = []
    for k, c in enumerate(colors):
        stops.append(N.GradientStop())
        stops[-1].offset, stops[-1].fill_color = k / max(len(colors) - 1, 1), c
    return kind(N.StopList(*stops), **kw)


def painted(paint: N.Node, *, unit: str = "box", place=None) -> N.Path:
    p = _box()
    p.add(paint)
    p.fill_paint = N.PaintUse(paint, place, unit)
    p.fill_opacity = 1.0
    return p


def nodes_of(s: Scene) -> list:
    c = package(s).Composition()
    return [c.Nodes(i) for i in range(c.NodesLength())]


def kind_of(node, cls):
    t = cls()
    t.Init(node.Kind().Bytes, node.Kind().Pos)
    return t


def test_a_gradient_a_picture_and_an_image_are_written_and_built(tmp_path) -> None:
    s = Scene(fps=10)
    sun, shadow = _box(key="sun"), N.SoftPicture(_box(), tinted=True)
    s.add(sun, painted(gradient((1, 0, 0), (0, 0, 1), spread="reflect", mix="linear", premultiplied=True)))
    shadow.source = sun
    shadow.blur_sigma = (.2, .1)
    whole = N.WholePicture(shadow, shadow)
    image = N.ImagePaint(np.arange(24, dtype=np.uint8).reshape(2, 3, 4), pixelated=True)
    s.add(whole, painted(image, place=(2, 0, 0, 1, 0, 0)))
    clipped = N.Group(_box(), cut := _box())
    cut.group_part, cut.fill_opacity, clipped.isolate, clipped.blend = fb.Part.Clip, 1.0, True, fb.BlendMode.Screen
    clipped.layer_opacity = .5
    s.add(clipped)

    got = nodes_of(s)
    by = {n.KindType(): (i, n) for i, n in enumerate(got)}
    i, g = by[fb.NodeKind.LinearGradient]
    g = kind_of(g, fb.LinearGradient)
    assert (g.Spread(), g.Interpolation(), g.Premultiplied()) == (fb.Spread.Reflect, fb.Interpolation.Linear, True)
    assert g.Stops() == by[fb.NodeKind.StopList][0]
    path = kind_of(got[got[i].Parent()], fb.Path2D)
    assert (path.FillPaint().Node(), path.FillPaint().Unit()) == (i, fb.PaintUnit.Box) and path.StrokePaint() is None
    soft = kind_of(by[fb.NodeKind.SoftPicture][1], fb.SoftPicture)
    assert got[soft.Source()].Key() == b"sun" and soft.Tinted() and not soft.Inverse()
    drawn = kind_of(by[fb.NodeKind.ImagePaint][1], fb.ImagePaint)
    assert drawn.Pixelated()
    use = kind_of(got[by[fb.NodeKind.ImagePaint][1].Parent()], fb.Path2D).FillPaint()
    assert list(use.Place().M()) == [2, 0, 0, 1, 0, 0]
    group = next(n for n in got if n.Isolate())
    assert group.Blend() == fb.BlendMode.Screen
    assert [n.Part() for n in got if n.Part()] == [fb.Part.Clip]

    if not PLD_IR.exists():
        pytest.skip("no pld-ir built")
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    p = subprocess.run([str(PLD_IR), "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr


def test_a_copy_is_painted_with_its_own_gradient_and_with_what_it_only_names() -> None:
    lamp, a = _box(), painted(gradient((1, 0, 0), (0, 0, 1)))
    a.stroke_paint = N.PaintUse(N.SoftPicture(lamp))
    a.add(a.stroke_paint.node)
    b = a.copy()
    assert b.fill_paint.node is b.children[0] is not a.children[0] and b.fill_paint.unit == "box"
    assert b.stroke_paint.node is b.children[1] and b.stroke_paint.node.source is lamp
    both = N.Group(lamp, a).copy()
    assert both.children[1].stroke_paint.node.source is both.children[0]


def test_a_paint_that_is_not_on_the_scene_is_named() -> None:
    p = _box()
    p.fill_paint = N.PaintUse(gradient((1, 0, 0)))
    s = Scene()
    s.add(p)
    with pytest.raises(SceneInvalid, match="is painted with.*LinearGradient"):
        s.to_wire()


def test_a_frame_needs_what_paints_it_and_all_that_its_picture_shows() -> None:
    inner = _box()
    away = N.Group(N.Group(inner))
    shadow = N.WholePicture(soft := N.SoftPicture(away), soft)
    other = _box()
    s, (first, second) = _scene(2, away, shadow, other)
    other.visible = False
    moved = inner.tween("translation", start=(0., 0., 0.), to=(1., 0., 0.), during=first)
    blurred = soft.tween("blur_sigma", start=(0., 0.), to=(1., 1.), during=first)
    unseen = other.tween("opacity", start=0., to=1., during=first)
    away.group_part = fb.Part.Source
    away.tween("opacity", start=1., to=0., during=second)  # off by itself at the end, not in the picture's words
    assert _kept(_reached(s, 15), moved, blurred, unseen) == [True, True, False]


def test_what_stands_before_one_lamp_is_copied_with_it_and_written_as_it_was_said(tmp_path) -> None:
    s = Scene(fps=10)
    blinds, candle, moon = _box(), N.FormLamp(), N.FormLamp()
    picture, form = N.SoftPicture(blinds, tinted=True), N.Form([N.FormPiece("capsule", (0, 0))], [(0., 0., 0., 1.)])
    lights = [N.FormLight(lamp, N.StopList(N.GradientStop(), N.GradientStop())) for lamp in (candle, moon)]
    paint = N.FormPaint(form, *lights, casters=[N.FormCaster(blinds, picture=picture, height=.5, far=.25, inverse=True, lamp=moon)])
    wall = _box()
    wall.fill_opacity, wall.fill_paint = 1.0, N.PaintUse(paint)
    room = N.Group(blinds, candle, moon, picture, form, paint, wall)
    other = room.copy()
    (own,), (theirs,) = paint.casters, other.children[5].casters
    assert (own.node, own.picture, own.lamp) == (blinds, picture, moon)
    assert (theirs.node, theirs.picture, theirs.lamp) == (other.children[0], other.children[3], other.children[2])
    assert moon in paint.named()
    s.add(room, other)
    got = nodes_of(s)
    names = {id(n): i for i, n in enumerate(m for m in _walked(s))}
    for one in (paint, other.children[5]):
        c, by = kind_of(got[names[id(one)]], fb.FormPaint).Casters(0), one.casters[0]
        assert (c.Node(), c.Picture(), c.Lamp()) == tuple(names[id(n)] for n in (by.node, by.picture, by.lamp))
        assert (c.Height(), c.Far(), c.Inverse()) == (.5, .25, True)
        # No extra slots even under ForceDefaults: these casts predate sheets.
        assert all(c._tab.Offset(slot) == 0 for slot in (24, 26, 28))

    if not PLD_IR.exists():
        pytest.skip("no pld-ir built")

    def built(name) -> str:
        (tmp_path / f"{name}.wire").write_bytes(s.to_wire())
        p = subprocess.run([str(PLD_IR), "build", str(tmp_path / f"{name}.wire"), "-o", str(tmp_path / f"{name}.pldn")], capture_output=True, text=True)
        return "" if p.returncode == 0 else p.stdout + p.stderr

    assert built("whole") == ""
    paint.casters = (N.FormCaster(blinds, form, inverse=True),)
    assert "and with no picture" in built("wrong")


def _walked(s: Scene) -> list:
    out, stack = [], [s.root]
    while stack:
        out.append(node := stack.pop())
        stack.extend(reversed(node.children))
    return out


def test_a_sheet_and_its_blurs_belong_to_the_copy_not_the_original() -> None:
    s = Scene(fps=10)
    boards = N.Form([N.FormPiece("plane", (0, 1))], [(0, 0, 1, 3), (0, 0, .1, 0)])
    pane = N.Form([N.FormPiece("plane", (0, 1))], [(0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1), (1, .1, .2, 0)])
    bulb, body, form = N.FormLamp(), _box(), N.Form([N.FormPiece("capsule", (0, 0))], [(0., 0., 0., 1.)])
    blurs = [N.SoftPicture(body, tinted=True) for _ in range(3)]
    for i, b in enumerate(blurs):
        b.blur_sigma = (.1 * 2**i,) * 2
    paint = N.FormPaint(form, N.FormLight(bulb, N.StopList(N.GradientStop(), N.GradientStop())), stands=boards,
                        casters=[N.FormCaster(body, picture=blurs[0], lamp=bulb, stands=pane, softer=tuple(blurs[1:]), shadow=True)])
    room = N.Group(boards, pane, bulb, body, form, *blurs, paint)
    s.add(room, copy := room.copy())
    got = nodes_of(s)
    names = {id(n): i for i, n in enumerate(_walked(s))}
    for a, b, _, _, _, _, second, third, p in (room.children, copy.children):
        written = kind_of(got[names[id(p)]], fb.FormPaint)
        c = written.Casters(0)
        assert written.Stands() == names[id(a)]
        assert c.Stands() == names[id(b)] and c.Shadow()
        assert [c.Softer(i) for i in range(c.SofterLength())] == [names[id(second)], names[id(third)]]
        assert all(n in p.named() for n in (a, b, second, third))
