"""The updater emitter at the compile (C3 AD7, AD13; V5 head 1, the default frame clock):
a handle's updaters become step clips, one step a frame, in Manim's update order; under an
animation on their object they step through it where its copies are live and are split
around it where they are frozen; three refusals under live copies, each with its remedy
applied as worded and building.

Two kinds of test: the clips the emitter writes (`Node.step`, recorded), and the built
package evaluated frame by frame (`golden.Evaluated`, which needs `pld-ir`). Which items
suspend an object, and where it is on Manim's scene lists, are V3's reads
(`Compiler.suspenders`, `suspension_spans`, `live`, `on_lists`), which the seams call. The
pictures a built scene is held to within a play are V10's suspension golden's
(`tests/parity/goldens/suspension.json`)."""

from __future__ import annotations

import contextvars
import csv
import functools
import gc
import inspect
import itertools
import math
import os
import queue
import random
import re
import struct
import sys
import threading
import types
import weakref
from collections import defaultdict, deque
from fractions import Fraction
from types import SimpleNamespace

import numpy as np
import pytest

from palladion import (Add, AddUpdater, ClearUpdaters, Dot, FadeIn, FadeOut, Indicate, RemoveUpdater,
                       ReplacementTransform, Square, ValueTracker, VGroup)
from palladion.animation import schedule, updaters
from palladion.animation.updaters import WAITING, UpdaterRefused
from palladion.core import nodes as N
from palladion.theme import constants as C
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.composition import AnimationGroup, LaggedStart, Succession

from . import golden
from .updater_seams import classing, emitting, entering, hooks, pending, suspending  # noqa: F401  (fixtures)

FPS = 10
DT = 1 / FPS


@pytest.fixture
def steps(monkeypatch):
    """Every `Node.step` the compile makes: (node, property, its interval, its Updater, fn)."""
    made = []
    real = N.Node.step

    def step(self, prop, fn, **kw):
        clip = real(self, prop, fn, **kw)
        made.append((self, prop, kw.get("during"), kw.get("updater"), fn))
        return clip

    monkeypatch.setattr(N.Node, "step", step)
    return made


def dot(key, at=(0.0, 0.0, 0.0)):
    d = Dot(at)
    d.node.key = key
    return d


def scene(*handles, timeline):
    s = Scene(fps=FPS)
    s.add(*handles)
    s.timeline = timeline
    return s


def mover(speed=4.0):
    def move(m, dt):
        m.shift(C.RIGHT * speed * dt)

    return move


def x(ev, key, frame):
    return ev.prop(key, "translation", frame)[0]


def on(steps_, node, prop="translation"):
    return [s for s in steps_ if s[0] is node and s[1] == prop]


def _clause(n: int, facts: str = "") -> str:
    """The admission's refusal by clause `n`, `facts` (a pattern) after its words."""
    return rf"^.* is not admitted: clause {n} \({re.escape(updaters.CLAUSES[n])}\) fails: {facts}"


def _refused(s, n: int, facts: str = ""):
    """Builds `s`, which the admission refuses by clause `n` (its facts matching `facts`)."""
    with pytest.raises(updaters.Inadmissible, match=_clause(n, facts)) as got:
        s.to_wire()
    assert got.value.clause == n
    return got.value


# -- outside any animation: one step a frame, in Manim's update order -------------------

def test_a_time_step_updater_steps_once_a_frame(emitting, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(mover())
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert x(ev, "d", k) == pytest.approx(0.4 * k, abs=1e-12)


def test_a_tracker_advanced_by_its_step_is_a_clock(emitting, pld_ir, tmp_path):
    t = ValueTracker(0.0)
    t.node.key = "t"
    t.add_updater(lambda m, dt: m.increment_value(dt))
    ev = golden.Evaluated(pld_ir, scene(t, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert ev.prop("t", "value", k)[0] == pytest.approx(DT * k, abs=1e-12)


def test_a_follower_of_another_updaters_object_is_refused_by_clause_4(emitting):
    """Clause 4, strict: a follower of an object another updater writes is refused, though
    the emitter would compose the two in one frame by the updaters' keys (V1's read rule,
    Manim's update order)."""
    d, sq = dot("d"), Square(0.5)
    sq.node.key = "sq"
    d.add_updater(mover())
    sq.add_updater(lambda m: m.move_to(d))
    _refused(scene(d, sq, timeline=Sequential(Wait(1))), 4, r"it reads Dot\['d'\]'s \w+, and an updater writes it\.$")


def test_two_updaters_of_one_handle_are_one_call_in_attach_order(emitting, steps, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(mover(4.0))
    d.add_updater(mover(1.0))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert len(on(steps, d.node)) == 1
    assert x(ev, "d", FPS) == pytest.approx(5.0, abs=1e-12)


def test_two_handles_writing_one_property_are_one_clip_of_their_steps(emitting, steps, pld_ir, tmp_path):
    """`lab` is in `a`'s family: `a`'s updater and `lab`'s own write its place, one clip of
    the two steps in update order (`a` before its members)."""
    a, lab = dot("a"), dot("lab")
    a.add(lab)
    a.add_updater(lambda m, dt: m.submobjects[0].shift(C.RIGHT * dt))
    lab.add_updater(lambda m, dt: m.shift(C.UP * dt))
    ev = golden.Evaluated(pld_ir, scene(a, timeline=Sequential(Wait(1))), tmp_path)
    (clip,) = on(steps, lab.node)
    assert len(clip[4]) == 2
    assert ev.prop("lab", "translation", FPS)[:2] == pytest.approx([1.0, 1.0], abs=1e-12)


def test_writers_of_one_property_not_one_after_the_other_are_refused(emitting):
    g, xx, lab = dot("g"), dot("x"), dot("lab")
    g.add(xx, lab)
    g.add_updater(lambda m, dt: m.submobjects[1].shift(C.RIGHT * dt))
    xx.add_updater(mover())
    lab.add_updater(lambda m, dt: m.shift(C.UP * dt))
    with pytest.raises(UpdaterRefused, match=r"^the updater at test_updater_emit\.py:\d+ \(on <Dot key='lab'>\) and "
                                             r"the updater at test_updater_emit\.py:\d+ \(on <Dot key='lab'>\) both "
                                             r"write Dot\['lab'\]'s translation in one frame, .* Write translation of "
                                             r"Dot\['lab'\] in one updater\.$"):
        scene(g, timeline=Sequential(Wait(1))).to_wire()
    g, xx, lab = dot("g"), dot("x"), dot("lab")
    g.add(xx, lab)
    g.add_updater(lambda m, dt: (m.submobjects[1].shift(C.RIGHT * dt), m.submobjects[1].shift(C.UP * dt)))
    xx.add_updater(mover())
    scene(g, timeline=Sequential(Wait(1))).to_wire()


class _Held:  # a library's object: what it holds is not rebound
    pass


_Held.__module__ = "numpy"


def test_a_handle_reached_through_a_librarys_object_is_refused_by_clause_1(emitting):
    """A library's object is passed through as it is: the write lands on the real handle,
    which no view records, and the build's every node is compared after the call."""
    d, e = dot("d"), dot("e")
    held = _Held()
    held.e = e
    d.add_updater(lambda m, dt: held.e.shift(C.RIGHT * dt))
    _refused(scene(d, e, timeline=Sequential(Wait(0.5))), 1, r"it changes Dot\['e'\] on the object itself")


def test_state_kept_in_python_is_refused_by_clause_3(emitting):
    d = dot("d")
    hist = []

    def step(m, dt):
        hist.append(dt)
        m.set_x(len(hist) * 0.4)

    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it changes hist from call to call, state kept in Python\.$")
    assert hist == []


class _Jitter:
    """A helper whose method is the updater, holding its generator."""

    def __init__(self, gen):
        self.gen = gen

    def step(self, m, dt):
        m.shift(C.RIGHT * self.gen.uniform(-1.0, 1.0) * dt)


def _draws():
    """(case, the updater, the generator it draws from, the name the refusal gives the
    draw): each form of a draw an updater can reach."""
    rng, seeded, r, rs = np.random.default_rng(), np.random.default_rng(7), random.Random(), np.random.RandomState()
    return [
        ("random", lambda m, dt: m.shift(C.RIGHT * random.uniform(-1.0, 1.0) * dt), random,
         "random.uniform"),
        ("numpy.random", lambda m, dt: m.shift(C.RIGHT * np.random.normal() * dt), np.random,
         "numpy.random.normal"),
        ("a Generator in a closure", lambda m, dt: m.shift(C.RIGHT * rng.normal() * dt), rng,
         "Generator.normal"),
        ("a seeded Generator", lambda m, dt: m.shift(C.RIGHT * seeded.normal() * dt), seeded,
         "Generator.normal"),
        ("a RandomState on the helper", _Jitter(rs).step, rs, "RandomState.uniform"),
        ("a random.Random", lambda m, dt: m.shift(C.RIGHT * r.gauss(0.0, 1.0) * dt), r, "Random.gauss"),
    ]


def _state(gen):
    if gen is random:
        return random.getstate()
    if gen is np.random:
        return repr(np.random.get_state())
    if isinstance(gen, np.random.Generator):
        return repr(gen.bit_generator.state)
    if isinstance(gen, np.random.RandomState):
        return repr(gen.get_state())
    return gen.getstate()


@pytest.mark.parametrize("case", range(6), ids=[c[0] for c in _draws()])
def test_a_random_draw_in_an_updater_is_refused_at_its_line_before_it_draws(emitting, case):
    """A draw advances its generator's state: clause 3, at its line, whatever the generator
    (the module functions of `random` and `numpy.random`, a `Generator`, `RandomState` or
    `Random` held in a closure, seeded too), before it draws. A method of an author's object
    holding one is refused by clause 1 first."""
    _, step, gen, name = _draws()[case]
    code = getattr(step, "__func__", step).__code__
    line = code.co_firstlineno + (code.co_name != "<lambda>")
    d = dot("d")
    d.add_updater(step)
    before = _state(gen)
    if isinstance(step, types.MethodType):
        _refused(scene(d, timeline=Sequential(Wait(0.5))), 1, r"it is a method bound to ")
    else:
        _refused(scene(d, timeline=Sequential(Wait(0.5))), 3,
                 rf"it draws a random value at test_updater_emit\.py:{line} \({re.escape(name)}\), from a generator "
                 r"whose state each draw advances; the trace stops here, before the draw\.$")
    assert _state(gen) == before


# -- an iterator the updater holds: refused by name at the capture, before it moves ---------


def _held_refusal(fn, label, what, line) -> str:
    return (rf"^{_upd(fn)}, attached to .* is not admitted: clause 3 \({re.escape(updaters.CLAUSES[3])}\) fails: it "
            rf"holds {re.escape(label)}, {re.escape(what)}, at test_updater_emit\.py:{line}, which a step would "
            r"advance; the trace stops here, before anything moves it\.$")


def _marked(fn) -> int:
    """The line of `fn`'s source marked `# <-`: where the refusal names what it holds."""
    lines, first = inspect.getsourcelines(fn)
    return first + next(i for i, s in enumerate(lines) if "# <-" in s)


def _ones():
    return (v for v in [1.0, 2.0, 3.0])


class _Holder:
    def __init__(self, src):
        self.src = src


class _Counter:
    """An author's iterator: its class defines `__next__`."""

    def __init__(self):
        self.i = 0

    def __iter__(self):
        return self

    def __next__(self):
        self.i += 1
        return float(self.i)

    def step(self, m, dt):  # <-
        m.set_x(next(self))


class _Queue(list):
    """A list that is its own iterator: walking it advances it."""

    def __iter__(self):
        return self

    def __next__(self):
        if not self:
            raise StopIteration
        return self.pop(0)


_HELD_GLOBAL = None


def _held_routes():
    """Each route by which the capture meets an iterator: `(d, tmp_path, files)` -> (the
    updater, the label and kind the refusal names, its line, the author's next value)."""

    def cell(d, tmp_path, files):
        gen = _ones()

        def step(m, dt):
            m.set_x(next(gen))  # <-

        return step, "gen", "a generator", _marked(step), lambda: next(gen)

    def loop(d, tmp_path, files):
        listed = iter([1.0, 2.0, 3.0])

        def step(m, dt):
            for v in listed:  # <-
                m.set_x(v)
                break

        return step, "listed", "a list_iterator", _marked(step), lambda: next(listed)

    def cycle(d, tmp_path, files):
        cycled = itertools.cycle([1.0, 2.0])

        def step(m, dt):
            m.set_x(next(cycled))  # <-

        return step, "cycled", "a cycle", _marked(step), lambda: next(cycled)

    def global_(d, tmp_path, files):
        global _HELD_GLOBAL
        _HELD_GLOBAL = itertools.count(1)

        def step(m, dt):
            m.set_x(float(next(_HELD_GLOBAL)))  # <-

        return step, "_HELD_GLOBAL", "a count", _marked(step), lambda: float(next(_HELD_GLOBAL))

    def default(d, tmp_path, files):
        gen = _ones()

        def step(m, dt, src=gen):  # <-
            m.set_x(next(src))

        return step, "src", "a generator", _marked(step), lambda: next(gen)

    def partial(d, tmp_path, files):
        gen = _ones()
        take = functools.partial(next, gen)

        def step(m, dt):
            m.set_x(take())  # <-

        return step, "take", "a generator", _marked(step), lambda: next(gen)

    def author_attribute(d, tmp_path, files):
        holder = _Holder(_ones())

        def step(m, dt):
            m.set_x(next(holder.src))  # <-

        return step, "holder.src", "a generator", _marked(step), lambda: next(holder.src)

    def namespace_attribute(d, tmp_path, files):
        ns = SimpleNamespace(src=_ones())

        def step(m, dt):
            m.set_x(next(ns.src))  # <-

        return step, "ns.src", "a generator", _marked(step), lambda: next(ns.src)

    def list_item(d, tmp_path, files):
        items = [_ones()]

        def step(m, dt):
            m.set_x(next(items[0]))  # <-

        return step, "items[0]", "a generator", _marked(step), lambda: next(items[0])

    def tuple_item(d, tmp_path, files):
        pair = (0.0, _ones())

        def step(m, dt):
            m.set_x(next(pair[1]))  # <-

        return step, "pair[1]", "a generator", _marked(step), lambda: next(pair[1])

    def dict_value(d, tmp_path, files):
        table = {"a": _ones()}

        def step(m, dt):
            m.set_x(next(table["a"]))  # <-

        return step, "table['a']", "a generator", _marked(step), lambda: next(table["a"])

    def author_iterator(d, tmp_path, files):
        c = _Counter()

        def step(m, dt):
            m.set_x(next(c))  # <-

        return step, "c", "a _Counter, whose class has __next__", _marked(step), lambda: next(c)

    def own_iterator_list(d, tmp_path, files):
        q = _Queue([1.0, 2.0])

        def step(m, dt):
            m.set_x(next(q))  # <-

        return step, "q", "a _Queue, whose class has __next__", _marked(step), lambda: next(q)

    def bound_self(d, tmp_path, files):
        c = _Counter()
        return c.step, "self", "a _Counter, whose class has __next__", _marked(_Counter.step), lambda: next(c)

    def method_wrapper(d, tmp_path, files):
        it = iter([1.0, 2.0])
        take = it.__next__

        def step(m, dt):
            m.set_x(take())  # <-

        return step, "take", "the __next__ method of a list_iterator", _marked(step), lambda: next(it)

    def generator_method(d, tmp_path, files):
        gen = _ones()
        send = gen.send

        def step(m, dt):
            m.set_x(send(None))  # <-

        return step, "send", "the send method of a generator", _marked(step), lambda: next(gen)

    def file(d, tmp_path, files):
        path = tmp_path / "xs.txt"
        path.write_text("1\n2\n3\n")
        f = open(path)  # noqa: SIM115  (closed by the test)
        files.append(f)

        def step(m, dt):
            m.set_x(float(f.readline()))  # <-

        return step, "f", "a TextIOWrapper", _marked(step), lambda: float(f.readline())

    def file_method(d, tmp_path, files):
        path = tmp_path / "xs.txt"
        path.write_text("1\n2\n3\n")
        f = open(path)  # noqa: SIM115  (closed by the test)
        files.append(f)
        read = f.readline

        def step(m, dt):
            m.set_x(float(read()))  # <-

        return step, "read", "the readline method of a TextIOWrapper", _marked(step), lambda: float(f.readline())

    def handle_attribute(d, tmp_path, files):
        d.xs = _ones()

        def step(m, dt):
            m.set_x(next(m.xs))  # <-

        return step, "xs", "a generator", _marked(step), lambda: next(d.xs)

    def handle_underscore(d, tmp_path, files):
        d._xs = _ones()

        def step(m, dt):
            m.set_x(next(m._xs))  # <-

        return step, "_xs", "a generator", _marked(step), lambda: next(d._xs)

    def handle_tuple(d, tmp_path, files):
        d.xs = (_ones(),)

        def step(m, dt):
            m.set_x(next(m.xs[0]))  # <-

        return step, "xs[0]", "a generator", _marked(step), lambda: next(d.xs[0])

    def handle_list_with_handle(d, tmp_path, files):
        d.parts = [dot("o"), _ones()]

        def step(m, dt):
            m.set_x(next(m.parts[1]))  # <-

        return step, "parts[1]", "a generator", _marked(step), lambda: next(d.parts[1])

    def handle_dict(d, tmp_path, files):
        d.table = {"a": _ones()}

        def step(m, dt):
            m.set_x(next(m.table["a"]))  # <-

        return step, "table['a']", "a generator", _marked(step), lambda: next(d.table["a"])

    def handle_dunder(d, tmp_path, files):
        d.__xs = _ones()  # set outside a class: not mangled, `__xs` itself

        def step(m, dt):
            m.set_x(next(m.__xs))  # <-

        return step, "__xs", "a generator", _marked(step), lambda: next(d.__xs)

    def fileless_iterator(d, tmp_path, files):
        """An author's class made where its module has no file (a notebook's cell, `python
        -c`, exec'd source): the author's by its `__next__`."""
        module = types.ModuleType("fileless")
        exec(compile("class Ticker:\n"
                     "    def __init__(self):\n"
                     "        self.i = 0\n"
                     "\n"
                     "    def __next__(self):\n"
                     "        self.i += 1\n"
                     "        return float(self.i)\n", "<notebook-cell>", "exec"), module.__dict__)
        assert not hasattr(module, "__file__")
        t = module.Ticker()

        def step(m, dt):
            m.set_x(next(t))  # <-

        return step, "t", "a Ticker, whose class has __next__", _marked(step), lambda: next(t)

    def delegated_on_handle(d, tmp_path, files):
        """A class whose `__next__` is assigned, not defined: a list iterator's bound one."""

        class Delegated:
            __next__ = iter([1.0, 2.0]).__next__

        d.tick = Delegated()

        def step(m, dt):
            m.set_x(next(m.tick))  # <-

        return step, "tick", "a Delegated, whose class has __next__", _marked(step), lambda: next(d.tick)

    def count_subclass(d, tmp_path, files):
        """An author's subclass of a builtin iterator, with no body: `__next__` inherited."""

        class Counting(itertools.count):
            pass

        c = Counting(1)

        def step(m, dt):
            m.set_x(float(next(c)))  # <-

        return step, "c", "a Counting, whose class has __next__", _marked(step), lambda: float(next(c))

    def csv_reader(d, tmp_path, files):
        rows = csv.reader(["1", "2"])

        def step(m, dt):
            m.set_x(float(next(rows)[0]))  # <-

        return step, "rows", "a reader", _marked(step), lambda: float(next(rows)[0])

    def csv_dict_reader(d, tmp_path, files):
        """Pure Python of the standard library's: refused by its module's name too."""
        rows = csv.DictReader(["x", "1", "2"])

        def step(m, dt):
            m.set_x(float(next(rows)["x"]))  # <-

        return step, "rows", "a DictReader", _marked(step), lambda: float(next(rows)["x"])

    def scandir(d, tmp_path, files):
        (tmp_path / "1").write_text("")  # one entry: a moved iterator has none left
        entries = os.scandir(tmp_path)
        files.append(entries)

        def step(m, dt):
            m.set_x(float(next(entries).name))  # <-

        return step, "entries", "a ScandirIterator", _marked(step), lambda: float(next(entries).name)

    def struct_iter_unpack(d, tmp_path, files):
        unpacked = struct.iter_unpack("<d", struct.pack("<2d", 1.0, 2.0))

        def step(m, dt):
            m.set_x(next(unpacked)[0])  # <-

        return step, "unpacked", "a unpack_iterator", _marked(step), lambda: next(unpacked)[0]

    def handle_own_iterator_list(d, tmp_path, files):
        """Refused before the handle's view is made, which would iterate it: at the
        updater's own line."""
        d.queue = _Queue([1.0, 2.0])

        def step(m, dt):  # <-
            m.set_x(next(m.queue))

        return step, "queue", "a _Queue, whose class has __next__", _marked(step), lambda: next(d.queue)

    return {name.rstrip("_"): f for name, f in locals().items()}


@pytest.mark.parametrize("route", list(_held_routes()))
def test_an_iterator_the_updater_holds_is_refused_by_name_at_the_capture_before_it_moves(emitting, route, tmp_path):
    """An iterator the updater holds is state a step advances: wherever the capture meets one
    it is refused by name (clause 3), before anything copies, walks or probes it, and the
    author's iterator does not move. A method of an author's object is refused by clause 1
    first, before the capture."""
    d, files = dot("d"), []
    try:
        step, label, what, line, following = _held_routes()[route](d, tmp_path, files)
        d.add_updater(step)
        if isinstance(step, types.MethodType):
            _refused(scene(d, timeline=Sequential(Wait(0.5))), 1, r"it is a method bound to ")
        else:
            with pytest.raises(UpdaterRefused, match=_held_refusal(step, label, what, line)):
                scene(d, timeline=Sequential(Wait(0.5))).to_wire()
        assert following() == 1.0  # the author's iterator did not move: its next value is still the first
    finally:
        for f in files:
            f.close()


def _next_dot(key, values):
    """A handle that is itself an author's iterator: its `__next__` takes from `values`."""

    class NextDot(Dot):
        def __next__(self):
            return next(values)

    d = NextDot((0.0, 0.0, 0.0))
    d.node.key = key
    return d


class _Follower:
    def __init__(self, other):
        self.other = other

    def step(self, m, dt):  # <-
        m.set_x(next(self.other))


@pytest.mark.parametrize("path", ["argument", "through_self", "through_live"])
def test_a_handle_that_is_an_iterator_is_refused_where_its_view_is_made(emitting, path):
    """A handle whose class has `__next__` is refused where its view is made (clause 3),
    before the view, which inherits the `__next__`, is stepped; reached through a method of
    an author's object, clause 1 refuses the method first. The author's object does not
    move."""
    values = iter([1.0, 2.0])
    if path == "argument":
        held = d = _next_dot("d", values)

        def step(m, dt):  # <-
            m.set_x(next(m))

        d.add_updater(step)
        with pytest.raises(UpdaterRefused, match=_held_refusal(step, repr(held), "a NextDot, whose class has __next__",
                                                               _marked(step))):
            scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    else:
        held, d = _next_dot("o", values), dot("d")
        d.add_updater(_Follower(held if path == "through_self" else held.live).step)
        _refused(scene(d, timeline=Sequential(Wait(0.5))), 1, r"it is a method bound to ")
    assert next(held) == 1.0


def test_the_updater_named_is_the_one_holding_the_iterator(emitting):
    """Two updaters on one handle, each read alone: the refusal names the second, which
    holds the iterator."""
    gen = _ones()

    def take(m):
        m.set_x(next(gen))  # <-

    d = dot("d")
    d.add_updater(mover())
    d.add_updater(take)
    with pytest.raises(UpdaterRefused, match=_held_refusal(take, "gen", "a generator", _marked(take))):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert next(gen) == 1.0


def test_a_list_iterated_afresh_each_call_and_a_handles_list_read_twice_still_trace(emitting, pld_ir, tmp_path):
    """No iterator is held: the trace reads a list iterated afresh at each call as Manim's same
    values each frame, and a second read of a handle's list attribute as the first's copy. The
    admission refuses the list itself (clause 3: the script can change it between frames)."""
    values = [0.5, 0.25]
    d = dot("d")
    d.xs = [0.5]

    def step(m, dt):
        total = 0.0
        for v in values:
            total += v
        if m.xs is m.xs:
            m.shift(C.RIGHT * (total + m.xs[0]) * dt)

    t = updaters.trace([step], d, dt=DT)
    (w,) = t.writes.values()
    assert w.step(N.StepState(N.Components((0.0, 0.0, 0.0)), DT, 0.0, 0.0))[0] == pytest.approx(0.125, abs=1e-12)
    assert d.xs == [0.5]
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it holds values, a list")


def test_a_write_only_file_the_updater_writes_to_is_refused_by_clause_3(emitting, tmp_path):
    """A file open only for writing consumes nothing when written to, so the trace does not
    stop there; the file is Python state all the same."""
    with open(tmp_path / "log.txt", "w") as f:
        def step(m, dt):
            f.write("step\n")
            m.shift(C.RIGHT * dt)

        d = dot("d")
        d.add_updater(step)
        _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it holds f, a TextIOWrapper")


def test_stderr_the_updater_prints_to_is_refused_by_clause_3(emitting):
    """The process's stderr, held by the updater, is Python state (`sys.__stderr__`: under
    pytest `sys.stderr` is a capture file opened for reading too)."""
    import sys

    err = sys.__stderr__

    def step(m, dt):
        print("", end="", file=err)
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it holds err, a TextIOWrapper")


def test_an_arrays_flat_iterator_is_refused_by_clause_3_and_does_not_move(emitting):
    """numpy's iterators are a library's, which the capture's check passes over; the flat
    iterator is Python state all the same, and does not move."""
    arr = np.array([[0.75, 2.0]])
    flat = arr.flat

    def step(m, dt):
        m.set_x(float(flat[0]))

    d = dot("d")
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it holds flat, a flatiter")
    assert next(flat) == 0.75


def _quiet_caller():
    """`call(f)`, `return f()`, compiled as a site of one of palladion's modules the watch
    may stop watching (`updaters._QUIET`): a fresh code object per test."""
    space: dict = {}
    exec(compile("def call(f):\n    return f()\n", updaters._QUIET[0] + "_a_test_site.py", "exec"), space)
    return space["call"]


def _refused_draw(step) -> None:
    d = dot("d")
    d.add_updater(step)
    with pytest.raises(UpdaterRefused, match=r" draws a random value at "):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def _builds(step) -> None:
    d = dot("d")
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_a_quiet_site_that_called_an_authors_function_still_sees_a_draw_there_later(emitting):
    """A site of palladion's that is passed a callable stays watched once it calls the
    author's function: a generator's method passed there later, in a later trace or in the
    same one, is refused; so is a draw inside the author's function."""
    rng, call = np.random.default_rng(1), _quiet_caller()
    _refused_draw(lambda m, dt: m.shift(C.RIGHT * call(rng.random) * dt))
    _builds(lambda m, dt: m.shift(C.RIGHT * call(lambda: 1.0) * dt))
    _refused_draw(lambda m, dt: m.shift(C.RIGHT * call(rng.random) * dt))
    call = _quiet_caller()
    _refused_draw(lambda m, dt: m.shift(C.RIGHT * (call(lambda: 1.0) + call(rng.random)) * dt))
    _refused_draw(lambda m, dt: m.shift(C.RIGHT * call(lambda: rng.random()) * dt))


def test_a_quiet_site_that_calls_what_it_was_passed_stays_watched(emitting):
    """A site of palladion's that calls a function it was passed (a parameter, or a closure
    over one) stays watched after calling one of palladion's own, so a generator's method
    passed there later is refused: a summation's term after a sine."""
    from palladion import expr as X

    rng = np.random.default_rng(2)
    _builds(lambda m, dt: m.set_x(X.summation(3, X.sin)))
    _refused_draw(lambda m, dt: m.set_x(X.summation(3, rng.normal)))
    plus_one = X.const(1.0).__add__  # a bound method of palladion's own object: the local the CALL reports
    _builds(lambda m, dt: m.set_x(X.summation(3, plus_one)))
    _refused_draw(lambda m, dt: m.set_x(X.summation(3, rng.normal)))


def test_an_updater_without_dt_that_draws_is_refused_by_clause_3(emitting):
    def jitter(m):
        m.set_x(random.uniform(-1.0, 1.0))

    d = dot("d")
    d.add_updater(jitter)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it draws a random value at ")


def test_making_a_generator_in_a_step_is_refused(emitting):
    """Making a generator in a step draws nothing yet, but a generator made or read in a step
    is one of the forms no frame can show (clause 3): refused at the call into `numpy.random`."""
    def step(m, dt):
        rng = np.random.default_rng(3)
        rng.spawn(1)
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it calls numpy\.random\.\w+ at test_updater_emit\.py:\d+: "
                                                         r"a draw or a read of the clock")


def test_with_no_monitoring_tool_id_free_the_build_fails_by_name(emitting):
    import sys

    mon, taken = sys.monitoring, []
    try:
        for i in range(6):
            if mon.get_tool(i) is None:
                mon.use_tool_id(i, "a test's tool")
                taken.append(i)
        d = dot("d")
        d.add_updater(mover())
        with pytest.raises(RuntimeError, match=r"^the updater move cannot be traced: the trace watches its calls for "
                                               r"random draws through sys\.monitoring, and all six of its tool ids "
                                               r"are held by other tools \(.*a test's tool.*\)\. Run the build "
                                               r"without the tool that holds them\.$"):
            scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    finally:
        for i in taken:
            mon.free_tool_id(i)


def test_on_an_interpreter_without_sys_monitoring_the_trace_is_refused_by_name(emitting, monkeypatch):
    import sys

    d = dot("d")
    d.add_updater(mover())
    monkeypatch.delattr(sys, "monitoring")
    with pytest.raises(RuntimeError, match=r"^tracing an updater needs Python 3\.12 or later \(sys\.monitoring\); "
                                           r"this is \d+\.\d+$"):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def _upd(fn) -> str:
    return re.escape(updaters._updater_name(fn))


def test_a_draw_inside_a_library_function_is_refused_at_the_authors_call(emitting):
    from palladion.theme.colors import random_bright_color

    def tint(m):
        m.set_color(random_bright_color())

    d, line = dot("d"), tint.__code__.co_firstlineno + 1
    d.add_updater(tint)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3,
             rf"it draws a random value at test_updater_emit\.py:{line} \(random\.choice\)")


def test_reading_a_generators_state_in_a_step_is_refused(emitting):
    """Reading a generator's state draws nothing, but a generator read in a step is one of the
    forms no frame can show (clause 3): refused at the call into the generator."""
    def step(m, dt):
        random.getstate()
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it calls random\.getstate at test_updater_emit\.py:\d+")


def test_attach_and_remove_during_the_scene_are_items_of_the_timeline(emitting, steps, pld_ir, tmp_path):
    d = dot("d")
    f = mover()
    s = scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, f), Wait(0.5), RemoveUpdater(d, f), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 1
    assert [x(ev, "d", k) for k in (0, 5)] == [0.0, 0.0]
    assert x(ev, "d", 10) == pytest.approx(2.0, abs=1e-12) and x(ev, "d", 15) == pytest.approx(2.0, abs=1e-12)


def test_an_items_point_skips_the_children_of_no_length_beside_it(emitting, steps, pld_ir, tmp_path):
    """An `AddUpdater` starts at the next child of positive length and a removal ends at
    the previous one, past an `Add` (of length 0) between them."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    f = mover()
    s = scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, f), Add(e), Wait(0.5), Add(e), ClearUpdaters(d),
                                     Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 1
    assert x(ev, "d", 5) == 0.0 and x(ev, "d", 15) == pytest.approx(2.0, abs=1e-12)


def test_a_removal_on_the_handle_undoes_only_an_attachment_on_the_handle(emitting, steps, pld_ir, tmp_path):
    """A call on the handle is an edit at the scene's start, wherever the script writes it:
    here after the timeline that attaches the same updater during the scene."""
    d = dot("d")
    f = mover()
    s = scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, f), Wait(0.5)))
    d.remove_updater(f)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert x(ev, "d", 5) == 0.0 and x(ev, "d", 10) == pytest.approx(2.0, abs=1e-12)


def test_a_method_bound_to_its_handle_is_refused_by_clause_1(emitting):
    """A write through a bound method's `self` is not told from one through its first
    parameter."""
    class Rover(Dot):
        def roll(self, m, dt):
            m.shift(C.RIGHT * 4 * dt)

    r = Rover()
    r.node.key = "r"
    s = scene(r, timeline=Sequential(Wait(0.5), AddUpdater(r, r.roll), Wait(0.5), RemoveUpdater(r, r.roll),
                                     Wait(0.5)))
    _refused(s, 1, r"it is a method bound to <Rover key='r'>")


def test_clear_updaters_during_the_scene_reaches_the_members(emitting, steps, pld_ir, tmp_path):
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.add_updater(mover())
    b.add_updater(mover())
    s = scene(VGroup(a, b), timeline=Sequential(Wait(0.5), ClearUpdaters(VGroup(a, b)), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert x(ev, "a", 10) == pytest.approx(2.0, abs=1e-12) and x(ev, "b", 10) == pytest.approx(2.0, abs=1e-12)


def test_suspend_and_resume_on_the_handle_are_at_the_scenes_start(emitting, steps):
    d, e = dot("d"), dot("e")
    d.add_updater(mover())
    d.suspend_updating()
    e.add_updater(mover())
    e.suspend_updating()
    e.resume_updating()
    scene(d, e, timeline=Sequential(Wait(0.5))).to_wire()
    assert on(steps, d.node) == [] and len(on(steps, e.node)) == 1


@pytest.mark.parametrize("recursive", [True, False])
def test_a_resume_on_the_handle_calls_in_manims_order(emitting, recursive):
    """Manim 0.20.1's `resume_updating(recursive=True)` resumes each member first (its own
    resume calls its family), then `update(dt=0, recursive)` calls the object's updaters and
    each member's family: a parent and a member calls member, parent, member. Without
    `recursive`, the object's updaters alone."""
    p, c = dot("p"), dot("c")
    p.add(c)
    calls = []
    p.add_updater(lambda m: calls.append("p"))
    c.add_updater(lambda m: calls.append("c"))
    p.suspend_updating(recursive=recursive)
    p.resume_updating(recursive=recursive)
    assert calls == (["c", "p", "c"] if recursive else ["p"])


def _resume_edit(caller: str, target: str) -> str:
    return (_clause(3) + rf"it calls (remove|clear)_updaters? on <Dot key='{target}'> at test_updater_emit\.py:\d+, "
            rf"while resume_updating at test_updater_emit\.py:\d+ calls the updaters of <Dot key='{caller}'>: Manim "
            r"honours that edit partway through the resume's calls")


def test_an_updater_editing_the_schedule_during_a_resume_is_refused(emitting):
    """Manim calls `once` on the member's own resume, and it takes itself off before the
    parent's update reaches the member again; this build reads the resume's calls whole before
    making them, so it would call `once` twice: refused at the resume's line, the edit named."""
    p, c = dot("p"), dot("c")
    p.add(c)

    def once(m):
        m.shift(C.RIGHT)
        m.remove_updater(once)

    c.add_updater(once)
    p.suspend_updating()
    with pytest.raises(updaters.Inadmissible, match=_resume_edit("p", "c")):
        p.resume_updating()


def test_an_edit_of_another_handle_during_a_resume_off_the_scene_is_refused_at_the_line(emitting):
    """The helper is never on the scene, so nothing the admission reads names it; the clear its
    updater makes at the resume is refused at the resume's line, where Manim clears `d`'s mover
    and this build would keep it."""
    d, helper = dot("d"), dot("helper")
    d.add_updater(mover())
    helper.add_updater(lambda m: d.clear_updaters())
    helper.suspend_updating()
    with pytest.raises(updaters.Inadmissible, match=_resume_edit("helper", "d")):
        helper.resume_updating()


def test_a_resume_whose_updaters_edit_nothing_builds(emitting, steps):
    d, helper = dot("d"), dot("helper")
    d.add_updater(mover())
    helper.add_updater(lambda m: m.set_x(d.get_x()))
    helper.suspend_updating()
    helper.resume_updating()
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert len(on(steps, d.node)) == 1


@pytest.mark.parametrize("where", ["Parallel", "Succession", "LaggedStart", "AnimationGroup", ".at"])
def test_an_item_off_the_roots_sequential_is_refused_and_the_remedy_builds(emitting, where):
    d = dot("d")
    item = AddUpdater(d, _placing())
    inner = {"Parallel": lambda: Parallel(Wait(0.5), item), "Succession": lambda: Succession(Wait(0.5), item),
             "AnimationGroup": lambda: AnimationGroup(Wait(0.5), item),
             "LaggedStart": lambda: LaggedStart(Wait(0.5), item), ".at": lambda: item.at(0.5)}[where]()
    with pytest.raises(UpdaterRefused, match=rf"^AddUpdater\(.*, move\) at .*(inside {where}|placed with \.at)"
                                             rf".*\. Put AddUpdater\(.*, move\) between two children of the "
                                             rf"scene's root Sequential\.$"):
        scene(d, timeline=Sequential(Wait(0.5), inner, Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, _placing()), Wait(0.5))).to_wire()


@pytest.mark.parametrize("anchor", ["at", "until"])
@pytest.mark.parametrize("kind", ["add", "remove", "clear"])
def test_an_anchored_updater_item_is_refused_and_the_remedy_builds(emitting, kind, anchor):
    """An anchor (`.at`, `.until`) on any updater item: the scene-list model passes the
    items as changing no list (`_no_play`), so an anchored one is refused, naming the
    anchor, and the item placed between two root children builds."""
    def items(d, f):
        attach = AddUpdater(d, f)
        made = {"add": lambda: attach, "remove": lambda: RemoveUpdater(d, f), "clear": lambda: ClearUpdaters(d)}
        return attach, made[kind]()

    d, f = dot("d"), mover()
    attach, item = items(d, f)
    text = re.escape(item._text())
    getattr(item, anchor)(0.5 if anchor == "at" else 1.0)
    tl = [Wait(0.5), item, Wait(0.5)] if kind == "add" else [attach, Wait(0.5), item, Wait(0.5)]
    with pytest.raises(UpdaterRefused, match=rf"^{text} at .* is placed with \.{anchor}\. Put {text} between two "
                                             rf"children of the scene's root Sequential\.$"):
        scene(d, timeline=Sequential(*tl)).to_wire()
    d, f = dot("d"), mover()
    attach, item = items(d, f)
    tl = [Wait(0.5), item, Wait(0.5)] if kind == "add" else [attach, Wait(0.5), item, Wait(0.5)]
    scene(d, timeline=Sequential(*tl)).to_wire()


def test_call_updater_during_the_scene_is_refused_at_the_items_line_and_the_remedy_builds(emitting, steps):
    d = dot("d")
    f = mover()
    with pytest.raises(UpdaterRefused, match=r"^AddUpdater\(.*, move, call_updater=True\) at "
                                             r"test_updater_emit\.py:\d+: Manim calls the updater move once when it "
                                             r"is attached, a zero step between two plays, which the default clock "
                                             r"does not make\. Write AddUpdater\(.*, move\) without "
                                             r"call_updater=True\.$"):
        scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, f, call_updater=True), Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, f), Wait(0.5))).to_wire()
    assert len(on(steps, d.node)) == 1


def test_a_first_write_shows_one_frame_after_the_attachment(emitting, pld_ir, tmp_path):
    """A named difference of the default clock: Manim draws an absolute follower's first
    write on its attachment's frame; here it shows at the next."""
    d = dot("d")
    d.add_updater(lambda m: m.set_x(3.0))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(0.5))), tmp_path)
    assert x(ev, "d", 0) == 0.0 and x(ev, "d", 1) == pytest.approx(3.0)


def test_a_value_set_by_call_updater_holds_through_a_frozen_play(suspending, pld_ir, tmp_path):
    """The call at the line wrote a number: while a group's play freezes the object and the
    tracker it read moves, the object stays where the call put it."""
    tr = ValueTracker(1.0)
    tr.node.key = "tr"
    d = dot("d")
    d.add_updater(lambda m: m.move_to(C.RIGHT * tr.get_value()), call_updater=True)
    play = Parallel(tr.animate(rate_func=lambda p: p).set_value(4.0), AnimationGroup(Indicate(d)))
    ev = golden.Evaluated(pld_ir, scene(tr, d, timeline=Sequential(play)), tmp_path)
    assert ev.prop("tr", "value", 5)[0] > 1.0
    centre = [(p.min() + p.max()) / 2 for p in (ev.points("d", k)[:, 0] for k in range(0, 11))]
    assert centre == pytest.approx([1.0] * 11, abs=1e-9)


def test_a_views_refusal_names_the_updaters_call(emitting):
    sq = Square(0.5)

    def tilt(m, dt):
        m.rotate(.5).stretch(1 + dt, 0)

    sq.add_updater(tilt)
    with pytest.raises(NotImplementedError) as e:
        scene(sq, timeline=Sequential(Wait(0.5))).to_wire()
    assert str(e.value).startswith("the updater tilt calls rotate at test_updater_emit.py:")
    assert ".animate" not in str(e.value)


def _turning(m, dt):
    m.apply_matrix([[1.02 * math.cos(.1), -1.02 * math.sin(.1)], [1.02 * math.sin(.1), 1.02 * math.cos(.1)]],
                   about_point=C.UP)


def _turning_said(m, dt):
    m.rotate(.1, about_point=C.UP).scale(1.02, about_point=C.UP)


def test_a_turn_and_a_size_given_as_a_matrix_step_as_rotate_and_scale(emitting, pld_ir, tmp_path):
    a, b = (Square(0.5).shift(C.RIGHT) for _ in range(2))
    a.node.key, b.node.key = "a", "b"
    a.add_updater(_turning)
    b.add_updater(_turning_said)
    ev = golden.Evaluated(pld_ir, scene(a, b, timeline=Sequential(Wait(0.5))), tmp_path)
    for frame in range(int(FPS / 2)):
        np.testing.assert_allclose(ev.points("a", frame), ev.points("b", frame), atol=1e-9)
    assert abs(ev.prop("a", "angle", 3)[0]) > .2


@pytest.mark.parametrize("matrix", [[[1, .1], [0, 1]], [[0, 1], [1, 0]]], ids=["a lean", "a mirror aslant"])
def test_a_matrix_no_node_holds_is_refused_by_name_in_an_updater(emitting, matrix):
    sq = Square(0.5)
    if matrix[0][0]:
        sq.add_updater(lambda m, dt: m.apply_matrix([[1, .1], [0, 1]]))
    else:
        sq.add_updater(lambda m, dt: m.apply_matrix([[0, 1], [1, 0]]))
    with pytest.raises(UpdaterRefused, match="leans or mirrors it aslant.*`rotate`.*`ApplyMatrix"):
        scene(sq, timeline=Sequential(Wait(0.5))).to_wire()


def test_an_object_never_on_the_scene_is_not_updated(emitting, steps):
    d, e = dot("d"), dot("e")
    d.add_updater(mover())
    scene(e, timeline=Sequential(Wait(1))).to_wire()
    assert steps == []


def test_a_number_kept_in_python_is_refused_by_clause_3(emitting):
    """A number kept in a dict, advanced each frame (AD13's case 2): state the trace would
    have to step as a value of its own."""
    d = dot("d")
    state = {"x": 0.0}

    def step(m, dt):
        state["x"] += 4.0 * dt
        m.set_x(state["x"])

    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it changes state from call to call")
    assert state == {"x": 0.0}


def _number_on_the_handle(d):
    d.t = 0.0

    def step(m, dt):
        m.t += 4.0 * dt
        m.set_x(m.t)

    return step


def _number_on_a_bound_self(d):
    class Ball(type(d)):
        def step(self, m, dt):
            self.t += 4.0 * dt
            m.set_x(self.t)

    d.__class__ = Ball
    d.t = 0.0
    return d.step


def _number_in_a_namespace(d):
    held = SimpleNamespace(x=0.0)
    d.held = held

    def step(m, dt):
        held.x += 4.0 * dt
        m.set_x(held.x)

    return step


def _number_in_a_defaultdict(d):
    held = defaultdict(float, x=0.0)
    d.held = held

    def step(m, dt):
        held["x"] += 4.0 * dt
        m.set_x(held["x"])

    return step


def _number_in_a_deque(d):
    held = deque([0.0], maxlen=4)
    d.held = held

    def step(m, dt):
        held[0] += 4.0 * dt
        m.set_x(held[0])

    return step


def _number_in_a_dict_on_the_handle(d):
    d.held = {"x": 0.0}

    def step(m, dt):
        m.held["x"] += 4.0 * dt
        m.set_x(m.held["x"])

    return step


KEPT = [_number_on_the_handle, _number_on_a_bound_self, _number_in_a_namespace, _number_in_a_defaultdict,
        _number_in_a_deque, _number_in_a_dict_on_the_handle]


def _kept(d):
    held = d.__dict__.get("held")
    return d.__dict__.get("t"), (dict(vars(held)) if isinstance(held, SimpleNamespace) else
                                 list(held) if isinstance(held, deque) else dict(held or {}))


@pytest.mark.parametrize("keep", KEPT, ids=lambda f: f.__name__[1:])
def test_a_number_kept_on_the_handle_or_a_librarys_object_is_refused_and_left_as_it_was(keep, emitting):
    """Clause 3 (a method bound to the handle, clause 1 first)."""
    d = dot("d")
    d.add_updater(keep(d))
    before = _kept(d)
    _refused(scene(d, timeline=Sequential(Wait(1))), 1 if keep is _number_on_a_bound_self else 3)
    assert _kept(d) == before


def test_a_list_on_the_handle_grown_is_refused_and_left_as_it_was(emitting):
    """The trace reads a container on a handle's attribute as its copy, as a cell's: a list
    grown there is state kept in Python (clause 3), and the handle's own is left as it was."""
    d = dot("d")
    d.history = []
    d.add_updater(lambda m, dt: (m.history.append(dt), m.set_x(len(m.history))))
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it changes history from call to call")
    assert d.history == []


def _array_on_the_handle(d):
    d.v = np.zeros(3)

    def step(m, dt):
        m.v += C.RIGHT * 4.0 * dt
        m.move_to(m.v)

    return step, lambda: d.v


def _array_on_a_bound_self(d):
    class Ball(type(d)):
        def step(self, m, dt):
            self.v += C.RIGHT * 4.0 * dt
            m.move_to(self.v)

    d.__class__ = Ball
    d.v = np.zeros(3)
    return d.step, lambda: d.v


def _array_on_an_objects_self(d):
    class Mover:
        def __init__(self):
            self.v = np.zeros(3)

        def step(self, m, dt):
            self.v += C.RIGHT * 4.0 * dt
            m.move_to(self.v)

    o = Mover()
    return o.step, lambda: o.v


def _array_in_a_closure_out(d):
    v, w = np.zeros(3), C.RIGHT * 0.4

    def step(m, dt):
        np.add(v, w, out=v)
        m.move_to(v)

    return step, lambda: v


ARRAYS = [_array_on_the_handle, _array_on_a_bound_self, _array_on_an_objects_self, _array_in_a_closure_out]


@pytest.mark.parametrize("keep", ARRAYS, ids=lambda f: f.__name__[1:])
def test_an_array_changed_in_place_is_refused_and_left_as_it_was(keep, emitting):
    d = dot("d")
    step, held = keep(d)
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 1 if isinstance(step, types.MethodType) else 3)
    assert np.array_equal(held(), np.zeros(3))


@pytest.mark.parametrize("keep", [_number_on_the_handle, _number_on_a_bound_self], ids=["handle", "bound self"])
def test_a_number_kept_on_the_object_under_a_copying_play_is_refused_first_by_the_admission(keep, suspending):
    """A number kept on the object is clause 3's, a method bound to it clause 1's, before the
    play that copies the object is read at all."""
    d = dot("d")
    s, _ = _fading(d, keep(d))
    _refused(s, 1 if keep is _number_on_a_bound_self else 3)


# -- on Manim's scene lists: where the model puts the object (V3's `on_lists`) ---------------

# Off and on again without a suspender: a fade that does not suspend its object's updaters
# (`suspend_mobject_updating=False`), so the floor (`_refuse_held_state`), which refuses a
# stateful write wherever anything suspends its carrier, leaves these scenes to the lists.
def _on(m):
    return FadeIn(m, suspend_mobject_updating=False)


def _off(m):
    return FadeOut(m, suspend_mobject_updating=False)


@pytest.fixture
def placed(monkeypatch):
    """`(start, end)` in seconds of every step clip the emit writes."""
    got = []
    real = updaters._span

    def span(compiler, clock, a, b, fn):
        got.append((clock.time(a), clock.time(b)))
        return real(compiler, clock, a, b, fn)

    monkeypatch.setattr(updaters, "_span", span)
    return got


def test_where_objects_are_on_the_lists_in_v3s_facts(emitting, monkeypatch):
    """The read's facts, which the double gives and V3's read must give alike: listed
    before the timeline, on at the root's begin in the first root child; off at a remover's
    end, a lagged group's end for a member, a replacement's end for its source, where its
    target comes on; a Succession's first member on at the Succession's begin, a later one
    at its own set-up."""
    got = {}
    real = updaters.plan

    def plan(compiler, handles):
        got.update({k: schedule.on_lists(compiler, h) for k, h in objs.items()})
        real(compiler, handles)

    monkeypatch.setattr(updaters, "plan", plan)
    a, b, c, d, e, f, sq = *(dot(k) for k in "abcdef"), Square(0.5)
    objs = dict(a=a, b=b, d=d, e=e, f=f, sq=sq)
    w, fo, fi = Wait(0.5), FadeOut(a), FadeIn(d)
    lg = LaggedStart(FadeOut(b), Indicate(c), lag_ratio=0.5)
    s1, s2 = Succession(Indicate(c), fi), Succession(FadeIn(f), Indicate(c))
    rt = ReplacementTransform(e, sq)
    root = Sequential(w, fo, lg, s1, s2, rt, Wait(0.5))
    scene(a, b, c, e, timeline=root).to_wire()
    E, S = schedule.Edge, schedule.Span
    start = E(w, root, "begin")
    assert got["a"].spans == (S(start, E(fo, fo, "end")),)
    assert got["b"].spans == (S(start, E(lg, lg, "end")),)
    assert got["d"].spans == (S(E(s1, fi, "setup"), None),)
    assert got["f"].spans == (S(E(s2, s2, "begin"), None),)
    assert got["e"].spans == (S(start, E(rt, rt, "end")),)
    assert got["sq"].spans == (S(E(rt, rt, "end"), None),)
    assert all(x.stop is None for x in got.values())


def _driving(d, e):
    """An updater on `d` that shifts `e` through a captured name and keeps a number."""
    state = {"x": 0.0}

    def drive(m, dt):
        state["x"] += 4.0 * dt
        e.set_x(state["x"])

    d.add_updater(drive)
    return state


def test_an_updater_set_up_at_the_start_steps_from_when_its_object_first_comes_on(suspending, placed):
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    d.add_updater(mover())
    scene(e, timeline=Sequential(Wait(0.5), Wait(0.5), _on(d), Wait(0.5))).to_wire()
    assert placed and set(placed) == {(1, Fraction(5, 2))}


def test_an_updater_set_up_at_the_start_on_an_object_faded_in_later(suspending, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(mover())
    ev = golden.Evaluated(pld_ir, scene(timeline=Sequential(Wait(0.5), Wait(0.5), _on(d), Wait(0.5))), tmp_path)
    assert [x(ev, "d", k) for k in (10, 15, 20)] == pytest.approx([0.0, 2.0, 4.0], abs=1e-9)


def test_an_add_updater_before_its_object_comes_on_starts_with_it(suspending, placed):
    d, f = dot("d"), mover()
    scene(timeline=Sequential(Wait(0.5), AddUpdater(d, f), Wait(0.5), _on(d), Wait(0.5))).to_wire()
    assert placed == [(1, Fraction(5, 2))]


def test_an_object_never_on_the_scene_writes_nothing_to_another(emitting, steps):
    d, e = dot("d"), dot("e")
    _driving(d, e)
    scene(e, timeline=Sequential(Wait(1))).to_wire()
    assert steps == []


def test_an_object_faded_out_for_good_stops_its_writes(suspending, placed, steps):
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    d.add_updater(mover())
    scene(d, e, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5))).to_wire()
    assert len(on(steps, d.node)) == 1
    assert set(placed) == {(0, Fraction(3, 2))}


def test_a_succession_taking_its_object_off_refuses_a_stateful_write(suspending):
    """A `Succession` suspends what it names whatever its members' flags (clause 5's walk:
    groups count whatever their flag), so a stateful updater whose object a member takes off
    without suspending it is refused there."""
    d = dot("d")
    d.add_updater(mover())
    _refused(scene(d, timeline=Sequential(Wait(0.5), Succession(_off(d), Wait(0.5)), Wait(0.5))), 5)


RETURN = (r"^the updater move, attached to <Dot key='d'> at test_updater_emit\.py:\d+, covers <Dot key='d'> leaving "
          r"the scene at the end of FadeOut at test_updater_emit\.py:\d+ and coming back at the start of FadeIn at "
          r"test_updater_emit\.py:\d+: Manim calls the updater move while <Dot key='d'> is on, not while it is off, "
          r"and again from the return with the state it had when it left\. This build does not carry an updater "
          r"across a return\. Put AddUpdater\(<Dot key='d'>, move\) after FadeIn at test_updater_emit\.py:\d+, the "
          r"child of the scene's root Sequential that brings <Dot key='d'> back on for the last time, in place of "
          r"<Dot key='d'>\.add_updater\(move\) at test_updater_emit\.py:\d+\.$")


def test_an_updater_across_a_return_is_refused_and_the_remedy_builds(suspending, placed):
    """Off and on again by fades that hold no updater: the return refusal, and its remedy as
    worded builds. With fades that suspend the object, the floor's facts come first."""
    d, f = dot("d"), mover()
    d.add_updater(f)
    with pytest.raises(UpdaterRefused, match=RETURN):
        scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), _on(d), Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), _on(d), AddUpdater(d, f), Wait(0.5))).to_wire()
    assert placed == [(3, Fraction(7, 2))]
    d = dot("d")
    d.add_updater(f)
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>", "FadeOut")):
        scene(d, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()


def test_a_return_inside_a_nested_sequential_names_the_root_child_and_the_remedy_builds(suspending, placed):
    """The returning play stands inside a `Sequential` that is itself a child of the root one:
    the remedy names that child, where an `AddUpdater` may stand, and builds as worded."""
    d, f = dot("d"), mover()
    d.add_updater(f)
    inner = Sequential(_on(d), Wait(0.5))
    with pytest.raises(UpdaterRefused, match=r"Put AddUpdater\(<Dot key='d'>, move\) after Sequential at "
                                             rf"test_updater_emit\.py:{inner.site[1]}, the child of the scene's root "
                                             r"Sequential that brings <Dot key='d'> back on for the last time"):
        scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), inner, Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), Sequential(_on(d), Wait(0.5)), AddUpdater(d, f),
                                 Wait(0.5))).to_wire()
    assert placed == [(Fraction(7, 2), 4)]


def test_the_return_remedy_names_the_last_return_and_builds(suspending, placed):
    d, f = dot("d"), mover()
    d.add_updater(f)

    def plays(d, *after):
        return Sequential(Wait(0.5), _off(d), Wait(0.5), _on(d), Wait(0.5), _off(d), Wait(0.5), _on(d),
                          *after, Wait(0.5))

    with pytest.raises(UpdaterRefused, match=RETURN) as e:
        scene(d, timeline=plays(d)).to_wire()
    last = plays(d).items[7]
    assert f"after FadeIn at test_updater_emit.py:{last.site[1]}," in str(e.value)
    d = dot("d")
    scene(d, timeline=plays(d, AddUpdater(d, f))).to_wire()
    assert placed == [(6, Fraction(13, 2))]


STOPPED_FIRST = (r"^the updater move, attached to <Dot key='d'> at test_updater_emit\.py:\d+, starts in Manim when "
                 r"<Dot key='d'> first comes on the scene, and the scene-list model stops before that \(the model "
                 r"does not port Thing at x\.py:1\), so this build cannot place it\. Write AddUpdater\(<Dot key='d'>, "
                 r"move\) before the child of the scene's root Sequential that brings <Dot key='d'> on, in place of "
                 r"<Dot key='d'>\.add_updater\(move\) at test_updater_emit\.py:\d+\.$")


def test_a_stop_before_the_object_comes_on_is_refused_and_the_remedy_builds(suspending, entering, placed):
    stop = schedule.OnLists((), schedule.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    d, f = dot("d"), mover()
    d.add_updater(f)
    entering[d] = stop
    with pytest.raises(UpdaterRefused, match=STOPPED_FIRST):
        scene(timeline=Sequential(Wait(0.5), _on(d), Wait(0.5))).to_wire()
    d = dot("d")
    entering.clear()
    entering[d] = stop
    scene(timeline=Sequential(Wait(0.5), AddUpdater(d, f), _on(d), Wait(0.5))).to_wire()
    assert placed == [(Fraction(1, 2), 2)]


def test_a_span_open_at_the_models_stop_steps_to_the_scenes_end(suspending, entering, placed):
    """The named difference past a stop: the model sees no exit after it, so the updater
    steps to its removal or the scene's end, through a `FadeOut` Manim stops it at."""
    d = dot("d")
    d.add_updater(mover())
    root = Sequential(Wait(0.5), _off(d), Wait(0.5))
    entering[d] = schedule.OnLists((schedule.Span(schedule.Edge(root.items[0], root, "begin"), schedule.STOPPED),),
                                   schedule.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


def test_an_off_that_is_neither_none_nor_an_edge_is_stopped(suspending, entering, placed):
    """V3's read has its own `STOPPED`: any `off` that is not None and not an `Edge` is a
    span open at the stop, stepped on."""
    class Elsewhere:
        pass

    d = dot("d")
    d.add_updater(mover())
    root = Sequential(Wait(0.5), _off(d), Wait(0.5))
    entering[d] = schedule.OnLists((schedule.Span(schedule.Edge(root.items[0], root, "begin"), Elsewhere()),),
                                   schedule.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


# Membership per write: a stateful write (its step reads its old value or the frame period,
# or it advances state kept in Python) or a foreign one (outside the carrier's family) is cut
# to the lists; a stateless write of the carrier's own family is emitted over its whole window.
STOP = schedule.ModelStops("the model does not port Thing at x.py:1", "stopped")


def _out_and_back():
    """`d` faded out, then in again; the read knows the exit and stops before the return."""
    d = dot("d")
    w, fo = Wait(0.5), _off(d)
    root = Sequential(w, fo, Wait(0.5), _on(d), Wait(0.5))
    E = schedule.Edge
    return d, root, schedule.OnLists((schedule.Span(E(w, root, "begin"), E(fo, fo, "end")),), STOP)


def _clock():
    t = ValueTracker(0.0)
    t.node.key = "t"
    t.add_updater(lambda m, dt: m.increment_value(dt))
    return t


def _level():
    """A tracker no updater writes, at 2: what a stateless follower reads (a read of a value an
    updater writes, `_clock`'s, is stateful)."""
    t = ValueTracker(2.0)
    t.node.key = "t"
    return t


def _clip(steps_, node, placed_, prop="translation"):
    """The interval of `node`'s one clip of `prop`, in seconds, from `placed`."""
    k = [i for i, s_ in enumerate(steps_) if s_[0] is node and s_[1] == prop]
    assert len(k) == 1, k
    return placed_[k[0]]


def test_a_follower_out_and_back_past_a_stop_is_emitted_over_its_whole_window(suspending, entering, placed, steps):
    t = _level()
    d, root, lists = _out_and_back()
    d.add_updater(lambda m: m.set_x(t.get_value()))
    entering[d] = lists
    scene(t, d, timeline=root).to_wire()
    assert _clip(steps, d.node, placed) == (0, Fraction(7, 2))


def test_a_follower_out_and_back_past_a_stop_is_right_on_its_return(suspending, entering, pld_ir, tmp_path):
    t = _level()
    d, root, lists = _out_and_back()
    d.add_updater(lambda m: m.set_x(t.get_value()))
    entering[d] = lists
    ev = golden.Evaluated(pld_ir, scene(t, d, timeline=root), tmp_path)
    for k in (20, 25, 30, 35):
        assert x(ev, "d", k) == pytest.approx(2.0, abs=1e-12)


def test_a_follower_of_an_object_entering_after_a_stop_builds_over_its_whole_window(suspending, entering, placed,
                                                                                     steps):
    t = _level()
    d = dot("d")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    entering[d] = schedule.OnLists((), STOP)
    scene(t, timeline=Sequential(Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    assert _clip(steps, d.node, placed) == (0, 2)


def test_a_dt_holder_that_left_before_a_stop_does_not_step_after_it(suspending, entering, placed):
    d, root, lists = _out_and_back()
    d.add_updater(mover())
    entering[d] = lists
    scene(d, timeline=root).to_wire()
    assert placed == [(0, Fraction(3, 2))]


def test_a_follower_and_a_stepper_attached_after_a_return_build(suspending, placed, steps):
    """Each write is its own updater's: `follow` (attached at the start) is a follower,
    emitted whole and never refused across the return; `stepper`, attached after the return,
    makes the property it shares with `follow` advance, so that write is cut to its window."""
    def follow(m):
        m.set_x(1.0)

    def stepper(m, dt):
        m.shift(C.UP * dt)

    d = dot("d")
    d.add_updater(follow)
    scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), _on(d), AddUpdater(d, stepper),
                                 Wait(0.5))).to_wire()
    assert sorted(p for s_, p in zip(steps, placed, strict=True) if s_[0] is d.node) == [(0, 3), (3, Fraction(7, 2))]


def test_a_dt_updater_writing_a_second_property_of_a_touched_view_is_cut(suspending, placed, steps):
    """`width` reads the frame period on a view `follow` touched first: its write is its own,
    stateful, and cut to the lists, while `follow`'s stays whole."""
    def follow(m):
        m.set_x(1.0)

    def width(m, dt):
        m.set_stroke(width=dt * 20)

    d = dot("d")
    d.add_updater(follow)
    d.add_updater(width)
    scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5))).to_wire()
    assert _clip(steps, d.node, placed, "stroke_width") == (0, Fraction(3, 2))
    assert _clip(steps, d.node, placed) == (0, 2)


def test_a_real_stop_of_the_model_is_quoted_by_its_fact(hooks, monkeypatch):
    """An empty animation group stops the model where Manim raises, and the scene builds;
    an object first faded in after it, with an updater set up at the start, is refused
    quoting the stop's own fact: a clause with no remedy of its own."""
    seen = []
    real = schedule.on_lists

    def spy(compiler, handle):
        got = real(compiler, handle)
        seen.append(got)
        return got

    monkeypatch.setattr(schedule, "on_lists", spy)
    d = dot("d")
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused) as e:
        scene(timeline=Sequential(AnimationGroup(run_time=1), _on(d), Wait(0.5))).to_wire()
    fact = next(x.stop.fact for x in seen if x.stop is not None)
    assert f"({fact})" in str(e.value)
    assert not fact.endswith(".") and "Write" not in fact and "Put" not in fact


# -- under an animation on the object ---------------------------------------------------

def _fading(d, f=None):
    d.add_updater(f or mover())
    a = FadeOut(d)
    return scene(d, timeline=Sequential(Wait(0.5), a, Wait(0.5))), a


def test_live_copies_step_through_the_play_unsplit(suspending, steps, pld_ir, tmp_path):
    """A stateless write through the argument of the play's animated family steps on through
    the play's copies, one clip. (A stateful one there is the floor's.)"""
    t = _level()
    d = dot("d")
    s, _ = _fading(d, lambda m: m.set_x(t.get_value()))
    s.add(t)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 1
    for k in range(5, 15):
        assert x(ev, "d", k) == pytest.approx(2.0, abs=1e-12)
    d = dot("d")
    s, _ = _fading(d)
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>", "FadeOut")):
        s.to_wire()


def test_a_group_member_holding_the_object_refuses_a_stateful_write(suspending):
    """V3's read answers a lagged group's member as the group: a stateful write of the
    object under it is refused with its facts (it held through the group's span before the
    hold check fell back to the floor)."""
    d, o = dot("d"), dot("o", (0.0, -2.0, 0.0))
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>", "LaggedStart")):
        scene(d, timeline=Sequential(Wait(0.5), LaggedStart(Indicate(d), FadeIn(o), lag_ratio=0.5), Wait(0.5))).to_wire()


@pytest.mark.parametrize("plays", ["one", "two"])
def test_a_captured_write_of_the_object_is_refused_by_clause_1(suspending, plays):
    d = dot("d")
    d.add_updater(lambda m, dt: d.shift(C.RIGHT * 4 * dt))
    tl = (Sequential(Wait(0.5), Indicate(d), Wait(0.5)) if plays == "one" else
          Sequential(Wait(0.5), Succession(Indicate(d), rate_func=lambda p: p * p * (3 - 2 * p)), Wait(0.5), Indicate(d),
                     Wait(0.5)))
    _refused(scene(d, timeline=tl), 1, r"it writes Dot\['d'\]'s translation \(at .*\) through a captured name")


def _shifting_a_member():
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    g = VGroup(a, b)
    a.add_updater(lambda m, dt: b.shift(C.RIGHT * 4 * dt))
    return a, b, scene(g, timeline=Sequential(Wait(0.5), Indicate(g), Wait(0.5)))


def test_a_captured_write_of_a_sibling_is_refused_by_clause_1(suspending):
    _, b, s = _shifting_a_member()
    _refused(s, 1, r"it writes Dot\['b'\]'s translation \(at .*\) through a captured name")


def _shifting_through_the_argument():
    """`a`'s updater shifts `b` through its argument (`m.other`): under `Indicate(a)`,
    Manim's copy of `a` holds a clone of `b`, whose changes the play's end drops."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.other = b
    a.add_updater(lambda m, dt: m.other.shift(C.RIGHT * 4 * dt))
    return a, b, scene(a, b, timeline=Sequential(Wait(0.5), Indicate(a), Wait(0.5)))


def test_an_argument_write_outside_the_carriers_family_is_refused_by_clause_1(suspending):
    _, b, s = _shifting_through_the_argument()
    _refused(s, 1, r"it writes Dot\['b'\]'s translation \(at .*\), outside <Dot key='a'>'s family")


def test_an_introducer_member_of_a_group_is_live_and_declared(suspending, steps, monkeypatch):
    """Manim leaves an introducer's object out of the group it suspends: where every member
    holding the object introduces it and no `group=` is given, its updaters run through the
    member's copies (a follower steps on through the group, its play declared live). A member
    that does not introduce it, or a given `group=`, freezes it: the follower is split around
    the group. A stateful write under any group is refused with its facts, introducer or not."""
    from palladion.timeline import compile as K

    told = []
    live = K.Compiler.live

    def record(self, node, prop, item):
        told.append((node, prop, item))
        live(self, node, prop, item)

    monkeypatch.setattr(K.Compiler, "live", record)

    def follower(d):
        d.add_updater(lambda m: m.set_x(1.0))

    d, o = dot("d"), dot("o", (0.0, -1.0, 0.0))
    follower(d)
    g = AnimationGroup(FadeIn(d), Indicate(o))
    scene(o, timeline=Sequential(Wait(0.5), g, Wait(0.5))).to_wire()
    assert len(on(steps, d.node)) == 1 and (d.node, None, g) in told
    for make in (lambda d: AnimationGroup(FadeIn(d), Indicate(d)), lambda d: AnimationGroup(FadeIn(d), group=d)):
        steps.clear()
        told.clear()
        d = dot("d")
        follower(d)
        scene(d, timeline=Sequential(Wait(0.5), make(d), Wait(0.5))).to_wire()
        assert len(on(steps, d.node)) == 2 and told == []
    for make in (lambda d: AnimationGroup(FadeIn(d), Indicate(o)), lambda d: AnimationGroup(FadeIn(d), Indicate(d)),
                 lambda d: AnimationGroup(FadeIn(d), group=d)):
        d, o = dot("d"), dot("o", (0.0, -1.0, 0.0))
        d.add_updater(mover())
        with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>",
                                                        "AnimationGroup")):
            scene(o, timeline=Sequential(Wait(0.5), make(d), Wait(0.5))).to_wire()


def test_an_inner_group_given_group_freezes_its_object_for_a_stateless_write(suspending, steps):
    """Which members of a group hold the object is V3's suspended family of each, not its own
    objects: `AnimationGroup(AnimationGroup(Wait(1), group=d), FadeIn(d))` has an inner group
    whose `group=` holds `d`, so the outer group freezes `d` though its only animation on `d`
    introduces it. A stateless follower is split around the group (it stepped on through it,
    one clip, when the inner group's `group=` was missed); a stateful write is refused."""
    d = dot("d")
    d.add_updater(lambda m: m.set_x(1.0))
    scene(timeline=Sequential(Wait(0.5), AnimationGroup(AnimationGroup(Wait(1), group=d), FadeIn(d)), Wait(0.5))
          ).to_wire()
    assert len(on(steps, d.node)) == 2
    d = dot("d")
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>",
                                                    "AnimationGroup")):
        scene(timeline=Sequential(Wait(0.5), AnimationGroup(AnimationGroup(Wait(1), group=d), FadeIn(d)),
                                  Wait(0.5))).to_wire()


# -- the three refusals, each with its remedy applied as worded ---------------------------

def test_a_property_written_both_ways_is_refused_by_clause_1(suspending):
    d = dot("d")
    s, _ = _fading(d, lambda m: (m.set_x(1.0), d.set_y(1.0)))
    _refused(s, 1, r"it writes Dot\['d'\]'s translation \(at .*\) through a captured name")
    d = dot("d")
    s, _ = _fading(d, lambda m: (m.set_x(1.0), m.set_y(1.0)))
    s.to_wire()


def test_a_refusal_names_the_updater_whose_write_it_is(suspending):
    """Of a handle's updaters, the refusal names the one that wrote what it refuses: each is
    read alone by the admission, and traced together after it."""
    d = dot("d")

    def first(m):
        m.set_x(1.0)

    def second(m):
        d.set_y(1.0)

    d.add_updater(first)
    s, _ = _fading(d, second)
    with pytest.raises(UpdaterRefused, match=r"^the updater second, attached to "):
        s.to_wire()
    d, sq = dot("d"), Square(0.5)

    def idle(m):
        return None

    def move(m):
        m.set_x(1.0)

    d.add_updater(idle)
    d.add_updater(move)
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to "):
        scene(d, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()


def test_a_trace_that_parts_between_object_and_copy_is_refused_and_the_remedy_builds(suspending):
    d = dot("d")

    def upd(m):
        if m is d:
            m.set_x(1.0)

    s, _ = _fading(d, upd)
    with pytest.raises(UpdaterRefused, match=r"Write the updater to do the same with a copy of .* as its first "
                                             r"parameter as with .* itself\.$"):
        s.to_wire()
    d = dot("d")
    s, _ = _fading(d, lambda m: m.set_x(1.0))
    s.to_wire()


def test_an_animation_of_the_stepped_property_is_refused_by_clause_5(suspending):
    """An animation beside a step that advances the property it writes suspends the carrier:
    a stateful updater under it is clause 5's."""
    d = dot("d")
    d.add_updater(mover())
    _refused(scene(d, timeline=Sequential(d.animate.shift(C.RIGHT), Wait(0.5))), 5,
             r"it is stateful \(it takes dt\), and <Dot key='d'>\.animate\.shift\(\.\.\.\) at .* suspends <Dot "
             r"key='d'>'s family\.$")


REPLACED = (r"the updater move, attached to .* at test_updater_emit\.py:\d+, steps .*, which "
            r"ReplacementTransform\(.*\) at test_updater_emit\.py:\d+ morphs into its result: the emitter steps no "
            r"morph's result\. Put AddUpdater\(.*, move\) after the ReplacementTransform at "
            r"test_updater_emit\.py:\d+\.$")


FOLLOWED = (r"^the updater move steps <Dot key='d'>'s translation, whose authored value follows an expression "
            r"\(.*\): a step clip carries the value from frame to frame, so the expression would be read once, at the "
            r"clip's start, and dropped after it\. Set <Dot key='d'>'s translation to a value, not an expression, "
            r"before the updater move is attached at test_updater_emit\.py:\d+\.$")


def test_an_updater_stepping_a_followed_property_is_refused_and_the_remedy_builds(emitting):
    t = ValueTracker(1.0)
    d = dot("d")
    d.move_to((t.value, 1.0, 0.0))
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=FOLLOWED):
        scene(t, d, timeline=Sequential(Wait(0.5))).to_wire()
    t = ValueTracker(1.0)
    d = dot("d")
    d.move_to((1.0, 1.0, 0.0))
    d.add_updater(mover())
    scene(t, d, timeline=Sequential(Wait(0.5))).to_wire()


def _placing():
    """A stateless updater named `move`: it sets its object's x outright."""
    def move(m):
        m.set_x(1.0)

    return move


def test_an_updater_on_a_replaced_source_across_its_play_is_refused_and_the_remedy_builds(suspending):
    """A stateless write (a stateful one on a morph's source is the floor's: the morph
    suspends it, and its remedy would keep a suspender of the target in the scene)."""
    d, sq = dot("d"), Square(0.5)
    d.add_updater(_placing())
    with pytest.raises(UpdaterRefused, match=REPLACED):
        scene(d, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()
    d, sq = dot("d"), Square(0.5)
    scene(d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(sq, _placing()), Wait(0.5))).to_wire()
    d, sq = dot("d"), Square(0.5)
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>",
                                                    "ReplacementTransform")):
        scene(d, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()


def test_an_updater_on_a_replaced_source_after_its_play_emits_nothing(suspending, steps):
    """The read knows the source left at the replacement's end: Manim never calls an updater
    attached to it after the play, and nothing is emitted. A stateful one there is the
    floor's: the floor reads every suspender of the carrier in the scene, with no window."""
    d, sq = dot("d"), Square(0.5)
    scene(d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(d, _placing()), Wait(0.5))).to_wire()
    assert steps == []
    d, sq = dot("d"), Square(0.5)
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater move", "<Dot key='d'>",
                                                    "ReplacementTransform")):
        scene(d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(d, mover()), Wait(0.5))).to_wire()


def test_a_follower_on_a_replaced_source_after_its_play_emits_nothing(suspending, steps):
    """A stateless follower too: the read knows the source left at the replacement's end."""
    t, d, sq = _level(), dot("d"), Square(0.5)
    scene(t, d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(d, lambda m: m.set_x(t.get_value())),
                                    Wait(0.5))).to_wire()
    assert not any(s_[0] is d.node for s_ in steps)


def test_an_updater_on_a_replaced_source_after_its_play_open_at_a_stop_is_refused_and_the_remedy_builds(
        suspending, entering):
    """Where the source's span is open at the model's stop, its window runs on past the
    play, and the refusal stands."""
    def stopped(entering, d, sq, attach):
        stop = schedule.ModelStops("the model does not port Thing at x.py:1", "stopped")
        root = Sequential(Wait(0.5), ReplacementTransform(d, sq), attach, Wait(0.5))
        entering.clear()
        entering[d] = schedule.OnLists((schedule.Span(schedule.Edge(root.items[0], root, "begin"), schedule.STOPPED),),
                                       stop)
        entering[sq] = schedule.OnLists((), stop)
        return scene(d, timeline=root)

    d, sq = dot("d"), Square(0.5)
    with pytest.raises(UpdaterRefused, match=REPLACED):
        stopped(entering, d, sq, AddUpdater(d, _placing())).to_wire()
    d, sq = dot("d"), Square(0.5)
    stopped(entering, d, sq, AddUpdater(sq, _placing())).to_wire()


# -- reads of what another node draws: refused where a stateful write keeps them ---------

def _site(text: str) -> str:
    """`text` as a whole message, each `@` a site of this file."""
    return "^" + re.escape(text).replace("@", r"test_updater_emit\.py:\d+") + "$"


def _floor(written=None, upd="the updater _advance", h="<Dot key='x'>", g=None):
    """Clause 5's refusal, facts only: a stateful updater `upd` on `h` and a suspender of its
    family (`g`, any where None). `written` is not named: the clause is the updater's."""
    head = _site(f"{upd}, attached to {h} at @ is not admitted: clause 5 ({updaters.CLAUSES[5]}) fails: it is "
                 "stateful (")[:-1]
    play = re.escape(g) + r"[^ ]*" if g else r".+?"
    return head + rf"[^)]*\), and {play} at test_updater_emit\.py:\d+ suspends {re.escape(h)}'s family\.$"


def _ends(side=0.5, at=2.0):
    src, tgt = Square(1.0), Square(side).shift(C.RIGHT * at)
    src.node.key, tgt.node.key = "src", "tgt"
    return src, tgt


def _chaser(h):
    """A stateful write (it advances `m` from its own old value) that reads `h`'s centre."""
    def chase(m, dt):
        m.shift((h.get_center() - m.get_center()) * dt)

    return chase


def _follower(h):
    def follow(m):
        m.next_to(h, C.UP)

    return follow


@pytest.fixture
def drawn_reads(monkeypatch):
    """The nodes each write's traced step reads, as `_check_drawn` is handed it in the
    build: `{id(written node): {id(read node)}}`."""
    seen: dict = defaultdict(set)
    real = updaters._check_drawn

    def spy(compiler, clock, pw, *rest):
        seen[id(pw.write.node)] |= {id(n) for n, _, _ in updaters._reads(pw.write)}
        return real(compiler, clock, pw, *rest)

    monkeypatch.setattr(updaters, "_check_drawn", spy)
    return seen


def _reads_only(seen, h, read, not_read):
    """`h`'s write reads `read`'s node and no node of `not_read`'s family."""
    got = seen[id(h.node)]
    assert id(read.node) in got
    assert not got & {id(x.node) for x in not_read.get_family() if x.node is not None}


def _during(src, tgt, upd="chase", cls="ReplacementTransform", root=None):
    """A stateful read of a morph's source during its play, refused."""
    return _site(
        f"the updater {upd}, attached to <Dot key='e'> at @, reads {src!r} while {cls}({src!r}, {tgt!r}) at @ draws it "
        "through its morph, and its write carries the value from frame to frame, so it keeps after the play what it "
        f"read there: Manim's {src!r} moves and restyles in place towards {tgt!r}, and here it holds its own place "
        f"and style. Attach the updater {upd} with AddUpdater(<Dot key='e'>, {upd}) after the {root or cls} at @, "
        f"reading {tgt!r} in it.")


def _after(src, tgt, upd):
    return _site(
        f"the updater {upd}, attached to <Dot key='e'> at @, reads {src!r} after ReplacementTransform({src!r}, "
        f"{tgt!r}) at @: Manim's {src!r} keeps {tgt!r}'s place and style from then on, and here it keeps its own. "
        f"Read {tgt!r} in the updater {upd} instead.")


@pytest.mark.parametrize("stateful", [True, False], ids=["stateful", "stateless"])
def test_a_replaced_sources_read_after_its_play_is_refused_and_the_remedy_builds(stateful, suspending,
                                                                               drawn_reads):
    src, tgt = _ends()
    e = dot("e")
    f = _chaser(src) if stateful else _follower(src)
    e.add_updater(f)
    with pytest.raises(UpdaterRefused, match=_after(src, tgt, f.__name__)):
        scene(src, e, timeline=Sequential(ReplacementTransform(src, tgt), Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")
    if stateful:
        def chase(m, dt):
            m.shift((tgt.get_center() - m.get_center()) * dt)
        e.add_updater(chase)
    else:
        e.add_updater(lambda m: m.next_to(tgt, C.UP))
    scene(src, e, timeline=Sequential(ReplacementTransform(src, tgt), Wait(0.5))).to_wire()
    _reads_only(drawn_reads, e, tgt, src)


@pytest.mark.parametrize("cls", ["ReplacementTransform", "ClockwiseTransform"])
def test_a_morph_sources_read_during_its_play_by_a_stateful_write_is_refused_and_the_remedy_builds(
        cls, suspending, drawn_reads):
    """The remedy, attached after the play and reading the target, is not a read of the
    replaced source after it."""
    from palladion import morph

    RT = getattr(morph, cls)
    src, tgt = _ends()
    e, f = dot("e"), _chaser(src)
    with pytest.raises(UpdaterRefused, match=_during(src, tgt, cls=cls)):
        scene(src, e, timeline=Sequential(AddUpdater(e, f), RT(src, tgt), RemoveUpdater(e, f), Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")

    def chase(m, dt):
        m.shift((tgt.get_center() - m.get_center()) * dt)

    scene(src, e, timeline=Sequential(RT(src, tgt), AddUpdater(e, chase), Wait(0.5))).to_wire()
    _reads_only(drawn_reads, e, tgt, src)


def _half_faded():
    """`src` faded in to half its paint before the morph, read by its fill opacity."""
    src, tgt = _ends()
    src.set_fill(opacity=1.0)
    tgt.set_fill(opacity=1.0)
    e = dot("e")

    def grow(m, dt):
        m.shift(C.RIGHT * src.get_fill_opacity() * dt)

    return src, tgt, e, grow, [FadeIn(src, rate_func=lambda t: 0.5 * t)]


def _grown_member():
    """`src`'s empty member, which the morph's alignment grows into the target's square,
    and a chaser of `src`'s centre."""
    src = VGroup(Square(1.0), VGroup())
    tgt = VGroup(Square(1.0), VGroup(Square(1.0).shift(C.RIGHT * 4)))
    e = dot("e")
    return src, tgt, e, _chaser(src), []


def _same_ends():
    """Ends of the same points and place, the target restyled: refused all the same."""
    src, tgt = Square(1.0), Square(1.0).set_stroke(width=8)
    src.node.key, tgt.node.key = "src", "tgt"
    e = dot("e")
    return src, tgt, e, _chaser(src), []


@pytest.mark.parametrize("case", [_half_faded, _grown_member, _same_ends], ids=["half-faded", "grown", "same"])
def test_a_stateful_read_of_a_morphs_source_is_refused_without_comparing_its_ends(case, suspending):
    """No read of the source is proved unchanged through the play: the fill opacity of a
    source faded in to half, which a guard holding the paint alike at both ends admitted;
    the centre of a group whose empty member the alignment grows; ends alike in points and
    place."""
    src, tgt, e, f, before = case()
    with pytest.raises(UpdaterRefused, match=_during(src, tgt, upd=f.__name__)):
        scene(src, e, timeline=Sequential(*before, AddUpdater(e, f), ReplacementTransform(src, tgt),
                                          RemoveUpdater(e, f), Wait(0.5))).to_wire()


def _empty_member(src, tgt, empty, upd, after):
    play = f"ReplacementTransform({src!r}, {tgt!r}) at @"
    head = f"the updater {upd}, attached to <Dot key='e'> at @, reads {empty!r}"
    if after:
        return _site(f"{head} after {play}: Manim's morph leaves {empty!r}, a member of {src!r} without points, "
                     f"holding parts at their places in {tgt!r}, and here it stays empty. Read {tgt!r} in the "
                     f"updater {upd} instead.")
    return _site(f"{head} while {play} draws it through its morph, and its write carries the value from frame to "
                 f"frame, so it keeps after the play what it read there: Manim's morph fills {empty!r}, a member of "
                 f"{src!r} without points, with parts that move while it plays, and here it stays empty. Attach the "
                 f"updater {upd} with AddUpdater(<Dot key='e'>, {upd}) after the ReplacementTransform at @, reading "
                 f"{tgt!r} in it.")


@pytest.mark.parametrize("after", [False, True], ids=["during", "after"])
def test_a_read_of_a_morphed_sources_empty_member_is_refused_and_the_remedy_builds(after, suspending):
    """`part = src[1]`, an empty `VGroup()` the morph fills (Manim's centre of it moves from
    the origin to the target's square, `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/grown_member.out`),
    reads as nothing and leaves no `Read`: a stateful chaser of it during the play, and a stateless
    follower of it after, are refused by its being reached."""
    src, tgt, e, _, _ = _grown_member()
    part = src[1]
    f = _follower(part) if after else _chaser(part)
    off = () if after else (RemoveUpdater(e, f),)
    with pytest.raises(UpdaterRefused, match=_empty_member(src, tgt, part, f.__name__, after)):
        scene(src, e, timeline=Sequential(AddUpdater(e, f), ReplacementTransform(src, tgt), *off, Wait(0.5))).to_wire()
    src, tgt, e, _, _ = _grown_member()
    f = _follower(tgt) if after else _chaser(tgt)
    scene(src, e, timeline=Sequential(ReplacementTransform(src, tgt), AddUpdater(e, f), Wait(0.5))).to_wire()


def _sharing(swapped=False):
    """A pair that shares a member, first in both or (`swapped`) first in the source and
    last in the target: `(source, target, the shared member)`."""
    common = Square(1.0)
    common.node.key = "common"
    src = VGroup(common, Square(0.5).shift(C.LEFT * 2))
    right = Square(0.5).shift(C.RIGHT * 2)
    tgt = VGroup(right, common) if swapped else VGroup(common, right)
    return src, tgt, common


@pytest.mark.parametrize("swapped", [False, True], ids=["same-slot", "swapped"])
@pytest.mark.parametrize("after", [False, True], ids=["during", "after"])
def test_a_member_the_pair_share_is_refused_during_the_play_and_reading_the_target_builds(
        after, swapped, suspending, drawn_reads):
    """A read of the source is refused, and the remedy that reads the target builds, though
    the target's box reads the shared member. A stateful read of the shared member during
    the play is refused in either slot, comparing nothing (Manim's stays at x = 0 in its
    own slot and moves to 2 in another, `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/shared_swapped.out`),
    and its remedy builds; after the play a read of it is admitted."""
    src, tgt, common = _sharing(swapped)
    e = dot("e")
    f = _follower(src) if after else _chaser(src)
    with pytest.raises(UpdaterRefused, match=_after(src, tgt, "follow") if after else _during(src, tgt)):
        scene(src, e, timeline=Sequential(AddUpdater(e, f), ReplacementTransform(src, tgt),
                                          *(() if after else (RemoveUpdater(e, f),)), Wait(0.5))).to_wire()
    src, tgt, common = _sharing(swapped)
    e = dot("e")
    f = _follower(tgt) if after else _chaser(tgt)
    scene(src, e, timeline=Sequential(ReplacementTransform(src, tgt), AddUpdater(e, f), Wait(0.5))).to_wire()
    assert {id(common.node), id(tgt[1 - swapped].node)} <= drawn_reads[id(e.node)]
    src, tgt, common = _sharing(swapped)
    e = dot("e")
    if not after:
        f = _chaser(common)
        with pytest.raises(UpdaterRefused, match=_during(src, tgt)):
            scene(src, e, timeline=Sequential(AddUpdater(e, f), ReplacementTransform(src, tgt), RemoveUpdater(e, f),
                                              Wait(0.5))).to_wire()
        return
    scene(src, e, timeline=Sequential(ReplacementTransform(src, tgt), AddUpdater(e, _follower(common)),
                                      Wait(0.5))).to_wire()
    assert id(common.node) in drawn_reads[id(e.node)]


def test_a_matched_part_with_no_partner_read_during_its_play_is_refused_and_the_remedy_builds(
        suspending, drawn_reads):
    """Two squares into one: the key's counts differ, so `TransformMatchingShapes` names no
    partner for either square. A stateful read of one during the play is refused all the
    same, its remedy builds, and a stateful updater beside the play reading neither builds."""
    from palladion.morph import TransformMatchingShapes

    def ends():
        part = Square(1.0)
        part.node.key = "part"
        return VGroup(part, Square(1.0).shift(C.RIGHT * 2)), VGroup(Square(1.0).shift(C.UP)), part

    src, tgt, part = ends()
    e = dot("e")
    e.add_updater(_chaser(part))
    with pytest.raises(UpdaterRefused, match=r"reads <Square key='part'> while TransformMatchingShapes\("):
        scene(src, e, timeline=Sequential(TransformMatchingShapes(src, tgt), Wait(0.5))).to_wire()
    src, tgt, part = ends()
    e = dot("e")

    def chase(m, dt):
        m.shift((part.get_center() - m.get_center()) * dt)

    tms = TransformMatchingShapes(src, tgt)
    scene(src, e, timeline=Sequential(tms, AddUpdater(e, chase), Wait(0.5))).to_wire()
    assert id(part.node) in drawn_reads[id(e.node)]
    assert [q for p, q, _ in tms.drawn_elsewhere() if p is part] == [None]
    src, tgt, part = ends()
    e, other = dot("e"), dot("other")
    e.add_updater(_chaser(other))
    scene(src, e, other, timeline=Sequential(TransformMatchingShapes(src, tgt), Wait(0.5))).to_wire()


def test_a_group_the_script_dropped_may_be_collected_during_the_compile():
    """A handle links to the groups it was in; Python frees a dropped one when it next collects its garbage,
    between an updater's trace and the clips as well as at any other time."""
    lead, e = Square(1.0), dot("e")
    dropped = VGroup(lead)
    dropped.itself = dropped  # what only a collection frees
    gone = weakref.ref(dropped)
    del dropped
    e.add_updater(_chaser(lead))
    alive = []

    def rate(t):  # traced as its clip is written
        alive.append(gone() is not None)
        gc.collect()
        return t

    gc.disable()
    try:
        scene(lead, e, timeline=Sequential(FadeIn(Square(0.5), rate_func=rate), Wait(0.5))).to_wire()
    finally:
        gc.enable()
    assert alive[0] and gone() is None


def test_a_replaced_source_read_after_its_play_in_a_retimed_nested_group(suspending, drawn_reads):
    """`AnimationGroup(AnimationGroup(rt, Wait(2)), run_time=1)`: the outer group halves the
    inner, so the one-second morph ends at 0.5 s, and a follower of the source over the
    group reads it after the play in the last half-second."""
    src, tgt = _ends()
    e, f = dot("e"), _follower(src)
    with pytest.raises(UpdaterRefused, match=_after(src, tgt, "follow")):
        scene(src, e, timeline=Sequential(
            AddUpdater(e, f), AnimationGroup(AnimationGroup(ReplacementTransform(src, tgt), Wait(2)), run_time=1),
            RemoveUpdater(e, f), Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")

    def follow(m):
        m.next_to(tgt, C.UP)

    scene(src, e, timeline=Sequential(
        AddUpdater(e, follow), AnimationGroup(AnimationGroup(ReplacementTransform(src, tgt), Wait(2)), run_time=1),
        RemoveUpdater(e, follow), Wait(0.5))).to_wire()
    _reads_only(drawn_reads, e, tgt, src)


def _matching():
    """A `TransformMatchingShapes` whose matched square moves: `(source, target, its square)`."""
    from palladion.morph import TransformMatchingShapes

    part = Square(1.0)
    part.node.key = "part"
    src, tgt = VGroup(part, Dot(C.RIGHT)), VGroup(Square(1.0).shift(C.UP), Dot(C.LEFT))
    return src, tgt, part, TransformMatchingShapes


def test_a_matched_parts_read_during_its_play_by_a_stateful_write_is_refused_and_the_remedy_builds(
        suspending, drawn_reads):
    src, tgt, part, TMS = _matching()
    e = dot("e")
    e.add_updater(_chaser(part))
    with pytest.raises(UpdaterRefused, match=_site(
            f"the updater chase, attached to <Dot key='e'> at @, reads {part!r} while TransformMatchingShapes("
            f"{src!r}, {tgt!r}) at @ draws it through its morph, and its write carries the value from frame to "
            f"frame, so it keeps after the play what it read there: Manim's {part!r} moves and restyles in place, "
            "and here it holds its own place and style. Attach the updater chase with AddUpdater(<Dot key='e'>, "
            "chase) after the TransformMatchingShapes at @.")):
        scene(src, e, timeline=Sequential(TMS(src, tgt), Wait(0.5))).to_wire()
    src, tgt, part, TMS = _matching()
    e = dot("e")

    def chase(m, dt):
        m.shift((part.get_center() - m.get_center()) * dt)

    scene(src, e, timeline=Sequential(TMS(src, tgt), AddUpdater(e, chase), Wait(0.5))).to_wire()
    assert id(part.node) in drawn_reads[id(e.node)]


def _copied(tgt_text, src, tgt, root="TransformFromCopy"):
    return _site(
        f"the updater chase, attached to <Dot key='e'> at @, reads {tgt_text} while TransformFromCopy({src!r}, "
        f"{tgt!r}) at @ draws it through its morph, and its write carries the value from frame to frame, so it "
        f"keeps after the play what it read there: Manim's {tgt_text} starts at {src!r}'s place and style and "
        "morphs to its own, and here it holds its own from the play's first frame. Attach the updater chase with "
        f"AddUpdater(<Dot key='e'>, chase) after the {root} at @.")


def test_a_copys_target_read_during_its_play_by_a_stateful_write_is_refused_and_the_remedy_builds(
        suspending, drawn_reads):
    from palladion.morph import TransformFromCopy

    src, tgt = _ends()
    e = dot("e")
    e.add_updater(_chaser(tgt))
    with pytest.raises(UpdaterRefused, match=_copied(repr(tgt), src, tgt)):
        scene(src, e, timeline=Sequential(TransformFromCopy(src, tgt), Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")

    def chase(m, dt):
        m.shift((tgt.get_center() - m.get_center()) * dt)

    scene(src, e, timeline=Sequential(TransformFromCopy(src, tgt), AddUpdater(e, chase), Wait(0.5))).to_wire()
    _reads_only(drawn_reads, e, tgt, src)


@pytest.mark.xfail(strict=True, reason="named limit: a read of the follower is a Read of its own node (V1's "
                   "read rule), so a stateful step that reads it folds in the follower's value, which follows "
                   "the source's held value, not the drawn pair; the Transform cut makes the pair readable")
def test_a_stateful_read_of_a_follower_of_a_morphs_source_is_refused(suspending):
    """`g` keeps what it reads of `f`, which follows the morph's source through the play."""
    src, tgt = _ends()
    f, g = dot("f"), dot("g")

    def follow(m):
        m.move_to(src)

    def grow(m, dt):
        m.shift(C.RIGHT * f.get_x() * dt)

    with pytest.raises(UpdaterRefused, match=re.escape(f"reads {src!r} while ReplacementTransform(")):
        scene(src, f, g, timeline=Sequential(AddUpdater(f, follow), AddUpdater(g, grow), ReplacementTransform(src, tgt),
                                             RemoveUpdater(g, grow), RemoveUpdater(f, follow), Wait(0.5))).to_wire()


def _remedied(kind):
    """Each drawn-elsewhere remedy as an author writes it: a chaser whose body reads the
    target, placed as the refusal's remedy says."""
    from palladion.morph import ReplacementTransform as RT, TransformFromCopy

    src, tgt = _ends()
    e = dot("e")

    def chase(m, dt):
        m.shift((tgt.get_center() - m.get_center()) * dt)

    if kind == "after":
        e.add_updater(chase)
        root = Sequential(RT(src, tgt), Wait(0.5))
    else:
        play = RT(src, tgt) if kind == "during" else TransformFromCopy(src, tgt)
        root = Sequential(play, AddUpdater(e, chase), Wait(0.5))
    return scene(src, e, timeline=root), tgt.get_center()[0]


@pytest.mark.parametrize("kind", ["after", "during", "copy"])
def test_each_drawn_elsewhere_remedy_reads_the_target_frame_by_frame(kind, suspending, pld_ir, tmp_path):
    """The remedy's read is the target's value: every frame the chaser moves, it moves by
    (target - itself) times the frame period."""
    s, tx = _remedied(kind)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    xs = [x(ev, "e", k) for k in range(len(ev.frames))]
    moved = [(a, b) for a, b in zip(xs, xs[1:]) if b != a]
    assert len(moved) >= 3
    for a, b in moved:
        assert b == pytest.approx(a + (tx - a) * DT, abs=1e-9)


def test_a_nested_play_names_the_root_child_to_attach_after_and_the_remedy_builds(suspending):
    from palladion.morph import TransformFromCopy

    src, tgt = _ends()
    e = dot("e")
    e.add_updater(_chaser(tgt))
    with pytest.raises(UpdaterRefused, match=_copied(repr(tgt), src, tgt, root="Sequential")):
        scene(src, e, timeline=Sequential(Sequential(Wait(0.2), TransformFromCopy(src, tgt)), Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")
    scene(src, e, timeline=Sequential(Sequential(Wait(0.2), TransformFromCopy(src, tgt)), AddUpdater(e, _chaser(tgt)),
                                      Wait(0.5))).to_wire()


def _faded(fill=1.0):
    """A square (filled to `fill`) inside an owner (its node the square's parent) a `FadeOut`
    fades, and a stateful write of `e` that reads the square's paint opacity."""
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    sq = Square(1.0).set_fill(opacity=fill)
    sq.node.key = "sq"
    g = Owner(Group(), sq)
    g.node.key = "g"
    e = dot("e")

    def grow(m, dt):
        m.shift(C.RIGHT * sq.get_fill_opacity() * dt)

    return sq, g, e, grow


def _fade_refused(sq, g, root="FadeOut"):
    return _site(
        f"the updater grow, attached to <Dot key='e'> at @, reads {updaters._node_name(sq.node)}'s fill_opacity "
        f"while FadeOut at @ fades {updaters._node_name(g.node)}, and its write carries the value from frame to "
        "frame: the fade writes the node's opacity, which a read of fill_opacity does not include, where Manim's "
        f"fade changes fill_opacity itself. Attach the updater grow with AddUpdater(<Dot key='e'>, grow) after "
        f"the {root} at @.")


def test_a_stateful_read_of_paint_opacity_during_a_fade_of_an_ancestor_is_refused_and_the_remedy_builds(
        suspending, drawn_reads):
    sq, g, e, grow = _faded()
    e.add_updater(grow)
    with pytest.raises(UpdaterRefused, match=_fade_refused(sq, g)):
        scene(g, e, timeline=Sequential(FadeOut(g), Wait(0.5))).to_wire()
    sq, g, e, grow = _faded()
    scene(g, e, timeline=Sequential(FadeOut(g), AddUpdater(e, grow), Wait(0.5))).to_wire()
    assert id(sq.node) in drawn_reads[id(e.node)]


def test_a_read_of_paint_opacity_held_at_zero_through_a_fade_builds(suspending):
    """An unfilled square reads 0 under the fade and in Manim's alike."""
    sq, g, e, grow = _faded(fill=0.0)
    e.add_updater(grow)
    scene(g, e, timeline=Sequential(FadeOut(g), Wait(0.5))).to_wire()


def test_a_fade_retimed_by_its_succession_ends_where_the_compile_ends_it(suspending):
    """A 2 s fade in a Succession of 1 s ends at 1 s: the refusal names the Succession, and a
    read from its end on builds."""
    sq, g, e, grow = _faded()
    e.add_updater(grow)
    with pytest.raises(UpdaterRefused, match=_fade_refused(sq, g, root="Succession")):
        scene(g, e, timeline=Sequential(Succession(FadeOut(g, run_time=2), run_time=1), Wait(1))).to_wire()
    sq, g, e, grow = _faded()
    scene(g, e, timeline=Sequential(Succession(FadeOut(g, run_time=2), run_time=1), AddUpdater(e, grow),
                                    Wait(1))).to_wire()


def test_stateless_followers_during_a_play_stay_named_differences(suspending):
    """A follower is right again once the play ends: a morph's source read through the play,
    a copy's target, paint opacity under a fade, each builds."""
    from palladion.morph import TransformFromCopy

    src, tgt = _ends()
    e, f = dot("e"), _follower(src)
    scene(src, e, timeline=Sequential(AddUpdater(e, f), ReplacementTransform(src, tgt), RemoveUpdater(e, f),
                                      Wait(0.5))).to_wire()
    src, tgt = _ends()
    e = dot("e")
    e.add_updater(_follower(tgt))
    scene(src, e, timeline=Sequential(TransformFromCopy(src, tgt), Wait(0.5))).to_wire()
    sq, g, e, _ = _faded()
    e.add_updater(lambda m: m.set_x(sq.get_fill_opacity()))
    scene(g, e, timeline=Sequential(FadeOut(g), Wait(0.5))).to_wire()


def test_a_member_of_an_owner_and_the_owners_box_are_read_through_the_morph(suspending):
    """A member drawn inside an owner the morph turns, read itself or through the owner's
    box: each refused as a read of the source, never an error."""
    from palladion.core import Group
    from palladion.mobject.owner import Owner

    for read in ("member", "owner"):
        sq, sq2 = Square(1.0), Square(1.0).shift(C.RIGHT * 2)
        g = Owner(Group(), sq)
        src, tgt = VGroup(sq), VGroup(sq2)
        e, f = dot("e"), _chaser(sq if read == "member" else g)
        with pytest.raises(UpdaterRefused, match=_during(src, tgt)):
            scene(g, e, timeline=Sequential(AddUpdater(e, f), ReplacementTransform(src, tgt), RemoveUpdater(e, f),
                                            Wait(0.5))).to_wire()


def test_a_replaced_source_in_a_succession_nested_in_a_lagged_group_is_timed_by_its_own_play(suspending):
    """The group plays on after the Succession's morph: a follower of the source over the
    group reads it after the morph."""
    src, tgt = _ends()
    e, f = dot("e"), _follower(src)
    with pytest.raises(UpdaterRefused, match=_after(src, tgt, "follow")):
        scene(src, e, timeline=Sequential(AddUpdater(e, f), AnimationGroup(Succession(ReplacementTransform(src, tgt)),
                                                                           Wait(3)),
                                          RemoveUpdater(e, f), Wait(0.5))).to_wire()


def test_a_carriers_write_of_another_object_is_refused_by_clause_1(suspending):
    e, inc = dot("e"), dot("inc", (0.0, -1.0, 0.0))
    e.add_updater(lambda m, dt: inc.shift(C.RIGHT * dt))
    _refused(scene(e, inc, timeline=Sequential(Wait(0.5), AnimationGroup(Indicate(e)), Wait(0.5))), 1)


def test_an_updater_beside_an_animation_of_what_it_writes_is_refused_and_the_remedy_builds(suspending):
    """An updater on `d` writes `d`'s place while `FadeIn(d, shift=UP, suspend_mobject_updating=
    False)` plays and nothing holds `d`'s updaters: which of the two the frame shows is
    not decided here, so it is refused (the `beside` seam, raised on the real compile), and
    attaching the updater after the play builds."""
    d = dot("d")

    def place(m):
        m.move_to(C.RIGHT)

    d.add_updater(place)
    with pytest.raises(WAITING["beside"], match=_site(
            "the updater place, attached to <Dot key='d'> at @, writes <Dot key='d'>'s translation while "
            "FadeIn at @ animates it, and nothing holds <Dot key='d'>'s updaters there: "
            "which of the two a frame shows is not decided here. Attach the updater place with AddUpdater("
            "<Dot key='d'>, place) after it.")):
        scene(d, timeline=Sequential(FadeIn(d, shift=C.UP, suspend_mobject_updating=False), Wait(0.5))).to_wire()
    d = dot("d")

    def place(m):  # noqa: F811
        m.move_to(C.RIGHT)

    scene(d, timeline=Sequential(FadeIn(d, shift=C.UP, suspend_mobject_updating=False), AddUpdater(d, place),
                                 Wait(0.5))).to_wire()


def test_the_beside_refusal_lists_every_play_that_writes_the_property(suspending):
    """Two shifts of `d` that hold no updater, one after the other, `d`'s updater writing its
    place over both: both are listed, and attaching the updater after the last of them
    builds."""
    d = dot("d")

    def place(m):
        m.move_to(C.RIGHT)

    d.add_updater(place)
    with pytest.raises(WAITING["beside"], match=_site(
            "the updater place, attached to <Dot key='d'> at @, writes <Dot key='d'>'s translation while "
            "FadeIn at @ and FadeIn at @ animate it, and nothing "
            "holds <Dot key='d'>'s updaters there: which of the two a frame shows is not decided here. Attach the "
            "updater place with AddUpdater(<Dot key='d'>, place) after the last of them.")):
        scene(d, timeline=Sequential(FadeIn(d, shift=C.UP, suspend_mobject_updating=False),
                                     FadeIn(d, shift=C.RIGHT, suspend_mobject_updating=False), Wait(0.5))).to_wire()
    d = dot("d")

    def place(m):  # noqa: F811
        m.move_to(C.RIGHT)

    scene(d, timeline=Sequential(FadeIn(d, shift=C.UP, suspend_mobject_updating=False),
                                 FadeIn(d, shift=C.RIGHT, suspend_mobject_updating=False), AddUpdater(d, place),
                                 Wait(0.5))).to_wire()


def _holding(e, seconds):
    return AnimationGroup(Wait(seconds), group=e)


@pytest.mark.parametrize("case", ["pair", "three", "pinned", "pinned-overlap"])
def test_holds_the_scene_does_not_order_refuse_a_stateful_write(suspending, case):
    """Groups holding `e`'s updaters whose starts the tree does not prove equal (an
    overlapping pair, a cluster of three, two anchored apart, two whose anchors overlap): a
    stateful write under any of them is refused with its facts, before any hold is placed."""
    lengths = {"pair": [2, 1], "three": [2, 2, 1], "pinned": [1, 1], "pinned-overlap": [2, 1]}[case]
    pins = {"pinned": [1, 3], "pinned-overlap": [1, 2]}.get(case)
    e = dot("e")
    e.add_updater(mover())
    gs = [_holding(e, n) for n in lengths]
    gs = [g.at(t) for g, t in zip(gs, pins)] if pins else gs
    inner = {"pair": lambda: Parallel(gs[0], Sequential(Wait(0.5), gs[1])),
             "three": lambda: Parallel(gs[0], gs[1], Sequential(Wait(0.5), gs[2]))}.get(case, lambda: Parallel(*gs))()
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='e'>", "the updater move", "<Dot key='e'>",
                                                    "AnimationGroup")):
        scene(e, timeline=Sequential(inner, Wait(0.5))).to_wire()


@pytest.mark.parametrize("case", ["pair", "three"])
def test_holds_the_scene_does_not_order_refuse_a_stateless_write_and_the_remedy_builds(suspending, case):
    """The same unordered groups over a stateless write of `e`'s own (admitted: no clause
    fails), which this build places no hold over: refused, each group listed, and the
    remedy, the groups in one Sequential in their order with no `.at` or `.until`, builds."""
    lengths = {"pair": [2, 1], "three": [2, 2, 1]}[case]

    def made():
        e = dot("e")
        e.add_updater(lambda m: m.set_x(1.0))
        return e, [_holding(e, n) for n in lengths]

    e, gs = made()
    inner = Parallel(gs[0], Sequential(Wait(0.5), gs[1])) if case == "pair" else \
        Parallel(gs[0], gs[1], Sequential(Wait(0.5), gs[2]))
    listed = ", ".join([r"AnimationGroup at test_updater_emit\.py:\d+"] * (len(lengths) - 1))
    with pytest.raises(UpdaterRefused, match=rf"^the updater at test_updater_emit\.py:\d+, attached to <Dot key='e'> "
                                             rf"at .*, is held by {listed} and AnimationGroup at "
                                             r"test_updater_emit\.py:\d+: these hold <Dot key='e'>'s updaters, and "
                                             r"this build places no hold over them\. Put the animations listed in one "
                                             r"Sequential, in the order they should play, with no \.at or \.until on "
                                             r"any of them\.$"):
        scene(e, timeline=Sequential(inner, Wait(0.5))).to_wire()
    e, gs = made()
    scene(e, timeline=Sequential(*gs, Wait(0.5))).to_wire()


# The floor: a stateful write builds under no suspender of its carrier. The scenes are those
# of `shorter_holder.py`, `holder_ends.py` and their builds in
# `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/` (the release's pictures, which the
# release's own spans will be held to), and those the hold checks before the floor built or
# refused: each now refuses with its facts, on both routes.

def _advance(m, dt):
    m.shift(C.RIGHT * dt)


def _short(x, y, holder=None, shape="play"):
    """`Sequential(Parallel(holder, y's two-second move), Wait(1))`, the holder by default
    `AnimationGroup(Indicate(x, run_time=1))`; `shape` "own play" puts the holder in a play of
    its own."""
    g = holder if holder is not None else AnimationGroup(Indicate(x, run_time=1))
    move = y.animate(run_time=2).shift(C.RIGHT)
    if shape == "own play":
        return Sequential(g, move, Wait(1))
    return Sequential(Parallel(g, move), Wait(1))


def _route(route, request, monkeypatch):
    from palladion.timeline import solve

    if route == "solve":
        request.getfixturevalue("pld_ir")
    else:
        monkeypatch.setattr(solve, "tool", lambda: None)


def _live(write):
    """x carries `_advance`, a stateful write of `write` ("captured": x itself through a
    closure; "argument": `m.other`, the Dot w; "self": `m.shift`, through the argument), and
    the handles to add."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    hs = [x, y]
    if write == "argument":
        w = dot("w", (0.0, -2.0, 0.0))
        x.other = w
        hs.append(w)

        def _advance(m, dt):
            m.other.shift(C.RIGHT * dt)
    elif write == "self":
        def _advance(m, dt):
            m.shift(C.RIGHT * dt)
    else:
        def _advance(m, dt):
            x.shift(C.RIGHT * dt)
    x.add_updater(_advance)
    return x, y, hs


def _hold():
    from palladion.timeline.animation import Hold

    return Hold()


def _brief(x):
    return AnimationGroup(Wait(0.01), group=x)


def _g(x, n=1):
    return AnimationGroup(Indicate(x, run_time=n))


def _move(y, n=2):
    return y.animate(run_time=n).shift(C.RIGHT)


# (write, timeline of (x, y)): every shape a hold check before the floor met
HELD = {
    "a group shorter than its play": ("self", lambda x, y: _short(x, y)),
    "a group as long as its play": ("self", lambda x, y: _short(x, y, AnimationGroup(Indicate(x, run_time=1),
                                                                                    run_time=2))),
    "a group in a play of its own": ("self", lambda x, y: _short(x, y, shape="own play")),
    "a group nested in a group": ("self", lambda x, y: _short(x, y, AnimationGroup(_g(x)))),
    "a LaggedStart": ("self", lambda x, y: _short(x, y, LaggedStart(Indicate(x), Wait(0.5), lag_ratio=1))),
    "a group after a wait inside the play": ("self", lambda x, y: Sequential(
        Parallel(Sequential(Wait(0.5), _g(x)), _move(y)), Wait(1))),
    "a group ending its play after a wait": ("self", lambda x, y: Sequential(
        Parallel(Sequential(Wait(1), _g(x)), _move(y)), Wait(1))),
    "a group anchored early": ("self", lambda x, y: _short(x, y, _g(x).at(0.5))),
    "a group anchored to end with its play": ("self", lambda x, y: _short(x, y, _g(x).at(1))),
    "a Succession's first member": ("self", lambda x, y: Sequential(
        Parallel(Succession(_g(x), Wait(1)), _move(y, 3)), Wait(1))),
    "a Succession's last member": ("self", lambda x, y: Sequential(
        Parallel(Succession(Wait(0.5), _g(x)), _move(y, 3)), Wait(1))),
    "a group inside a Succession's member": ("self", lambda x, y: Sequential(
        Parallel(Succession(AnimationGroup(_g(x), Wait(1.5)), Wait(1)), _move(y, 3)), Wait(1))),
    "a hand-off, a wait after": ("self", lambda x, y: Sequential(
        Parallel(Succession(_g(x), Wait(1)), _move(y)), Wait(1))),
    "a hand-off, the scene ending": ("self", lambda x, y: Sequential(Parallel(Succession(_g(x), Wait(1)), _move(y)))),
    "a hold of no frame alone": ("self", lambda x, y: Sequential(_brief(x), Wait(1))),
    "a hold of no frame beside a move": ("self", lambda x, y: _short(x, y, _brief(x))),
    "a hold of no frame a later .until stretches": ("self", lambda x, y: Sequential(_brief(x), Wait(1).until(1.1))),
    "a hold of no frame beside a long holder": ("self", lambda x, y: Sequential(
        Parallel(_brief(x), AnimationGroup(Wait(2), group=x)), Wait(1))),
    "a live play shorter than its play, captured": ("captured", lambda x, y: Sequential(
        Parallel(Indicate(x, run_time=1), _move(y)), Wait(1))),
    "a live play shorter than its play, dropped": ("argument", lambda x, y: Sequential(
        Parallel(Indicate(x, run_time=1), _move(y)), Wait(1))),
    "a live play in a play of its own, captured": ("captured", lambda x, y: Sequential(
        Indicate(x, run_time=1), _move(y), Wait(1))),
    "a live play in a play of its own, dropped": ("argument", lambda x, y: Sequential(
        Indicate(x, run_time=1), _move(y), Wait(1))),
    "a dropped live play beside a long holder": ("argument", lambda x, y: Sequential(
        Parallel(Indicate(x, run_time=1), AnimationGroup(Wait(2), group=x)), Wait(1))),
    "a pinned live play inside a long holder's play": ("argument", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(2), group=x), Indicate(x, run_time=1).at(0.5)), Wait(1))),
    "a holder beside a pinned sibling, frozen": ("captured", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(1), group=x), Wait(1).at(1)), Wait(1))),
    "a holder beside a pinned sibling, live": ("captured", lambda x, y: Sequential(
        Parallel(Indicate(x, run_time=1), Wait(1).at(1)), Wait(1))),
    "a holder beside a pinned sibling, dropped": ("argument", lambda x, y: Sequential(
        Parallel(Indicate(x, run_time=1), Wait(1).at(1)), Wait(1))),
    "a holder behind a pin": ("self", lambda x, y: Sequential(
        Wait(1).at(0), Parallel(AnimationGroup(Wait(1), group=x), Wait(1)), Wait(1))),
    "a time a sibling branch's .until moves": ("argument", lambda x, y: Sequential(
        Parallel(Sequential(Wait(1), AnimationGroup(Wait(3), group=x)),
                 Sequential(Parallel(Wait(1)), Indicate(x, run_time=1).until(3))), Wait(1))),
    "a pin before the holders' play": ("argument", lambda x, y: Sequential(
        Wait(1).at(0), Parallel(AnimationGroup(Wait(2), group=x), Indicate(x, run_time=1).at(1.5), Wait(4)), Wait(1))),
    "a beside-succession, through the argument": ("self", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1))), Wait(1))),
    "a beside-succession, dropped": ("argument", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1))), Wait(1))),
    "a beside-succession, captured": ("captured", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1))), Wait(1))),
    "a chain of holders": ("self", lambda x, y: Sequential(*[_holding(x, 1) for _ in range(16)], Wait(1))),
    "a pin outside: an .until naming the holder's start": ("self", lambda x, y: (lambda g: Sequential(
        _hold().until(g.start), Parallel(g, Wait(1)), Wait(1)))(AnimationGroup(Wait(1), group=x))),
    "a pin beside: a sibling branch's .until": ("self", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(1), group=x), Sequential(Wait(0.5), _hold().until(2))), Wait(1))),
    "a pin after the play": ("self", lambda x, y: Sequential(
        Parallel(AnimationGroup(Wait(1), group=x), _hold()), Wait(1).at(3), Wait(1))),
}


@pytest.mark.parametrize("route", ["solve", "windows"])
@pytest.mark.parametrize("shape", list(HELD))
def test_a_stateful_write_under_a_suspender_of_its_carrier_is_refused_with_its_facts(
        suspending, shape, route, request, monkeypatch):
    """A stateful updater under any suspender of its carrier's family, whatever its length
    (a hold too short to take a frame included), wherever it plays, pinned or not, with the
    solve and without: clause 5, facts only. A write of another object, through a captured
    name or the argument's attribute, is clause 1's first."""
    _route(route, request, monkeypatch)
    write, timeline_of = HELD[shape]
    x_, y, hs = _live(write)
    if write == "self":
        with pytest.raises(UpdaterRefused, match=_floor()):
            scene(*hs, timeline=timeline_of(x_, y)).to_wire()
    else:
        _refused(scene(*hs, timeline=timeline_of(x_, y)), 1)


@pytest.mark.parametrize("where", ["before", "after"])
def test_a_holder_outside_the_writes_window_still_refuses(suspending, where):
    """No attach window: a holder in a root child before an `AddUpdater`, or after a
    `RemoveUpdater`, refuses the stateful write all the same."""
    x_ = dot("x")
    if where == "before":
        tl = Sequential(_holding(x_, 1), AddUpdater(x_, _advance), Wait(1))
    else:
        x_.add_updater(_advance)
        tl = Sequential(Wait(1), RemoveUpdater(x_, _advance), _holding(x_, 1), Wait(0.5))
    with pytest.raises(UpdaterRefused, match=_floor()):
        scene(x_, timeline=tl).to_wire()


# The last read's findings (a45f56692a3faa47c), each refused on both routes.
READ = {
    "a holder in a nested Sequential before the removal": lambda x_: Sequential(
        Wait(1), Sequential(Wait(0.5), _holding(x_, 1)), RemoveUpdater(x_, _advance), Wait(1)),
    "a brief Succession suspender at the attachment": lambda x_: Sequential(
        Wait(0.5), AddUpdater(x_, _advance), Succession(Indicate(x_), run_time=0.01), Wait(1)),
    "an explicit inner group in an introducer's group": lambda x_: Sequential(
        Wait(0.5), AnimationGroup(AnimationGroup(Wait(1), group=x_), FadeIn(x_)), Wait(0.5)),
}


@pytest.mark.parametrize("route", ["solve", "windows"])
@pytest.mark.parametrize("finding", list(READ))
def test_the_last_reads_floor_findings_are_refused(suspending, finding, route, request, monkeypatch):
    _route(route, request, monkeypatch)
    x_ = dot("x")
    if finding != "a brief Succession suspender at the attachment":
        x_.add_updater(_advance)
    with pytest.raises(UpdaterRefused, match=_floor()):
        scene(x_, timeline=READ[finding](x_)).to_wire()


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_write_through_the_argument_and_a_captured_name_is_refused_by_clause_1(
        suspending, route, request, monkeypatch):
    _route(route, request, monkeypatch)
    x_ = dot("x")

    def _both_ways(m, dt):
        m.shift(C.RIGHT * dt)
        x_.shift(C.RIGHT * dt)

    _refused(scene(x_, timeline=Sequential(Indicate(x_), AddUpdater(x_, _both_ways), Wait(1))), 1,
             r"it writes Dot\['x'\]'s translation \(at .*\) through a captured name")


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_stateless_write_split_on_a_pinned_timeline_is_refused_by_clause_6(suspending, route, request, monkeypatch):
    """The last read's sibling-branch gap pair: a follower split around a frozen group on one
    branch while the other branch's `.until(5)` can reverse what the tree orders. Any `.at` or
    `.until` on the timeline refuses an updater whose family a suspender holds (clause 6)."""
    _route(route, request, monkeypatch)
    x_, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x_.add_updater(lambda m: m.next_to(y, C.UP))
    tl = Sequential(Parallel(Sequential(Wait(1), _holding(x_, 1)), Sequential(Wait(0.5), _hold().until(5))), Wait(1))
    _refused(scene(x_, y, timeline=tl), 6, r"AnimationGroup at .* suspends <Dot key='x'>'s family, so its writes may "
                                           r"be split around holds, and the timeline carries the \.until of Hold at ")


@pytest.mark.parametrize("play", ["FadeIn", "FadeOut", "Indicate", "animate", "Succession"])
def test_a_stateful_write_under_any_live_play_on_its_carrier_is_refused_by_clause_5(suspending, play):
    x_ = dot("x")
    x_.add_updater(_advance)
    p = {"FadeIn": lambda: FadeIn(x_), "FadeOut": lambda: FadeOut(x_), "Indicate": lambda: Indicate(x_),
         "animate": lambda: x_.animate.set_opacity(0.5), "Succession": lambda: Succession(FadeIn(x_))}[play]()
    with pytest.raises(UpdaterRefused, match=_floor()):
        scene(x_, timeline=Sequential(p, Wait(1))).to_wire()


def test_a_stateful_write_with_no_suspender_builds(suspending, steps):
    x_ = dot("x")
    x_.add_updater(_advance)
    scene(x_, timeline=Sequential(Wait(1), Wait(1))).to_wire()
    assert len(on(steps, x_.node)) == 1


# -- stateful by structure; the structural walk; routes under live copies --------------

_HELD = _clause(5)


def test_a_saturating_tracker_beside_a_move_is_the_floors(suspending):
    """`v` at -4 advanced by `dt` and clamped at 0: a numeric reading of its step may see no
    advance (the clamp), but its updater takes `dt`, so the write is stateful, and a frozen
    holder of `v` beside a 2 s move refuses it at the floor."""
    v, o = ValueTracker(-4.0), dot("o", (0.0, -2.0, 0.0))
    v.node.key = "v"
    v.add_updater(lambda m, dt: m.set_value(np.minimum(m.get_value() + dt, 0.0)))
    tl = Sequential(AnimationGroup(AnimationGroup(Wait(1), group=v), o.animate(run_time=2).shift(C.RIGHT)), Wait(1))
    with pytest.raises(UpdaterRefused, match=_HELD):
        scene(v, o, timeline=tl).to_wire()


@pytest.mark.parametrize("form", ["one updater", "two updaters"])
def test_a_stroke_set_outright_then_by_dt_is_the_floors(suspending, form):
    """`set_stroke(width=1)` then `set_stroke(width=20 * dt)`: an updater that writes the
    property takes `dt`, so the write is stateful, in one updater or composed from two (the
    first of which does not take `dt`), and a holder of the object refuses it at the floor."""
    d = dot("d")
    if form == "one updater":
        d.add_updater(lambda m, dt: m.set_stroke(width=1).set_stroke(width=20 * dt))
    else:
        d.add_updater(lambda m: m.set_stroke(width=1))
        d.add_updater(lambda m, dt: m.set_stroke(width=20 * dt))
    with pytest.raises(UpdaterRefused, match=_HELD):
        scene(d, timeline=Sequential(AnimationGroup(Wait(1), group=d))).to_wire()


def test_an_absolute_write_whose_updater_takes_dt_and_ignores_it_is_the_floors(suspending):
    """The cost of telling stateful by structure: `dt` taken and never read is stateful too."""
    d = dot("d")
    d.add_updater(lambda m, dt: m.set_x(1.0))
    with pytest.raises(UpdaterRefused, match=_HELD):
        scene(d, timeline=Sequential(Wait(0.5), Indicate(d), Wait(0.5))).to_wire()


def test_a_follower_of_a_value_an_updater_writes_is_refused_by_clause_4(suspending):
    t, d = _clock(), dot("d")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    _refused(scene(t, d, timeline=Sequential(Wait(0.5), Indicate(d), Wait(0.5))), 4,
             r"it reads Tracker\['t'\]'s value, and an updater writes it\.$")


@pytest.mark.parametrize("write", ["stateful", "stateless"])
def test_a_succession_naming_the_object_inside_a_group_refuses_every_write(suspending, write):
    """`Succession(Wait(1), group=d)` inside an `AnimationGroup`: V3's read finds no suspender
    of `d` there, the structural walk does. A stateful updater is refused as stateful under a
    suspender, a stateless one as a hold the lifecycle read does not cover: both clause 5."""
    d = dot("d")
    d.add_updater(mover() if write == "stateful" else _placing())
    s = scene(d, timeline=Sequential(Wait(0.5), AnimationGroup(Succession(Wait(1), group=d)), Wait(0.5)))
    _refused(s, 5, r"it is stateful" if write == "stateful" else
             r"\w+ at .* names <Dot key='d'> inside a group or a wrapper, where the scene's lifecycle read does not "
             r"say whether or over what span it holds")


class _Targets:
    def __init__(self, targets):
        self.targets = targets

    def step(self, m):
        self.targets[0].set_x(1.0)


class _Other:
    def __init__(self, other):
        self.other = other

    def step(self, m):
        self.other.set_x(1.0)


def test_a_write_through_a_held_list_is_refused_by_clause_1(suspending):
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.add_updater(_Targets([b]).step)
    _refused(scene(a, b, timeline=Sequential(Indicate(a), Wait(0.5))), 1, r"it is a method bound to ")


def test_an_authors_object_read_by_one_updater_and_bound_to_another_is_refused(suspending):
    """The first updater, in order, holds the author's object (clause 3); the second, a
    method bound to it, would be clause 1's."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    driver = _Other(b)
    a.add_updater(lambda m: driver.other)
    a.add_updater(driver.step)
    _refused(scene(a, b, timeline=Sequential(Indicate(a), Wait(0.5))), 3, r"it holds driver, a _Other")


@pytest.mark.parametrize("play", ["Indicate", "animate", "FadeIn"])
def test_a_captured_write_of_another_object_is_refused_by_clause_1(suspending, play):
    x_, w = dot("x"), dot("w", (0.0, -2.0, 0.0))

    def _other(m, dt):
        w.shift(C.RIGHT * dt)

    x_.add_updater(_other)
    p = {"Indicate": lambda: Indicate(x_, run_time=0.5), "animate": lambda: x_.animate(run_time=0.5).shift(C.UP),
         "FadeIn": lambda: FadeIn(x_, run_time=0.5)}[play]()
    _refused(scene(x_, w, timeline=Sequential(p, Wait(0.3))), 1, r"it writes Dot\['w'\]'s translation")


def test_a_stateless_follower_under_a_group_shorter_than_its_play_builds(suspending, steps):
    """Case (d): a follower carries nothing past the group, follows again from its end, where
    Manim holds it to the play's end, and equals the release from there (a named difference):
    it builds, split around the group."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.next_to(y, C.UP))
    scene(x, y, timeline=_short(x, y)).to_wire()
    assert len(on(steps, x.node)) == 1


def test_a_captured_follower_is_refused_by_clause_1(suspending):
    """The release's case (live-follower) wrote its follower through a closure: clause 1."""
    x_, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x_.add_updater(lambda m: x_.next_to(y, C.UP))
    _refused(scene(x_, y, timeline=Sequential(Parallel(Indicate(x_, run_time=1), y.animate(run_time=2).shift(C.RIGHT)),
                                              Wait(1))), 1)


def _manim_clock(text: str) -> str:
    return _site(f"{text} Manim's frame clock (frame_clock='manim'), whose zero steps, boundary calls and "
                 "first-frame call this build does not write for updaters. Build the scene without "
                 "frame_clock='manim'.")


@pytest.mark.parametrize("by", ["call", "AddUpdater"])
def test_an_updater_under_manims_frame_clock_is_refused_and_the_remedy_builds(emitting, by):
    """Under `Scene(frame_clock="manim")` every updater is refused, attached by a call on the
    handle or by an updater item: Manim steps it by zero at a play's first frame and calls it
    at each boundary, which no step clip writes (an updater attached by a call over two
    waits draws a step ahead of the release from the second wait on,
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/updater_manim_clock.out`). The
    remedy as worded, the same scene without `frame_clock='manim'`, builds."""

    def build(**clock):
        d, move = dot("d"), mover()
        if by == "call":
            d.add_updater(move)
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.5), *([AddUpdater(d, move)] if by == "AddUpdater" else []), Wait(0.5))
        return s

    text = ("the updater move on <Dot key='d'> would run under" if by == "call"
            else "AddUpdater(<Dot key='d'>, move) at @ changes <Dot key='d'>'s updaters under")
    with pytest.raises(UpdaterRefused, match=_manim_clock(text)):
        build(frame_clock="manim").to_wire()
    build().to_wire()


@pytest.mark.parametrize("waits", [1, 2])
def test_the_manim_clock_remedy_names_each_frozen_frame_wait_and_builds_as_worded(emitting, waits):
    """Under Manim's frame clock with a `Wait(frozen_frame=False)`, the default clock refuses
    the argument (`Compiler._check_frame_clock`), so the remedy drops both: the option and
    each Wait's `frozen_frame=...`, by site. The scene as the remedy words it builds (its frames
    are not claimed to be the release's: this build's limit is what the refusal states)."""

    def build(frozen, **clock):
        d, move = dot("d"), mover()
        d.add_updater(move)
        s = Scene(fps=FPS, **clock)
        s.add(d)
        kw = {"frozen_frame": False} if frozen else {}
        s.timeline = Sequential(Wait(0.5), *[Wait(0.5, **kw) for _ in range(waits)])
        return s

    sites = "the Wait at @" if waits == 1 else "each Wait at @ and @"
    text = _site("the updater move on <Dot key='d'> would run under Manim's frame clock (frame_clock='manim'), whose "
                 "zero steps, boundary calls and first-frame call this build does not write for updaters. Build the "
                 f"scene without frame_clock='manim', and drop frozen_frame=... from {sites}.")
    with pytest.raises(UpdaterRefused, match=text):
        build(True, frame_clock="manim").to_wire()
    build(False).to_wire()


@pytest.mark.parametrize("frozen", [True, False, None])
def test_the_manim_clock_remedy_says_the_updaters_step_over_a_wait_frozen_frame_true_held(emitting, frozen):
    """Dropping an explicit `frozen_frame=True` changes the scene: Manim holds the updaters over
    that wait, and the default clock steps them. So where a Wait that is a play of its own
    carries `frozen_frame=True` the remedy says so, and only there (not for `False`, nor with no
    argument)."""
    d, move = dot("d"), mover()
    d.add_updater(move)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    kw = {} if frozen is None else {"frozen_frame": frozen}
    s.timeline = Sequential(Wait(0.5), Wait(0.5, **kw))
    with pytest.raises(UpdaterRefused) as got:
        s.to_wire()
    clause = "on the default clock the updaters step over the Wait at"
    assert (clause in str(got.value)) is (frozen is True), str(got.value)
    if frozen is True:
        assert str(got.value).endswith("which frozen_frame=True holds them over in Manim."), str(got.value)


@pytest.mark.parametrize("frozen", [True, False, None])
def test_the_manim_clock_remedy_says_nothing_of_stepping_over_a_wait_inside_a_play(emitting, frozen):
    """`frozen_frame` holds the updaters only over a wait that is itself a play: beside a
    `FadeIn` in a `Parallel`, Manim calls the updater over the wait whatever its argument
    (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/frozen_in_group.out`, the
    three runs "beside FadeIn"). So the remedy still drops every explicit `frozen_frame`, but
    says the updaters step over a wait only where a `True` wait is a play of its own."""
    d, e, move = dot("d"), dot("e", (1.0, 0.0, 0.0)), mover()
    d.add_updater(move)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    kw = {} if frozen is None else {"frozen_frame": frozen}
    s.timeline = Sequential(Wait(0.5), Parallel(Wait(0.5, **kw), FadeIn(e, run_time=0.3)))
    with pytest.raises(UpdaterRefused) as got:
        s.to_wire()
    text = str(got.value)
    assert "step over" not in text, text
    assert ("drop frozen_frame=... from the Wait at" in text) is (frozen is not None), text


@pytest.mark.parametrize("by", ["RemoveUpdater", "ClearUpdaters"])
def test_a_removal_under_manims_frame_clock_is_refused_by_name_and_the_remedy_builds(emitting, by):
    """A removal item is refused under Manim's frame clock all the same, with no attachment
    before it, named as the author wrote it; the same scene without `frame_clock='manim'`
    builds."""

    def build(**clock):
        d, move = dot("d"), mover()
        s = Scene(fps=FPS, **clock)
        s.add(d)
        item = RemoveUpdater(d, move) if by == "RemoveUpdater" else ClearUpdaters(d)
        s.timeline = Sequential(Wait(0.5), item, Wait(0.5))
        return s

    text = f"{by}(<Dot key='d'>{', move' if by == 'RemoveUpdater' else ''}) at @ changes <Dot key='d'>'s updaters under"
    with pytest.raises(UpdaterRefused, match=_manim_clock(text)):
        build(frame_clock="manim").to_wire()
    build().to_wire()


@pytest.mark.parametrize("truth", ["false", "raising"])
def test_an_updater_item_names_a_callable_whose_truth_is_false_or_raises(emitting, truth):
    """An updater item names its function by whether one is given, never by its truth: a
    callable object that is false, or whose `__bool__` raises, is still named in the
    refusal."""

    class Step:
        __name__ = "step"

        def __call__(self, m):
            pass

        def __bool__(self):
            if truth == "raising":
                raise TypeError("no truth")
            return False

    d = dot("d")
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.5), RemoveUpdater(d, Step()), Wait(0.5))
    with pytest.raises(UpdaterRefused, match=_manim_clock("RemoveUpdater(<Dot key='d'>, step) at @ changes "
                                                          "<Dot key='d'>'s updaters under")):
        s.to_wire()


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_brief_holds_under_an_anchored_parent_refuse_a_stateful_write(suspending, route, request, monkeypatch):
    """Holds of a fixed length that rounds to no frames are suspenders all the same (a pin
    can give one a frame): a stateful write under two of them, under an anchored parent, is
    refused with its facts on both routes."""
    _route(route, request, monkeypatch)
    e = dot("e")
    e.add_updater(mover())
    s = scene(e, timeline=Sequential(Wait(1), Parallel(_holding(e, 0.01), _holding(e, 0.01)).at(1), Wait(0.5)))
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='e'>", "the updater move", "<Dot key='e'>",
                                                    "AnimationGroup")):
        s.to_wire()


def test_brief_holds_by_their_compiled_length_refuse_a_stateful_write(suspending):
    """A `Succession` retimes its one-second member to a hundredth of a second, which rounds
    to no frames: a stateful updater under it is refused all the same (clause 5)."""
    e = dot("e")
    e.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=_floor(upd="the updater move", h="<Dot key='e'>")):
        scene(e, timeline=Sequential(Wait(0.5), Parallel(Succession(FadeIn(e, run_time=1), run_time=0.01),
                                                         Succession(FadeIn(e, run_time=1), run_time=0.01)),
                                     Wait(0.5))).to_wire()


def test_an_updater_that_refuses_a_step_of_twice_the_period_builds(suspending):
    """No trace is run at any step but the frame period: an updater that refuses a larger
    one builds."""
    def place(m, dt):
        if dt > 1.5 * DT:
            raise ValueError("a step this large is not one of mine")
        m.set_x(1.0)

    e = dot("e")
    e.add_updater(place)
    scene(e, timeline=Sequential(Wait(0.5))).to_wire()


def test_live_is_declared_for_an_absolute_write_through_the_argument_only(suspending, monkeypatch):
    """V3's `Compiler.live(node, prop, item)` drops the play's own clip of the property: an
    absolute write through the argument overrides it in Manim. The carrier's form (`prop`
    None) is declared for every live play on it: its updaters run through the play's
    copies. A stateful updater under a suspender is refused before anything is declared."""
    from palladion.timeline import compile as K

    told = []
    live = K.Compiler.live

    def record(self, node, prop, item):
        told.append((node, prop, item))
        live(self, node, prop, item)

    monkeypatch.setattr(K.Compiler, "live", record)
    e = dot("e")
    s, a = _fading(e, lambda m: m.set_x(1.0))
    s.to_wire()
    assert told == [(e.node, "translation", a), (e.node, None, a)]
    told.clear()
    f = dot("f")
    f.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='f'>", "the updater move", "<Dot key='f'>",
                                                    "AnimationGroup")):
        scene(f, timeline=Sequential(AnimationGroup(Indicate(f)))).to_wire()
    assert told == []


def test_an_absolute_writer_under_an_animation_of_that_property(suspending, pld_ir, tmp_path):
    """The live rule (AD7, V3's `Compiler.live`): the animation's own change of what the
    updater sets outright through its argument does not show; the dot stays where the
    updater puts it through the play."""
    tr = ValueTracker(0.0)
    d = dot("d")
    d.add_updater(lambda m: m.move_to(C.RIGHT * tr.get_value()))
    ev = golden.Evaluated(pld_ir, scene(tr, d, timeline=Sequential(d.animate.shift(C.UP))), tmp_path)
    assert all(ev.prop("d", "translation", k)[:2] == pytest.approx((0.0, 0.0), abs=1e-12)
               for k in range(len(ev.frames)))


# -- V10's suspension golden: within a play, counting Manim's zero first step --------------
# The golden's programs (`tests/parity/generators/suspension.py`) attach their updaters
# through these: Manim's code, run on Palladion's handles. Their call counter is left out
# (a number kept in Python would be stepped as a value of its own).

def FollowArg(m, tr):
    m.add_updater(lambda x: x.move_to(C.RIGHT * tr.get_value()), call_updater=True)


def FollowCaptured(m, tr):
    m.add_updater(lambda x: m.move_to(C.RIGHT * tr.get_value()), call_updater=True)


def StepIn(m, v):
    m.add_updater(lambda x, dt: x.shift(C.RIGHT * v * dt))


def _stepper(write):
    state = {"x": 0.0}

    def step(x, dt):
        state["x"] += 4.0 * dt
        write(x).set_x(state["x"])
    return step


def StepOutArg(m, v):
    m.add_updater(_stepper(lambda x: x))


def StepCapturedShift(m, v):
    def step(x, dt):
        m.shift(C.RIGHT * v * dt)
    m.add_updater(step)


def StepSince(m):
    state = {"t": 0.0}

    def step(x, dt):
        state["t"] += dt
        x.set_x(state["t"])
    m.add_updater(step)


PROGRAM = {f.__name__: f for f in (FollowArg, FollowCaptured, StepIn, StepOutArg, StepCapturedShift, StepSince)}

# The cases of head 1 (the default clock): one object's updater under one play's animation,
# live and frozen, the frozen split, a captured incremental write.
HEAD_ONE = [
    "argument writer under a top-level FadeOut: x follows, the animation shows on what it does not write",
    "argument writer, FadeOut member of an AnimationGroup: frozen",
    "argument writer, Indicate member of a LaggedStart: frozen",
    "argument writer, FadeIn member of an AnimationGroup, the object not yet on the scene: an introducer, live",
    "argument writer, FadeOut member of a Succession: live",
    "time step in the mobject under a top-level FadeOut: the ordinary rate",
    "time step in the mobject on an Indicate member of an AnimationGroup beside a FadeIn, then a wait: frozen for "
    "the group's span, then steps from where it stood",
    "time step on the time since it was attached (state outside), frozen across a group's play and live across "
    "the wait after it",
    "incremental write through the captured name under Indicate: held through the play, resumes from where it stood",
]


def _built(case: dict, pld_ir, tmp_path):
    """The case's program run on Palladion's classes, its objects added, its plays one
    after another (a play of several animations a Parallel), built and evaluated."""
    from palladion.timeline import Parallel

    objs = golden.PROGRAMS.run(case["steps"], golden.Namespace(**PROGRAM), golden.Color, lambda step, v: None)
    for i, name in enumerate(case["watch"]):
        objs[name].node.key = f"w{i}"
    s = Scene(fps=case["fps"])
    s.add(*[objs[n] for n in case["add"]])
    plays = [objs[n[0]] if len(n) == 1 else Parallel(*[objs[x] for x in n]) for n in case["plays"]]
    s.timeline = Sequential(*plays)
    return golden.Evaluated(pld_ir, s, tmp_path)


def _manim_rows(run: dict, member: int = 0) -> tuple:
    """Per row of a run (each frame of the play, then the read after it): the watched
    member's centre x and its fill opacity."""
    p = run["points"][member]
    frames = [golden.decode(f) for f in p] if isinstance(p, list) else list(golden.decode(p))
    xs = np.array([(f[:, 0].min() + f[:, 0].max()) / 2 for f in frames])
    return xs, golden.decode(run["style"])[:, member, 3]


# Held within each play, through the double of V3's read: each case's watched object's steps
# frame to frame (Manim's first frame of a play steps by zero, so values within a play may
# stand a whole number of steps apart) and its opacity at every frame.
def _golden_case(name):
    return pytest.param(name, id=name[:60])


# The golden's cases a stateful write under a suspender of its carrier makes: refused with
# their facts (`_refuse_held_state`), the release's rows kept for the release's own spans.
HELD_GOLDEN = {
    "time step in the mobject under a top-level FadeOut: the ordinary rate",
    "time step in the mobject on an Indicate member of an AnimationGroup beside a FadeIn, then a wait: frozen for "
    "the group's span, then steps from where it stood",
    "time step on the time since it was attached (state outside), frozen across a group's play and live across "
    "the wait after it",
    "incremental write through the captured name under Indicate: held through the play, resumes from where it stood",
}


@pytest.mark.parametrize("name", [_golden_case(n) for n in HEAD_ONE])
def test_the_built_scene_is_the_suspension_golden_within_a_play(name, suspending, pld_ir, tmp_path):
    case = {c["name"]: c for c in golden.load("suspension")}[name]
    if name in HELD_GOLDEN:
        with pytest.raises(updaters.Inadmissible):
            _built(case, pld_ir, tmp_path)
        return
    ev = _built(case, pld_ir, tmp_path)
    start = 0
    for run in case["runs"]:
        xs, opacity = _manim_rows(run)
        n = run["frames"]
        pts = [ev.points("w0", start + j)[:, 0] for j in range(n)]
        ours = np.array([(p.min() + p.max()) / 2 for p in pts])
        np.testing.assert_allclose(np.diff(ours), np.diff(xs[:n]), atol=1e-6, err_msg=f"{name}: x's steps")
        style = np.array([ev.style("w0", start + j)[3] for j in range(n)])
        np.testing.assert_allclose(style, opacity[:n], atol=1e-6, err_msg=f"{name}: opacity")
        start += n


def test_the_updater_ids_are_the_cases():
    assert len(set(HEAD_ONE)) == len(HEAD_ONE) and HELD_GOLDEN <= set(HEAD_ONE)
    assert np.isfinite(DT)


# -- a schedule edit inside a traced step ------------------------------------------------

_VERBS = ("add_updater", "remove_updater", "clear_updaters", "suspend_updating", "resume_updating")


def _edited(m, dt):
    m.shift(C.UP * dt)


def _verb_args(verb) -> tuple:
    return (_edited,) if verb in ("add_updater", "remove_updater") else ()


def _edits(line: int, verb: str, obj: str, upd: str = "the updater step") -> str:
    """The admission's refusal (clause 3) of a step that calls a schedule verb, a pattern;
    `upd` the updater named (where it is attached, when the admission reads it)."""
    return (rf"^{re.escape(upd)}(, attached to .* at test_updater_emit\.py:\d+)? is not admitted: clause 3 "
            rf"\({re.escape(updaters.CLAUSES[3])}\) fails: it calls {verb} on {re.escape(obj)} at "
            rf"test_updater_emit\.py:{line}, which changes the updaters' schedule, Python state Manim honours from "
            r"the next call\.$")


@pytest.mark.parametrize("verb", _VERBS)
def test_a_step_that_edits_the_schedule_through_its_argument_is_refused_by_name(emitting, verb):
    """The bake's `BAKE_EDITS_UPDATERS`, met by the trace: a call of any of the five verbs
    on the argument while it steps is refused with its facts and no remedy, where it was
    dropped (`add_updater`, `clear_updaters`, `suspend_updating`), wrong (`remove_updater`:
    the other kept running, where Manim removes it after the first call) or a
    `RecursionError` (`resume_updating`, whose zero-step call ran the step again)."""
    d, args = dot("d"), _verb_args(verb)

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        getattr(m, verb)(*args)

    if verb == "remove_updater":
        d.add_updater(_edited)
    d.add_updater(step)
    before = list(d.__dict__["_updaters"])
    with pytest.raises(UpdaterRefused) as got:
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert re.match(_edits(step.__code__.co_firstlineno + 2, verb, "<Dot key='d'>"), str(got.value))
    assert d.__dict__["_updaters"] == before


def test_a_caught_updater_schedule_edit_still_fails_admission(emitting):
    d = dot("d")

    def step(m, dt):
        try:
            m.clear_updaters()
        except UpdaterRefused:
            pass
        m.shift(C.RIGHT * dt)

    d.add_updater(step)
    with pytest.raises(UpdaterRefused, match="calls clear_updaters"):
        scene(d, timeline=Sequential(Wait(.3))).to_wire()


class _Keeper:
    """An author's object whose method is the updater, holding a handle."""

    def __init__(self, h):
        self.h = h

    def step(self, m, dt):
        m.shift(C.RIGHT * dt)
        self.h.remove_updater(_edited)


def _edit_paths():
    """(case, the handle the updater is on, the updater, the handle its verb reaches, that
    handle's repr, the verb): each path other than the argument."""
    out = []
    d1, captured = dot("d"), dot("e")  # names no later case rebinds: the step closes over them

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        captured.clear_updaters()

    out.append(("a captured handle", d1, step, captured, "<Dot key='e'>", "clear_updaters"))
    a, b = dot("a"), dot("b")
    g = VGroup(a, b)

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        m[0].suspend_updating()

    out.append(("a member of the argument", g, step, a, "<Dot key='a'>", "suspend_updating"))
    d3, e3 = dot("d"), dot("e")
    out.append(("a bound self's handle", d3, _Keeper(e3).step, e3, "<Dot key='e'>", "remove_updater"))
    d4, e4 = dot("d"), dot("e")
    held = Indicate(e4)

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        held.mobject.add_updater(_edited)

    out.append(("a handle a library's object holds", d4, step, e4, "<Dot key='e'>", "add_updater"))
    return out


@pytest.mark.parametrize("case", range(4), ids=[c[0] for c in _edit_paths()])
def test_a_step_that_edits_the_schedule_by_another_path_is_refused_by_name(emitting, case):
    """The refusal holds on every path a step reaches a handle by: a captured handle (its
    view), a handle a library's object holds, which the trace does not rebind (the real
    handle, whose record the call would edit): clause 3. A collection with no node is clause
    2's, where the trace is stopped by the verb; a bound `self` is clause 1's, before the
    trace."""
    _, on, step, reached, shown, verb = _edit_paths()[case]
    if verb == "remove_updater":
        reached.add_updater(_edited)
    on.add_updater(step)
    before = list(reached.__dict__.get("_updaters", []))
    code = getattr(step, "__func__", step).__code__
    shown_on = (on,) if any(x is reached for x in on.get_family()) else (on, reached)
    s = scene(*shown_on, timeline=Sequential(Wait(0.5)))
    if isinstance(step, types.MethodType):
        _refused(s, 1, r"it is a method bound to ")
    elif getattr(on, "node", None) is None:
        _refused(s, 2, r".* has no node")
    else:
        with pytest.raises(UpdaterRefused) as got:
            s.to_wire()
        assert re.match(_edits(code.co_firstlineno + 2, verb, shown), str(got.value))
    assert reached.__dict__.get("_updaters", []) == before


def test_the_verbs_outside_a_trace_edit_the_schedule_as_before(emitting):
    """A call on the handle in the script, and `resume_updating`'s zero-step call there,
    are no step's: they build as before."""
    d = dot("d")
    d.add_updater(_edited)
    d.add_updater(mover())
    d.remove_updater(_edited)
    d.suspend_updating()
    d.resume_updating()
    d.clear_updaters()
    d.add_updater(mover(), call_updater=True)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert [e.kind for e in updaters._events(d)] == ["add", "add", "remove", "suspend", "resume", "clear", "add"]


def _spiral(n):
    return 0.0 if n == 0 else 0.1 + _spiral(n - 1)


def test_a_function_whose_closure_reaches_itself_is_refused_at_the_capture(emitting):
    """A nested function that names itself holds itself in its closure, so the trace's copy
    of it would hold a copy of itself without end (a `RecursionError` before): the trace
    cannot read the state there, and clause 3 refuses it at the capture, facts only. At the
    module's top level it names itself as a global and traces."""
    d = dot("d")

    def spiral(n):
        return 0.0 if n == 0 else 0.1 + spiral(n - 1)

    def step(m, dt):
        m.shift(C.RIGHT * spiral(3) * dt)

    d.add_updater(step)
    line = spiral.__code__.co_firstlineno
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3,
             rf"it reaches spiral \(defined at test_updater_emit\.py:{line}\), whose closure reaches spiral itself, "
             r"so the trace cannot copy what its closure holds and does not read the state there\.$")
    d = dot("d")

    def step(m, dt):
        m.shift(C.RIGHT * _spiral(3) * dt)

    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_a_step_that_removes_itself_by_its_own_name_is_refused_at_the_capture_first(emitting):
    """A nested step that removes itself names itself: the capture, which runs before the
    step does, refuses it before the step reaches the verb."""
    d = dot("d")

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        m.remove_updater(step)

    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3,
             r"it reaches step \(defined at test_updater_emit\.py:\d+\), whose closure reaches step itself")


def test_a_trace_view_kept_past_its_trace_refuses_a_verb_and_the_real_handle_takes_it(emitting):
    """The view check stands without a running trace: a view the step handed out, used
    after the trace has returned, refuses the verb and keeps its record; the handle
    itself then takes the same call."""
    d, box = dot("d"), queue.SimpleQueue()

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        box.put(m)

    updaters.trace([step], d, dt=DT)
    view = box.get_nowait()
    assert view is not d and view.__dict__["_real"] is d
    before = list(view.__dict__.get("_updaters", []))
    line = inspect.currentframe().f_lineno + 2
    with pytest.raises(UpdaterRefused) as got:
        view.clear_updaters()
    assert re.match(_edits(line, "clear_updaters", "<Dot key='d'>"), str(got.value))
    assert view.__dict__.get("_updaters", []) == before
    d.clear_updaters()
    assert [e.kind for e in updaters._events(d)] == ["clear"]


def test_a_verb_on_another_thread_while_a_trace_runs_is_not_refused(emitting):
    """The running traces are each thread's own: a call on a handle made by another thread
    while a step is being traced is a call in that thread's script, and is recorded. (Run
    through the trace itself: the admission refuses the events the step holds, clause 3.)"""
    d, other = dot("d"), dot("o")
    started, finished, got = queue.SimpleQueue(), queue.SimpleQueue(), queue.SimpleQueue()

    def worker():
        started.get(timeout=30)
        try:
            other.add_updater(_edited)
            got.put(None)
        except Exception as e:  # noqa: BLE001 (the assertion names it)
            got.put(e)
        finished.put(None)

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        started.put(None)
        finished.get(timeout=30)

    t = threading.Thread(target=worker)
    t.start()
    updaters.trace([step], d, dt=DT)
    t.join(30)
    assert got.get_nowait() is None
    assert [e.kind for e in updaters._events(other)] == ["add"]


def test_a_verb_in_a_trace_inside_a_step_names_the_inner_updater(emitting):
    """A trace run inside a step: the verb is the inner step's, which is named, though the
    view it reaches is the outer trace's."""
    d, e = dot("d"), dot("e")
    held = Indicate(e)  # the inner trace's handle, as itself (a library's object is not rebound)

    def outer(m, dt):
        def inner(n, dt):
            n.shift(C.UP * dt)
            m.clear_updaters()

        updaters.trace([inner], held.mobject, dt=dt)

    with pytest.raises(UpdaterRefused) as got:
        updaters.trace([outer], d, dt=DT)
    assert re.match(_edits(outer.__code__.co_firstlineno + 3, "clear_updaters", "<Dot key='d'>",
                                    "the updater inner"), str(got.value))


def shift(m, dt):
    m.shift(C.RIGHT * dt)


def wander(m, dt, depth=2):
    if depth:
        return wander(m, dt, depth - 1)
    m.shift(C.RIGHT * dt)


@pytest.mark.parametrize("fn", [shift, wander], ids=["named as a method it calls", "calling itself by name"])
def test_a_top_level_updater_that_names_itself_as_a_global_builds(emitting, fn):
    """A top-level function reached again through a global name (`m.shift` names the
    global `shift`; `wander` calls itself) is copied once more and the copy ends, as
    before the guard: the namespace takes each global once."""
    d = dot("d")
    d.add_updater(fn)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_a_step_that_holds_itself_in_a_container_it_closes_over_traces(emitting):
    """A container is copied once, before its items: a step reached again through a list it
    closes over ends there, and is copied as before. The admission refuses the list
    (clause 3)."""
    d = dot("d")

    def step(m, dt):
        m.shift(C.RIGHT * len(chain) * dt)

    chain = [step]
    updaters.trace([step], d, dt=DT)
    d.add_updater(step)
    _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it holds chain, a list")


def test_a_verb_run_in_a_fresh_context_inside_a_step_is_refused(emitting):
    """The running traces follow the thread's call stack, not the Python context: a verb on
    a handle the trace does not rebind (one a library's object holds), run by the step in
    a fresh `contextvars.Context`, is the step's and is refused, and the handle's record
    is left as it was."""
    d, e = dot("d"), dot("e")
    held = Indicate(e)

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        contextvars.Context().run(held.mobject.clear_updaters)

    e.add_updater(_edited)
    d.add_updater(step)
    before = list(e.__dict__.get("_updaters", []))
    with pytest.raises(UpdaterRefused) as got:
        scene(d, e, timeline=Sequential(Wait(0.5))).to_wire()
    assert re.match(_edits(step.__code__.co_firstlineno + 2, "clear_updaters", "<Dot key='e'>"), str(got.value))
    assert e.__dict__.get("_updaters", []) == before
    assert [x.kind for x in updaters._events(e)] == ["add"]


def test_a_context_copied_in_a_step_and_run_after_its_trace_does_not_refuse_a_verb(emitting):
    """A context the step copied, run once the trace has returned, runs no step: a verb
    there on a handle is the script's, and is recorded."""
    d, other, box = dot("d"), dot("o"), queue.SimpleQueue()

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        box.put(contextvars.copy_context())

    updaters.trace([step], d, dt=DT)
    box.get_nowait().run(other.add_updater, _edited)
    assert [x.kind for x in updaters._events(other)] == ["add"]


# Levels of nesting under the default recursion limit: on palladion-cpu up to 474 build at two
# frames a level (the capture's), and only 316 at three.
_DEEP = 380


def test_a_step_closing_over_a_deeply_nested_list_traces(emitting):
    """The capture copies a container's items by `value` itself, one Python frame for the
    item and one for its container per level: a step that closes over a list nested a few
    hundred levels deep (and only takes its length) traces under the default recursion
    limit, and the admission refuses the list (clause 3)."""
    d, tree = dot("d"), []
    for _ in range(_DEEP):
        tree = [tree]

    def step(m, dt):
        m.shift(C.RIGHT * len(tree) * dt)

    d.add_updater(step)
    limit = sys.getrecursionlimit()
    sys.setrecursionlimit(1000)  # the default, whatever the runner set
    try:
        updaters.trace([step], d, dt=DT)
        _refused(scene(d, timeline=Sequential(Wait(0.5))), 3, r"it holds tree, a list")
    finally:
        sys.setrecursionlimit(limit)


# -- admitted forms that drew wrongly: each left to the bake, beside a form that builds --------

def test_a_partial_override_under_a_live_play_that_moves_what_it_passes_through_is_refused(suspending):
    """`set_x` sets x and passes y and z through; the live play's whole translation clip is
    dropped where the updater writes it, while Manim's copies carry the play's rise in y."""
    d = dot("d")
    d.add_updater(lambda m: m.set_x(0))
    with pytest.raises(UpdaterRefused, match=r"^the updater at test_updater_emit\.py:\d+, attached to <Dot key='d'> "
                                             r"at .*, sets Dot\['d'\]'s translation through its first parameter "
                                             r"\(at .*\) and passes its y through unchanged, which "
                                             r"<Dot key='d'>\.animate\.shift\(\.\.\.\) at .* changes while it plays"):
        scene(d, timeline=Sequential(d.animate.shift(C.UP))).to_wire()


@pytest.mark.parametrize("form", ["the play moves only what it sets", "it sets every component"])
def test_an_override_under_a_live_play_that_moves_only_what_it_sets_builds(suspending, form):
    d = dot("d")
    if form == "the play moves only what it sets":
        d.add_updater(lambda m: m.set_x(0))
        play = d.animate.shift(C.RIGHT)
    else:
        d.add_updater(lambda m: m.move_to(C.ORIGIN))
        play = d.animate.shift(C.UP)
    scene(d, timeline=Sequential(play)).to_wire()


def test_a_composed_write_reading_a_box_an_earlier_write_moved_is_refused(suspending):
    """`a`'s updater shifts its member `c`, then `c`'s own sets its x: one step of `c`'s
    translation, whose `set_x` reads `c`'s box at the previous frame, before the shift."""
    a, c = dot("a"), dot("c")
    a.add(c)
    a.add_updater(lambda m, dt: m.submobjects[0].shift(C.RIGHT * dt))
    c.add_updater(lambda m: m.set_x(0))
    with pytest.raises(UpdaterRefused, match=r"^the updater at .* \(on <Dot key='c'>\) reads Dot\['c'\]'s anchor box "
                                             r"\(at .*\), which the updater at .* \(on <Dot key='a'>\) changes in the "
                                             r"same frame before it: the two write Dot\['c'\]'s translation as one step"):
        scene(a, timeline=Sequential(Wait(1))).to_wire()


def test_a_composed_write_from_its_own_value_builds_and_composes(emitting, pld_ir, tmp_path):
    a, c = dot("a"), dot("c")
    a.add(c)
    a.add_updater(lambda m, dt: m.submobjects[0].shift(C.RIGHT * dt))
    c.add_updater(lambda m, dt: m.shift(C.UP * dt))
    ev = golden.Evaluated(pld_ir, scene(a, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert ev.prop("c", "translation", k)[:2] == pytest.approx([DT * k, DT * k], abs=1e-12)


def test_a_stateless_write_made_wholly_off_the_lists_is_refused(suspending):
    """`d` comes on only after its updater is removed: Manim never calls it, and the last
    write of the window, x = 3, would show."""
    d = dot("d")
    f = lambda m: m.set_x(3)  # noqa: E731
    d.add_updater(f)
    with pytest.raises(UpdaterRefused, match=r"^the updater at .*, attached to <Dot key='d'> at .*, writes "
                                             r"Dot\['d'\]'s translation up to the end of Wait at .*, where it is taken "
                                             r"off, and <Dot key='d'> is off the scene's lists when it is taken off and "
                                             r"comes on at the start of Add at .* with that write in force"):
        scene(timeline=Sequential(Wait(1), RemoveUpdater(d, f), Add(d, run_time=1))).to_wire()


@pytest.mark.parametrize("form", ["on through its window", "never on"])
def test_a_stateless_write_whose_last_write_cannot_show_stale_builds(suspending, form):
    d = dot("d")
    f = lambda m: m.set_x(3)  # noqa: E731
    d.add_updater(f)
    if form == "on through its window":
        s = scene(d, timeline=Sequential(Wait(1), RemoveUpdater(d, f), Wait(1)))
    else:
        s = scene(timeline=Sequential(Wait(1), RemoveUpdater(d, f), Wait(1)))
    s.to_wire()


def test_an_updater_under_a_parent_suspended_alone_is_refused(suspending):
    """Manim's `Mobject.update` returns at `a`, suspended on its own, before it reaches `c`."""
    a, c, e = dot("a"), dot("c"), dot("e")
    a.add(c)
    c.add_updater(mover(1.0))
    a.suspend_updating(recursive=False)
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to <Dot key='c'> at .*, is under "
                                             r"<Dot key='a'>, whose own updating the suspend_updating at .* leaves "
                                             r"suspended: Manim's update of <Dot key='a'> returns before it reaches "
                                             r"<Dot key='c'>"):
        scene(a, e, timeline=Sequential(e.animate.shift(C.UP))).to_wire()


@pytest.mark.parametrize("form", ["resumed", "a sibling suspended"])
def test_an_updater_whose_ancestors_update_reaches_it_builds(suspending, form):
    a, c, b, e = dot("a"), dot("c"), dot("b"), dot("e")
    a.add(c, b)
    c.add_updater(mover(1.0))
    if form == "resumed":
        a.suspend_updating(recursive=False)
        a.resume_updating(recursive=False)
    else:
        b.suspend_updating(recursive=False)
    scene(a, e, timeline=Sequential(e.animate.shift(C.UP))).to_wire()


def _halving(form):
    d = dot("d").set_stroke(opacity=1)
    if form == "the pair":
        d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
        d.add_updater(lambda m: m.set_stroke(opacity=m.get_fill_opacity()))
    else:
        d.add_updater(lambda m: m.set_stroke(opacity=m.get_stroke_opacity() / 2))
    return d, scene(timeline=Sequential(Wait(1), Add(d, run_time=1)))


def test_feedback_across_one_carriers_updaters_is_cut_to_the_lists_as_one_updater_is(emitting, pld_ir, tmp_path):
    """Each of the pair is stateless alone; together they halve the stroke's opacity each
    frame, a recurrence, so the write is cut to where `d` is on the lists, from `Add`'s start,
    and draws as one updater halving it alone, which the admission cuts so already. Against
    the release (`feedback.out`, `feedback_build.out` in
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`): equal while `d` is off, one
    halving behind from its entry, both alike. That is the named first-write difference, in the
    module's words: "On the default clock, an updater's first write in a window shows one frame
    after the window starts, whether by its attachment or by its object's entry onto the scene's
    lists". So frames 0 to 9 equal the release's, frame 10 is the first write (shown at 11), and
    from frame 11 the build's frame k is the release's frame k - 1."""
    got = {}
    for form in ("the pair", "one updater"):
        _, s = _halving(form)
        ev = golden.Evaluated(pld_ir, s, tmp_path, name=form.replace(" ", "_"))
        got[form] = [ev.prop("d", "stroke_opacity", k)[0] for k in range(2 * FPS + 1)]
    assert got["the pair"] == got["one updater"]
    assert got["the pair"][:FPS + 1] == pytest.approx([1.0] * (FPS + 1), abs=1e-12)
    assert got["the pair"][FPS + 1:] == pytest.approx([0.5 ** k for k in range(1, FPS + 1)], abs=1e-12)
    # against the release's rows (`feedback.out`, case (feedback), stroke at t = k / 10): equal over the
    # wait, then one frame behind from the entry, the named first-write difference
    release = [1.0] * FPS + [0.5 ** k for k in range(1, FPS + 1)]
    assert got["the pair"][:FPS] == pytest.approx(release[:FPS], abs=1e-12)
    assert got["the pair"][FPS + 1:] == pytest.approx(release[FPS:2 * FPS], abs=1e-12)


@pytest.mark.parametrize("form", ["the pair", "one updater"])
def test_a_halving_recurrence_is_cut_to_the_lists(emitting, form, monkeypatch):
    """Both writes are stateful, so `_Lists.cut` places them: neither steps before `d` comes on."""
    cuts = []
    real = updaters._Lists.cut

    def cut(self, fn, s0, s1):
        got = real(self, fn, s0, s1)
        cuts.append((self.h, got))
        return got

    monkeypatch.setattr(updaters._Lists, "cut", cut)
    d, s = _halving(form)
    s.to_wire()
    assert cuts and all(h is d and got is not None and got[0].item is not None for h, got in cuts)


def _halve_fill(m):
    m.set_fill(opacity=m.get_stroke_opacity() / 2)


def _copy_fill(m):
    m.set_stroke(opacity=m.get_fill_opacity())


def test_an_off_list_write_seeding_a_later_recurrence_is_refused_by_clause_5(emitting):
    """`_halve_fill` alone is stateless, so over the wait, while `d` is off the lists, it would
    be emitted and zero the fill; from `Add`'s start the pair halves from that zero, where
    Manim, which calls no updater of `d` while it is off, starts it from fill 1. The pair is in
    force together over part of `_halve_fill`'s attachment only: refused."""
    d = dot("d").set_stroke(opacity=0)
    d.add_updater(_halve_fill)
    s = scene(timeline=Sequential(Wait(1), AddUpdater(d, _copy_fill, index=0), Add(d, run_time=1)))
    _refused(s, 5, r"traced with (the updater )?_copy_fill, in force with it on <Dot key='d'> as Manim runs them "
                   r"together, it is stateful \(together they read Dot\['d'\]'s \w+_opacity, which they write\), "
                   r"and they are in force together over part of its attachment only")


def test_a_recurrence_attached_at_once_by_items_starts_from_its_objects_entry(emitting, pld_ir, tmp_path):
    """The same pair, both attached at `Add`'s start: one window, nothing written while `d` is
    off, so the fill halves from 1 (one frame behind from the entry, the named first-write
    difference)."""
    d = dot("d").set_stroke(opacity=0)
    s = scene(timeline=Sequential(Wait(1), AddUpdater(d, _copy_fill), AddUpdater(d, _halve_fill),
                                  Add(d, run_time=1)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    fill = [ev.prop("d", "fill_opacity", k)[0] for k in range(2 * FPS + 1)]
    assert fill == pytest.approx([1.0] * (FPS + 1) + [0.5 ** k for k in range(1, FPS + 1)], abs=1e-12)


def _seeding(on_from_start: bool):
    """A stateless fill write attached at the scene's start, then a stateful stroke write that
    reads the fill, ahead of it in Manim's list, from `Add`'s start."""
    d = dot("d").set_stroke(opacity=0.5)
    d.add_updater(lambda m: m.set_fill(opacity=0.25))
    grow = AddUpdater(d, lambda m: m.set_stroke(opacity=m.get_stroke_opacity() * m.get_fill_opacity() + 0.1),
                      index=0)
    return d, scene(*([d] if on_from_start else []), timeline=Sequential(Wait(1), grow, Add(d, run_time=1)))


def test_a_stateless_write_off_the_lists_seeding_a_stateful_one_is_refused_by_clause_5(emitting):
    """The fill write, stateless, would be emitted over the wait while `d` is off; the stroke
    write, cut to the lists, would start from that fill, which Manim never wrote there."""
    _, s = _seeding(False)
    _refused(s, 5, r"it is stateful, and its write of Dot\['d'\]'s stroke_opacity \(at .*\) reads Dot\['d'\]'s "
                   r"fill_opacity, which .* writes \(at .*\) from the scene's start while <Dot key='d'> is not "
                   r"proved on the scene's lists")


def test_a_stateless_write_on_the_lists_before_a_stateful_one_builds(emitting, pld_ir, tmp_path):
    """`d` on the lists from the start: Manim calls the fill write over the wait too."""
    _, s = _seeding(True)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.prop("d", "fill_opacity", FPS)[0] == pytest.approx(0.25, abs=1e-12)


def test_a_recurrence_cleared_and_attached_again_over_an_off_list_wait_starts_from_the_entry(emitting, pld_ir,
                                                                                                tmp_path):
    """The halving pair cleared at the wait's end and attached again at `Add`'s start: two
    attachment windows, not one span, so the first, wholly while `d` is off, steps nothing, and
    the stroke halves from `Add`'s start as the pinned single attachment does
    (`test_feedback_across_one_carriers_updaters_is_cut_to_the_lists_as_one_updater_is`)."""
    d = dot("d").set_stroke(opacity=1)
    f = lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2)  # noqa: E731
    g = lambda m: m.set_stroke(opacity=m.get_fill_opacity())  # noqa: E731
    d.add_updater(f)
    d.add_updater(g)
    s = scene(timeline=Sequential(Wait(1), ClearUpdaters(d), AddUpdater(d, f), AddUpdater(d, g), Add(d, run_time=1)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    got = [ev.prop("d", "stroke_opacity", k)[0] for k in range(2 * FPS + 1)]
    assert got == pytest.approx([1.0] * (FPS + 1) + [0.5 ** k for k in range(1, FPS + 1)], abs=1e-12)


def test_a_recurrence_across_a_return_is_refused(emitting):
    """The pair's one window meets two spans of `d` on the lists: cut to the lists it is the
    return refusal, as one stateful updater's is."""
    d = dot("d").set_stroke(opacity=1)
    d.add_updater(_halve_fill)
    d.add_updater(_copy_fill)
    with pytest.raises(UpdaterRefused, match=r"covers <Dot key='d'> leaving the scene at the end of FadeOut at .* and "
                                             r"coming back at the start of FadeIn at "):
        scene(d, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5), _on(d), Wait(0.5))).to_wire()


def test_segments_keep_attachment_windows_apart_across_a_clear(emitting, monkeypatch):
    """`_segments` keeps a clear and a reattachment of the same updaters at one point as two
    segments, each inside its windows, so `_Lists.cut` meets a window for each."""
    seen = []
    real = updaters._segments

    def segments(compiler, clock, h, timed):
        got = real(compiler, clock, h, timed)
        seen.append(got)
        return got

    monkeypatch.setattr(updaters, "_segments", segments)
    d = dot("d").set_stroke(opacity=1)
    f = lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2)  # noqa: E731
    g = lambda m: m.set_stroke(opacity=m.get_fill_opacity())  # noqa: E731
    d.add_updater(f)
    d.add_updater(g)
    scene(timeline=Sequential(Wait(1), ClearUpdaters(d), AddUpdater(d, f), AddUpdater(d, g),
                              Add(d, run_time=1))).to_wire()
    (segs, windows), = seen
    assert len(segs) == 2 and len(windows) == 4


def test_a_no_dt_recurrence_over_a_lone_wait_steps_every_frame(emitting, pld_ir, tmp_path):
    """A named difference of the default clock (`docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md`):
    it keeps true time and steps the updater every frame of a lone `Wait`, where Manim's
    wait, static, calls it on none."""
    d = dot("d")
    d.add_updater(lambda m: m.shift(C.RIGHT * 0.1))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert x(ev, "d", k) == pytest.approx(0.1 * k, abs=1e-12)


@pytest.mark.parametrize("when", ["during", "later_move", "reverse"])
@pytest.mark.usefixtures("suspending")
def test_persistent_transform_updater_does_not_direct_the_read_to_its_target(when):
    from palladion.morph import Transform

    src, tgt = _ends()
    e = dot("e")
    e.add_updater(_chaser(src) if when == "during" else _follower(src))
    play = Transform(src, tgt, reverse_rate_function=when == "reverse")
    later = {"during": [], "later_move": [src.animate.shift(C.RIGHT)], "reverse": [Wait(0.5)]}
    with pytest.raises(UpdaterRefused) as error:
        scene(src, e, timeline=Sequential(play, *later[when])).to_wire()
    message = str(error.value)
    assert "Transform(" in message and "morphed shape" in message and "cannot represent" in message
    assert "instead" not in message and "Attach " not in message
