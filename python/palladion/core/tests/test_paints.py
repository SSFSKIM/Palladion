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
