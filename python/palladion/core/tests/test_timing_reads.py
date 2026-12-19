"""The core's two reads of a scene's timing (`Scene.intervals`, `Scene.timing_wire`): the
intervals in wire order, and a wire of the timing alone whose table is the one `to_wire`
writes (one account, not two)."""

from __future__ import annotations

from fractions import Fraction

import pytest

from palladion.core import Group, Scene
from palladion.core import scene as core_scene
from palladion.ir import container
from palladion.ir import schema_fb as fb


def timing_record(wire: bytes) -> tuple:
    """Every field of a wire's timing table, its cues and its frame rate, as plain values:
    what the solve reads, compared field by field (two buffers share strings and tables
    differently, so their offsets differ where their contents do not)."""
    pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
    comp, rate = pkg.Composition(), pkg.FrameRate()
    t = comp.Timing()

    def prov(x):
        p = x.Provenance()
        return None if p is None else (p.File(), p.Line())

    ivs = tuple((x.Min(), x.Preferred(), x.Max(), x.Weight(), x.Group(), tuple(x.ChildrenAsNumpy().tolist())
                 if x.ChildrenLength() else (), x.Node(), x.Label(), prov(x))
                for x in (t.Intervals(i) for i in range(t.IntervalsLength())))
    cons = tuple(((c.A().Kind(), c.A().Index()), (c.B().Kind(), c.B().Index()), c.Lo(), c.Hi(), c.Label(), prov(c))
                 for c in (t.Constraints(i) for i in range(t.ConstraintsLength())))
    cues = tuple((c.Name(), c.Time()) for c in (comp.Cues(i) for i in range(comp.CuesLength())))
    return (rate.Num(), rate.Den()), t.Root(), ivs, cons, cues


def _timed_scene(fps=30) -> tuple[Scene, list]:
    """A scene with nodes, clips, nested groups, a weight, a pin to a cue, a bounded
    constraint and a narration: everything `to_wire` writes beside the timing as well."""
    s = Scene(fps=fps)
    a = s.beat(1, label="a", site=("author.py", 3))
    b = s.beat(0.5, min=0.25, max=2, weight=3.0, label="b", site=("author.py", 4))
    c = s.beat(0, label="c", site=("author.py", 5))
    inner = s.par(b, c, label="inner", site=("author.py", 6))
    s.timeline = s.seq(a, inner, label="root", site=("author.py", 7))
    cue = s.cue("drop", 0.75, site=("author.py", 8))
    s.constrain(a.end, cue, lo=0, label="pin", site=("author.py", 9))
    s.constrain(b.start, c.start, lo=-0.1, hi=0.2, site=("author.py", 10))
    n = s.narration("ab" * 32, size=8, duration_flicks=23520000, site=("author.py", 11))
    g = Group(key="g")
    s.add(g)
    g.tween("opacity", to=0.5, during=a, site=("author.py", 12))
    return s, [a, b, c, inner, s.timeline, n]


@pytest.mark.parametrize("fps", [30, Fraction(30000, 1001)])
def test_the_timing_wire_writes_the_table_to_wire_writes(fps) -> None:
    s, _ = _timed_scene(fps)
    assert timing_record(s.timing_wire()) == timing_record(s.to_wire())


def test_the_timing_wire_carries_no_node_and_leaves_the_scene_as_it_was() -> None:
    s, _ = _timed_scene()
    before, live = s.to_wire(), len(core_scene.scenes())
    pkg = fb.ScenePackage.GetRootAs(container.read(s.timing_wire()).ir, 0)
    assert pkg.Composition().NodesLength() == 1 and pkg.Composition().TracksLength() == 0  # the root alone
    assert s.to_wire() == before and len(core_scene.scenes()) == live


def test_the_timing_wire_is_readable_where_the_whole_wire_is_not() -> None:
    """A node that reads one not yet in the scene (attached last, as a compile attaches
    what its nodes read): the whole wire refuses, the timing wire answers, and its table is
    the one the whole wire writes once the read node is in."""
    s, _ = _timed_scene()
    later, done = Group(key="later"), _timed_scene()[0]
    s.root.children[0].opacity = later.read("opacity")
    done.root.children[0].opacity = later.read("opacity")
    done.add(later)
    with pytest.raises(ValueError, match="which is on another scene"):
        s.to_wire()
    assert timing_record(s.timing_wire()) == timing_record(done.to_wire())


def test_intervals_are_the_wire_order_and_a_snapshot() -> None:
    s, made = _timed_scene()
    got = s.intervals()
    assert got == tuple(made)  # in the order made: a, b, c, inner, root, the narration
    assert [iv.label.encode() for iv in got] == [x[7] for x in timing_record(s.to_wire())[2]]
    s.beat(1)
    assert len(s.intervals()) == len(got) + 1 and s.intervals()[:len(got)] == got


def test_constraints_are_the_wire_order_and_a_snapshot() -> None:
    s, (a, b, c, *_) = _timed_scene()
    got = s.constraints()
    assert [k.label for k in got] == ["pin", ""]  # in the order made
    wire = timing_record(s.to_wire())[3]
    assert [(k.label.encode(), k.lo, k.hi) for k in got] == [(x[4] or b"", x[2], x[3]) for x in wire]
    s.constrain(a.start, c.end, lo=0)
    assert len(s.constraints()) == len(got) + 1 and s.constraints()[:len(got)] == got


def test_the_timing_wire_refuses_an_interval_that_names_a_node() -> None:
    """The timing wire has no nodes, so an interval's node would be written as none there and
    its table would not be `to_wire`'s: it refuses, naming the interval; `to_wire` is as before."""
    s, (a, *_) = _timed_scene()
    before = s.to_wire()
    a.node = s.root.children[0]
    with pytest.raises(RuntimeError) as e:
        s.timing_wire()
    assert str(e.value) == ("timing_wire: the interval a at author.py:3 names a node, which the timing wire cannot "
                            "carry (it has no nodes): its table would differ from to_wire's")
    was, now = timing_record(before), timing_record(s.to_wire())
    assert was[2][0][6] == -1 and now[2][0][6] >= 0  # to_wire writes the node's index there
    assert now[2][0][:6] + now[2][0][7:] == was[2][0][:6] + was[2][0][7:] and now[2][1:] == was[2][1:] \
        and now[3:] == was[3:] and now[:2] == was[:2]  # and nothing else of its table changes
