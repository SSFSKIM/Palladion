"""The cache of a number line's placed ends against no cache (C3 V7; `number_line.py`).

One seeded sequence of edits and reads runs twice, the cache on and then off, and every
read must give the same result to the bit: arrays by type, dtype, shape and bytes,
expressions by structure, refusals by type and message. The operations are what can move
an axis or change what its reads rest on: base edits of the axes, of an axis, of a rigid
owner holding them and of a collection holding them (shift, scale, stretch, rotate,
move_to, next_to); a direct write of a node's transform; membership (an axis out of its
axes and back, the axes into a rigid owner and out, a tip popped and put back, a
`MovingRegion` entering an axis's family and leaving it, the axes or an axis laid out by a
`Flex` and taken out); a copy; an expression-valued
shift; `.animate` and `.live`; and edits under `settling()`. A stale read here is a
silently misplaced plot."""

from __future__ import annotations

import gc
import random
import re
import weakref

import numpy as np
import pytest

from palladion.core import Group as CoreGroup
from palladion.expr import Expr
from palladion.geometry.arc import TipableVMobject
from palladion.layout import Flex
from palladion.mobject import Group, Owner, ValueTracker
from palladion.mobject.handle import settling
from palladion.plot import Axes, LogBase, NumberLine, NumberPlane, number_line
from palladion.plot.number_line import HITS, ends_cache
from palladion.timeline import Scene

SEEDS = (1, 2, 3, 4)
STEPS = 300
DIRS = [np.array(v, dtype=float) for v in ((1, 0, 0), (0, 1, 0), (-1, 0, 0), (0, -1, 0), (1, 1, 0))]


class _Canon:
    """Results in a form two runs compare exactly: an object that differs between the
    runs by identity alone (a tracker an expression reads) by its order of first sight."""

    def __init__(self) -> None:
        self.seen: dict[int, int] = {}
        self.exprs: dict[int, tuple] = {}
        self.keep: list = []

    def obj(self, o) -> int:
        if id(o) not in self.seen:
            self.seen[id(o)] = len(self.seen)
            self.keep.append(o)
        return self.seen[id(o)]

    def __call__(self, v):
        if isinstance(v, Expr):  # a graph: each node once, then by its number (shared nodes stay shared)
            got = self.exprs.get(id(v))
            if got is None:
                body = ("expr", int(v.op), repr(v.value) if v.op == 0 else None, getattr(v, "index", None),
                        None if getattr(v, "owner", None) is None else self.obj(v.owner),
                        tuple(self(a) for a in v.args))
                got = self.exprs[id(v)] = ("node", len(self.exprs))
                self.keep.append(v)
                return (got, body)
            return got
        if isinstance(v, np.ndarray):
            if v.dtype == object:
                return (type(v).__name__, v.shape, tuple(self(x) for x in v.reshape(-1)))
            return (type(v).__name__, v.dtype.str, v.shape, v.tobytes())
        if isinstance(v, (list, tuple)):
            return (type(v).__name__, tuple(self(x) for x in v))
        if isinstance(v, float):
            return ("float", v.hex())
        return (type(v).__name__, repr(v))


def _scene(rng: random.Random, log: list) -> None:
    canon = _Canon()
    trackers = [ValueTracker(0.5), ValueTracker(-1.0)]
    pool = [Axes(x_range=(-3, 5, 1), y_range=(-2, 4, 1), x_length=6, y_length=4)]
    owners: list = []
    moved: list = []  # axes an expression moved: read, and shifted by numbers (their reads grow with each edit)

    def read(what: str, f) -> None:
        try:
            log.append((what, canon(f())))
        except Exception as e:  # noqa: BLE001 - a refusal is a result too
            log.append((what, "raised", type(e).__name__, re.sub(r"0x[0-9a-f]+", "0x", str(e))))

    def edit(what: str, f) -> None:
        try:
            f()
            log.append((what, "ok"))
        except Exception as e:  # noqa: BLE001
            log.append((what, "raised", type(e).__name__, re.sub(r"0x[0-9a-f]+", "0x", str(e))))

    def ax() -> Axes:
        return rng.choice(pool)

    def any_ax() -> Axes:
        return rng.choice(pool + moved)

    def target(a: Axes):
        """What a base edit moves: the axes, one axis, or what holds the axes."""
        k = rng.randrange(4)
        if k == 0:
            return a
        if k == 1:
            return rng.choice((a.x_axis, a.y_axis))
        if k == 2:
            return Group(a)  # a collection: the edit passes to its members
        holders = [o for o in owners if any(m is a for m in o.submobjects)]
        return holders[0] if holders else a

    def base_edit() -> None:
        a, d = ax(), rng.choice(DIRS)
        t = target(a)
        k = rng.randrange(7)
        if k == 0:
            edit("shift", lambda: t.shift(d * rng.uniform(-1, 1)))
        elif k == 1:
            edit("scale", lambda: t.scale(rng.choice((0.5, 0.8, 1.25, 2.0))))
        elif k == 2:
            edit("stretch", lambda: t.stretch(rng.choice((0.5, 1.5, -1.0)), rng.randrange(2)))
        elif k == 3:
            edit("rotate", lambda: t.rotate(rng.uniform(-1, 1), about_point=rng.choice((None, d))))
        elif k == 4:
            edit("move_to", lambda: t.move_to(d * rng.uniform(-2, 2)))
        elif k == 5:
            edit("next_to", lambda: t.next_to(rng.choice(pool).x_axis, d))
        else:
            node = rng.choice((a.x_axis, a.y_axis, a)).node
            edit("node", lambda: setattr(node, "translation", tuple(d * rng.uniform(-1, 1))))

    def membership(k: int | None = None) -> None:
        a = ax()
        k = rng.randrange(6) if k is None else k
        if k == 0:  # an axis out of its axes, read, and back
            axis = rng.choice((a.x_axis, a.y_axis))
            edit("remove axis", lambda: a.remove(axis))
            read("n2p out", lambda: axis.n2p(1))
            edit("add axis", lambda: a.add(axis))
        elif k == 1:  # the axes into a rigid owner, or out of one
            holders = [o for o in owners if any(m is a for m in o.submobjects)]
            if holders:
                edit("leave owner", lambda: holders[0].remove(a))
            else:
                def enter() -> None:
                    o = Owner(CoreGroup(type_name="Rigid"))
                    o.add(a)
                    owners.append(o)
                edit("enter owner", enter)
        elif k == 2:  # a tip popped and put back
            axis = rng.choice((a.x_axis, a.y_axis))
            if axis.has_tip():
                edit("pop tip", axis.pop_tips)
            else:
                edit("add tip", axis.add_tip)
        elif k == 3:  # a moving region into an axis's family, read, and out
            axis = rng.choice((a.x_axis, a.y_axis))
            try:
                g = a.plot(lambda x: 0.5 * x + 1)
                region = a.get_area(g, x_range=(0, trackers[0].get_value() + 1.0))
            except Exception as e:  # noqa: BLE001
                log.append(("region", "raised", type(e).__name__))
                return
            # into the line, or deeper (its ticks), where the line's own members do not change
            holder = rng.choice((axis, axis.ticks)) if hasattr(axis, "ticks") else axis
            edit("region in", lambda: holder.add(region))
            read("start with region", axis.get_start)
            read("end with region", axis.get_end)
            read("c2p with region", lambda: a.c2p(1, 1))
            edit("region out", lambda: holder.remove(region))
            read("start without region", axis.get_start)
        elif k == 4 and (rng.random() < 0.5 or not any(e[0] == "into layout" for e in log)):
            # the axes (or one axis) laid out by a container, and taken out
            held = rng.choice((a, a.x_axis))
            read("before layout", lambda: (held.get_start() if held is not a else a.c2p(1, 1)))
            flex = []
            edit("into layout", lambda: flex.append(Flex(held)))
            read("in layout", lambda: a.c2p(1, 1))
            read("in layout ends", a.x_axis.get_end)
            if flex:
                edit("out of layout", lambda: flex[0].remove(held))
                if held is not a:
                    edit("axis back", lambda: a.add(held))
        elif k == 5 and len(pool) < 4:
            edit("copy", lambda: pool.append(a.copy()))
        else:
            edit("new", lambda: pool.append(Axes(x_range=(0, rng.randrange(2, 6), 1), y_range=(-1, 3, 1))))

    def reads() -> None:
        a = any_ax()
        x, y = rng.uniform(-3, 5), rng.uniform(-2, 4)
        k = rng.randrange(8)
        if k == 0:
            read("c2p", lambda: a.c2p(x, y))
        elif k == 1:
            read("c2p many", lambda: a.c2p([x, 0.0, 1.0], [y, 1.0, -1.0]))
        elif k == 2:
            read("p2c", lambda: a.p2c((x, y, 0.0)))
        elif k == 3:
            read("n2p", lambda: rng.choice((a.x_axis, a.y_axis)).n2p(x))
        elif k == 4:
            read("p2n", lambda: a.x_axis.p2n((x, y, 0.0)))
        elif k == 5:
            axis = rng.choice((a.x_axis, a.y_axis))
            read("ends", lambda: (axis.get_start(), axis.get_end(), axis.get_start_and_end()))
        elif k == 6:
            read("c2p expr", lambda: a.c2p(trackers[1].get_value(), y))
        else:
            read("origin", a.get_origin)

    def other(k: int | None = None) -> None:
        a = ax()
        k = rng.randrange(4) if k is None else k
        if k == 0:  # an expression-valued placement: a copy (or one axis of it) shifted by a tracker
            if moved and rng.random() < 0.6:
                m = rng.choice(moved)
                edit("shift moved", lambda: rng.choice((m, m.x_axis)).shift(rng.choice(DIRS) * 0.5))
            else:
                def expr_shift() -> None:
                    c = a.copy()
                    rng.choice((c, c.y_axis)).shift(trackers[0].get_value() * rng.choice(DIRS))
                    moved[:] = [c]
                edit("expr shift", expr_shift)
        elif k == 1:
            edit("animate", lambda: a.animate.shift(rng.choice(DIRS)).scale(1.1))
            read("animate c2p", lambda: a.animate.c2p(1, 1))
            read("animate ends", lambda: a.animate.x_axis.get_start())
        elif k == 2:
            read("live c2p", lambda: a.live.c2p(1, 1))
            read("live ends", lambda: a.live.y_axis.get_end())
        else:
            with settling():
                base_edit()

    for k in range(6):  # each membership change and each other operation at least once, read after
        membership(k)
        reads()
    for k in range(4):
        other(k)
        reads()
    for _ in range(STEPS):
        r = rng.random()
        if r < 0.45:
            reads()
        elif r < 0.75:
            base_edit()
        elif r < 0.9:
            membership()
        else:
            other()


def _counting(read, counts: list):
    """`read` (an uncached end read) counting its calls in `counts[0]`. The wrapper's code is
    compiled under the library's own file name, so the frame walk that names the author's
    method in a refusal (`handle._authored_method`, `expr._internal`) passes over it as it
    passes over the library: a wrapper in this file would change the method named."""
    ns = {"read": read, "counts": counts}
    exec(compile("def counted(self):\n    counts[0] += 1\n    return read(self)\n", number_line.__file__, "exec"),
         ns)
    return ns["counted"]


@pytest.mark.parametrize("seed", SEEDS)
def test_cached_ends_are_the_uncached_ones(seed, monkeypatch) -> None:
    counts = [0]
    for name in ("get_start", "get_end"):  # the reads `NumberLine._end` makes when it does not serve
        monkeypatch.setattr(TipableVMobject, name, _counting(getattr(TipableVMobject, name), counts))
    runs = {}
    for on in (True, False):
        log: list = []
        hits, counts[0] = HITS[0], 0
        with ends_cache(on):
            _scene(random.Random(seed), log)
        runs[on] = (log, HITS[0] - hits, counts[0])
    (cached, hits, cached_reads), (plain, plain_hits, plain_reads) = runs[True], runs[False]
    assert len(cached) == len(plain)
    for i, (a, b) in enumerate(zip(cached, plain, strict=True)):
        assert a == b, f"step {i}: cached {a!r:.300} != uncached {b!r:.300}"
    # The cache served, only when on, and in place of most of the uncached reads.
    assert plain_hits == 0, plain_hits
    assert hits > 0 and cached_reads < plain_reads / 2, (hits, cached_reads, plain_reads)
    kinds = {e[0] for e in plain}
    assert {"region in", "start with region", "copy", "enter owner", "remove axis", "node", "into layout",
            "expr shift"} <= kinds, kinds


def _ends_after_reuse(on: bool) -> list:
    """Ends read, then what the key names let go and collected, and new objects made in
    their place (which may take their ids), then the ends read again."""
    out = []
    with ends_cache(on):
        a = Axes(x_range=(-3, 5, 1), y_range=(-2, 4, 1), x_length=6, y_length=4)
        line = a.x_axis
        for _ in range(20):
            out.append(line.get_start_and_end())
            line.pop_tips()  # the tip goes, and with it its node
            gc.collect()
            line.add_tip()  # a new tip and node, made where the old may have been
            out.append(line.get_start_and_end())
            o = Owner(CoreGroup(type_name="Rigid"))
            o.add(a)
            o.shift((0.25, 0.0, 0.0))
            out.append(line.get_start_and_end())
            o.remove(a)
            del o
            gc.collect()  # the owner and its node go
            out.append(line.get_start_and_end())
            for _ in range(3):  # the node's authored values replaced, the old ones collected
                line.node.translation = (0.1, 0.0, 0.0)
                gc.collect()
                out.append(line.get_start_and_end())
                line.shift((-0.1, 0.0, 0.0))
    return [np.asarray(p).tobytes() for pair in out for p in pair]


def test_a_collected_object_whose_id_is_reused_is_a_miss() -> None:
    assert _ends_after_reuse(True) == _ends_after_reuse(False)


def _outcome(f):
    try:
        return np.asarray(f()).tobytes()
    except Exception as e:  # noqa: BLE001
        return (type(e).__name__, str(e))


class _Emptied(NumberLine):
    """A line whose override says when it has points."""

    empty = False

    def has_points(self) -> bool:
        return not self.empty and super().has_points()


class _ChildTip(NumberLine):
    """A line whose tip is a property over a member."""

    @property
    def tip(self):
        return self.__dict__.get("_held_tip")

    @tip.setter
    def tip(self, value) -> None:
        self.__dict__["_held_tip"] = value


def _overrides(on: bool) -> list:
    out = []
    with ends_cache(on):
        line = _Emptied(x_range=(0, 4, 1))
        out.append(_outcome(line.get_end))
        line.empty = True
        out.append(_outcome(line.get_end))
        line = _ChildTip(x_range=(0, 4, 1), include_tip=True)
        out.append(_outcome(line.get_end))
        line.tip.shift((1.0, 0.0, 0.0))
        out.append(_outcome(line.get_end))
    return out


def test_a_subclass_that_reads_its_own_way_is_read_afresh() -> None:
    assert _overrides(True) == _overrides(False)


def test_an_expression_in_the_state_is_not_kept() -> None:
    """A tip's authored translation reading another node, kept in an entry, would keep the
    axes alive after the author dropped them."""
    a = Axes()
    a.x_axis.tip.node.translation = (a.y_axis.live.get_center()[0], 0.0, 0.0)
    a.x_axis.get_start()
    a.x_axis.tip.node.translation = (0.0, 0.0, 0.0)
    gone = weakref.ref(a)
    del a
    gc.collect()
    assert gone() is None


def _moved_by_the_core(on: bool) -> list:
    """The axes' node moved under a rigid owner's node by the core links alone (as a morph
    detaches a node: `morph.morphing`), no member changing: the chain above is read from
    the state, never from the count of membership changes."""
    out = []
    with ends_cache(on):
        a = Axes(x_range=(-3, 5, 1), y_range=(-2, 4, 1), x_length=6, y_length=4)
        o = Owner(CoreGroup(type_name="Rigid"))
        o.shift((0.5, 0.25, 0.0))
        out.append(_outcome(a.x_axis.get_end))
        o.node.children.append(a.node)
        a.node.parent = o.node
        out.append(_outcome(a.x_axis.get_end))
        o.node.children.remove(a.node)
        a.node.parent = None
        out.append(_outcome(a.x_axis.get_end))
    return out


def test_a_node_moved_by_the_core_is_read_afresh() -> None:
    assert _moved_by_the_core(True) == _moved_by_the_core(False)


class _Shifted(NumberLine):
    def number_to_point(self, number):
        return super().number_to_point(number) + 1.0


class _Later(NumberLine):
    def get_end(self):
        return super().get_end() * 2.0


COORDS = [(1, 2), (1.5, -0.0), ([1, 2, 3], [4, 5, 6]), ([[1, 2, 3], [4, 5, 6]],), ([[1, 2]],), (np.array([[1, 2], [3, 4], [5, 6]]),),
          (np.arange(12.0).reshape(1, 2, 6),), (1, 2, 3), ([1, 2], [3, 4], [5, 6]), ([], []), (1,)]


def _points(on: bool, make) -> list:
    out = []
    with ends_cache(on):
        ax, tracker = make(), ValueTracker(1.0)
        for change in (lambda: None, lambda: ax.shift((1.0, -0.0, 0.0)), lambda: ax.x_axis.rotate(0.3), lambda: ax.scale(0.5),
                       lambda: setattr(ax.y_axis.node, "translation", (tracker.get_value(), 0.0, 0.0)), lambda: ax.shift((1, 0, 0))):
            change()
            for _ in range(2):  # the first asks for the ends, the second has them
                out += [_outcome(lambda c=c: [repr(v) for v in np.asarray(ax.c2p(*c)).reshape(-1)]) for c in COORDS]
                out.append(_outcome(lambda: np.asarray(ax.c2p(1, 2)).dtype.str))
    return out


def _with(kind):
    def make():
        ax = Axes(x_range=(-3, 5, 1), y_range=(-2, 4, 1))
        for axis in (ax.x_axis, ax.y_axis):
            axis.__class__ = kind
        return ax
    return make


@pytest.mark.parametrize("make", [
    Axes, NumberPlane, lambda: Axes(x_range=(0, 3), y_axis_config={"scaling": LogBase()}, y_range=(0, 3)),
    _with(_Shifted), _with(_Later)], ids=["axes", "a plane", "a logarithm", "its own points", "its own end"])
def test_a_point_from_one_look_at_each_axis_is_the_point(make) -> None:
    got = _points(True, make)
    assert got == _points(False, make) and sum(isinstance(g, bytes) for g in got) > len(got) / 2


def test_each_axis_is_looked_at_once_for_a_point(monkeypatch) -> None:
    ax, looks, state = Axes(), [], number_line._placement_state
    ax.c2p(1, 1)
    monkeypatch.setattr(number_line, "_placement_state", lambda line: looks.append(line) or state(line))
    ax.c2p(1, 1)
    assert len(looks) == 2


def test_in_the_play_form_a_point_is_where_the_plays_left_it() -> None:
    ax, scene = Axes(), Scene()
    was = ax.c2p(1, 1)
    assert ax.x_axis._ends_of_numbers() is not None
    try:
        scene.play(ax.animate.shift((1.0, 2.0, 0.0)))
        assert ax.x_axis._ends_of_numbers() is None and np.allclose(ax.c2p(1, 1), was + (1, 2, 0))
    finally:
        number_line.HOOK[0] = None
