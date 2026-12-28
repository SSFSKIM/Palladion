"""The core's hooks for a timeline compiler (C3 V3): `Scene.compiling()`, a
transaction that leaves the scene as it was when the block raises; `site=` on the
calls that make intervals, cues, constraints and clips; `Node.base()`, the authored
value, never evaluated."""

from __future__ import annotations

import functools
import types

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import (Camera, Dash, Equation, ExprPath, Flex, Glyph, Grid, Group, LatticeLines, Light, MappedPath,
                            LinearPath, Lines, ParametricCurve, Path, PathSwitch, Rig, Bent, BentSurface, SampledCurve, Scene, Surface, Table, ColorScale, Copies, Text,
                            Tracker)
from palladion.core import bakes
from palladion.core import nodes as N
from palladion.core import timing as T
from palladion.core.fields import Axis, SampledField
from palladion.core.finish import FrameFinish
from palladion.core.footage import Footage
from palladion.core.shaders import Inside, Shader, ShaderValue
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.bending import OfCopy
from palladion.mobject.own_time import Word
from palladion.mobject.world import Glass
from palladion.timeline.trails import TraceNode

V = fb.PathVerb
SQUARE = ([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [[0, 0], [1, 0], [1, 1], [0, 1]])


def scene() -> Scene:
    s = Scene(fps=30)
    a, b = s.beat(1), s.beat(2)
    s.timeline = s.seq(a, b)
    p = Path(*SQUARE, key="p")
    t = Tracker(key="t")
    s.add(Group(p, key="g"), t)
    p.opacity = 0.5
    p.tween("translation", to=(1.0, 0.0, 0.0), during=a)
    t.tween("value", to=(2.0, 0.0), during=b)
    s.cue("c", 0.5)
    return s


class Boom(Exception):
    pass


def test_a_raising_compile_leaves_the_scene_as_it_was() -> None:
    s = scene()
    before = s.to_wire()
    p = s.root.children[0].children[0]
    stray = Group(key="stray")  # made before, attached inside
    with pytest.raises(Boom):
        with s.compiling():
            c = s.beat(3)
            s.timeline = s.seq(s.timeline, c)
            s.constrain(c.start, c.end, lo=1)
            s.cue("late", 2)
            s.blob("cd" * 32)
            s.timeline = s.seq(s.timeline, s.narration("ef" * 32, size=8, duration_flicks=23520000))
            s.background = (1.0, 1.0, 1.0)
            p.opacity = 0.1
            p.stroke_width = 0.2
            p.tween("opacity", to=0.0, during=c)
            p.add(Group(key="new"))
            s.add(stray)
            s.root.children[1].key = "renamed"
            raise Boom()
    assert s.to_wire() == before
    assert stray.parent is None
    s.add(stray)  # it can be added again
    # A block that does not raise keeps what it did.
    with s.compiling():
        p.opacity = 0.25
    assert p.base("opacity") == 0.25


def test_compiling_is_not_reentrant() -> None:
    s = scene()
    with s.compiling():
        with pytest.raises(RuntimeError, match="not re-entrant"):
            with s.compiling():
                pass
    with s.compiling():  # usable again after
        pass


def test_a_failed_restore_makes_the_scene_unusable(monkeypatch) -> None:
    s = scene()

    def fail(saved):
        raise ValueError("cannot restore")

    monkeypatch.setattr(s, "_restore", fail)
    with pytest.raises(Boom):
        with s.compiling():
            raise Boom()
    with pytest.raises(RuntimeError, match="unusable.*Boom.*cannot restore"):
        s.to_wire()


def test_the_last_transaction_keeps_nothing_and_ends_the_scene(monkeypatch) -> None:
    s, stray = scene(), Group(key="stray")
    monkeypatch.setattr(s, "_save", lambda also: pytest.fail("saved"))
    with s.compiling(last=True):
        s.enroll(stray)
        s.add(stray)
        assert s.to_wire()
    with pytest.raises(RuntimeError, match="unusable.*last"):
        s.to_wire()
    other = scene()
    with pytest.raises(Boom):
        with other.compiling(last=True):
            raise Boom()
    with pytest.raises(RuntimeError, match="unusable.*last"):
        other.to_wire()


def every_node_class() -> list[type]:
    out, todo = [], [N.Node]
    while todo:
        c = todo.pop()
        out.append(c)
        todo.extend(c.__subclasses__())
    # A subclass a test defines in its body outlives the test (`__subclasses__` still lists it,
    # through a weak reference, until the garbage collector reclaims it), so which classes are
    # alive depends on the test order: only the package's own classes count, not a private one
    # or one defined in a test module, nor one of the second copy that pytest makes of a module
    # under the name `python.palladion.…` (mobject/guards.py).
    return [c for c in out if not c.__name__.startswith("_") and not _in_a_test(c) and c.__module__.startswith("palladion.")]


def _in_a_test(cls: type) -> bool:
    mod = cls.__module__
    return ".tests." in mod or mod.rsplit(".", 1)[-1].startswith("test_")


def a_table() -> Table:
    t = Table(2, numbers=[4, 7], step=100, time=E.time() * 2)
    t.constant("size", [1.0, 2.0])
    t.sampled("place", 2, "place")
    t.sample({"place": [(0, 0), (1, 1)]}, rows=[0, 1])
    t.formula("twice", E.param(0) * 2)
    return t


def a_field() -> SampledField:
    f = SampledField(Axis(2, 0.0, 1.0), step=100, flow="flow")
    f.sampled("flow", 1)
    f.sample({"flow": [[0.0, 1.0], [2.0, 3.0]]}, count=2)
    return f


def one_of(cls: type) -> N.Node:
    """An instance of each node class: a class missing here fails the test below."""
    from palladion.paint.node import LightPart, Part, SharePart

    s = Scene()
    makers = {
        N.Node: lambda: N.Node(), Group: lambda: Group(), Path: lambda: Path(*SQUARE, dash=Dash()),
        ExprPath: lambda: ExprPath([V.MoveTo, V.LineTo], [(0, 0), (E.time(), 1)]),
        LinearPath: lambda: LinearPath([V.MoveTo, V.LineTo], [(np.eye(2), [(1, 0), (E.time(), 1)])], pieces=[1]),
        MappedPath: lambda: MappedPath([V.MoveTo, V.LineTo], np.array([[0.], [1.]]), (E.param(0), E.time())),
        PathSwitch: lambda: PathSwitch([Path(*SQUARE), ExprPath([V.MoveTo], [(E.time(), 1)])]),
        ParametricCurve: lambda: ParametricCurve(lambda t: (t, t), (0.0, 1.0)),
        SampledCurve: lambda: SampledCurve(lambda x: x, (0.0, 1.0), 4),
        Text: lambda: Text("a"), Equation: lambda: Equation("x"), Glyph: lambda: Glyph((0, 1)),
        Tracker: lambda: Tracker(), Part: lambda: Part(), LightPart: lambda: LightPart(), SharePart: lambda: SharePart(), Flex: lambda: Flex(), Grid: lambda: Grid(columns=2),
        Surface: lambda: Surface(lambda u, v: (u, v, u * v)), Camera: lambda: Camera(), Light: lambda: Light(), N.Density: lambda: N.Density(),
        LatticeLines: lambda: LatticeLines(first=(-2, -1), last=(2, 1), domain_min=(-3, -2), domain_max=(3, 2),
                                           follows_view=True, ratios=(2, 5)),
        N.SurfaceMark: lambda: N.SurfaceMark(size=(2, 1)), N.Cutter: lambda: N.Cutter("ball"), N.CutterPlace: lambda: N.CutterPlace(N.Cutter()),
        N.StepTrail: lambda: N.StepTrail(Tracker(), keep=3, resolver=lambda fps: 2),
        TraceNode: lambda: TraceNode([], []), Glass: lambda: Glass(),
        N.GradientStop: lambda: N.GradientStop(), N.StopList: lambda: N.StopList(),
        N.LinearGradient: lambda: N.LinearGradient(), N.RadialGradient: lambda: N.RadialGradient(),
        N.SoftPicture: lambda: N.SoftPicture(Path(*SQUARE)),
        N.WholePicture: lambda: N.WholePicture(N.SoftPicture(Path(*SQUARE))),
        N.ImagePaint: lambda: N.ImagePaint(np.zeros((2, 3, 4), np.uint8)),
        N.Form: lambda: N.Form([N.FormPiece("capsule", (0, 0))], [(0, 0, 0, 1)]), N.FormLamp: lambda: N.FormLamp(),
        N.RestMesh: lambda: N.RestMesh([(0, 0), (1, 0), (0, 1)], [(0, 1, 2)], [(np.eye(3), [(1, 0), (0, 1), (E.time(), 0)])]),
        N.FormPaint: lambda: N.FormPaint(N.Form([N.FormPiece("swell", (0, 0))], [(0, 0, 0, 1)])),
        N.WideLight: lambda: N.WideLight([1, 4, 0, 1, 0, .2, .3, E.time()], [N.WideGiver("sky", (2,))], factor=1, closed=.5),
        N.Edge: lambda: N.Edge(N.EdgePlace()), N.EdgePlace: lambda: N.EdgePlace(),
        N.FormLight: lambda: N.FormLight(N.FormLamp(), N.StopList()),
        Table: lambda: a_table(), SampledField: lambda: a_field(), Footage: lambda: Footage(clip="gen/clip"),
        Word: lambda: Word(Group(), "speed"),
        Copies: lambda: Copies(Table(1)), OfCopy: lambda: OfCopy(Copies(Table(1)), (0, 0, 1)),
        Lines: lambda: Lines(Table(1), place="at"),
        ColorScale: lambda: ColorScale([((0, 0, 0), 0), ((1, 1, 1), 1)], missing=(1, 0, 0)),
        Rig: lambda: Rig(b"program", {0: E.time(), 2: 1.5}, [("hand", 3, (0,))]), BentSurface: lambda: BentSurface(Bent(Rig(b"program", {}), 0, b"skin"), mesh=(np.zeros(9), np.arange(3), np.zeros(0))),
        ShaderValue: lambda: ShaderValue("tint", 0, 3), Inside: lambda: Inside(Shader((("a.slang", "x"),), "A", matter=True), .1),
        bakes.Wind: lambda: bakes.Wind(), bakes.Pin: lambda: bakes.Pin(np.arange(3)), bakes.Vent: lambda: bakes.Vent(),
        bakes.Bake: lambda: bakes.Bake(Surface(lambda u, v: (u, v, u * v)), [bakes.Wind()], step=1, settle=0),
        FrameFinish: lambda: FrameFinish(),
        Shader: lambda: Shader((("a.slang", "struct A {}"),), "A", textures={"grain": np.zeros((2, 3, 4), np.uint8)}, size=(4, 4)),
    }
    assert cls in makers, f"{cls.__name__}: add it here, and check compiling() restores what it holds"
    return makers[cls]()


# Values a compile replaces rather than changes in place; an interval is the scene's
# (its list is restored) and a node another of the tree's.
IMMUTABLE = (str, bytes, Bent, int, float, bool, type(None), tuple, frozenset, E.Expr, np.ndarray, N.TextStyle, N.Dash,
             N.PaintUse, N.FromCurrent, T.Interval,
             types.FunctionType, functools.partial)  # a StepTrail's resolver: called as the scene is written


def test_compiling_restores_every_attribute() -> None:
    # The scene's: each restored or fixed at construction (a new attribute fails here).
    s = Scene()
    assert set(vars(s)) == set(Scene._RESTORED) | set(Scene._FIXED), set(vars(s)) ^ (
        set(Scene._RESTORED) | set(Scene._FIXED))
    # A node's whole __dict__ is restored; a container is copied, anything else must
    # be replaced rather than changed in place (arrays included).
    for cls in every_node_class():
        n = one_of(cls)
        for name, v in vars(n).items():
            assert isinstance(v, (list, set, dict) + IMMUTABLE) or isinstance(v, N.Node), (cls.__name__, name, v)


def test_site_names_the_author_line() -> None:
    s = Scene(fps=30)
    here = ("author.py", 12)
    a = s.beat(1, site=here)
    b = s.beat(1, site=("author.py", 13))
    s.timeline = s.seq(a, b, site=("author.py", 14))
    s.par(s.beat(1), site=("author.py", 15))
    s.constrain(a.start, b.start, lo=0, site=("author.py", 16))
    assert s.cue("c", 0, site=("author.py", 17)).site == ("author.py", 17)
    g = Group()
    s.add(g)
    g.tween("opacity", to=0.5, during=a, site=("author.py", 18))
    g.follow("opacity", lambda t: t, during=b, site=("author.py", 19))
    g.progress("opacity", lambda p, o: (p,), during=a, site=("author.py", 20))
    g.spring("opacity", target=1.0, during=b, stiffness=100, damping=10, site=("author.py", 21))
    Path(*SQUARE).warp(lambda p, x, y: (x, y), during=a, site=("author.py", 22))
    assert s.narration("ab" * 32, size=8, duration_flicks=23520000, site=("author.py", 23)).site == ("author.py", 23)
    pkg = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir, 0)
    t = pkg.Composition().Timing()
    assert [t.Intervals(i).Provenance().Line() for i in (0, 1, 2, 4)] == [12, 13, 14, 15]  # 3: par's beat
    assert t.Constraints(0).Provenance().Line() == 16
    tr = pkg.Composition().Tracks(0)
    assert sorted(tr.Clips(i).Provenance().Line() for i in range(tr.ClipsLength())) == [18, 19, 20, 21]
    assert tr.Clips(0).Provenance().File().decode() == "author.py"
    # Validated: a file string and a positive line.
    for bad, err in [(("f.py",), TypeError), ((1, 2), TypeError), (("f.py", True), TypeError),
                     (("f.py", 0), ValueError), ("f.py:3", TypeError)]:
        with pytest.raises(err):
            s.beat(1, site=bad)


def test_base_is_the_authored_value() -> None:
    s = Scene()
    b = s.beat(1)
    g = Group()
    assert g.base("opacity") == 1.0  # unset: the value the evaluator gives it
    assert tuple(g.base("translation")) == (0.0, 0.0, 0.0)
    g.opacity = 0.5
    g.tween("opacity", to=0.0, during=b)
    assert g.base("opacity") == 0.5  # animated, but the authored base is still readable
    g.translation = (E.time(), 0.0, 0.0)
    x = g.base("translation")[0]
    assert isinstance(x, E.Expr)  # an expression object, never evaluated
    g.scale = (2.0, 2.0, 2.0)
    assert tuple(g.base("scale")) == (2.0, 2.0, 2.0)
    with pytest.raises(AttributeError):
        g.base("nonesuch")


def test_also_restores_nodes_outside_the_tree() -> None:
    # A timeline's own node, written to and attached inside the block, comes back as it was.
    s = scene()
    before = s.to_wire()
    extra = Group(Group(key="leaf"), key="extra")
    extra.opacity = 0.75
    with pytest.raises(Boom):
        with s.compiling(also=[extra, extra]):
            extra.visible = 0.0
            extra.tween("opacity", to=0.0, during=s.timeline)
            extra.children[0].opacity = 0.1
            s.add(extra)
            raise Boom()
    assert s.to_wire() == before
    assert extra.parent is None and extra.base("visible") == 1.0 and not extra._clips
    assert extra.base("opacity") == 0.75 and extra.children[0].base("opacity") == 1.0
    with pytest.raises(TypeError):
        with s.compiling(also=["x"]):
            pass


def test_payloads_changed_in_place_come_back() -> None:
    s = scene()
    before = s.to_wire()
    p = s.root.children[0].children[0]
    with pytest.raises(Boom):
        with s.compiling():
            p.points[0] = 9.0  # an array changed in place
            s._intervals[0].label = "renamed"
            p._clips[0].additive = True
            raise Boom()
    assert s.to_wire() == before


def test_a_bad_group_site_changes_nothing() -> None:
    s = Scene()
    a = s.beat(1)
    with pytest.raises(ValueError):
        s.seq(a, site=("x.py", 0))
    s.seq(a)  # a is still free to group


def test_nested_payloads_and_children_of_outside_nodes_come_back() -> None:
    s = scene()
    surf = Surface(positions=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[[0, 1, 2]])
    surf.mesh = tuple(a.copy() for a in surf.mesh)  # its own can't be written to
    s.add(surf)
    before = s.to_wire()
    extra = Group(key="extra")
    new = Group(key="new")
    with pytest.raises(Boom):
        with s.compiling(also=(x for x in [extra])):  # any iterable, a generator included
            surf.mesh[0][0] = 5.0
            extra.add(new)
            raise Boom()
    assert s.to_wire() == before
    assert new.parent is None and extra.children == []
    extra.add(new)  # the same attachment works again


# -- Scene.enroll: a node taken into the transaction after the block has begun ------------

def late_node(s: Scene) -> Group:
    """A node outside the scene's tree, with a clip and a child, as a timeline's own node is."""
    g = Group(Group(key="late-leaf"), key="late")
    g.opacity = 0.75
    g.tween("opacity", to=0.25, during=s.timeline)
    return g


def test_a_late_node_comes_back_with_its_clips_after_an_exception() -> None:
    s = scene()
    g = late_node(s)
    clips = g.clips()
    with pytest.raises(Boom):
        with s.compiling():
            s.enroll(g)
            g.visible = 0.0
            g.children[0].opacity = 0.1
            clips[0].__dict__["probe"] = "written"  # a clip's own field, changed in place
            g.tween("visible", to=1.0, during=s.timeline)
            raise Boom()
    assert g.base("visible") == 1.0 and g.base("opacity") == 0.75 and g.children[0].base("opacity") == 1.0
    assert g.clips() == clips and g.clips()[0] is clips[0]  # the list back, each clip itself
    assert "probe" not in vars(clips[0])


def test_a_node_attached_under_a_late_node_is_detached_again() -> None:
    s = scene()
    g = late_node(s)
    newcomer = Group(key="newcomer")
    with pytest.raises(Boom):
        with s.compiling():
            s.enroll(g)
            g.add(newcomer)
            raise Boom()
    assert newcomer.parent is None and newcomer not in g.children


def test_a_second_enroll_keeps_the_state_of_the_first() -> None:
    s = scene()
    g = late_node(s)
    with pytest.raises(Boom):
        with s.compiling():
            s.enroll(g)
            g.opacity = 0.5
            s.enroll(g, g.children[0])  # held, itself and through its parent: nothing saved again
            g.opacity = 0.1
            raise Boom()
    assert g.base("opacity") == 0.75


def test_a_node_linked_under_a_held_one_without_add_is_refused() -> None:
    """Only a link the core did not see puts a node that is not held under a held one:
    enroll refuses it by name, with nothing of the call saved."""
    s = scene()
    g = late_node(s)
    unseen = Group(key="unseen")
    with pytest.raises(Boom):
        with s.compiling():
            unseen.parent = s.root  # a direct write: Node.add would have joined it
            s.root.children.append(unseen)
            with pytest.raises(ValueError, match="'unseen' is under a node the transaction holds"):
                s.enroll(g, unseen)
            assert id(g) not in s._saved[4], "nothing of the call is saved"
            g.opacity = 0.1
            raise Boom()
    assert unseen.parent is None and g.base("opacity") == 0.1  # detached by the restore; g never enrolled


def test_enroll_outside_compiling_and_of_a_non_node_is_refused() -> None:
    s = scene()
    g = late_node(s)
    with pytest.raises(RuntimeError, match="none is in progress"):
        s.enroll(g)
    with pytest.raises(Boom):
        with s.compiling():
            held = len(s._saved[1])
            with pytest.raises(TypeError, match="takes nodes, not str"):
                s.enroll(g, "x")
            assert len(s._saved[1]) == held and id(g) not in s._saved[4]
            raise Boom()


def test_a_normal_exit_restores_nothing_and_keeps_nothing() -> None:
    import gc
    import weakref

    s = scene()
    g = late_node(s)
    with s.compiling():
        s.enroll(g)
        g.opacity = 0.1
    assert g.base("opacity") == 0.1 and s._saved is None
    ref = weakref.ref(g)
    del g
    gc.collect()
    assert ref() is None, "the transaction kept the late node alive"


def test_a_held_node_linked_under_an_enrolled_one_keeps_its_own_place() -> None:
    """Enroll a node, link it under a new one, enroll that: the new one's saved children omit
    it, so after a restore the child is detached and the new node does not list it."""
    s = scene()
    child = Group(key="child")
    with pytest.raises(Boom):
        with s.compiling():
            s.enroll(child)
            holder = Group(child, key="holder")
            s.enroll(holder)
            raise Boom()
    assert child.parent is None and holder.children == []


def test_a_child_enrolled_before_its_parent_is_consistent() -> None:
    """Enrolling a child, then its parent (both outside the tree, the child already under it):
    no refusal, and both come back as they were."""
    s = scene()
    g = late_node(s)
    leaf = g.children[0]
    with pytest.raises(Boom):
        with s.compiling():
            s.enroll(leaf)
            s.enroll(g)
            leaf.opacity = 0.2
            raise Boom()
    assert leaf.parent is g and g.children == [leaf] and leaf.base("opacity") == 1.0


def test_a_snapshot_that_fails_saves_nothing_of_the_call(monkeypatch) -> None:
    s = scene()
    a, b = Group(key="a"), Group(key="b")

    class Unsaveable(dict):
        def copy(self):
            raise MemoryError("no room")

    with pytest.raises(Boom):
        with s.compiling():
            vars(b)["meta"] = Unsaveable()
            with pytest.raises(MemoryError):
                s.enroll(b, a)  # a is saved first, then b fails
            assert id(a) not in s._saved[4] and id(b) not in s._saved[4]
            del vars(b)["meta"]
            s.enroll(b)  # a retry saves it
            assert id(b) in s._saved[4]
            raise Boom()


def test_a_retained_enroll_error_keeps_no_snapshot_alive() -> None:
    import gc
    import weakref

    s = scene()
    g = late_node(s)
    kept = []
    with s.compiling():
        s.enroll(g)
        try:
            s.enroll("x")
        except TypeError as e:
            kept.append(e)  # its traceback holds enroll's frame, and the saved state with it
    ref = weakref.ref(g)
    del g
    gc.collect()
    assert ref() is None, "a retained error kept the transaction's snapshots alive"
    assert kept


# -- what enters a held tree joins the transaction as of the moment before it enters -------

def test_a_node_with_clips_attached_and_written_during_a_failed_block_comes_back() -> None:
    """C3's gap: a node made before the block, with clips of its own, attached under the
    scene's tree during the block and written on. A failure detaches it and gives back its
    clips, so the scene's wire is what it was."""
    s = scene()
    g = late_node(s)
    clips = g.clips()
    before = s.to_wire()
    with pytest.raises(Boom):
        with s.compiling():
            s.root.add(g)
            g.tween("visible", to=0.0, during=s.timeline)
            g.opacity = 0.2
            raise Boom()
    assert g.parent is None and g not in s.root.children
    assert g.clips() == clips and g.base("opacity") == 0.75
    assert s.to_wire() == before and s.to_wire() == before


def test_an_entrant_comes_back_with_its_subtree() -> None:
    s = scene()
    g = late_node(s)
    leaf = g.children[0]
    with pytest.raises(Boom):
        with s.compiling():
            s.root.add(g)
            leaf.opacity = 0.3
            leaf.add(Group(key="grandchild"))
            raise Boom()
    assert leaf.base("opacity") == 1.0 and leaf.children == [] and leaf.parent is g


def test_a_node_made_inside_the_block_and_attached_is_saved_harmlessly() -> None:
    s = scene()
    before = s.to_wire()
    with pytest.raises(Boom):
        with s.compiling():
            made = Group(Group(key="inner"), key="made")
            s.root.add(made)
            assert id(made) in s._saved[4] and id(made.children[0]) in s._saved[4]
            raise Boom()
    assert made.parent is None and made.children[0].parent is made
    assert s.to_wire() == before


def test_an_add_outside_a_transaction_joins_nothing() -> None:
    s = scene()
    with s.compiling():
        pass
    assert not N._JOINS  # each transaction's join leaves with it
    Group().add(Group())


def test_a_restore_unlinks_a_node_from_a_parent_it_does_not_reach() -> None:
    """Two scenes' transactions overlapping: a node restored to its earlier place is taken off
    the children of a parent outside the restore, so the two links agree."""
    outer, inner = scene(), scene()
    child = Group(key="child")
    with pytest.raises(Boom):
        with outer.compiling():
            outer.root.add(child)  # joins outer: saved detached
            with pytest.raises(Boom):
                with inner.compiling(also=[outer.root]):
                    raise Boom()
            child.parent = None  # let go by a link the core did not see
            outer.root.children.remove(child)
            inner.root.add(child)  # inner's transaction is over: a plain link
            raise Boom()
    assert child.parent is None and child not in inner.root.children


def test_enrolling_a_parent_after_many_enrolled_children_is_linear(monkeypatch) -> None:
    """Counts the work and not the time, which is the machine's load as much as the code's: the
    lines Python runs while a parent is enrolled whose children the transaction holds already.
    A loop on one line counts once per pass, and a search of a list of nodes made inside C
    (`remove`, `in`, `index`) runs the line of the `__eq__` given to `Group` here for each
    node it passes that is not the one sought (C tries identity first, so a hit runs none).
    Eight times the children may run at most eight times the lines; a pass over the
    children for each child runs sixty-four times. No collection runs while the lines are
    counted: one would run the finalizers of whatever the suite left behind, and their lines
    are not the enroll's.

    What the count cannot see is a pass made inside C over values with no Python `__eq__`:
    the children's ids kept in a list, a `tuple` or `set` of the children built for each
    child. The test below measures those."""
    import gc
    import sys

    # On `Group` for this test alone, and not on a subclass: a node class made here would
    # outlive the test among `Node`'s subclasses, which other tests enumerate.
    monkeypatch.setattr(Group, "__eq__", lambda a, b: a is b, raising=False)

    def lines(k: int) -> int:
        s = scene()
        kids = [Group() for _ in range(k)]
        ran = 0

        def line(frame, event, arg):
            nonlocal ran
            ran += event == "line"
            return line

        with s.compiling():
            s.enroll(*kids)
            parent = Group(*kids)
            before, collecting = sys.gettrace(), gc.isenabled()
            gc.disable()
            sys.settrace(lambda frame, event, arg: line)  # each frame entered from here on
            try:
                s.enroll(parent)
            finally:
                sys.settrace(before)
                if collecting:
                    gc.enable()
        return ran

    small, large = lines(200), lines(1600)
    # The count saw the walk over the children. A walk made wholly inside C would fail this
    # line and be no fault: it would then want another floor.
    assert small > 200, small
    assert large <= 8 * small, (small, large)


def test_enrolling_a_parent_after_many_enrolled_children_takes_linear_time() -> None:
    """The passes the count above cannot see, by the processor time of this thread, which a
    loaded machine stretches far less than it stretches the clock: the least of five enrolls
    of a parent at 400 held children and at 6,400. Sixteen times the children take about
    sixteen times the time (17 measured at K1); with the children's ids kept in a list, or
    a `tuple` of the children built for each child, about two hundred times. The bound is
    four times linear, so far from both that load decides neither.

    One class of quadratic walk passes both tests: a removal from the front of the saved
    children for each held child (`remove` in list order, `pop(0)`, `del [0]`). Its only
    work inside C is the `memmove` that closes the list up, about 30 times the time for
    sixteen times the children."""
    import gc
    import time

    def least(k: int) -> int:
        best = None
        for _ in range(5):
            s = scene()
            kids = [Group() for _ in range(k)]
            with s.compiling():
                s.enroll(*kids)
                parent = Group(*kids)
                collecting = gc.isenabled()
                gc.disable()
                try:
                    start = time.thread_time_ns()
                    s.enroll(parent)
                    took = time.thread_time_ns() - start
                finally:
                    if collecting:
                        gc.enable()
            best = took if best is None else min(best, took)
        return best

    small, large = least(400), least(6400)
    assert small > 0, small  # the clock resolved the smaller enroll
    assert large <= 4 * 16 * small, (small, large)
