"""`P.ShaderVolume`: a thing in space whose shader's fields are numbers of its own."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.ir import container
from palladion.ir import schema_fb as fb

FILE = Path(__file__).parent / "volume" / "mist.slang"
WALL = np.arange(48, dtype=np.uint8).reshape(3, 4, 4)


def mist(**fields):
    return pl.ShaderVolume(FILE, "Mist", **dict(size=2, color="#40c0ff", thick=1.5, values={"width": .9}, paper=WALL) | fields)


class Wire:
    def __init__(self, scene):
        comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
        self.nodes = [comp.Nodes(i) for i in range(comp.NodesLength())]
        self.tracks = {(t.Node(), t.Property()): t for t in (comp.Tracks(i) for i in range(comp.TracksLength()))}

    def of(self, kind, cls):
        out = {}
        for i, n in enumerate(self.nodes):
            if n.KindType() == kind:
                t = cls()
                t.Init(n.Kind().Bytes, n.Kind().Pos)
                out[i] = t
        return out

    def fields(self, shader):
        return {v.Field().decode(): i for i, v in self.of(fb.NodeKind.ShaderValue, fb.ShaderValue).items() if self.nodes[i].Parent() == shader}


def test_what_the_package_holds():
    s = pl.Scene()
    s.add(mist(size=(2, 4, 1), detail=.5, unlit=True))
    w = Wire(s)
    (at, d), = w.of(fb.NodeKind.Density, fb.Density).items()
    assert (d.Kind(), d.Detail()) == (fb.DensityKind.Shader, .5)
    assert [(v.X(), v.Y(), v.Z()) for v in (d.Low(), d.High())] == [(-1, -2, -.5), (1, 2, .5)]
    shaders = w.of(fb.NodeKind.Shader, fb.Shader)
    assert shaders[d.Shader()].Point() == fb.ShaderPoint.AlongRay and shaders[d.Shader()].TypeName() == b"Mist"
    assert set(w.fields(d.Shader())) == {"color", "thick", "width"}


def test_without_a_size_it_is_everywhere():
    s = pl.Scene()
    s.add(mist(size=None))
    (_, d), = Wire(s).of(fb.NodeKind.Density, fb.Density).items()
    assert d.Low() is None and d.High() is None and d.Detail() == 1


def test_its_fields_are_numbers_of_its_own():
    s = pl.Scene()
    m = mist()
    s.add(m)
    s.play(m.animate.shift(pl.RIGHT).set(thick=3))
    m.thick = 4
    s.play(m.animate.set(color="#ff8040", values={"width": .5}))
    w = Wire(s)
    (at, d), = w.of(fb.NodeKind.Density, fb.Density).items()
    own = w.fields(d.Shader())
    moved = {node for node, _ in w.tracks}
    assert {at, own["thick"], own["width"], own["color"]} <= moved


def test_a_field_is_read_and_followed():
    m = mist()
    follower = pl.Dot3D().move_to((m.thick, 0, 0))
    s = pl.Scene()
    s.add(m, follower)
    s.play(m.animate.set(thick=3))
    Wire(s)
    assert m.value("width") is not None and m.width == pytest.approx(2)  # the object's own width beside the field's


def test_a_field_goes_before_what_only_drawn_shapes_have():
    m = pl.ShaderVolume(FILE, "Mist", size=2, edge="#ff0000", stroke_width=2)
    m.set(edge="#00ff00")
    m.stroke_width = 3
    s = pl.Scene()
    s.add(m)
    s.play(m.animate.set(stroke_width=5, edge="#0000ff"))
    w = Wire(s)
    (_, d), = w.of(fb.NodeKind.Density, fb.Density).items()
    own = w.fields(d.Shader())
    assert {own["edge"], own["stroke_width"]} <= {node for node, _ in w.tracks}


def test_a_copy_has_fields_of_its_own():
    s = pl.Scene()
    a = mist()
    group = pl.Group(a, a.copy().shift(pl.RIGHT)).copy()
    s.add(group)
    s.play(group[0].animate.set(thick=3))
    w = Wire(s)
    shaders = [d.Shader() for d in w.of(fb.NodeKind.Density, fb.Density).values()]
    assert len(set(shaders)) == 2
    assert [any(node == w.fields(k)["thick"] for node, _ in w.tracks) for k in shaders] == [True, False]


def test_a_copy_after_a_play_starts_as_it_stands():
    s = pl.Scene()
    paper = pl.ShaderTexture(FILE, "Paper", size=(8, 8))
    a = mist(paper=paper)
    s.add(a)
    s.play(a.animate.set(thick=3))
    b = a.copy().shift(pl.RIGHT)
    s.play(pl.FadeIn(b), b.animate.set(thick=5))
    w = Wire(s)
    shaders = [d.Shader() for d in w.of(fb.NodeKind.Density, fb.Density).values()]
    assert len(set(shaders)) == 2
    assert len(w.of(fb.NodeKind.Shader, fb.Shader)) == 3  # one texture for both


def test_it_comes_and_goes():
    s = pl.Scene()
    m = mist()
    s.play(pl.FadeIn(m))
    s.play(m.animate.set_color(pl.RED))
    s.play(pl.FadeOut(m))
    Wire(s)


@pytest.mark.parametrize("make, error, says", [
    (lambda: mist(width=.2), ValueError, "values="),
    (lambda: mist(size=(1, 2)), ValueError, "three sides"),
    (lambda: mist(size=0), ValueError, "above 0"),
    (lambda: mist(detail=.3), ValueError, "detail"),
    (lambda: mist().set(thik=2), AttributeError, "no field 'thik'"),
    (lambda: mist().set(paper=2), ValueError, "whole film"),
    (lambda: pl.ShaderVolume(FILE, "Mist", thick=1).set_color(pl.RED), AttributeError, "no colour"),
])
def test_refused(make, error, says):
    with pytest.raises(error, match=says):
        make()
