"""What a script says of its shaders, what the package then holds, and what is refused at the line."""

from __future__ import annotations

import hashlib
import struct
import zlib
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.core import Light
from palladion.core.shaders import source_bytes
from palladion.expr import Expr
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.shader import effects, source

LOOK = Path(__file__).parent / "look" / "look.slang"
WALL = np.arange(48, dtype=np.uint8).reshape(3, 4, 4)
ON, REACH, NUMBERS = fb.PropertyId.Visible, fb.PropertyId.ShaderReach, fb.PropertyId.ShaderElement


def grade(**fields):
    given = dict(amount=0, ink=pl.RED, middle=(0, 1), photo=WALL, wide=pl.ShaderSampler(wrap=("repeat", "mirror")),
                 mix=np.eye(3), paper=pl.ShaderTexture(LOOK, "Paper", size=(32, 16), cell=4))
    return pl.ShaderEffect(LOOK, "Grade", **given | fields)


def smear(**fields):
    return pl.ShaderEffect(LOOK, "Smear", **dict(reach=.5, radius=.1) | fields)


class Wire:
    """The parts of a scene's wire these tests ask about."""

    def __init__(self, scene, **kw):
        self.wire = container.read(scene.to_wire(**kw))
        self.comp = fb.ScenePackage.GetRootAs(self.wire.ir).Composition()
        self.nodes = [self.comp.Nodes(i) for i in range(self.comp.NodesLength())]
        self.effects = [self.comp.Effects(i) for i in range(self.comp.EffectsLength())]
        self.tracks = {(t.Node(), t.Property()): t for t in (self.comp.Tracks(i) for i in range(self.comp.TracksLength()))}

    def table(self, i, cls):
        t, n = cls(), self.nodes[i]
        t.Init(n.Kind().Bytes, n.Kind().Pos)
        return t

    def shader(self, i):
        return self.table(i, fb.Shader)

    def names(self):
        return [self.shader(i).TypeName().decode() for i in self.effects]

    def fields(self, i):
        """The numbers under shader `i`: (field, element) to what it is given at the start."""
        out = {}
        for k, n in enumerate(self.nodes):
            if n.Parent() == i:
                v, p = self.table(k, fb.ShaderValue), n.Properties(0)
                c = fb.Constant()
                c.Init(p.Value().Bytes, p.Value().Pos)
                assert (p.Id(), p.ValueType(), n.KindType()) == (NUMBERS, fb.Value.Constant, fb.NodeKind.ShaderValue)
                out[v.Field().decode(), v.Element()] = tuple(c.ValuesAsNumpy()[:v.Size()])
        return out


def test_the_package_holds_the_shader_what_it_reads_and_what_it_is_given():
    s = pl.Scene()
    s.camera.add_effects(grade(), smear(reach=3, reach_unit="pixels"))
    s.wait(1)
    w = Wire(s)
    assert w.names() == ["Grade", "Smear"]
    g, blur = map(w.shader, w.effects)
    assert w.fields(w.effects[0]) == {("amount", 0): (0,), ("ink", 0): (*pl.RED, 1), ("middle", 0): (0, 1),
                                      ("mix", 0): (1, 0, 0), ("mix", 1): (0, 1, 0), ("mix", 2): (0, 0, 1)}
    # The files a shader is made of, its own first; the same two for all three types.
    files = fb.ShaderSource.GetRootAs(w.wire.resources[g.Source().Index()][1])
    assert [files.Files(i).Path().decode() for i in range(files.FilesLength())] == ["look.slang", "noise/cells.slang"]
    assert files.Files(0).Text().decode() == LOOK.read_text() and blur.Source().Index() == g.Source().Index()
    textures = {t.Field().decode(): t for t in (g.Textures(i) for i in range(g.TexturesLength()))}
    image = fb.ImageData.GetRootAs(w.wire.resources[textures["photo"].Image().Index()][1])
    assert (image.Width(), image.Height(), image.PixelsAsNumpy().tolist()) == (4, 3, WALL.reshape(-1).tolist())
    paper = w.shader(textures["paper"].Node())
    assert (paper.Point(), paper.Width(), paper.Height(), g.Width()) == (fb.ShaderPoint.DataTexel, 32, 16, 0)
    wide = g.Samplers(0)
    assert (wide.Smooth(), wide.WrapU(), wide.WrapV()) == (True, fb.TextureWrap.Repeat, fb.TextureWrap.Mirror)
    assert (blur.ReachUnit(), w.nodes[w.effects[1]].Properties(0).Id()) == (fb.ReachUnit.Pixel, REACH)


def test_a_field_moves_as_a_tracker_does_and_others_read_it():
    s, g, b, dot = pl.Scene(), grade(), smear(), pl.Dot()
    s.camera.add_effects(g, b)
    s.add(dot)
    dot.add_updater(lambda m: m.set_x(g.amount).set_fill(g.ink))
    paper = pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)
    s.camera.add_effects(grade(paper=paper))
    s.play(g.animate.set(amount=.8, ink=pl.BLUE), b.animate.set(reach=.2), paper.animate.set(cell=8))
    w = Wire(s)
    moved = sorted((w.nodes[n].KindType(), p) for n, p in w.tracks if w.nodes[n].KindType() >= fb.NodeKind.Shader)
    assert moved == [(fb.NodeKind.Shader, REACH)] + [(fb.NodeKind.ShaderValue, NUMBERS)] * 3
    assert NUMBERS in {w.comp.Reads(i).Property() for i in range(w.comp.ReadsLength())}


def test_an_effect_follows_a_value():
    s, x = pl.Scene(), pl.ValueTracker(0)
    s.camera.add_effects(grade(amount=x.value, ink=pl.interpolate_color(pl.RED, pl.BLUE, x.value)))
    s.play(x.animate.set_value(1))
    w = Wire(s)
    assert [w.nodes[n].KindType() for n, _ in w.tracks] == [fb.NodeKind.Tracker]


def test_updaters_move_the_fields_of_effects_and_of_their_textures():
    s, x = pl.Scene(fps=10), pl.ValueTracker(0)
    paper = pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)
    g, b = grade(paper=paper), smear()
    s.camera.add_effects(g, b)
    b.add_updater(lambda m: m.set(radius=x.value))
    paper.add_updater(lambda m, dt: m.set(cell=m.cell + dt))
    s.play(x.animate.set_value(1))
    w = Wire(s)
    assert {w.table(n, fb.ShaderValue).Field() for n, p in w.tracks if p == NUMBERS} == {b"radius", b"cell"}


HOLDS_NUMBERS = {  # each kind that has fields: how one is made, and how its number is read and set
    "an effect": (lambda: smear(radius=.2), lambda e: e.radius, lambda e, v: e.set(radius=v)),
    "an effect's reach": (lambda: smear(reach=.2), lambda e: e.reach, lambda e, v: e.set(reach=v)),
    "a texture": (lambda: pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=.2), lambda t: t.cell, lambda t, v: t.set(cell=v)),
    "a material": (lambda: pl.ShaderMaterial(LOOK.with_name("stone.slang"), "Marble", grain=.2, stone=pl.WHITE, vein=pl.BLUE, polish=.5),
                   lambda m: m.grain, lambda m, v: m.set(grain=v)),
    "a painted material": (lambda: pl.PaintedMaterial("#c79db4", fill=.2), lambda m: m.fill, lambda m, v: m.set(fill=v)),
    "a tracker": (lambda: pl.ValueTracker(.2), lambda t: t.get_value(), lambda t, v: t.set_value(v)),  # which all go by
}


@pytest.mark.parametrize("kind", HOLDS_NUMBERS)
def test_a_read_after_a_play_answers_with_what_it_left(kind):
    make, read, put = HOLDS_NUMBERS[kind]
    s, x = pl.Scene(fps=10), make()
    dot, box = pl.Dot((read(x), 0, 0)), pl.Square()
    s.add(dot, box)
    if isinstance(x, pl.ShaderMaterial):
        s.add(pl.Sphere(material=x))
    elif isinstance(x, (pl.ShaderEffect, pl.ShaderTexture)):
        s.camera.add_effects(x if isinstance(x, pl.ShaderEffect) else grade(paper=x))
    s.play(box.animate.shift(pl.UP))
    assert dot.get_x() == pytest.approx(.2), "which nothing changed yet"
    s.play(put(x.animate, .8))
    assert dot.get_x() == pytest.approx(.8) and pl.Dot((read(x), 1, 0)).get_y() == 1
    put(x, .4)
    assert dot.get_x() == pytest.approx(.4), "a line after a play"
    s.play(put(x.animate, .7), box.animate.shift(pl.RIGHT))
    assert dot.get_x() == pytest.approx(.7), "beside another"
    s.play(put(x.animate(rate_func=lambda t: .5 * t), .9))
    assert isinstance(dot.get_x(), Expr), "where the play leaves it is not known here, and it is read as it goes on"
    s.to_wire()


def test_a_field_that_a_play_leaves_alone_is_read_beside_it():
    s, look, box = pl.Scene(fps=10), pl.PaintedMaterial("#c79db4", fill=.2, softness=.07), pl.Square()
    s.add(box, pl.Sphere(material=look))
    s.play(look.animate.set(fill=.8), box.animate.shift((look.softness, 0, 0)))
    assert box.get_x() == pytest.approx(.07)
    s.play(look.animate.set(fill=.3), box.animate.shift((look.fill, 0, 0)))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        box.get_x()


@pytest.mark.parametrize("made", ["before the word", "after the word", "a second when it is gone"])
@pytest.mark.parametrize("then", ["nothing more", "in front of it", "to the front"])
def test_what_goes_and_comes_back_has_its_place_beside_an_effect(made, then):
    """The effect had a place in the order of the picture, which its node refused, and the scene was not built."""
    s, look = pl.Scene(fps=10), smear()
    word, box, dot = pl.Square(key="word"), pl.Square(key="box"), pl.Dot(key="dot")
    if made == "before the word":
        s.camera.add_effects(look)
    s.add(word, dot)
    if made != "before the word":
        s.camera.add_effects(look)
    s.play(pl.FadeOut(word))
    if made == "a second when it is gone":
        s.camera.add_effects(smear(radius=.2))
    s.play(pl.FadeIn(box))
    if then == "to the front":
        s.bring_to_front(dot)
    s.play(pl.FadeIn(word))
    if then == "in front of it":
        dot.set_order(in_front_of=word)
    s.wait(.5)
    w = Wire(s)
    assert len(w.effects) == 1 + (made == "a second when it is gone")
    ranked = {n for n, p in w.tracks if p == fb.PropertyId.PaintRank}
    stated = {i for i, n in enumerate(w.nodes) for k in range(n.PropertiesLength()) if n.Properties(k).Id() == fb.PropertyId.PaintRank}
    kinds = {w.nodes[i].KindType() for i in ranked | stated}
    assert ranked and fb.NodeKind.Shader not in kinds


def test_a_field_set_on_a_line_after_a_play_holds_from_there():
    s, e, paper = pl.Scene(fps=10), smear(), pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)
    s.camera.add_effects(e, grade(paper=paper))
    s.wait(1)
    paper.cell, e.radius, e.reach = 8, .4, .2
    s.wait(1)
    paper.set(cell=4)
    s.play(pl.Do(e.set, radius=.7), pl.Wait(1))
    w = Wire(s)
    steps = sorted((w.table(n, fb.ShaderValue).Field().decode() if p == NUMBERS else "reach", t.ClipsLength())
                   for (n, p), t in w.tracks.items())
    assert steps == [("cell", 2), ("radius", 2), ("reach", 1)] and w.fields(w.effects[0])["radius", 0] == (.1,)
    for line in (lambda: setattr(e, "radios", 1), lambda: e.set(radius=(1, 2))):  # as before the first play
        with pytest.raises((AttributeError, ValueError), match="no field 'radios'|made with a number"):
            line()
    with pytest.raises(ValueError, match="make the texture again"):
        pl.Scene().camera.add_effects(grade(paper=paper).copy())


def test_effects_come_and_go_at_the_lines_that_say_so():
    s, a, b = pl.Scene(fps=10), grade(), smear()
    s.camera.add_effects(b, a)
    s.camera.remove_effects(b)  # before the film starts: it never was
    s.wait(1)
    s.camera.add_effects(b)
    s.wait(1)
    s.camera.remove_effects(a)
    s.wait(1)
    s.camera.add_effects(a)
    s.wait(1)
    shown = [Wire(s, at=Fraction(t, 2)).names() for t in (1, 3, 5, 7)]
    assert Wire(s).names() == ["Grade", "Smear"]
    assert shown == [["Grade"], ["Grade", "Smear"], ["Smear"], ["Grade", "Smear"]]


def on_the_frame_that_moves(s, held: bool, first: bool):
    """A scene with an effect that reads a texture, and a camera whose frame has a size of its own and moves."""
    dot = pl.Dot()
    look = grade(amount=dot.live.get_center()[0] / 4)
    if first:
        s.camera.add_effects(look)
    s.camera.frame.set(width=12)
    if not first:
        s.camera.add_effects(look)
    s.add(dot, *([pl.Square().fix_in_frame()] if held else []))
    s.play(dot.animate.shift(pl.RIGHT), s.camera.frame.animate.set(width=8).move_to(pl.UP))
    s.camera.add_effects(smear())
    s.wait(.3)
    return s


@pytest.mark.parametrize("held, first", [(False, False), (False, True), (True, False)])
def test_effects_lie_on_a_camera_whose_frame_has_a_size_of_its_own_and_moves(held, first):
    s = on_the_frame_that_moves(pl.Scene(fps=10), held, first)
    w = Wire(s)
    view, of = w.comp.ViewGroup(), [n.Parent() for n in w.nodes]
    root = of[view]
    assert w.names() == ["Grade", "Smear"] and {of[i] for i in w.effects} == {root}
    assert [w.nodes[i].KindType() for i in range(len(of)) if of[i] == root].count(fb.NodeKind.Shader) == 3  # its texture too
    for t in (0, 1, Fraction(5, 4)):  # one frame's own wire has the same
        one = Wire(s, at=t)
        assert one.names() == (["Grade"] if t < 1 else ["Grade", "Smear"])
        assert {one.nodes[i].Parent() for i in one.effects} == {one.nodes[one.comp.ViewGroup()].Parent()}


def test_a_copy_is_an_effect_of_its_own():
    s, a = pl.Scene(), smear()
    s.camera.add_effects(a)
    s.wait(1)
    s.camera.remove_effects(a)
    b = a.copy()
    b.set(radius=.4)
    s.camera.add_effects(b)
    s.wait(1)
    w = Wire(s)
    assert [w.fields(i)["radius", 0] for i in w.effects] == [(.1,), (.4,)]


WORDS = ("light", "width", "color", "opacity", "visible", "z_index", "base", "live", "points", "fields", "node", "set", "copy", "animate", "_step")


def test_every_word_but_the_constructors_own_is_a_field():
    """Whatever an object has by that name: `light` was free on the 49th landing's day and an object's word on the next one's."""
    for word in WORDS:
        for made in (smear, lambda **f: pl.ShaderTexture(LOOK, "Paper", size=(8, 8), **f), lambda **f: pl.ShaderMaterial(LOOK, "Stone", **f)):
            assert word in vars(made(**{word: 2}))["fields"]
        e, s = smear(**{word: 2}), pl.Scene(fps=10)
        s.camera.add_effects(e)
        e.set(**{word: 3})
        s.play(e.animate.set(**{word: 5}))
        w = Wire(s)
        assert w.fields(w.effects[0]) == {("radius", 0): (.1,), (word, 0): (3,)}, word
        assert [w.table(n, fb.ShaderValue).Field().decode() for n, _ in w.tracks] == [word]


def test_a_script_reads_and_sets_its_field_whatever_an_object_has_by_that_name(monkeypatch):
    s, x = pl.Scene(fps=10), pl.ValueTracker(0)
    e, dot = smear(light=.5, color=pl.RED, visible=1, set=4), pl.Dot()
    s.camera.add_effects(e)
    s.add(dot)
    same = lambda a, b: all(p is q for p, q in zip(a, b, strict=True))  # noqa: E731 - a read is one expression, the same each time
    assert same([e.light, e.visible, *e.color], [e.value("light"), e.value("visible"), *e.value("color")])
    dot.add_updater(lambda m: m.set_x(e.light).set_fill(e.color))
    e.light, e.color = .7, pl.BLUE
    assert callable(e.set) and e.value("set") is not None  # what it does stays what it does
    monkeypatch.setattr(type(e).__mro__[2], "radius", property(lambda self: "the object's"), raising=False)  # a word objects gain later
    assert e.radius is e.value("radius")
    e.radius = .2
    s.play(x.animate.set_value(1))
    w = Wire(s)
    given = w.fields(w.effects[0])
    assert given == {("light", 0): (pytest.approx(.7),), ("color", 0): (*pl.BLUE, 1), ("visible", 0): (1,), ("set", 0): (4,), ("radius", 0): (.2,)}
    assert NUMBERS in {w.comp.Reads(i).Property() for i in range(w.comp.ReadsLength())}  # what the dot follows
    with pytest.raises(AttributeError, match="no light of its own"):  # the object's, where the shader has no such field
        smear().light


METHODS = ("scale", "fade", "shift", "rotate", "set", "animate")


@pytest.mark.parametrize("word", METHODS)
def test_a_field_named_as_what_a_shader_does_is_set_on_its_line_and_read_by_value(word):
    for made in (smear, lambda **f: pl.ShaderTexture(LOOK, "Paper", size=(8, 8), **f), lambda **f: pl.ShaderMaterial(LOOK, "Stone", **f)):
        e = made(**{word: 2})
        setattr(e, word, 3)
        assert e.value(word) is not None and word not in vars(e) and callable(e.copy)
        assert word == "animate" or callable(getattr(e, word))
    e, s = smear(**{word: 2}), pl.Scene(fps=10)
    s.camera.add_effects(e)
    setattr(e, word, 3)
    s.wait(1)
    setattr(e, word, 4)  # after a play: from here on
    s.play(e.animate.set(**{word: 5}))
    w = Wire(s)
    assert w.fields(w.effects[0]) == {("radius", 0): (.1,), (word, 0): (3,)}
    assert {w.table(n, fb.ShaderValue).Field().decode() for n, _ in w.tracks} == {word}


def test_what_a_shader_does_read_as_a_number_says_how_the_field_is_read():
    e, v = smear(scale=2, fade=1), pl.ValueTracker(1)
    for line in (lambda: e.scale * 2, lambda: 2 - e.scale, lambda: -e.scale, lambda: float(e.scale), lambda: e.scale > 1, lambda: v.value * e.scale,
                 lambda: v.value + e.scale, lambda: pl.Dot().set_x(e.scale), lambda: smear(amount=e.scale), lambda: exec("e.scale += 1", {"e": e})):
        with pytest.raises(TypeError, match=r'`scale` is what every object does.*value\("scale"\)'):
            line()
    assert e.value("scale") * 2 is not None
    assert e.scale.__name__ == "scale" and e.scale.__self__ is e and "scale" in repr(e.scale)


def test_a_method_with_a_fields_name_is_called_from_the_line_that_calls_it():
    """After a play, what it does is done from there on."""
    def script(**fields) -> list:
        s, e = pl.Scene(fps=10), smear(**fields)
        s.camera.add_effects(e)
        s.wait(1)
        e.set(radius=.4)
        w = Wire(s)
        return [w.table(n, fb.ShaderValue).Field().decode() for n, _ in w.tracks]

    assert script(set=1, copy=2, scale=3) == script() == ["radius"]


def test_a_picture_of_a_shader_is_not_set_on_a_line_whatever_its_name():
    picture = np.zeros((4, 4, 4), np.uint8)
    e = smear(scale=picture, color=picture)
    for word in ("scale", "color"):
        with pytest.raises(ValueError, match="hold for the whole film"):
            setattr(e, word, picture)
    with pytest.raises(AttributeError, match="a texture or a sampler, which the shader alone reads"):
        e.color  # noqa: B018 - not the object's white


def test_a_field_with_a_word_of_the_constructors_goes_through_values():
    e = smear(values={"reach": 2, "key": 3, "values": 4})
    assert e.fields.keys() == {"radius", "reach", "key", "values"} and e.reach is e.value("reach") and e.node.key is None
    p = pl.ShaderTexture(LOOK, "Paper", size=(8, 8), values={"size": 2})
    assert p.fields.keys() == {"size"} and p.node.size == (8, 8)
    with pytest.raises(ValueError, match="'radius' is given twice, in values= and by its name"):
        smear(values={"radius": 1})


# What gives a texture, a material and an effect where a colour or a picture goes: the mark each is refused with, by name.
GOES = {"Paper": r"Tex2D.*paper=texture", "Stone": r"material=material", "Smear": r"camera\.add_effects\(effect\)"}


# Where a flat shape's paint goes, a colour or a gradient; and where one colour goes, or a picture.
PAINTED = [
    lambda x: pl.Square(fill_color=x), lambda x: pl.Square(color=x), lambda x: pl.Line(pl.LEFT, pl.RIGHT, stroke_color=x),
    lambda x: pl.Square().set_fill(x), lambda x: pl.Square().set_color(x), lambda x: setattr(pl.Square(), "fill_color", x),
    lambda x: pl.VGroup(pl.Square()).set_color(x),
]
ONE_COLOUR = [
    lambda x: pl.LinearGradient(pl.RED, x), lambda x: pl.color_gradient([x, pl.RED], 3), lambda x: pl.interpolate_color(pl.RED, x, .5),
    lambda x: pl.Sphere(color=x), lambda x: pl.Curve3D(lambda t: (t, t, t), color=x),
    lambda x: pl.Scene(background=x), lambda x: pl.ImageMobject(x), lambda x: pl.ImagePaint(x),
]
# And where a paint is known as one and then refused, in words of its own.
NO_PAINT = [
    (lambda x: pl.Text("a", color=x), "is painted with one colour"), (lambda x: pl.Square(shadow=pl.Shadow(color=x)), "is painted with one colour"),
    (lambda x: pl.Square().animate.set_fill(x), "a colour does not turn into ShaderPaint"),
    (lambda x: pl.Square().animate.set(fill_color=x), "a colour does not turn into ShaderPaint"),
]


def _texture():
    return pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)


@pytest.mark.parametrize("given", [*PAINTED, *ONE_COLOUR, *(given for given, _ in NO_PAINT)])
def test_a_shader_is_no_colour_and_no_picture_and_says_where_it_goes(given):
    for made in (pl.ShaderMaterial(LOOK, "Stone"), smear(), *([_texture()] if given in ONE_COLOUR else [])):
        with pytest.raises(TypeError, match=f"is no (colour|picture).*({GOES[made.node.type_of]})"):
            given(made)


@pytest.mark.parametrize("given, says", NO_PAINT)
def test_a_texture_is_no_paint_there(given, says):
    with pytest.raises((TypeError, NotImplementedError, DiagnosticError), match=says):
        given(_texture())


@pytest.mark.parametrize("given", PAINTED)
def test_a_texture_goes_where_a_flat_shapes_paint_goes(given):
    """What it is there: test_paints.py, test_a_texture_goes_where_a_colour_goes."""
    given(_texture())


def test_where_a_texture_goes_is_true():
    """The three uses the refusal names."""
    texture = pl.ShaderTexture(LOOK, "Paper", size=(8, 8), cell=2)
    s = pl.Scene()
    s.camera.add_effects(pl.ShaderEffect(LOOK, "Grade", paper=texture))
    s.add(pl.Sphere(material=pl.ShaderMaterial(LOOK, "Stone", paper=texture)))
    s.wait(1)
    w = Wire(s)
    assert sum(n.KindType() == fb.NodeKind.Shader for n in w.nodes) == 3


def test_what_is_no_colour_is_told_what_one_is():
    for thing in (pl.Square(), 3.5, object()):
        with pytest.raises(TypeError, match=r"a colour is .* not (Square|float|object)$"):
            pl.Square(fill_color=thing)


@pytest.mark.parametrize(("line", "error", "says"), [
    (lambda s, e: e.set(radios=1), AttributeError, "no field 'radios'; it was given radius"),
    (lambda s, e: e.set(radius=(1, 2)), ValueError, "2 numbers, and it was made with a number"),
    (lambda s, e: grade().set(paper=1), ValueError, "hold for the whole film"),
    (lambda s, e: grade().set(reach=1), ValueError, "made without a reach"),
    (lambda s, e: smear(reach=-1), ValueError, "0 or more"),
    (lambda s, e: smear(radius=[[1, 2], [1]]), ValueError, "rows of as many each"),
    (lambda s, e: smear(radius=None), TypeError, "not NoneType"),
    (lambda s, e: smear(photo="nowhere.png"), FileNotFoundError, "nowhere.png"),
    (lambda s, e: smear(photo=np.zeros((2, 2, 5), np.uint8)), ValueError, "1 to 4 numbers"),
    (lambda s, e: smear(photo=np.zeros((2, 2, 5))), ValueError, "1 to 4 numbers"),
    (lambda s, e: smear(photo=np.zeros((2, 16385, 1))), ValueError, "at most 16384"),
    (lambda s, e: smear(photo=np.full((2, 2, 1), np.nan)), ValueError, "a number that is none"),
    (lambda s, e: smear(photo=np.full((2, 2, 1), 2**24 + 1)), ValueError, "above 16,777,216"),
    (lambda s, e: smear(photo=e), TypeError, "ShaderTexture"),
    (lambda s, e: pl.ShaderTexture(LOOK, "Paper", size=(0, 4)), ValueError, "1 to 16384"),
    (lambda s, e: pl.ShaderEffect("look.slang", "Smear"), FileNotFoundError, "tests/look.slang"),
    (lambda s, e: s.camera.add_effects(pl.Dot()), TypeError, "takes ShaderEffects, not Dot"),
    (lambda s, e: s.camera.add_effects(e, e), ValueError, "given twice"),
    (lambda s, e: s.camera.remove_effects(smear()), ValueError, "not on this scene's camera"),
    (lambda s, e: pl.Scene().camera.add_effects(e), ValueError, "belongs to another scene"),
    (lambda s, e: s.remove(e), TypeError, "camera.remove_effects"),
    (lambda s, e: s.add(smear()), TypeError, "camera.add_effects"),
    (lambda s, e: s.add(pl.ShaderTexture(LOOK, "Paper", size=(4, 4))), TypeError, "a texture draws nothing"),
    (lambda s, e: s.play(pl.Add(smear())), DiagnosticError, "camera.add_effects"),
    (lambda s, e: setattr(e, "radios", 1), AttributeError, "no field 'radios'"),
    (lambda s, e: setattr(grade(), "photo", WALL), ValueError, "hold for the whole film"),
    (lambda s, e: s.play(pl.FadeIn(e)), DiagnosticError, "has no opacity"),
    (lambda s, e: e.shift(pl.UP), DiagnosticError, "has no translation"),
])
def test_what_cannot_be_is_refused_by_name(line, error, says):
    s, e = pl.Scene(), smear()
    s.camera.add_effects(e)
    with pytest.raises(error, match=says):
        line(s, e)
        s.wait(1)
        s.to_wire()


def test_a_source_is_every_file_it_names(tmp_path):
    (tmp_path / "deep").mkdir()
    for name, text in {
        "a.slang": '// import gone;\nimport palladion.shader; /* import gone; */ import deep.b_c;\n#include "d.h"\nimport missing;',
        "deep/b-c.slang": "import e; import f;",
        "deep/e.slang": 'static const uint k = 1u; // "import gone;"',
        "f.slang": "import a;",
        "d.h": "",
        "gone.slang": "",
    }.items():
        (tmp_path / name).write_text(text)
    assert [p for p, _ in source.closure(tmp_path / "a.slang")] == ["a.slang", "d.h", "deep/b-c.slang", "deep/e.slang", "f.slang"]
    (tmp_path / "deep" / "e.slang").write_text('#include "../../out.slang"')
    (tmp_path.parent / "out.slang").write_text("")
    with pytest.raises(ValueError, match="lies outside"):
        source.closure(tmp_path / "a.slang")


def test_a_picture_is_read_from_its_file(tmp_path):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    rows = zlib.compress(b"".join(b"\0" + row.tobytes() for row in WALL))
    (tmp_path / "wall.png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 4, 3, 8, 6, 0, 0, 0)) +
                                        chunk(b"IDAT", rows) + chunk(b"IEND", b""))
    assert smear(photo=tmp_path / "wall.png").node.textures["photo"].tolist() == WALL.tolist()
    (tmp_path / "text.png").write_text("no picture")
    with pytest.raises(ValueError, match="is not a picture"):
        smear(photo=str(tmp_path / "text.png"))


def test_a_table_of_numbers_arrives_as_it_is(tmp_path):
    """An array of floats for a Tex2D: every bit of it, whatever a picture's colours, copies and alpha are."""
    (tmp_path / "look.slang").write_text("""import palladion.shader;
struct Look : IFrameEffect {
    struct Params { float2 rows[3]; Tex2D wall, table; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        return float4(c.rgb * p.table.Load(int3(at.pixel % int2(3, 2), 0)).x + float3(p.rows[at.pixel.x % 3], p.wall.Load(int3(0)).y), c.a);
    }
};
""")
    single = np.float32([[.1, -2e-30, 3e30], [1 / 3, 7, -0.]])
    half = np.float16([[[.1, 2]], [[-3, 6e-8]]])
    for given, held in (single, single), (single[..., None], single), (single.astype(np.float64), single), (half, half), (np.uint16([[1, 65535]]), np.float32([[1, 65535]])):
        s = pl.Scene()
        e = pl.ShaderEffect(tmp_path / "look.slang", "Look", rows=np.arange(6.).reshape(3, 2), wall=half, table=given)
        s.camera.add_effects(e, e.copy())
        s.wait(1)
        w = Wire(s)
        textures = {t.Field().decode(): t for t in (w.shader(w.effects[0]).Textures(i) for i in range(2))}
        assert w.shader(w.effects[1]).Textures(1).Node() == textures["table"].Node()  # a copy reads the same one
        grid = w.table(textures["table"].Node(), fb.SampledField)
        assert [grid.Axes(i).Count() for i in range(grid.AxesLength())] == [held.shape[1], held.shape[0]]
        data = fb.ColumnData.GetRootAs(w.wire.resources[grid.Columns(textures["table"].Column()).Data().Index()][1])
        got = data.HalvesAsNumpy() if held.dtype == np.float16 else data.SinglesAsNumpy()
        assert got.tobytes() == held.tobytes()
        assert w.fields(w.effects[0]) == {("rows", 0): (0, 1), ("rows", 1): (2, 3), ("rows", 2): (4, 5)}


def test_a_source_has_the_bytes_the_daemon_writes_for_a_file_that_was_saved():
    """cpp/daemon/jobs/tests/shader_stage_test.cpp has the same sum: another layout of a text is another shader."""
    files = (("look.slang", "import noise.cells;\n"), ("noise/cells.slang", "// \u00e9\n"))
    assert hashlib.sha256(source_bytes(files)).hexdigest() == \
        "bf4aab87885ee8cce308861d0a9f48c4d987b7d9bc0c70abb2048b6a0ad51e1d"


NAMED = """import palladion.shader;
struct Other : IFrameEffect { struct Params { float reach_unit; }; };
struct Look : %s {
    // float key;
    struct Params {
        [Color] float3 ink; [Range(0.0, 2.0)] float %s;  // lamps
    };
};
"""


@pytest.mark.parametrize("make, point, words", [
    (pl.ShaderEffect, "IFrameFilter", ["reach", "reach_unit", "key"]), (pl.ShaderMaterial, "IPaintedSurface", ["lamps", "key"]),
    (pl.ShaderTexture, "IDataTexel", ["key"])])
def test_a_field_may_bear_the_name_of_a_word_of_the_engines(tmp_path, make, point, words):
    size = {"size": (8, 8)} if make is pl.ShaderTexture else {}
    for word in words:
        file = tmp_path / f"{word}.slang"
        file.write_text(NAMED % (point, f"{word}[2]" if word == "lamps" else word))
        value = (.25, .5) if word == "lamps" else .25
        it = make(file, "Look", ink=pl.RED, **size, **{word: value})
        held = lambda of: tuple(of.fields[word][0].node.base("value"))[:2]  # noqa: E731
        first = value if word == "lamps" else (value, 0)
        assert set(it.fields) == {"ink", word} and held(it) == first and it.node.key is None and not getattr(it.node, "lamps", ())
        # Beside a field that `values` gives, the word is the engine's.
        ours = {"reach": 2, "reach_unit": "pixels", "key": "wall", "lamps": Light(kind="directional")}[word]
        both = make(file, "Look", ink=pl.RED, values={word: value}, **size, **{word: ours})
        assert held(both) == first
        assert {"reach": lambda: both._reaches and not it._reaches, "reach_unit": lambda: both.node.reach_unit != it.node.reach_unit, "key": lambda: both.node.key == "wall",
                "lamps": lambda: both.node.lamps == (ours,)}[word]()


def test_a_word_that_is_no_field_stays_the_engines_and_the_two_are_told_apart(tmp_path):
    file = tmp_path / "look.slang"
    file.write_text(NAMED % ("IPaintedSurface", "lamps"))
    sun = Light(kind="directional")
    with pytest.raises(TypeError, match=r"declares a field `lamps` of its own.*values=\{'lamps': ...\}"):
        pl.ShaderMaterial(file, "Look", ink=pl.RED, lamps=sun)
    assert pl.ShaderMaterial(file, "Look", ink=pl.RED, lamps=.5, key="wall").node.key == "wall"  # a comment declares nothing
    file.write_text(NAMED % ("IDataTexel", "size"))
    with pytest.raises(ValueError, match="declares a field `size` too"):
        pl.ShaderTexture(file, "Look", size=(8, 8), ink=pl.RED)
    assert pl.ShaderTexture(file, "Look", size=(8, 8), ink=pl.RED, values={"size": .5}).node.size == (8, 8)


def test_a_field_given_a_value_that_goes_on_changing_at_a_line_after_a_play_says_what_to_write():
    s, look, v = pl.Scene(fps=10), smear(), pl.ValueTracker(.3)
    s.camera.add_effects(look)
    s.add(v, pl.Square())
    s.wait(.5)
    with pytest.raises(NotImplementedError, match=r"(?s)x\.animate\(run_time=0\)\.set\(.*ValueTracker"):
        look.set(radius=v.value)
        s.to_wire()
    s, look = pl.Scene(fps=10), smear()  # and what it says is taken
    s.camera.add_effects(look)
    s.add(pl.Square())
    s.wait(.5)
    s.play(look.animate(run_time=0).set(radius=look.radius + .1))
    s.wait(.5)
    s.to_wire()


def test_what_a_slang_text_says_beside_its_other_types() -> None:
    text = """
struct Params { float a; };  // one { that opens nothing
struct One : ISurfaceMaterial { float f() { if (a) { b(); } } float base; };
struct Two : ISurfaceMaterial { int g() { return 1; } }
struct Three : IMatter { };
struct Open : ISurfaceMaterial { int h() { """
    said = effects._said_by(text, "Two", "ISurfaceMaterial|IPaintedSurface")
    assert "struct Two : ISurfaceMaterial { int g() { return 1; } }" in said and "struct Three : IMatter { };" in said
    assert "One" not in said and "base" not in said and "Open" not in said and "h()" not in said and "opens nothing" not in said
