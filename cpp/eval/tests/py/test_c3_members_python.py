"""C3's schema members (C3 AD6-AD9, schema version after 5): the core SDK writes each
one into the wire form and reads back what it wrote, and `pld-ir build` refuses
each, by SCHEMA_MEMBER_UNIMPLEMENTED naming it, until the engine evaluates it.

Run by ctest (`pld_eval_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import os
import subprocess
from collections import deque
from pathlib import Path as FsPath

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import (Dash, Equation, ExprPath, Glyph, Group, Path, Scene, TextStyle, Tracker)
from palladion.core.nodes import Captured, OutlineEnd, draw
from palladion.ir import container
from palladion.ir import schema_fb as fb

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)

V = fb.PathVerb
SQUARE = ([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [[0, 0], [1, 0], [1, 1], [0, 1]])


def package(scene: Scene):
    c = container.read(scene.to_wire())
    return fb.ScenePackage.GetRootAs(c.ir, 0), c


def every_member() -> tuple[Scene, dict]:
    """A scene that uses every member once."""
    s = Scene(fps=30)
    tracker = Tracker(key="t")
    a = Path(*SQUARE, key="a", join="round", cap="square", miter_limit=10.0, trim_mode="arc_length",
             dash=Dash(count=7, ratio=0.25, equal_lengths=False, pattern=(0.1, 0.2)))
    a.stroke_scale = 2.0
    a.trim_start, a.trim_end, a.dash_offset = 0.25, 0.75, 0.5
    curve = ExprPath([V.MoveTo, V.CubicTo], [(0, 0), (tracker.read("value"), 1), (2, E.time()), (3, 0)], key="e")
    letter = Glyph((0, 1), key="x")
    eq = Equation("x+y", letter, Glyph(None, 2, key="u"), style=TextStyle(font_size=0.5))
    b1, b2 = s.beat(1), s.beat(1)
    s.timeline = s.seq(b1, b2)
    # Two objects that change their shape over the second beat: a path along an arc into the curve as it is at the end,
    # which comes less a move and is drawn in a look of its own, and a letter that shrinks to a point.
    m = Path(*SQUARE, key="m")
    p = E.time() - 1.0
    way = (curve.read_world(12), 2.0)
    draw(m, Captured(OutlineEnd(m, 1), OutlineEnd(curve, at_end=True, move=way), b2, (1.0 - p, 0.5, p, -0.5), turned=True,
                     rule=fb.MorphRule.Topology,
                     look=(fb.FillRule.EvenOdd, fb.LineJoin.Round, fb.LineCap.Butt, 4.0)))
    draw(letter, Captured(OutlineEnd(letter, 0), OutlineEnd(None, point=True), b2, (1.0 - p, 0.0, p, 0.0)))
    g = Group(a, curve, key="g")
    s.add(tracker, g, eq, m)
    tracker.tween("value", to=(3.0, 0.0), during=b1)
    # A scale by 2 of the current value about the group's captured centre x.
    centre = a.read_box("anchor", 0, captured=True)
    a.progress("scale", lambda p, x, y, z: (x * (1 + p), y + centre, z), during=b2)
    a.translation = (curve.read_world(12), tracker.read("value", 1), 0.0)
    a.opacity = curve.read_box("points", 4, frame=g) * 0.0 + 1.0  # in the group's coordinates
    curve.warp(lambda p, x, y: (x + p * y, y), during=b2, smooth_handles=True)
    return s, {"tracker": tracker, "a": a, "curve": curve, "eq": eq, "m": m}


def nodes_by_key(comp) -> dict:
    return {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}


def test_every_member_round_trips_through_the_wire() -> None:
    s, _ = every_member()
    pkg, c = package(s)
    comp = pkg.Composition()
    at = nodes_by_key(comp)

    # The tracker: its kind, and its Value written by a tween.
    assert comp.Nodes(at["t"]).KindType() == fb.NodeKind.Tracker

    # The path's stroke, trim and dash fields, and its new properties.
    a = comp.Nodes(at["a"])
    p = fb.Path2D()
    p.Init(a.Kind().Bytes, a.Kind().Pos)
    assert (p.Join(), p.Cap(), p.MiterLimit(), p.TrimMode()) == (
        fb.LineJoin.Round, fb.LineCap.Square, 10.0, fb.TrimMode.ArcLength)
    d = p.Dash()
    assert (d.Count(), d.Ratio(), d.EqualLengths(), list(d.PatternAsNumpy())) == (7, 0.25, False, [0.1, 0.2])
    ids = {a.Properties(i).Id() for i in range(a.PropertiesLength())}
    assert {fb.PropertyId.StrokeScale, fb.PropertyId.TrimStart, fb.PropertyId.TrimEnd,
            fb.PropertyId.DashOffset} <= ids

    # The expression path: verbs as a resource, two outputs per point.
    e = comp.Nodes(at["e"])
    p.Init(e.Kind().Bytes, e.Kind().Pos)
    assert p.SourceType() == fb.PathSource.ExprPath
    src = fb.ExprPath()
    src.Init(p.Source().Bytes, p.Source().Pos)
    verbs = fb.PathVerbs.GetRootAs(c.resources[src.Verbs().Index()][1], 0)
    assert list(verbs.VerbsAsNumpy()) == [V.MoveTo, V.CubicTo]
    assert src.Points().OutputsLength() == 8

    # The two that change their shape: their own drawing first, then the captured outline, with its ends, span and rule.
    def captured(alternate):
        assert alternate.SourceType() == fb.PathSource.LinearPath
        line = fb.LinearPath()
        line.Init(alternate.Source().Bytes, alternate.Source().Pos)
        assert line.Verbs() is None and line.TermsLength() == 1 and line.Terms(0).Data() is None
        return line.Captured(), line.Terms(0).Values().OutputsLength()

    def end_of(end):
        return end.Node(), end.Choice(), end.AtEnd(), end.Point(), end.Move() and end.Move().OutputsLength()

    nothing = 0xFFFFFFFF
    p.Init(comp.Nodes(at["m"]).Kind().Bytes, comp.Nodes(at["m"]).Kind().Pos)
    assert p.SourceType() == fb.PathSource.PathSwitch
    switch = fb.PathSwitch()
    switch.Init(p.Source().Bytes, p.Source().Pos)
    assert switch.AlternatesLength() == 2 and switch.Alternates(0).SourceType() == fb.PathSource.PathResource
    c1, values = captured(switch.Alternates(1))
    assert (c1.Interval(), c1.Rule(), c1.Turned(), c1.Place(), values) == (1, fb.MorphRule.Topology, True, nothing, 16)
    assert end_of(c1.Source()) == (at["m"], 1, False, False, None)
    assert end_of(c1.Target()) == (at["e"], nothing, True, False, 2)
    look = switch.Alternates(1).Look()
    assert (look.FillRule(), look.Join(), look.Cap(), look.MiterLimit(), look.Dash()) == (
        fb.FillRule.EvenOdd, fb.LineJoin.Round, fb.LineCap.Butt, 4.0, None)
    g = fb.Glyph()
    g.Init(comp.Nodes(at["x"]).Kind().Bytes, comp.Nodes(at["x"]).Kind().Pos)
    assert g.OutlinesLength() == 1 and g.Outlines(0).Look() is None
    c2, values = captured(g.Outlines(0))
    assert (c2.Interval(), c2.Rule(), c2.Turned(), c2.Place(), values) == (1, fb.MorphRule.Manim, False, nothing, 8)
    assert end_of(c2.Source()) == (at["x"], 0, False, False, None)
    assert end_of(c2.Target()) == (nothing, nothing, False, True, None)

    # Glyphs: their keys, the unknown range, the unbound item.
    for key, want in (("x", (0, 1, 0)), ("u", (0xFFFFFFFF, 0xFFFFFFFF, 2))):
        n = comp.Nodes(at[key])
        assert n.KindType() == fb.NodeKind.Glyph
        assert comp.Nodes(n.Parent()).KindType() == fb.NodeKind.Equation
        g = fb.Glyph()
        g.Init(n.Kind().Bytes, n.Kind().Pos)
        assert (g.SourceStart(), g.SourceEnd(), g.Ordinal(), g.Item()) == (*want, 0xFFFFFFFF)

    # Reads: one entry per distinct target, each Read leaf naming its own.
    reads = [comp.Reads(i) for i in range(comp.ReadsLength())]
    got = {(r.Node(), r.Channel(), r.Property(), r.Component(), r.Captured(), r.Frame()) for r in reads}
    world = 0xFFFFFFFF
    assert got == {
        (at["t"], fb.ReadChannel.Property, fb.PropertyId.Value, 0, False, world),
        (at["t"], fb.ReadChannel.Property, fb.PropertyId.Value, 1, False, world),
        (at["a"], fb.ReadChannel.AnchorBox, fb.PropertyId.Translation, 0, True, world),
        (at["e"], fb.ReadChannel.World, fb.PropertyId.Translation, 12, False, world),
        (at["e"], fb.ReadChannel.PointsBox, fb.PropertyId.Translation, 4, False, at["g"]),
    }
    graph = comp.Expr()
    leaves = [graph.Nodes(i).Index() for i in range(graph.NodesLength()) if graph.Nodes(i).Op() == fb.ExprOp.Read]
    assert sorted(leaves) == list(range(len(reads)))
    # The expression path's second point's x is the leaf that reads the tracker's value.
    x1 = graph.Nodes(src.Points().Outputs(2))
    assert x1.Op() == fb.ExprOp.Read
    r = comp.Reads(x1.Index())
    assert (r.Node(), r.Channel(), r.Property(), r.Component(), r.Captured()) == (
        at["t"], fb.ReadChannel.Property, fb.PropertyId.Value, 0, False)

    # Clips: a progress clip with its expression, a warp on Geometry.
    kinds = {}
    for t in range(comp.TracksLength()):
        tr = comp.Tracks(t)
        kinds[(tr.Node(), tr.Property())] = [tr.Clips(i).ContentType() for i in range(tr.ClipsLength())]
    assert kinds[(at["a"], fb.PropertyId.Scale)] == [fb.ClipContent.ProgressClip]
    assert kinds[(at["e"], fb.PropertyId.Geometry)] == [fb.ClipContent.WarpClip]
    assert kinds[(at["t"], fb.PropertyId.Value)] == [fb.ClipContent.Tween]

    # Their payloads: the progress clip's three outputs read Params 0..3 (progress,
    # then the current x, y, z), its y the captured box; the warp's map and flag.
    def clip_of(node, prop):
        for t in range(comp.TracksLength()):
            tr = comp.Tracks(t)
            if (tr.Node(), tr.Property()) == (node, prop):
                return tr.Clips(0)

    def params(i):
        n, out, stack = graph.Nodes(i), set(), [i]
        while stack:
            n = graph.Nodes(stack.pop())
            if n.Op() == fb.ExprOp.Param:
                out.add(n.Index())
            for o in (n.A(), n.B(), n.C()):
                if o != 0xFFFFFFFF:
                    stack.append(o)
        return out

    pc = fb.ProgressClip()
    c = clip_of(at["a"], fb.PropertyId.Scale)
    pc.Init(c.Content().Bytes, c.Content().Pos)
    outs = [pc.Value().Outputs(i) for i in range(pc.Value().OutputsLength())]
    assert [params(o) for o in outs] == [{0, 1}, {2}, {3}]

    def reads_from(i):
        out, stack = set(), [i]
        while stack:
            n = graph.Nodes(stack.pop())
            if n.Op() == fb.ExprOp.Read:
                r = comp.Reads(n.Index())
                out.add((r.Node(), r.Channel(), r.Component(), r.Captured()))
            stack.extend(o for o in (n.A(), n.B(), n.C()) if o != 0xFFFFFFFF)
        return out

    assert reads_from(outs[1]) == {(at["a"], fb.ReadChannel.AnchorBox, 0, True)}
    wc = fb.WarpClip()
    c = clip_of(at["e"], fb.PropertyId.Geometry)
    wc.Init(c.Content().Bytes, c.Content().Pos)
    assert wc.SmoothHandles() and wc.Map().OutputsLength() == 2
    assert [params(wc.Map().Outputs(i)) for i in range(2)] == [{0, 1, 2}, {2}]


def glyph_of(comp, i: int):
    n = comp.Nodes(i)
    assert n.KindType() == fb.NodeKind.Glyph
    g = fb.Glyph()
    g.Init(n.Kind().Bytes, n.Kind().Pos)
    return g


def test_a_glyphs_alternates_and_choice_round_trip_through_the_wire() -> None:
    # Choice 0 is the node's own key, alternates[i] choice i + 1, each item left for the build to
    # bind; `choice` is the Choice property, on what draws one of several.
    s = Scene(fps=30)
    g = Glyph((0, 1), alternates=[((1, 2), 0), (None, 3), [(2, 3), 1]], key="g")
    g.choice = 2
    plain = Glyph((3, 4), key="p")
    s.add(Equation("xyzw", g, plain))
    assert g.alternates == ((1, 2, 0), (0xFFFFFFFF, 0xFFFFFFFF, 3), (2, 3, 1))
    assert g.choice == 2.0 and plain.choice == 0.0
    assert not hasattr(Group, "choice")
    pkg, _ = package(s)
    comp = pkg.Composition()
    at = nodes_by_key(comp)
    x = glyph_of(comp, at["g"])
    assert (x.SourceStart(), x.SourceEnd(), x.Ordinal(), x.Item()) == (0, 1, 0, 0xFFFFFFFF)
    alts = [x.Alternates(i) for i in range(x.AlternatesLength())]
    assert [(a.SourceStart(), a.SourceEnd(), a.Ordinal(), a.Item()) for a in alts] == [
        (1, 2, 0, 0xFFFFFFFF), (0xFFFFFFFF, 0xFFFFFFFF, 3, 0xFFFFFFFF), (2, 3, 1, 0xFFFFFFFF)]
    n = comp.Nodes(at["g"])
    props = {n.Properties(i).Id(): n.Properties(i) for i in range(n.PropertiesLength())}
    c = fb.Constant()
    c.Init(props[fb.PropertyId.Choice].Value().Bytes, props[fb.PropertyId.Choice].Value().Pos)
    assert list(c.ValuesAsNumpy()) == [2.0]
    # No alternates: no vector at all, so the glyph is byte for byte today's.
    assert glyph_of(comp, at["p"]).AlternatesIsNone()
    # A copy keeps them.
    assert g.copy().alternates == g.alternates


def test_a_glyph_without_alternates_writes_todays_bytes(monkeypatch) -> None:
    def wire(**kw) -> bytes:
        s = Scene(fps=30)
        s.add(Equation("x", Glyph((0, 1), key="g", **kw)))
        return s.to_wire()

    assert wire() == wire(alternates=())
    # The wire of glyphs without alternates as the emitter before them wrote it (the merge parent
    # 6d490b25), at schema version 15: every site in the fixture, the script's name and the version
    # pinned, so only the encoding moves the digest. Retaken at schema 36, which has no runtime-input
    # table: the wire dumps equal to the one before it.
    import hashlib

    from palladion import ir
    from palladion.core import Text

    monkeypatch.setattr(ir, "SCHEMA_VERSION", 15)
    monkeypatch.setattr("sys.argv", ["glyph_fixture.py"])
    ns = {"Scene": Scene, "Glyph": Glyph, "Equation": Equation, "Text": Text}
    exec(compile(GLYPH_FIXTURE, "glyph_fixture.py", "exec"), ns)
    assert hashlib.sha256(ns["wire"]).hexdigest() == "b4c6662ab8c39f8bc78e870476729abbfeed97489e8e388bd9864c9d4b0b2bf3"


GLYPH_FIXTURE = """
s = Scene(fps=30)
b1, b2 = s.beat(1), s.beat(1)
s.timeline = s.seq(b1, b2)
g0 = Glyph((0, 1), key="a")
g1 = Glyph((1, 2), 0, key="b")
g2 = Glyph(None, 2, key="c")
g1.opacity = 0.5
g0.tween("opacity", to=0.25, during=b1)
s.add(Equation("x+y", g0, g1, g2, key="eq"), Text("ab", Glyph((0, 1)), Glyph((1, 2))))
wire = s.to_wire()
"""


def test_a_choice_is_set_or_stepped_never_tweened() -> None:
    s = Scene(fps=30)
    b = s.beat(1)
    g = Glyph((0, 1), alternates=[((1, 2), 0)])
    with pytest.raises(ValueError, match="a tween passes through the values between two choices"):
        g.tween("choice", to=1.0, during=b)
    with pytest.raises(ValueError, match="a spring passes through the values between two choices"):
        g.spring("choice", target=1.0, during=b, stiffness=100, damping=10)
    g.choice = 1
    g.follow("choice", lambda t: 0.0, during=b)  # a step
    g.tween("opacity", to=0.5, during=b)  # its other properties as any node's


def test_an_alternate_is_a_key() -> None:
    with pytest.raises(TypeError, match="source_range, ordinal"):
        Glyph((0, 1), alternates=[(1, 2, 0)])
    with pytest.raises(TypeError, match="source_range, ordinal"):
        Glyph((0, 1), alternates=[3])


@pytest.mark.parametrize("case,named", [
    ("on_a_group", "node 1 (Group): choice selects the item a Glyph draws"),
    ("on_an_equation", "node 1 (Equation): choice selects the item a Glyph draws; set it on its Glyph nodes"),
    ("not_an_integer", "its choice is the constant 1.5, which selects no item"),
    ("past_the_alternates", "its choice is the constant 2, which selects no item: a constant choice is an "
                            "integer from 0 to 1"),
])
def test_the_build_refuses_a_choice_that_selects_nothing_or_is_not_a_glyphs(tmp_path: FsPath, case: str,
                                                                            named: str) -> None:
    s = Scene(fps=30)
    s.timeline = s.beat(1)
    g = Glyph((0, 1), alternates=[((1, 2), 0)])
    if case == "on_a_group":
        n = Group()
        n._props[fb.PropertyId.Choice] = (1.0,)
        s.add(n)
    elif case == "on_an_equation":
        eq = Equation("xy", g)
        eq._props[fb.PropertyId.Choice] = (1.0,)
        s.add(eq)
    else:
        g.choice = 1.5 if case == "not_an_integer" else 2
        s.add(Equation("xy", g))
    out = build_fails(tmp_path, s)
    assert "PACKAGE_INVALID" in out and named in out, out


def test_a_plain_path_keeps_todays_stroke() -> None:
    s = Scene(fps=30)
    s.add(Path(*SQUARE, key="a"))
    pkg, _ = package(s)
    n = pkg.Composition().Nodes(1)
    p = fb.Path2D()
    p.Init(n.Kind().Bytes, n.Kind().Pos)
    assert (p.Join(), p.Cap(), p.MiterLimit(), p.TrimMode(), p.Dash()) == (
        fb.LineJoin.Miter, fb.LineCap.Butt, 4.0, fb.TrimMode.Proportion, None)
    assert pkg.Composition().ReadsLength() == 0


def test_a_read_names_its_node_by_identity() -> None:
    class Same(Group):
        def __eq__(self, other):
            return isinstance(other, Same)

        __hash__ = None

    a, b = Same(key="a"), Same(key="b")
    s = Scene(fps=30)
    s.add(a, b, Path(*SQUARE, key="p"))
    p = s.root.children[2]
    p.opacity = a.read("opacity") + b.read("opacity")
    pkg, _ = package(s)
    comp = pkg.Composition()
    assert sorted(comp.Reads(i).Node() for i in range(comp.ReadsLength())) == [1, 2]


def test_a_read_is_never_concrete_in_python() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(Tracker().read("value"))


def build_fails(tmp: FsPath, scene: Scene) -> str:
    wire = tmp / "s.wire"
    scene.write_wire(wire)
    p = subprocess.run([PLD_IR, "build", str(wire), "-o", str(tmp / "s.pldn")], capture_output=True, text=True)
    assert p.returncode != 0, "the build accepted a member the engine does not evaluate"
    return p.stdout + p.stderr


def one(member: str) -> Scene:
    """A scene that uses one member."""
    s = Scene(fps=30)
    b = s.beat(1)
    s.timeline = b
    if member == "Read":
        t = Tracker()
        a = Path(*SQUARE)
        a.opacity = t.read("value") * 0 + 1
        s.add(t, a)
    elif member == "Tracker":
        s.add(Tracker())
    elif member == "value":
        g = Group()
        g._props[fb.PropertyId.Value] = (1.0, 0.0)
        s.add(g)
    elif member == "stroke_scale":
        g = Group()
        g.stroke_scale = 2.0
        s.add(g)
    elif member == "ProgressClip":
        a = Path(*SQUARE)
        a.progress("opacity", lambda p, o: (o * p,), during=b)
        s.add(a)
    elif member == "ExprPath":
        s.add(ExprPath([V.MoveTo, V.LineTo], [(0, 0), (1, 1)]))
    elif member == "join":
        s.add(Path(*SQUARE, join="round"))
    elif member == "dash":
        s.add(Path(*SQUARE, dash=Dash()))
    elif member == "trim_start":
        a = Path(*SQUARE)
        a.trim_start = 0.5
        s.add(a)
    elif member == "WarpClip":
        a = Path(*SQUARE)
        a.warp(lambda p, x, y: (x, y + p), during=b)
        s.add(a)
    elif member == "OutlineCapture":
        a, z = Path(*SQUARE), Path(*SQUARE)
        p = E.time()
        draw(a, Captured(OutlineEnd(a, 1), OutlineEnd(z), b, (1.0 - p, 0.0, p, 0.0)))
        a.choice = 2.0
        s.add(a, z)
    elif member == "Glyph":
        s.add(Equation("x", Glyph((0, 1))))
    elif member == "frame":  # a world and a box read in an ancestor's coordinates
        a = Path(*SQUARE)
        g = Group(a)
        a.opacity = a.read_world(12, frame=g) * 0 + a.read_box("anchor", 3, frame=g) * 0 + 1
        s.add(g)
    elif member == "glyph_warp":
        g = Glyph((0, 1))
        g.warp(lambda p, x, y: (x, y * (1 + p)), during=b)
        s.add(Equation("x", g))
    return s


@pytest.mark.parametrize("member,named", [
    ("Glyph", "Glyph"), ("glyph_warp", "Glyph"),  # a warp is evaluated; the glyph it maps waits for its binding
])
def test_the_build_refuses_each_member_not_evaluated_yet(tmp_path: FsPath, member: str, named: str) -> None:
    out = build_fails(tmp_path, one(member))
    assert "SCHEMA_MEMBER_UNIMPLEMENTED" in out and named in out, out
    # A well-formed member is refused only as not evaluated yet, never as malformed.
    assert "PACKAGE_INVALID" not in out, out




@pytest.mark.parametrize("member", ["Read", "Tracker", "value", "stroke_scale", "ProgressClip", "dash", "trim_start",
                                    "join", "ExprPath", "WarpClip", "OutlineCapture", "frame"])
def test_each_member_the_engine_evaluates_builds(tmp_path: FsPath, member: str) -> None:
    wire = tmp_path / "s.wire"
    one(member).write_wire(wire)
    p = subprocess.run([PLD_IR, "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr


def test_a_frame_that_is_not_an_ancestor_is_refused(tmp_path: FsPath) -> None:
    # The SDK picks every frame, so a frame off the read's parent chain is a builder defect.
    s = Scene(fps=30)
    s.timeline = s.beat(1)
    a, b = Path(*SQUARE, key="a"), Group(key="b")
    a.opacity = a.read_world(12, frame=b) * 0 + 1
    s.add(a, b)
    out = build_fails(tmp_path, s)
    assert "PACKAGE_INVALID" in out and "Composition.reads[0]" in out and "is not" in out, out


def keys_of(tmp: FsPath, scene: Scene, name: str) -> list[str]:
    wire, pkg = tmp / f"{name}.wire", tmp / f"{name}.pldn"
    scene.write_wire(wire)
    b = subprocess.run([PLD_IR, "build", str(wire), "-o", str(pkg)], capture_output=True, text=True)
    assert b.returncode == 0, b.stdout + b.stderr
    k = subprocess.run([PLD_IR, "keys", str(pkg)], capture_output=True, text=True)
    assert k.returncode == 0, k.stderr
    import json
    return [json.loads(line)["frame_key"] for line in k.stdout.splitlines()]


def test_a_paths_stroke_style_survives_the_build_and_reaches_the_frame(tmp_path: FsPath) -> None:
    def make(**style) -> Scene:
        s = Scene(fps=30)
        s.timeline = s.beat(0.1)
        s.add(Path(*SQUARE, key="a", **style))
        return s

    plain = keys_of(tmp_path, make(), "plain")
    styled = keys_of(tmp_path, make(join="round", cap="round", miter_limit=10.0), "styled")
    c = container.read((tmp_path / "styled.pldn").read_bytes())
    assert c.built
    comp = fb.ScenePackage.GetRootAs(c.ir, 0).Composition()
    n = comp.Nodes(nodes_by_key(comp)["a"])
    p = fb.Path2D()
    p.Init(n.Kind().Bytes, n.Kind().Pos)
    assert (p.Join(), p.Cap(), p.MiterLimit()) == (fb.LineJoin.Round, fb.LineCap.Round, 10.0)
    # The style is in each frame: its keys differ from the plain path's, and a limit
    # alone moves a Miter join's.
    assert set(styled).isdisjoint(plain)
    assert set(keys_of(tmp_path, make(miter_limit=10.0), "limit")).isdisjoint(plain)


def test_a_tracker_drives_a_node_through_a_read_without_python(tmp_path: FsPath) -> None:
    # ValueTracker(0) -> 3 driving x = 2 * value renders as a direct tween of x to 6:
    # the package replays in pld-ir, with no Python, frame for frame.
    def make(read: bool) -> Scene:
        s = Scene(fps=30)
        lead, b, tail = s.beat(0.2), s.beat(1), s.beat(0.2)
        s.timeline = s.seq(lead, b, tail)
        a = Path(*SQUARE, key="a")
        a.stroke_width = 0.04
        if read:
            t = Tracker(key="t")
            s.add(t, a)
            t.tween("value", to=(3.0, 0.0), during=b)
            a.translation = (t.read("value") * 2.0, 0.0, 0.0)
        else:
            s.add(a)
            a.tween("translation", to=(6.0, 0.0, 0.0), during=b)
        return s

    via_read, direct = keys_of(tmp_path, make(True), "read"), keys_of(tmp_path, make(False), "direct")
    assert via_read == direct
    assert len(set(via_read)) > 20  # it moves


def test_a_relative_clip_renders_as_the_tween_it_equals(tmp_path: FsPath) -> None:
    # .animate.scale(2) as a clip of progress and the current value, about the centre
    # a captured box gives: the frames of the tween to the same values, from pld-ir.
    def make(relative: bool) -> Scene:
        s = Scene(fps=30)
        lead, b, tail = s.beat(0.2), s.beat(1), s.beat(0.2)
        s.timeline = s.seq(lead, b, tail)
        a = Path(*SQUARE, key="a")
        a.stroke_width = 0.04
        s.add(a)
        if relative:
            right = a.read_box("anchor", 3, captured=True)  # 1 at the start
            a.progress("scale", lambda p, x, y, z: (x * (1 + p * right), y * (1 + p), z), during=b)
        else:
            a.tween("scale", to=(2.0, 2.0, 1.0), during=b)
        return s

    relative, direct = keys_of(tmp_path, make(True), "relative"), keys_of(tmp_path, make(False), "direct")
    assert relative == direct
    assert len(set(relative)) > 20  # it moves


def test_a_progress_function_takes_elapsed_seconds_when_it_takes_one_more_argument(tmp_path: FsPath) -> None:
    # fn(p, *current) keeps its arity; fn(p, *current, elapsed) gets Param n + 1 (C3 AD13).
    s = Scene(fps=30)
    b = s.beat(1)
    s.timeline = b
    a, c = Path(*SQUARE, key="a"), Path(*SQUARE, key="c")
    s.add(a, c)
    a.progress("opacity", lambda p, o: (o * p,), during=b)
    c.progress("opacity", lambda p, o, elapsed: (o + elapsed,), during=b)
    pkg, _ = package(s)
    comp, graph = pkg.Composition(), pkg.Composition().Expr()
    at = nodes_by_key(comp)

    def params_of(node):
        for t in range(comp.TracksLength()):
            tr = comp.Tracks(t)
            if tr.Node() == node:
                pc = fb.ProgressClip()
                pc.Init(tr.Clips(0).Content().Bytes, tr.Clips(0).Content().Pos)
                out, stack = set(), [pc.Value().Outputs(0)]
                while stack:
                    n = graph.Nodes(stack.pop())
                    if n.Op() == fb.ExprOp.Param:
                        out.add(n.Index())
                    stack += [o for o in (n.A(), n.B(), n.C()) if o != 0xFFFFFFFF]
                return out

    assert params_of(at["a"]) == {0, 1}
    assert params_of(at["c"]) == {1, 2}  # opacity has one component: elapsed is Param 2
    wire = tmp_path / "s.wire"
    s.write_wire(wire)
    p = subprocess.run([PLD_IR, "build", str(wire), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert p.returncode == 0, p.stdout + p.stderr


def test_an_expression_path_from_the_sdk_replays_without_python(tmp_path: FsPath) -> None:
    # A cubic whose handle follows a tracker tweened 0 -> 1 over one beat: before the
    # tween its frames are those of the same path with the handle at 0, after it those
    # of the handle at 1, and it moves between (pld-ir renders it with no Python).
    def make(handle) -> Scene:
        s = Scene(fps=30)
        lead, b, tail = s.beat(0.2), s.beat(1), s.beat(0.2)
        s.timeline = s.seq(lead, b, tail)
        t = Tracker(key="t")
        x = t.read("value") if handle is None else handle
        p = ExprPath([V.MoveTo, V.CubicTo], [(0, 0), (x, 1), (2, x * 0.5), (3, 0)], key="p")
        p.stroke_width = 0.04
        s.add(t, p)
        t.tween("value", to=(1.0, 0.0), during=b)
        return s

    moving = keys_of(tmp_path, make(None), "moving")
    at_0, at_1 = keys_of(tmp_path, make(0.0), "at0"), keys_of(tmp_path, make(1.0), "at1")
    assert moving[0] == at_0[0] and moving[-1] == at_1[-1]
    assert len(set(at_0)) == 1 and at_0[0] != at_1[0]  # a constant path holds one frame
    assert len(set(moving)) > 20  # it moves


def test_an_expression_path_whose_verbs_and_points_disagree_is_refused_in_python() -> None:
    with pytest.raises(ValueError, match="consume 4 points"):
        ExprPath([V.MoveTo, V.CubicTo], [(0, 0), (1, 1)])
    # Each verb as given, before it is narrowed to a byte: 256 would become MoveTo, 1.99 LineTo.
    for verbs in ([256, V.LineTo], [V.MoveTo, 1.99], [V.MoveTo, float("nan")], [V.MoveTo, 9], [V.MoveTo, 1 + 2j],
                  [V.MoveTo, True], deque([V.MoveTo, True]), np.array([0, 1], dtype="timedelta64[s]")):
        with pytest.raises(ValueError, match="PathVerb values"):
            ExprPath(verbs, [(0, 0), (1, 1)])
    # A segment needs a point to start from; an empty path needs none.
    with pytest.raises(ValueError, match="start with MoveTo"):
        ExprPath([V.CubicTo], [(0, 0), (1, 1), (2, 0)])
    assert ExprPath([], []).verbs.size == 0
    # Integral values of a real type are verbs, whatever the type.
    assert list(ExprPath(np.array([0.0, 1.0]), [(0, 0), (1, 1)]).verbs) == [V.MoveTo, V.LineTo]
    assert list(ExprPath(np.array([0, 1], dtype=np.uint16), [(0, 0), (1, 1)]).verbs) == [V.MoveTo, V.LineTo]
    # A scalar verb is a stream of one.
    for one in (V.MoveTo, np.uint8(0)):
        assert list(ExprPath(one, [(0, 0)]).verbs) == [V.MoveTo]
    with pytest.raises(ValueError, match="PathVerb values"):
        ExprPath(True, [(0, 0)])


def test_a_stroke_scale_multiplies_the_stroke_width_of_its_subtree(tmp_path: FsPath) -> None:
    def make(width: float, *scales: float) -> Scene:
        s = Scene(fps=30)
        s.timeline = s.beat(0.1)
        a = Path(*SQUARE, key="a")
        a.stroke_width = width
        inner = Group(a)
        outer = Group(inner)
        for node, scale in zip((outer, inner), scales):
            node.stroke_scale = scale
        s.add(outer)
        return s

    plain = keys_of(tmp_path, make(1.5), "plain")
    # Its keys are those of the width the scales' product gives, and a scale of 1 is no scale.
    assert keys_of(tmp_path, make(0.25, 2.0, 3.0), "scaled") == plain
    assert keys_of(tmp_path, make(1.5, 1.0, 1.0), "ones") == plain
    assert set(keys_of(tmp_path, make(1.5, 2.0), "outer")).isdisjoint(plain)
