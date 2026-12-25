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
from palladion.core.shaders import source_bytes
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.shader import source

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


@pytest.mark.parametrize("change", [lambda e: e.set({"width": 3}), lambda e: e.set(width=3), lambda e: setattr(e, "width", 3)])
def test_a_field_may_be_named_as_something_every_object_has(change):
    with pytest.raises(ValueError, match=r"values=\{'node'"):
        smear(node=2)
    e = smear(width=2)
    change(e)
    s = pl.Scene()
    s.camera.add_effects(e)
    s.wait(1)
    w = Wire(s)
    assert w.fields(w.effects[0])["width", 0] == (3,)
    assert e.value("width") is not None


@pytest.mark.parametrize(("line", "error", "says"), [
    (lambda s, e: e.set(radios=1), AttributeError, "no field 'radios'; it was given radius"),
    (lambda s, e: e.set(radius=(1, 2)), ValueError, "2 numbers, and it was made with a number"),
    (lambda s, e: grade().set(paper=1), ValueError, "hold for the whole film"),
    (lambda s, e: grade().set(reach=1), ValueError, "made without a reach"),
    (lambda s, e: smear(reach=-1), ValueError, "0 or more"),
    (lambda s, e: smear(radius=[[1, 2], [1]]), ValueError, "rows of as many each"),
    (lambda s, e: smear(radius=None), TypeError, "not NoneType"),
    (lambda s, e: smear(photo="nowhere.png"), FileNotFoundError, "nowhere.png"),
    (lambda s, e: smear(photo=np.zeros((2, 2, 4))), ValueError, "of uint8, not"),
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


def test_a_source_has_the_bytes_the_daemon_writes_for_a_file_that_was_saved():
    """cpp/daemon/jobs/tests/shader_stage_test.cpp has the same sum: another layout of a text is another shader."""
    files = (("look.slang", "import noise.cells;\n"), ("noise/cells.slang", "// \u00e9\n"))
    assert hashlib.sha256(source_bytes(files)).hexdigest() == \
        "bf4aab87885ee8cce308861d0a9f48c4d987b7d9bc0c70abb2048b6a0ad51e1d"
