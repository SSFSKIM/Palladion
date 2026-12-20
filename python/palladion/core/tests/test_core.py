"""The Python core: nodes, properties, timing and the wire form."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path as FsPath

import flatbuffers
import numpy as np
import pytest

from palladion import expr as E
from palladion.core import (FROM_CURRENT, Dash, Equation, Flicks, Group, ParametricCurve, Path, SampledCurve, Scene,
                            Surface, Tracker, Updater)
from palladion.core.timing import INT64_MAX, to_flicks
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError


def package(scene: Scene):
    c = container.read(scene.to_wire())
    assert not c.built
    return fb.ScenePackage.GetRootAs(c.ir, 0), c


def test_a_callable_cannot_be_stored() -> None:
    g = Group()
    with pytest.raises(TypeError, match="callable"):
        g.opacity = lambda t: t
    with pytest.raises(TypeError, match="callable"):
        g.tween("opacity", to=np.sin, during=Scene().beat(1))


def test_a_url_cannot_be_stored() -> None:
    s = Scene()
    with pytest.raises(ValueError, match="URL"):
        s.blob("https://example.com/narration.wav")
    s.blob("ab" * 32, role="narration")  # a digest is how a package names external bytes


def test_arrays_must_be_numeric() -> None:
    with pytest.raises(TypeError, match="numeric"):
        Path([0, 1], np.array([object(), object()], dtype=object))


@pytest.mark.parametrize("limit,shown", [(0.5, "0.5"), (0.9999999, "0.9999999"), (0, "0.0"), (-1.0, "-1.0"),
                                         (float("nan"), "nan"), (float("inf"), "inf"), (float("-inf"), "-inf")])
def test_a_miter_limit_below_one_or_not_finite_is_refused_at_authoring(limit, shown) -> None:
    with pytest.raises(ValueError) as e:
        Path([0, 1], [[0, 0], [1, 1]], miter_limit=limit)
    assert str(e.value) == f"miter_limit is {shown}; it must be finite and >= 1"


def test_a_miter_limit_of_one_or_more_is_kept() -> None:
    assert Path([0, 1], [[0, 0], [1, 1]], miter_limit=1).miter_limit == 1.0
    assert Path([0, 1], [[0, 0], [1, 1]], miter_limit=10, join="round").miter_limit == 10.0


def test_properties_check_components_and_trace_expressions() -> None:
    g = Group()
    g.scale = 2.0
    assert g.scale == (2.0, 2.0, 2.0)
    g.opacity = E.sin(E.time())
    assert isinstance(g.opacity, E.Expr)
    with pytest.raises(ValueError, match="3 component"):
        g.translation = (1.0, 2.0)
    with pytest.raises(AttributeError):
        g.tween("fill_color", to=(1, 0, 0), during=Scene().beat(1))  # a Group has no fill


def test_reading_an_animated_property_raises() -> None:
    s = Scene()
    p = Path([0, 1], [[0, 0], [1, 1]])
    p.opacity = 1.0
    assert float(p.opacity) == 1.0
    p.tween("opacity", to=0.0, during=s.beat(1))
    with pytest.raises(DiagnosticError) as info:
        float(p.opacity)
    assert info.value.code == "TIME_VARYING_READ"


def test_flicks() -> None:
    assert to_flicks(1) == 705_600_000 and to_flicks(Flicks(7)) == 7
    assert to_flicks(1 / 24) == 29_400_000 and to_flicks(1001 / 24000) == 29_429_400
    with pytest.raises(TypeError):
        to_flicks("1s")


def test_wire_structure() -> None:
    s = Scene(fps=30)
    k = s.runtime_input("k", 0.5)
    a = Path([0, 1, 4], [[0, 0], [1, 0]], key="a")
    a.fill_color = (1.0, 0.0, 0.0)
    a.opacity = E.sin(E.time()) * k
    curve = ParametricCurve(lambda t: (t, t * t), (0, 1))
    s.add(Group(a, curve), Equation(r"\frac{1}{2}"), Surface(lambda u, v: (u, v, 0.0)),
          SampledCurve(lambda x: x ** 3, (0, 1), 5))
    b1, b2 = s.beat(1), s.beat(2, min=1, max=3)
    s.timeline = s.seq(b1, b2)
    a.tween("fill_color", to=(0.0, 0.0, 1.0), during=b2, rate=lambda u: u * u)
    s.constrain(b1.end, s.cue("go", 1.25))
    pkg, c = package(s)

    assert pkg.SchemaVersion() > 0 and (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (30, 1)
    comp = pkg.Composition()
    names = [comp.Nodes(i).TypeName().decode() for i in range(comp.NodesLength())]
    assert names == ["Scene", "Group", "Path", "ParametricCurve", "Equation", "Surface", "SampledCurve"]
    parents = [comp.Nodes(i).Parent() for i in range(comp.NodesLength())]
    assert parents == [-1, 0, 1, 1, 0, 0, 0]
    assert all(comp.Nodes(i).Id() == 0 for i in range(comp.NodesLength()))  # ids are the build's
    path = comp.Nodes(2)
    assert path.Key() == b"a" and comp.Nodes(1).Key() is None
    assert [path.Properties(i).Id() for i in range(path.PropertiesLength())] == sorted(
        [fb.PropertyId.FillColor, fb.PropertyId.Opacity])
    assert path.Provenance().File().decode().endswith("test_core.py")
    # Resources: the path's data and the sampled curve, hashes left to the build.
    assert pkg.ResourcesLength() == len(c.resources) == 2
    assert all(pkg.Resources(i).Hash().BytesAsNumpy().tobytes() == bytes(32) for i in range(2))
    # The expression graph is topological; the runtime input is declared.
    g = comp.Expr()
    for i in range(g.NodesLength()):
        n = g.Nodes(i)
        assert all(x == 0xFFFFFFFF or x < i for x in (n.A(), n.B(), n.C()))
    assert pkg.RuntimeInputsLength() == 1 and pkg.RuntimeInputs(0).DefaultValue() == 0.5
    # Timing: two beats and their sequence, a constraint to a cue.
    t = comp.Timing()
    assert t.IntervalsLength() == 3 and t.Root() == 2
    root = t.Intervals(2)
    assert root.Group() == fb.IntervalGroup.Sequential and list(root.ChildrenAsNumpy()) == [0, 1]
    assert (t.Intervals(1).Min(), t.Intervals(1).Preferred(), t.Intervals(1).Max()) == (
        705_600_000, 1_411_200_000, 2_116_800_000)
    assert root.Max() == INT64_MAX and root.Weight() == 0.0
    con = t.Constraints(0)
    assert (con.A().Kind(), con.A().Index(), con.B().Kind(), con.B().Index()) == (
        fb.TimeAnchorKind.IntervalEnd, 0, fb.TimeAnchorKind.Cue, 0)
    assert comp.Cues(0).Time() == 882_000_000
    # One track: the tween of the path's fill colour from its current value.
    assert comp.TracksLength() == 1
    tr = comp.Tracks(0)
    assert (tr.Node(), tr.Property()) == (2, fb.PropertyId.FillColor)
    clip = tr.Clips(0)
    assert clip.Interval() == 1 and clip.ContentType() == fb.ClipContent.Tween
    tween = fb.Tween()
    tween.Init(clip.Content().Bytes, clip.Content().Pos)
    assert tween.FromType() == fb.Value.FromCurrent and tween.ToType() == fb.Value.Constant
    assert tween.Rate() != 0xFFFFFFFF


def test_timeline_must_be_named_when_ambiguous() -> None:
    s = Scene()
    s.beat(1)
    s.beat(2)
    with pytest.raises(ValueError, match="scene.timeline"):
        s.to_wire()


def test_an_interval_joins_one_group() -> None:
    s = Scene()
    b = s.beat(1)
    s.seq(b)
    with pytest.raises(ValueError, match="already in a group"):
        s.par(b)


@pytest.mark.parametrize("where", ["property", "nested", "curve", "rate"])
def test_runtime_inputs_of_another_scene_are_refused(where) -> None:
    other = Scene()
    k = other.runtime_input("k")  # slot 0 of `other`
    s = Scene()
    s.runtime_input("mine")  # slot 0 of `s`: not the same slider
    g = Path([0, 1], [[0, 0], [1, 1]])
    beat = s.beat(1)
    if where == "property":
        g.opacity = k
    elif where == "nested":
        g.opacity = E.sin(E.time() + 2 * k) * 0.5 + 0.5  # the leaf deep inside a larger expression
    elif where == "curve":
        s.add(ParametricCurve(lambda t: (t, E.cos(t * k)), (0, 1)))
    else:
        g.tween("opacity", to=0.0, during=beat, rate=lambda a: a ** (1 + k))
    s.add(g)
    with pytest.raises(ValueError, match="not a runtime input declared by this scene"):
        s.to_wire()
    # Undeclared slots and owner-less leaves are refused the same way.
    t = Scene()
    h = Group()
    h.opacity = E.runtime_input(0) * 2
    t.add(h)
    with pytest.raises(ValueError, match="not a runtime input declared by this scene"):
        t.to_wire()


def test_vector_properties_guard_concrete_reads() -> None:
    s = Scene()
    k = s.runtime_input("k")
    g = Group()
    g.translation = (1.0, E.time(), 0.0)
    assert g.translation[0] == 1.0 and isinstance(g.translation[1], E.Expr)  # components read freely
    for read in (bool, float, int):
        with pytest.raises(DiagnosticError) as info:
            read(g.translation)
        assert info.value.code == "TIME_VARYING_READ" and info.value.file == __file__
    g.translation = (k, 0.0, 0.0)
    for read in (bool, float, int):
        with pytest.raises(DiagnosticError) as info:
            read(g.translation)
        assert info.value.code == "RUNTIME_INPUT_READ"
    g.translation = (1.0, 2.0, 3.0)
    assert bool(g.translation) and g.translation == (1.0, 2.0, 3.0)
    assert g.translation != (1.0, 2.0, 4.0) and g.translation != None  # noqa: E711 - tuple comparison kept
    assert (1.0, 2.0, 3.0) == g.translation
    with pytest.raises(TypeError, match="read a component"):
        float(g.translation)


def test_cycles_are_refused() -> None:
    s = Scene()
    a, b = Group(), Group()
    s.add(a)
    a.add(b)
    with pytest.raises(ValueError, match="cycle"):
        b.add(s.root)
    c = Group()
    with pytest.raises(ValueError, match="cycle"):
        c.add(c)
    beat = s.beat(1)
    with pytest.raises(ValueError, match="twice"):
        s.seq(beat, beat)
    s.seq(beat)  # still free: the refused call changed nothing


def test_background_is_one_constant_colour() -> None:
    with pytest.raises(TypeError, match="constant"):
        Scene(background=(E.time(), 0.0, 0.0))


def test_from_current_is_the_default_start() -> None:
    s = Scene()
    g = Group()
    clip = g.tween("opacity", to=0.0, during=s.beat(1))
    assert clip.start is FROM_CURRENT


def test_an_additive_tween_starts_from_the_neutral_offset() -> None:
    s = Scene()
    g = Group()
    assert g.tween("opacity", to=0.5, during=s.beat(1), additive=True).start == (0.0,)
    # A rotation offset composes, so its neutral offset is the identity quaternion.
    assert g.tween("rotation", to=(0, 0, 1, 0), during=s.beat(1), additive=True).start == (0.0, 0.0, 0.0, 1.0)


def test_an_unset_property_reads_as_its_unset_value() -> None:
    g = Group()
    assert g.opacity == 1.0 and float(g.opacity) == 1.0
    assert tuple(g.scale) == (1.0, 1.0, 1.0)
    assert tuple(g.rotation) == (0.0, 0.0, 0.0, 1.0)
    # Only authored values are serialized.
    s = Scene()
    s.add(g)
    pkg, _ = package(s)
    nodes = [pkg.Composition().Nodes(i) for i in range(pkg.Composition().NodesLength())]
    assert all(n.PropertiesLength() == 0 for n in nodes)


def test_a_beat_off_the_frame_grid_is_a_window() -> None:
    f = 29_400_000  # one frame at 24 fps
    s = Scene(fps=24)
    b = s.beat(0.1)  # 2.4 frames: free between 2 and 3, 2.4 preferred
    assert (b.min, b.preferred, b.max) == (2 * f, 70_560_000, 3 * f)
    b = s.beat(0.5)  # 12 frames: fixed
    assert (b.min, b.preferred, b.max) == (12 * f, 12 * f, 12 * f)
    b = s.beat(0.1, min=0.05)  # an explicit bound is hard as given
    assert (b.min, b.max) == (35_280_000, 3 * f)
    b = s.beat(Flicks(1), max=Flicks(1))
    assert (b.min, b.preferred, b.max) == (0, 1, 1)


def test_a_frame_rate_without_whole_flicks_per_frame_is_refused() -> None:
    for fps in (24, 25, 30, (24000, 1001), (30000, 1001), 60, (60000, 1001), 120, 240, 1000):
        Scene(fps=fps)
    for fps in (11, 0, -24, 1001, (1, 2)):
        with pytest.raises(ValueError):
            Scene(fps=fps)


def test_weights_are_stored_on_the_wire_grid_or_refused() -> None:
    s = Scene()
    assert s.beat(1, weight=0.1).weight == round(0.1 * 65536) / 65536
    assert s.beat(1, weight=0).weight == 0.0 and s.beat(1, weight=256).weight == 256.0
    assert s.beat(1, weight=1 / 256).weight == 1 / 256
    for w in (1e-6, 256.5, -1, float("nan"), float("inf")):
        with pytest.raises(ValueError):
            s.beat(1, weight=w)
    with pytest.raises(TypeError):
        s.beat(1, weight="heavy")


def test_the_frame_rate_is_fixed_for_a_scenes_lifetime() -> None:
    # A beat's default window is whole frames at the scene's rate, so the rate the
    # package carries is the one the beats were made at.
    s = Scene(fps=60)
    s.beat(1 / 60)
    with pytest.raises(AttributeError):
        s.frame_rate = 24
    with pytest.raises(AttributeError):
        s.frame = 1
    pkg, _ = package(s)
    assert (pkg.FrameRate().Num(), pkg.FrameRate().Den()) == (60, 1)


def _params_read(e) -> set:
    out, stack = set(), [e]
    while stack:
        x = stack.pop()
        if x.op == E.Op.Param:
            out.add(x.index)
        stack += [a for a in x.args if isinstance(a, E.Expr)]
    return out


def test_a_progress_function_gets_elapsed_seconds_only_when_it_cannot_do_without() -> None:
    # C3 AD13: fn(p, *current) as before; fn(p, *current, elapsed) when the shorter
    # call does not bind its signature and the longer one does.
    gain = 0.5

    def rest(p, o, elapsed, *more):
        return (o + elapsed,)

    cases = {
        "two": (lambda p, o: (o * p,), {0, 1}),
        "three": (lambda p, o, elapsed: (o + elapsed,), {1, 2}),
        "default": (lambda p, o, gain=gain: (o * p * gain,), {0, 1}),
        "variadic": (rest, {1, 2}),
        "any": (lambda *a: (a[1],), {1}),
    }
    for name, (fn, params) in cases.items():
        a = Path([0, 1], [[0, 0], [1, 0]], key=name)
        s = Scene(fps=30)
        b = s.beat(1)
        s.timeline = b
        s.add(a)
        clip = a.progress("opacity", fn, during=b)
        assert _params_read(clip.expr[0]) == params, name


def test_release_is_written_only_when_set() -> None:
    # Clip.release (C3 AD7): every clip method takes `release=`, false by default; the
    # writer stores the field only when it is set, so a scene with no released clip
    # keeps the bytes it had before the field existed (vtable slot 16: field id 6).
    s = Scene(fps=30)
    a = Path([0, 1], [[0, 0], [1, 0]], key="a")
    s.add(a)
    b1, b2, b3, b4, b5, b6 = (s.beat(1) for _ in range(6))
    s.timeline = s.seq(b1, b2, b3, b4, b5, b6)
    clips = [
        a.tween("opacity", to=0.5, during=b1),
        a.tween("opacity", to=0.2, during=b2, release=True),
        a.follow("translation", lambda t: (t, 0.0, 0.0), during=b3, release=True),
        a.progress("scale", lambda p, x, y, z: (x * p, y, z), during=b4, release=True),
        a.spring("angle", target=1.0, during=b5, stiffness=100.0, damping=10.0, release=True),
        a.warp(lambda p, x, y: (x + p, y), during=b6, release=True),
    ]
    assert [c.release for c in clips] == [False, True, True, True, True, True]
    pkg, _ = package(s)
    comp = pkg.Composition()
    written = {}
    for i in range(comp.TracksLength()):
        tr = comp.Tracks(i)
        for j in range(tr.ClipsLength()):
            clip = tr.Clips(j)
            written[(tr.Property(), clip.Interval())] = (clip.Release(), clip._tab.Offset(16) != 0)
    assert written[(fb.PropertyId.Opacity, 0)] == (False, False)  # default: not on the wire
    assert written[(fb.PropertyId.Opacity, 1)] == (True, True)
    for prop, iv in [(fb.PropertyId.Translation, 2), (fb.PropertyId.Scale, 3), (fb.PropertyId.Angle, 4),
                     (fb.PropertyId.Geometry, 5)]:
        assert written[(prop, iv)] == (True, True), prop


def test_a_reads_frame_is_written_only_when_set() -> None:
    # Read.frame (field id 5, vtable slot 14): the node whose coordinates a world or box read
    # answers in, written as that node's index; a read without one keeps the bytes it had
    # before the field existed. Reads that differ only in their frame are two entries.
    s = Scene(fps=30)
    view = Group(key="view")
    inner = Group(key="inner")
    sq = Path([0, 1], [[0, 0], [1, 0]], key="sq")
    inner.add(sq)
    view.add(inner)
    out = Path([0, 1], [[0, 0], [1, 0]], key="out")
    s.add(view, out)
    s.timeline = s.beat(1)
    out.translation = (sq.read_world(12) + sq.read_world(12, frame=view), sq.read_box("points", 3, frame=inner),
                       sq.read_world(13, frame=sq) + sq.read_box("anchor", 0))
    pkg, _ = package(s)
    comp = pkg.Composition()
    at = {comp.Nodes(i).Key().decode(): i for i in range(comp.NodesLength()) if comp.Nodes(i).Key()}
    got = set()
    for i in range(comp.ReadsLength()):
        r = comp.Reads(i)
        assert r.Node() == at["sq"]
        assert (r._tab.Offset(14) != 0) == (r.Frame() != 0xFFFFFFFF)  # written only when set
        got.add((r.Channel(), r.Component(), r.Frame()))
    world = 0xFFFFFFFF
    assert got == {(fb.ReadChannel.World, 12, world), (fb.ReadChannel.World, 12, at["view"]),
                   (fb.ReadChannel.PointsBox, 3, at["inner"]), (fb.ReadChannel.World, 13, at["sq"]),
                   (fb.ReadChannel.AnchorBox, 0, world)}


def test_a_reads_frame_must_be_in_the_scene() -> None:
    s = Scene(fps=30)
    sq = Path([0, 1], [[0, 0], [1, 0]])
    s.add(sq)
    s.timeline = s.beat(1)
    sq.opacity = sq.read_world(12, frame=Group())
    with pytest.raises(ValueError, match="a read, .*, answers in Group, which is not on this scene: a read answers in its "
                                         "node or one of the node's ancestors"):
        s.to_wire()


def test_a_dash_length_is_written_only_when_set(monkeypatch) -> None:
    # Dash.dash_length (C3 AD8, field id 4: vtable slot 12). The builder stores defaults, so
    # the writer adds the field only when it is set: a dash without one is the table it was
    # before the field existed (a vtable of four fields), and so the wire is the same bytes.
    def wire(dash: Dash) -> bytes:
        s = Scene(fps=30)
        s.add(Path([0, 1], [[0, 0], [1, 0]], key="a", dash=dash))
        return s.to_wire()

    def table(data: bytes):
        pkg = fb.ScenePackage.GetRootAs(container.read(data).ir, 0)
        path = fb.Path2D()
        path.Init(pkg.Composition().Nodes(1).Kind().Bytes, pkg.Composition().Nodes(1).Kind().Pos)
        tab = path.Dash()._tab
        vtable = tab.Pos - tab.Get(flatbuffers.number_types.SOffsetTFlags, tab.Pos)
        return path.Dash(), tab.Get(flatbuffers.number_types.VOffsetTFlags, vtable)

    plain, by_length = wire(Dash(count=7, ratio=0.4)), wire(Dash(ratio=0.4, dash_length=0.25))
    dash, vtable_size = table(plain)
    assert (dash.DashLength(), dash._tab.Offset(12), vtable_size) == (0.0, 0, 4 + 2 * 4)
    dash, vtable_size = table(by_length)
    assert dash.DashLength() == 0.25 and dash._tab.Offset(12) != 0 and vtable_size == 4 + 2 * 5
    assert by_length != plain

    # A writer that cannot write the field at all gives the same bytes for a dash without one.
    def unknown(*_):
        raise AssertionError("the dash length was written")

    monkeypatch.setattr(fb, "DashAddDashLength", unknown)
    assert wire(Dash(count=7, ratio=0.4)) == plain
    with pytest.raises(AssertionError):
        wire(Dash(ratio=0.4, dash_length=0.25))


def test_a_scenes_blobs_are_the_package_blob_table() -> None:
    from palladion.core import Blob

    s = Scene()
    assert s.blobs == ()
    a, b = "b" * 64, "a" * 64
    s.blob(a, size=10)
    s.narration(b, size=7, duration_flicks=705_600_000)
    s.blob(b, size=7)  # named again without a role: one entry, the narration's role kept
    assert s.blobs == (Blob(b, 7, "narration"), Blob(a, 10, ""))
    # The order and the values are the package's blob table's.
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    table = [pkg.Blobs(i) for i in range(pkg.BlobsLength())]
    assert [(bytes(t.Digest().Bytes(j) for j in range(32)).hex(), t.Size(), (t.Role() or b"").decode())
            for t in table] == [tuple(x) for x in s.blobs]
    # A copy: neither it nor its entries change the scene.
    held = s.blobs
    with pytest.raises((TypeError, AttributeError)):
        held[0].size = 0  # type: ignore[misc]
    assert s.blobs == held and isinstance(held, tuple)


# -- a Glyph's base key (C3 AD9) -------------------------------------------------------


def test_a_glyphs_base_key_is_the_key_its_base_choice_selects() -> None:
    from palladion.core import Glyph
    g = Glyph((0, 1), alternates=[((1, 2), 0), (None, 3)])
    assert g.base_key() == ((0, 1), 0)  # unset: choice 0, its own key
    g.choice = 1
    assert g.base_key() == ((1, 2), 0)
    g.choice = np.float64(2)  # an unknown range reads back as None, as declared
    assert g.base_key() == (None, 3)
    g.choice = 0
    assert g.base_key() == ((0, 1), 0)
    assert Glyph(None, 2).base_key() == (None, 2)


@pytest.mark.parametrize("value", [-1, 1.5, 3, float("nan"), float("inf")])
def test_a_base_choice_that_selects_nothing_has_no_key(value) -> None:
    from palladion.core import Glyph
    g = Glyph((0, 1), alternates=[((1, 2), 0), ((2, 3), 0)])
    g.choice = value
    assert g.base_key() is None


def test_an_expression_base_choice_is_varying_and_a_clip_leaves_the_base_key() -> None:
    from palladion.core import Glyph
    s = Scene(fps=30)
    b = s.beat(1)
    g = Glyph((0, 1), alternates=[((1, 2), 0)])
    g.choice = E.floor(E.time())
    assert g.base_key() is Glyph.VARYING
    assert repr(Glyph.VARYING) == "Glyph.VARYING"
    g.choice = E.floor(1.5)  # an expression even where its binding time is constant: the build evaluates it
    assert g.base_key() is Glyph.VARYING
    h = Glyph((0, 1), alternates=[((1, 2), 0)])
    h.choice = 1
    h.follow("choice", lambda t: 0.0, during=b)  # `.choice` is Tracked now; the base still reads
    assert h.base_key() == ((1, 2), 0)


# -- the step clip (C3 AD13) -------------------------------------------------------

def _value(e, params) -> float:
    """A traced expression's value with its parameters given."""
    return float(E.substitute((e,), params)[0])


def _step_clips(scene: Scene) -> list[tuple[int, int, int, list[int], int]]:
    """(node, property, interval, step's outputs, order) of every StepClip on the wire."""
    pkg, _ = package(scene)
    comp, out = pkg.Composition(), []
    for i in range(comp.TracksLength()):
        tr = comp.Tracks(i)
        for j in range(tr.ClipsLength()):
            clip = tr.Clips(j)
            if clip.ContentType() != fb.ClipContent.StepClip:
                continue
            st = fb.StepClip()
            st.Init(clip.Content().Bytes, clip.Content().Pos)
            outputs = [st.Step().Outputs(k) for k in range(st.Step().OutputsLength())]
            out.append((tr.Node(), tr.Property(), clip.Interval(), outputs, st.Order()))
    return out


def test_a_step_function_reads_the_previous_value_the_frame_period_elapsed_time_and_progress() -> None:
    # Params: 0 progress, 1..n the previous value, n+1 elapsed seconds, n+2 the frame period.
    a = Path([0, 1], [[0, 0], [1, 0]], key="a")
    s = Scene(fps=30)
    b = s.beat(1)
    s.timeline = b
    s.add(a)
    o = a.step("opacity", lambda st: st.value[0] + st.dt * 2 + st.elapsed * 3 + st.progress * 5, during=b)
    assert o.kind == "step" and len(o.expr) == 1
    assert _params_read(o.expr[0]) == {0, 1, 2, 3}
    assert _value(o.expr[0], {0: 0.5, 1: 1.0, 2: 0.25, 3: 1 / 30}) == 1.0 + (1 / 30) * 2 + 0.25 * 3 + 0.5 * 5
    t = a.step("translation", lambda st: (st.value[0] + st.dt, st.value[1] * st.elapsed, st.value[2]), during=b)
    assert [_params_read(e) for e in t.expr] == [{1, 5}, {2, 4}, {3}]


def test_a_sequence_of_functions_runs_in_order_on_one_state() -> None:
    # Two updaters of one property compose into one step: the second reads the first's result.
    a = Path([0, 1], [[0, 0], [1, 0]], key="a")
    s = Scene(fps=30)
    b = s.beat(1)
    s.timeline = b
    s.add(a)
    c = a.step("opacity", [lambda st: st.value[0] + st.dt, lambda st: st.value[0] * 2], during=b)
    assert _value(c.expr[0], {0: 0.0, 1: 0.5, 2: 0.0, 3: 0.25}) == (0.5 + 0.25) * 2
    d = a.step("angle", (lambda st: st.value[0] * 2, lambda st: (st.value[0] + st.dt,)), during=s.beat(1))
    assert _value(d.expr[0], {0: 0.0, 1: 0.5, 2: 0.0, 3: 0.25}) == 0.5 * 2 + 0.25


def test_a_step_is_refused_at_the_authors_line_when_it_cannot_be_one() -> None:
    a = Path([0, 1], [[0, 0], [1, 0]], key="a")
    s = Scene(fps=30)
    b = s.beat(1)
    s.add(a)
    with pytest.raises(ValueError, match="expected 3 component"):
        a.step("translation", lambda st: (st.value[0],), during=b)
    with pytest.raises(TypeError, match="function of a StepState"):
        a.step("opacity", 0.5, during=b)
    a.step("opacity", lambda st: st.value[0], during=b)
    with pytest.raises(ValueError, match="already stepped over this interval: pass both functions as one sequence"):
        a.step("opacity", lambda st: st.value[0] * 2, during=b)


def test_the_wire_carries_each_step_clip_with_its_step_and_a_dense_order() -> None:
    # Each call is an updater of its own, after every one made before it: the orders are the
    # order of writing, numbered densely per scene, never tied, whatever other scenes wrote.
    def scene(extra: int):
        for _ in range(extra):  # step clips of another scene, written first: no effect on this one's bytes
            Path([0, 1], [[0, 0], [1, 0]]).step("opacity", lambda st: st.value, during=Scene().beat(1))
        s = Scene(fps=30)
        a, c = Path([0, 1], [[0, 0], [1, 0]], key="a"), Tracker(key="t")
        s.add(a, c)
        b1, b2 = s.beat(1), s.beat(1)
        s.timeline = s.seq(b1, b2)
        c.step("value", lambda st: (st.value[0] + st.dt, st.value[1]), during=b1)
        a.step("opacity", lambda st: st.value[0] * 0.5, during=b1)
        a.step("translation", lambda st: st.value, during=b2)
        a.step("angle", lambda st: st.value[0] + c.read("value"), during=b2)
        return s

    s = scene(0)
    clips = {(prop, iv): (len(outs), order) for _, prop, iv, outs, order in _step_clips(s)}
    assert clips == {(fb.PropertyId.Value, 0): (2, 0), (fb.PropertyId.Opacity, 0): (1, 1),
                     (fb.PropertyId.Translation, 1): (3, 2), (fb.PropertyId.Angle, 1): (1, 3)}
    assert s.to_wire() == scene(3).to_wire()


def test_the_emitter_writes_a_step_clip_as_a_step_clip_never_through_the_springs_branch() -> None:
    # The emitter's chain of clip kinds ends in the Spring: a step clip has its own branch, so a
    # scene of steps alone carries StepClips with the property's components and no Spring.
    s = Scene(fps=30)
    a, c = Path([0, 1], [[0, 0], [1, 0]], key="a"), Tracker(key="t")
    s.add(a, c)
    b = s.beat(1)
    s.timeline = b
    a.step("translation", lambda st: st.value, during=b)
    c.step("value", lambda st: (st.value[0] + st.dt, st.value[1]), during=b)
    pkg, _ = package(s)
    comp = pkg.Composition()
    kinds = [comp.Tracks(i).Clips(j).ContentType() for i in range(comp.TracksLength())
             for j in range(comp.Tracks(i).ClipsLength())]
    assert kinds == [fb.ClipContent.StepClip, fb.ClipContent.StepClip], kinds
    assert sorted((prop, len(outs)) for _, prop, _, outs, _ in _step_clips(s)) == [
        (fb.PropertyId.Translation, 3), (fb.PropertyId.Value, 2)]


def test_one_updaters_writes_tie_and_keys_place_updaters() -> None:
    # The mutual update: two step clips naming one Updater share its order; with keys,
    # updaters stand by key, not by the order they were made.
    s = Scene(fps=30)
    a, c = Tracker(key="a"), Tracker(key="c")
    s.add(a, c)
    b = s.beat(1)
    s.timeline = b
    u = Updater()
    a.step("value", lambda st: (st.value[0] + c.read("value"), st.value[1]), during=b, updater=u)
    c.step("value", lambda st: (st.value[0] - a.read("value"), st.value[1]), during=b, updater=u)
    a.step("visible", lambda st: st.value, during=b)  # a new updater, after u
    assert sorted(o for *_, o in _step_clips(s)) == [0, 0, 1]

    def keyed(visible_key, q_key=(1, 5)):
        s = Scene(fps=30)
        x, y = Tracker(key="x"), Tracker(key="y")
        s.add(x, y)
        b = s.beat(1)
        s.timeline = b
        x.step("value", lambda st: st.value, during=b, updater=Updater(key=(2, 0)))
        y.step("value", lambda st: st.value, during=b, updater=Updater(key=q_key))
        if visible_key != "none":
            y.step("visible", lambda st: st.value, during=b,
                   updater=None if visible_key is None else Updater(key=visible_key))
        return s, x, y

    s2, x, y = keyed("none")  # by key, not by the order made
    assert {node: o for node, _, _, _, o in _step_clips(s2)} == {s2_index(s2, x): 1, s2_index(s2, y): 0}
    # Unkeyed among keyed: refused at writing; the fix as worded (a key for every step) builds.
    with pytest.raises(ValueError, match=r"2 of the scene's 3 step-clip updaters have a key, and the others have "
                                         r"none: a scene's updaters are all keyed or none\. Give every step\(\) of "
                                         r"the scene an updater=Updater\(key=\.\.\.\)\."):
        keyed(None)[0].to_wire()
    assert sorted(o for *_, o in _step_clips(keyed(3)[0])) == [0, 1, 2]
    # A duplicate key: refused; the fix as worded (another key for one of them) builds.
    with pytest.raises(ValueError, match=r"two updaters of the scene have the key \(2\.0, 0\.0\), so neither "
                                         r"stands before the other\. Give one of them another key"):
        keyed("none", q_key=(2, 0.0))[0].to_wire()
    assert sorted(o for *_, o in _step_clips(keyed("none", q_key=(2, 1))[0])) == [0, 1]
    p = Tracker()
    for bad in ("a", (1, "b"), float("nan"), True, ()):
        with pytest.raises(TypeError, match="finite number or a tuple"):
            Updater(key=bad)
    with pytest.raises(TypeError, match="updater is an Updater or None"):
        p.step("visible", lambda st: st.value, during=Scene().beat(1), updater=3)


def s2_index(scene: Scene, node) -> int:
    """The node's index in the wire's preorder (the scene root is 0)."""
    order, stack = [], [scene.root]
    while stack:
        n = stack.pop()
        order.append(n)
        stack.extend(reversed(n.children))
    return next(i for i, n in enumerate(order) if n is node)


def test_a_one_component_value_is_indexable() -> None:
    seen = []
    a = Path([0, 1], [[0, 0], [1, 0]], key="a")
    a.step("opacity", lambda st: seen.append(st.value) or (st.value[0],), during=Scene().beat(1))
    assert len(seen) == 1 and len(seen[0]) == 1 and seen[0][0].op == E.Op.Param and seen[0][0].index == 1


# -- the engine's reading of the bytes (pld-ir) ---------------------------------------

@pytest.fixture(scope="module")
def pld_ir() -> str:
    root = FsPath(__file__).resolve().parents[4]
    exe = os.environ.get("PALLADION_PLD_IR") or str(root / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def _built(pld_ir: str, s: Scene, tmp: FsPath) -> subprocess.CompletedProcess:
    (tmp / "scene.wire").write_bytes(s.to_wire())
    return subprocess.run([pld_ir, "build", str(tmp / "scene.wire"), "-o", str(tmp / "scene.pldn")],
                          capture_output=True, text=True)


def test_a_built_package_carries_the_step_clip_and_its_bake(pld_ir, tmp_path) -> None:
    # The engine validates the step (its parameters, a live and a captured read, no runtime
    # input), the build keeps it and its step stage writes its samples: the package evaluates.
    s = Scene(fps=30)
    a, c = Path([0, 1], [[0, 0], [1, 0]], key="a"), Tracker(key="t")
    s.add(a, c)
    b1, b2 = s.beat(1), s.beat(1)
    s.timeline = s.seq(b1, b2)
    c.tween("value", to=(3.0, 0.0), during=b1)
    a.step("translation", lambda st: (st.value[0] + c.read("value") * st.dt,
                                      st.value[1] + a.read("opacity", captured=True) * st.progress,
                                      st.value[2] + st.elapsed * 0.0), during=b2)
    p = _built(pld_ir, s, tmp_path)
    assert p.returncode == 0, p.stderr
    dump = json.loads(subprocess.run([pld_ir, "dump", str(tmp_path / "scene.pldn")], capture_output=True, text=True,
                                     check=True).stdout)
    steps = [(tr["property"], clip["content"]["value"]) for tr in dump["composition"]["tracks"]
             for clip in tr["clips"] if clip["content"]["type"] == "StepClip"]
    assert len(steps) == 1, steps
    prop, content = steps[0]
    assert prop == fb.PropertyId.Translation and len(content["step"]["outputs"]) == 3 and content["order"] == 0, steps
    assert not [c for tr in dump["composition"]["tracks"] for c in tr["clips"] if c["content"]["type"] == "Spring"]
    ev = subprocess.run([pld_ir, "evaluate", str(tmp_path / "scene.pldn")], capture_output=True, text=True)
    assert ev.returncode == 0, ev.stderr

    # A runtime input reaching the step is refused (RUNTIME_INPUT_IN_BAKED_SINK).
    s2 = Scene(fps=30)
    a2 = Path([0, 1], [[0, 0], [1, 0]], key="a")
    s2.add(a2)
    b = s2.beat(1)
    s2.timeline = b
    k = s2.runtime_input("k", 0.5)
    a2.step("opacity", lambda st: st.value[0] + k * st.dt, during=b)
    p2 = _built(pld_ir, s2, tmp_path)
    assert p2.returncode != 0
    assert "RUNTIME_INPUT_IN_BAKED_SINK" in p2.stderr and "StepClip.step is baked at build" in p2.stderr, p2.stderr


def test_a_private_layout_wire_is_not_an_authored_scene():
    # The exit hook can still see a failed probe through an exception's traceback.
    from palladion.core.scene import scenes

    authored = Scene(30)
    carrier = Scene(30, _register=False)
    assert authored in scenes() and carrier not in scenes()
