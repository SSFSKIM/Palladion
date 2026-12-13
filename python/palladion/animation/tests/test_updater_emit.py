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
import inspect
import itertools
import os
import queue
import random
import re
import struct
import sys
import threading
import types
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


def test_a_follower_attached_after_its_leader_reads_it_at_the_same_frame(emitting, steps, pld_ir, tmp_path):
    """Manim updates the scene's objects in the order they were added: the follower's step
    reads the leader stepped at that frame (V1's read rule, by the updaters' keys)."""
    d, sq = dot("d"), Square(0.5)
    sq.node.key = "sq"
    d.add_updater(mover())
    sq.add_updater(lambda m: m.move_to(d))
    ev = golden.Evaluated(pld_ir, scene(d, sq, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert x(ev, "sq", k) == pytest.approx(x(ev, "d", k), abs=1e-12)
    keys = [u.key for n, _, _, u, _ in steps]
    assert keys == sorted(keys) and [n.key for n, *_ in steps] == ["d", "sq"]


def test_two_updaters_of_one_handle_are_one_call_in_attach_order(emitting, steps, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(mover(4.0))
    d.add_updater(mover(1.0))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert len(on(steps, d.node)) == 1
    assert x(ev, "d", FPS) == pytest.approx(5.0, abs=1e-12)


def test_two_handles_writing_one_property_are_one_clip_of_their_steps(emitting, steps, pld_ir, tmp_path):
    a, lab = dot("a"), dot("lab")
    a.add_updater(lambda m, dt: lab.shift(C.RIGHT * dt))
    lab.add_updater(lambda m, dt: m.shift(C.UP * dt))
    ev = golden.Evaluated(pld_ir, scene(a, lab, timeline=Sequential(Wait(1))), tmp_path)
    (clip,) = on(steps, lab.node)
    assert len(clip[4]) == 2
    assert ev.prop("lab", "translation", FPS)[:2] == pytest.approx([1.0, 1.0], abs=1e-12)


def test_writers_of_one_property_not_one_after_the_other_are_refused(emitting):
    a, b, lab = dot("a"), dot("b"), dot("lab")
    a.add_updater(lambda m, dt: lab.shift(C.RIGHT * dt))
    b.add_updater(mover())
    lab.add_updater(lambda m, dt: m.shift(C.UP * dt))
    with pytest.raises(UpdaterRefused, match=r"^the updater at test_updater_emit\.py:\d+ \(on <Dot key='lab'>\) and "
                                             r"the updater at test_updater_emit\.py:\d+ \(on <Dot key='lab'>\) both "
                                             r"write Dot\['lab'\]'s translation in one frame, .* Write translation of "
                                             r"Dot\['lab'\] in one updater\.$"):
        scene(a, b, lab, timeline=Sequential(Wait(1))).to_wire()
    a, b, lab = dot("a"), dot("b"), dot("lab")
    b.add_updater(mover())
    lab.add_updater(lambda m, dt: (m.shift(C.RIGHT * dt), m.shift(C.UP * dt)))
    scene(a, b, lab, timeline=Sequential(Wait(1))).to_wire()


class _Held:  # a library's object: what it holds is not rebound
    pass


_Held.__module__ = "numpy"


def test_a_handle_reached_through_a_librarys_object_is_refused_and_the_remedy_builds(emitting):
    d, e = dot("d"), dot("e")
    held = _Held()
    held.e = e
    d.add_updater(lambda m, dt: held.e.shift(C.RIGHT * dt))
    with pytest.raises(UpdaterRefused, match=r"^the updater at test_updater_emit\.py:\d+ changes Dot\['e'\]'s "
                                             r"points through a name the emitter does not follow .* Give the "
                                             r"updater the handle of Dot\['e'\] through a closure\.$"):
        scene(d, e, timeline=Sequential(Wait(0.5))).to_wire()
    d, e = dot("d"), dot("e")
    d.add_updater(lambda m, dt: e.shift(C.RIGHT * dt))
    scene(d, e, timeline=Sequential(Wait(0.5))).to_wire()


def test_state_kept_in_python_other_than_a_number_is_refused_and_the_remedy_builds(emitting):
    d = dot("d")
    hist = []

    def step(m, dt):
        hist.append(dt)
        m.set_x(len(hist) * 0.4)

    d.add_updater(step)
    with pytest.raises(UpdaterRefused, match=r"^the updater step keeps state in Python between frames \(hist\), .* "
                                             r"Keep hist on a ValueTracker, read with get_value\(\) and advanced "
                                             r"with increment_value\(\)\.$"):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert hist == []
    d, hist = dot("d"), ValueTracker(0.0)

    def step(m, dt):
        hist.increment_value(1.0)
        m.set_x(hist.get_value() * 0.4)

    d.add_updater(step)
    scene(d, hist, timeline=Sequential(Wait(0.5))).to_wire()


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
def test_a_random_draw_in_an_updater_is_refused_at_its_line_and_the_remedy_builds(emitting, case):
    """A draw is traced once, at the compile, and would be held for every frame, where
    Manim draws again each frame: refused at its line, whatever the generator (the module
    functions of `random` and `numpy.random`, a `Generator`, `RandomState` or `Random`
    held in a closure or on a helper, seeded too), before it draws."""
    _, step, gen, name = _draws()[case]
    code = getattr(step, "__func__", step).__code__
    line = code.co_firstlineno + (code.co_name != "<lambda>")  # a method's draw is on its first line of code
    d = dot("d")
    d.add_updater(step)
    before = _state(gen)
    with pytest.raises(UpdaterRefused, match=(
            rf"^{_upd(step)} draws a random value at test_updater_emit\.py:{line} \({re.escape(name)}\): its step "
            r"is traced once, at the compile, so the value drawn there would be held for every frame, where Manim "
            r"draws a new one each frame\. " + re.escape(REMEDY) + "$")):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert _state(gen) == before  # refused before it drew
    _drawn_before(dot("d"), 0.5).to_wire()


REMEDY = ("Draw the values before the timeline into SampledTable(0, T, values), one for each frame of the T seconds "
          "the updater runs and one more, and read them in the updater with sampled(table, t), t the seconds it has "
          "counted (t += dt).")
REMEDY_WITHOUT_DT = ("Draw the values before the timeline into SampledTable(0, T, values), one for each frame of "
                     "the T seconds the updater runs and one more, and read them in the updater, given a dt "
                     "parameter, with sampled(table, t), t the seconds it has counted (t += dt).")


def _drawn_before(d, T, values=None):
    """The remedy as worded (`REMEDY`), on `d` over a wait of `T` seconds."""
    from palladion.expr import SampledTable, sampled

    if values is None:
        values = np.random.default_rng(7).normal(size=round(T * FPS) + 1)
    table, counted = SampledTable(0, T, values), {"t": 0.0}

    def jitter(m, dt):
        counted["t"] += dt
        m.set_x(sampled(table, counted["t"]))

    d.add_updater(jitter)
    return scene(d, timeline=Sequential(Wait(T)))


def test_the_remedy_for_a_draw_steps_through_the_values_drawn_before(emitting, pld_ir, tmp_path):
    """Frame k shows the k-th value drawn, as Manim's k-th call draws its k-th."""
    values = np.random.default_rng(7).normal(size=FPS + 1)
    ev = golden.Evaluated(pld_ir, _drawn_before(dot("d"), 1.0, values), tmp_path)
    for k in range(1, FPS + 1):
        assert x(ev, "d", k) == pytest.approx(values[k], abs=1e-9)


# -- an iterator the updater holds: refused by name at the capture, before it moves ---------

TABLE_REMEDY = ("Put the values before the timeline into SampledTable(0, T, values), one for each frame of the T "
                "seconds the updater runs and one more, and read them in the updater{dt} with sampled(table, t), t "
                "the seconds it has counted (t += dt).")


def _held_refusal(fn, label, what, line, dt=True) -> str:
    return (rf"^{_upd(fn)} holds {re.escape(label)}, {re.escape(what)}, at test_updater_emit\.py:{line}: a step "
            r"would advance it, and the step is traced once, at the compile, so a value taken from it there would be "
            r"held for every frame, where Manim's call takes the next one each frame\. "
            + re.escape(TABLE_REMEDY.format(dt="" if dt else ", given a dt parameter,")) + "$")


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
    """The step is traced once, at the compile, so a value taken from an iterator the
    updater holds would be held for every frame, where Manim's call takes the next one each
    frame: wherever the capture meets one it is refused by name, before anything copies,
    walks or probes it, and the author's iterator does not move."""
    d, files = dot("d"), []
    try:
        step, label, what, line, following = _held_routes()[route](d, tmp_path, files)
        d.add_updater(step)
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
    """A handle whose class has `__next__` is refused where its view is made or given,
    which every path to it passes (the argument's, a bound `self`'s attribute, a view it
    is handed such as `mob.live`, a capture), before the view, which inherits the
    `__next__`, is stepped; the author's object does not move."""
    values = iter([1.0, 2.0])
    if path == "argument":
        held = d = _next_dot("d", values)

        def step(m, dt):  # <-
            m.set_x(next(m))

        fn, line = step, _marked(step)
    else:
        held, d = _next_dot("o", values), dot("d")
        fn, line = _Follower(held if path == "through_self" else held.live).step, _marked(_Follower.step)
    d.add_updater(fn)
    with pytest.raises(UpdaterRefused, match=_held_refusal(fn, repr(held), "a NextDot, whose class has __next__",
                                                           line)):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert next(held) == 1.0


def test_the_updater_named_is_the_one_holding_the_iterator(emitting):
    """Two updaters traced as one call: the refusal names the second, which holds the
    iterator, and words the remedy for its parameters (no dt)."""
    gen = _ones()

    def take(m):
        m.set_x(next(gen))  # <-

    d = dot("d")
    d.add_updater(mover())
    d.add_updater(take)
    with pytest.raises(UpdaterRefused, match=_held_refusal(take, "gen", "a generator", _marked(take), dt=False)):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert next(gen) == 1.0


def test_the_remedy_for_an_iterator_builds(emitting):
    """The refusal's remedy, as worded: the values before the timeline in a SampledTable,
    read at the seconds the updater counts (its values step as `test_the_remedy_for_a_draw_
    steps_through_the_values_drawn_before` shows)."""
    _drawn_before(dot("d"), 0.5, [float(v) for v in range(round(0.5 * FPS) + 1)]).to_wire()


def test_a_list_iterated_afresh_each_call_and_a_handles_list_read_twice_still_trace(emitting, pld_ir, tmp_path):
    """No iterator is held: a list iterated afresh at each call is Manim's same values
    each frame, and a second read of a handle's list attribute is the first's copy."""
    values = [0.5, 0.25]
    d = dot("d")
    d.xs = [0.5]

    def step(m, dt):
        total = 0.0
        for v in values:
            total += v
        if m.xs is m.xs:
            m.shift(C.RIGHT * (total + m.xs[0]) * dt)

    d.add_updater(step)
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert x(ev, "d", FPS) == pytest.approx(1.25, abs=1e-9)
    assert d.xs == [0.5]


def test_a_write_only_file_the_updater_writes_to_still_traces(emitting, tmp_path):
    """A file open only for writing consumes nothing when written to, through itself or a
    method bound to it: not refused."""
    with open(tmp_path / "log.txt", "w") as f:
        log = f.write

        def step(m, dt):
            f.write("step\n")
            log("again\n")
            m.shift(C.RIGHT * dt)

        d = dot("d")
        d.add_updater(step)
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_stderr_the_updater_prints_to_still_traces(emitting):
    """The process's stderr, written to, consumes nothing: not refused. (`sys.__stderr__`:
    under pytest `sys.stderr` is a capture file opened for reading too.)"""
    import sys

    err = sys.__stderr__

    def step(m, dt):
        print("", end="", file=err)
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_an_arrays_flat_iterator_is_read_as_a_constant(emitting, pld_ir, tmp_path):
    """numpy's iterators are a library's, not refused: `flat[0]` is a constant read, as
    before, and the flat iterator does not move."""
    arr = np.array([[0.75, 2.0]])
    flat = arr.flat

    def step(m, dt):
        m.set_x(float(flat[0]))

    d = dot("d")
    d.add_updater(step)
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert x(ev, "d", FPS) == pytest.approx(0.75, abs=1e-9)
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


def test_an_updater_without_dt_is_told_to_take_one_and_the_remedy_builds(emitting):
    def jitter(m):
        m.set_x(random.uniform(-1.0, 1.0))

    d = dot("d")
    d.add_updater(jitter)
    with pytest.raises(UpdaterRefused, match=re.escape(REMEDY_WITHOUT_DT) + "$"):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    _drawn_before(dot("d"), 0.5).to_wire()  # given a dt parameter, as worded


def test_making_or_moving_a_generator_draws_nothing(emitting):
    rng = np.random.default_rng(3)

    def step(m, dt):
        rng.spawn(1)
        rng.bit_generator.jumped()
        np.random.PCG64(1).advance(5)
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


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
    with pytest.raises(UpdaterRefused, match=rf"^the updater tint draws a random value at "
                                             rf"test_updater_emit\.py:{line} \(random\.choice\): "):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()


def test_reading_and_seeding_a_generator_draws_nothing(emitting):
    rng = np.random.default_rng(3)

    def step(m, dt):
        random.getstate()
        rng.bit_generator.state  # noqa: B018 (a read)
        m.shift(C.RIGHT * dt)

    d = dot("d")
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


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


def test_remove_updater_during_the_scene_matches_a_fresh_bound_method(emitting, steps, pld_ir, tmp_path):
    class Rover(Dot):
        def roll(self, m, dt):
            m.shift(C.RIGHT * 4 * dt)

    r = Rover()
    r.node.key = "r"
    s = scene(r, timeline=Sequential(Wait(0.5), AddUpdater(r, r.roll), Wait(0.5), RemoveUpdater(r, r.roll),
                                     Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert x(ev, "r", 10) == pytest.approx(2.0, abs=1e-12) and x(ev, "r", 15) == pytest.approx(2.0, abs=1e-12)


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


@pytest.mark.parametrize("where", ["Parallel", "Succession", "LaggedStart", ".at"])
def test_an_item_off_the_roots_sequential_is_refused_and_the_remedy_builds(emitting, where):
    d = dot("d")
    item = AddUpdater(d, mover())
    inner = {"Parallel": lambda: Parallel(Wait(0.5), item), "Succession": lambda: Succession(Indicate(d), item),
             "LaggedStart": lambda: LaggedStart(Indicate(d), item), ".at": lambda: item.at(0.5)}[where]()
    with pytest.raises(UpdaterRefused, match=rf"^AddUpdater\(.*, move\) at .*(inside {where}|placed with \.at)"
                                             rf".*\. Put AddUpdater\(.*, move\) between two children of the "
                                             rf"scene's root Sequential\.$"):
        scene(d, timeline=Sequential(Wait(0.5), inner, Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), AddUpdater(d, mover()), Wait(0.5))).to_wire()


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
                                             r"is attached, which this build does not write between two plays yet\. "
                                             r"Write AddUpdater\(.*, move\) without call_updater=True\.$"):
        AddUpdater(d, f, call_updater=True)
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
        m.rotate(dt, axis=C.UP)

    sq.add_updater(tilt)
    with pytest.raises(NotImplementedError) as e:
        scene(sq, timeline=Sequential(Wait(0.5))).to_wire()
    assert str(e.value).startswith("the updater tilt calls rotate at test_updater_emit.py:")
    assert ".animate" not in str(e.value)


def test_an_object_never_on_the_scene_is_not_updated(emitting, steps):
    d, e = dot("d"), dot("e")
    d.add_updater(mover())
    scene(e, timeline=Sequential(Wait(1))).to_wire()
    assert steps == []


def test_state_kept_in_python_steps_once_a_frame(emitting, steps, pld_ir, tmp_path):
    """AD13's case 2: state outside the mobject (here a dict, as the golden's `_stepper`)
    is a value of its own, stepped once a frame under the default clock."""
    d = dot("d")
    state = {"x": 0.0}

    def step(m, dt):
        state["x"] += 4.0 * dt
        m.set_x(state["x"])

    d.add_updater(step)
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(FPS + 1):
        assert x(ev, "d", k) == pytest.approx(0.4 * k, abs=1e-9) or k == 0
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
def test_a_number_kept_on_the_handle_or_a_librarys_object_steps_and_is_left_as_it_was(keep, emitting, steps):
    d = dot("d")
    d.add_updater(keep(d))
    before = _kept(d)
    scene(d, timeline=Sequential(Wait(1))).to_wire()
    assert len(on(steps, d.node)) == 1 and sum(s[1] == "value" for s in steps) == 1
    assert _kept(d) == before and before[0] in (None, 0.0)


@pytest.mark.parametrize("keep", KEPT, ids=lambda f: f.__name__[1:])
def test_a_number_kept_on_the_handle_or_a_librarys_object_steps_once_a_frame(keep, emitting, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(keep(d))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    for k in range(1, FPS + 1):
        assert x(ev, "d", k) == pytest.approx(0.4 * k, abs=1e-9)



def test_a_list_on_the_handle_grown_is_refused_and_left_as_it_was(emitting):
    """The trace reads a container on a handle's attribute as its copy, as a cell's: a list
    grown there is state the emitter refuses (a number kept there is stepped, `KEPT`)."""
    d = dot("d")
    d.history = []
    d.add_updater(lambda m, dt: (m.history.append(dt), m.set_x(len(m.history))))
    with pytest.raises(UpdaterRefused, match=r"keeps state in Python between frames \(history\)"):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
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
ARRAY_KEPT = (r"keeps state in Python between frames \(.*\), which a step clip carries only where it is a number: "
              r"each frame's step is traced once, at the compile\. Keep each component of .* on its own "
              r"ValueTracker, read with get_value\(\) and advanced with increment_value\(\)\.$")


@pytest.mark.parametrize("keep", ARRAYS, ids=lambda f: f.__name__[1:])
def test_an_array_changed_in_place_is_refused_and_left_as_it_was(keep, emitting):
    d = dot("d")
    step, held = keep(d)
    d.add_updater(step)
    with pytest.raises(UpdaterRefused, match=ARRAY_KEPT):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert np.array_equal(held(), np.zeros(3))


def test_an_arrays_remedy_builds(emitting):
    d = dot("d")
    vx, vy = ValueTracker(0.0), ValueTracker(0.0)

    def step(m, dt):
        vx.increment_value(4.0 * dt)
        m.move_to((vx.get_value(), vy.get_value(), 0.0))

    d.add_updater(step)
    scene(d, vx, vy, timeline=Sequential(Wait(0.5))).to_wire()


@pytest.mark.parametrize("keep", [_number_on_the_handle, _number_on_a_bound_self], ids=["handle", "bound self"])
def test_a_number_kept_on_the_object_under_a_copying_play_is_the_floors(keep, suspending):
    """A play that copies the object suspends it, so a number kept on the object (or a bound
    `self`) there is a stateful write under a suspender: the floor's facts come first, and
    nothing offers the ValueTracker remedy, which the floor would refuse as well."""
    d = dot("d")
    s, _ = _fading(d, keep(d))
    with pytest.raises(UpdaterRefused, match=r"^the updater step, attached to .*, steps .* from state it carries from "
                                             r"frame to frame, and FadeOut at .* holds .*'s updaters: this build does "
                                             r"not yet place an updater's suspension under a play that holds its "
                                             r"object\.$"):
        s.to_wire()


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
    _driving(d, e)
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


def test_an_object_faded_out_for_good_stops_its_writes_and_its_state(suspending, placed, steps):
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    scene(d, e, timeline=Sequential(Wait(0.5), _off(d), Wait(0.5))).to_wire()
    assert len(on(steps, e.node)) == 1 and sum(s[1] == "value" for s in steps) == 1
    assert set(placed) == {(0, Fraction(3, 2))}


def test_the_span_ends_at_the_edge_the_model_gives(suspending, entering, placed):
    """A `Succession`'s remover member takes its object off at the Succession's end, as the
    model says: the span ends at the edge given, not at the member's end. Shown on a foreign
    write the lists cut (a stateless one: a stateful write under a `Succession`'s member is
    the floor's, below)."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))

    def place(m):
        e.set_x(1.0)

    d.add_updater(place)
    succ = Succession(FadeOut(d), Wait(0.5))
    root = Sequential(Wait(0.5), succ, Wait(0.5))
    E = schedule.Edge
    entering[d] = schedule.OnLists((schedule.Span(E(root.items[0], root, "begin"), E(succ, succ, "end")),), None)
    scene(d, e, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='e'>", "the updater drive", "<Dot key='d'>", "FadeOut")):
        scene(d, e, timeline=Sequential(Wait(0.5), Succession(FadeOut(d), Wait(0.5)), Wait(0.5))).to_wire()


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
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    root = Sequential(Wait(0.5), _off(d), Wait(0.5))
    entering[d] = schedule.OnLists((schedule.Span(schedule.Edge(root.items[0], root, "begin"), schedule.STOPPED),),
                                   schedule.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, e, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


def test_an_off_that_is_neither_none_nor_an_edge_is_stopped(suspending, entering, placed):
    """V3's read has its own `STOPPED`: any `off` that is not None and not an `Edge` is a
    span open at the stop, stepped on."""
    class Elsewhere:
        pass

    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    root = Sequential(Wait(0.5), _off(d), Wait(0.5))
    entering[d] = schedule.OnLists((schedule.Span(schedule.Edge(root.items[0], root, "begin"), Elsewhere()),),
                                   schedule.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, e, timeline=root).to_wire()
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


def test_a_follower_writing_another_object_is_cut_to_the_lists(suspending, placed, steps):
    t = _level()
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    d.add_updater(lambda m: e.set_x(t.get_value()))
    scene(t, d, e, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5))).to_wire()
    assert _clip(steps, e.node, placed) == (0, Fraction(3, 2))


def test_one_updater_gets_a_window_per_property_under_one_updater(suspending, entering, placed, steps):
    """One updater with a stateful write (`a`'s shift, from its own previous value) and a
    follower (`b`'s x): the first is cut at the exit the read knows, the second runs over the
    whole window, two clips over two intervals under one `Updater`. (An updater that takes
    `dt` makes every write of it stateful.)"""
    t = _level()
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    g = VGroup(a, b)
    w, fo = Wait(0.5), _off(g)
    root = Sequential(w, fo, Wait(0.5), _on(g), Wait(0.5))
    E = schedule.Edge
    g.add_updater(lambda m: (m[0].shift(C.RIGHT * 0.1), m[1].set_x(t.get_value())))
    entering[g] = schedule.OnLists((schedule.Span(E(w, root, "begin"), E(fo, fo, "end")),), STOP)
    scene(t, g, timeline=root).to_wire()
    assert _clip(steps, a.node, placed) == (0, Fraction(3, 2)) and _clip(steps, b.node, placed) == (0, Fraction(7, 2))
    assert next(s_ for s_ in steps if s_[0] is a.node)[3] is next(s_ for s_ in steps if s_[0] is b.node)[3]


def _stepping(d):
    st = {"x": 0.0}

    def upd(m, dt):
        st["x"] += dt
        m.move_to(C.RIGHT * 2 * st["x"])

    d.add_updater(upd)


def _counting(d):
    n = {"x": 0}

    def upd(m):
        n["x"] += 1
        m.set_x(0.2 * n["x"])

    d.add_updater(upd)


@pytest.mark.parametrize("keep", [_stepping, _counting], ids=["through dt", "no dt"])
def test_a_write_reading_kept_state_is_cut_with_it(keep, suspending, entering, placed, steps):
    """A write whose step reads state kept in Python is stateful, cut to the lists together
    with that state."""
    d, root, lists = _out_and_back()
    keep(d)
    entering[d] = lists
    scene(d, timeline=root).to_wire()
    state = next(i for i, s_ in enumerate(steps) if s_[1] == "value")
    assert placed[state] == (0, Fraction(3, 2)) and _clip(steps, d.node, placed) == (0, Fraction(3, 2))


@pytest.mark.parametrize("keep", [_stepping, _counting], ids=["through dt", "no dt"])
def test_a_write_reading_kept_state_follows_it_through_its_span(keep, suspending, entering, pld_ir, tmp_path):
    d, root, lists = _out_and_back()
    keep(d)
    entering[d] = lists
    ev = golden.Evaluated(pld_ir, scene(d, timeline=root), tmp_path)
    for k in range(1, 16):
        assert x(ev, "d", k) == pytest.approx(0.2 * k, abs=1e-9)  # f(st), st = 0.1 a frame; g(n), n = k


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
def test_a_captured_write_of_the_object_under_live_copies_is_refused(suspending, plays):
    """The interpolation overwrites what a captured write of the suspended object writes, so
    the write is held under `Indicate` (the golden's "incremental write through the captured
    name under Indicate"), under one play or under a remapped `Succession` member and a plain
    leaf after it: refused with its facts."""
    d = dot("d")
    d.add_updater(lambda m, dt: d.shift(C.RIGHT * 4 * dt))
    tl = (Sequential(Wait(0.5), Indicate(d), Wait(0.5)) if plays == "one" else
          Sequential(Wait(0.5), Succession(Indicate(d), rate_func=lambda p: p * p * (3 - 2 * p)), Wait(0.5), Indicate(d),
                     Wait(0.5)))
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater at @", "<Dot key='d'>", "Indicate")):
        scene(d, timeline=tl).to_wire()


def _shifting_a_member():
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    g = VGroup(a, b)
    a.add_updater(lambda m, dt: b.shift(C.RIGHT * 4 * dt))
    return a, b, scene(g, timeline=Sequential(Wait(0.5), Indicate(g), Wait(0.5)))


def test_a_captured_write_of_the_plays_animated_family_is_refused(suspending):
    """Held is told against the live play's animated family, not the carrier's: `b`, shifted
    through a captured name by its sibling's updater, is what `Indicate(g)` animates, so the
    write is held: refused with its facts."""
    _, b, s = _shifting_a_member()
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='b'>", "the updater at @", "<Dot key='a'>", "Indicate")):
        s.to_wire()


def _shifting_through_the_argument():
    """`a`'s updater shifts `b` through its argument (`m.other`): under `Indicate(a)`,
    Manim's copy of `a` holds a clone of `b`, whose changes the play's end drops."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.other = b
    a.add_updater(lambda m, dt: m.other.shift(C.RIGHT * 4 * dt))
    return a, b, scene(a, b, timeline=Sequential(Wait(0.5), Indicate(a), Wait(0.5)))


def test_an_argument_write_outside_the_plays_family_is_refused(suspending):
    """Manim's copy of `a` holds a clone of `b`, whose changes the play's end drops: the write
    is dropped under the play, refused with its facts."""
    _, b, s = _shifting_through_the_argument()
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='b'>", "the updater at @", "<Dot key='a'>", "Indicate")):
        s.to_wire()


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

def test_a_property_written_both_ways_is_refused_and_the_remedy_builds(suspending):
    """Stateless writes (a stateful write under the play is the floor's, first)."""
    d = dot("d")
    s, _ = _fading(d, lambda m: (m.set_x(1.0), d.set_y(1.0)))
    with pytest.raises(UpdaterRefused, match=r"Write translation through the updater's first parameter in every "
                                             r"write\.$"):
        s.to_wire()
    d = dot("d")
    s, _ = _fading(d, lambda m: (m.set_x(1.0), m.set_y(1.0)))
    s.to_wire()
    d = dot("d")
    s, _ = _fading(d, lambda m, dt: (m.shift(C.RIGHT * dt), d.shift(C.UP * dt)))
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='d'>", "the updater at @", "<Dot key='d'>",
                                                    "FadeOut")):
        s.to_wire()


def test_a_refusal_names_the_updater_whose_write_it_is(suspending):
    """Of a handle's updaters, traced together as one call, a refusal names the one that
    wrote what it refuses."""
    d = dot("d")

    def first(m):
        m.set_x(1.0)

    def second(m):
        d.set_y(1.0)

    d.add_updater(first)
    s, _ = _fading(d, second)
    with pytest.raises(UpdaterRefused, match=r"^the updater second writes "):
        s.to_wire()
    d, t, sq = dot("d"), ValueTracker(0.0), Square(0.5)

    def other(m):
        t.set_value(1.0)

    def move(m):
        m.set_x(1.0)

    d.add_updater(other)
    d.add_updater(move)
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to "):
        scene(d, t, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()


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


def test_an_animation_of_the_stepped_property_is_the_floors(suspending):
    """An animation beside a step that advances the property it writes is a stateful write
    under a suspender of its carrier: the floor's facts, and nothing else (the refusal that
    offered to play the animation before the attachment is gone: its remedy kept the
    suspender in the scene, which the floor refuses too)."""
    d = dot("d")
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to <Dot key='d'> at .*, steps <Dot key='d'>'s "
                                             r"translation from state it carries from frame to frame, and <Dot key='d'>"
                                             r"\.animate\.shift\(\.\.\.\) at .* holds <Dot key='d'>'s updaters"):
        scene(d, timeline=Sequential(d.animate.shift(C.RIGHT), Wait(0.5))).to_wire()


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


def _floor(written="<Dot key='x'>", upd="the updater _advance", h="<Dot key='x'>", g=None):
    """The refusal, facts only, of a stateful write under a suspender of its carrier `h`
    (`_refuse_held_state`); `g` the suspender named, any where None."""
    text = (f"{upd}, attached to {h} at @, steps {written}'s translation from state it carries from frame to frame, "
            f"and {g or '%G%'} at @ holds {h}'s updaters: this build does not yet place an updater's suspension under "
            "a play that holds its object.")
    return _site(text).replace(re.escape("%G%"), r"\w+")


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


def test_a_carriers_write_of_another_object_under_its_frozen_group_is_refused(suspending):
    """Frozen copies hold every write of the carrier's updater, its captured write of another
    object included: refused with its facts."""
    e, inc = dot("e"), dot("inc", (0.0, -1.0, 0.0))
    e.add_updater(lambda m, dt: inc.shift(C.RIGHT * dt))
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='inc'>", "the updater at @", "<Dot key='e'>",
                                                    "AnimationGroup")):
        scene(e, inc, timeline=Sequential(Wait(0.5), AnimationGroup(Indicate(e)), Wait(0.5))).to_wire()


def test_an_updater_beside_an_animation_of_what_it_writes_is_refused_and_the_remedy_builds(suspending):
    """An updater on `d` writes `e`'s place while `e.animate.shift(...)` plays and nothing
    holds `d`'s updaters: which of the two the frame shows is not decided here, so it is
    refused (the `beside` seam, raised on the real compile), and attaching the updater after
    the play builds."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))

    def place(m):
        e.move_to(C.RIGHT)

    d.add_updater(place)
    with pytest.raises(WAITING["beside"], match=_site(
            "the updater place, attached to <Dot key='d'> at @, writes <Dot key='e'>'s translation while "
            "<Dot key='e'>.animate.shift(...) at @ animates it, and nothing holds <Dot key='d'>'s updaters there: "
            "which of the two a frame shows is not decided here. Attach the updater place with AddUpdater("
            "<Dot key='d'>, place) after it.")):
        scene(d, e, timeline=Sequential(e.animate.shift(C.UP), Wait(0.5))).to_wire()
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))

    def place(m):  # noqa: F811
        e.move_to(C.RIGHT)

    scene(d, e, timeline=Sequential(e.animate.shift(C.UP), AddUpdater(d, place), Wait(0.5))).to_wire()


def test_the_beside_refusal_lists_every_play_that_writes_the_property(suspending):
    """Two shifts of `e` one after the other, an updater on `d` writing `e`'s place over
    both: both are listed, and attaching the updater after the last of them builds."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))

    def place(m):
        e.move_to(C.RIGHT)

    d.add_updater(place)
    with pytest.raises(WAITING["beside"], match=_site(
            "the updater place, attached to <Dot key='d'> at @, writes <Dot key='e'>'s translation while "
            "<Dot key='e'>.animate.shift(...) at @ and <Dot key='e'>.animate.shift(...) at @ animate it, and nothing "
            "holds <Dot key='d'>'s updaters there: which of the two a frame shows is not decided here. Attach the "
            "updater place with AddUpdater(<Dot key='d'>, place) after the last of them.")):
        scene(d, e, timeline=Sequential(e.animate.shift(C.UP), e.animate.shift(C.RIGHT), Wait(0.5))).to_wire()
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))

    def place(m):  # noqa: F811
        e.move_to(C.RIGHT)

    scene(d, e, timeline=Sequential(e.animate.shift(C.UP), e.animate.shift(C.RIGHT), AddUpdater(d, place),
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
    """Frozen, live-held and live-dropped writes alike, under any suspender of the carrier
    while the write is attached, whatever its length (a hold too short to take a frame
    included, since a pin can give it one), pinned or not, with the solve and without: the
    release resumes the updaters where it first finishes a suspender, which this build does
    not yet place, and the change that builds changes the author's picture, so no remedy is
    named. The shapes include the last reads' scenes (a sibling branch's `.until` that moves
    a live play's start; a brief hold a later `.until` stretches to a frame; a `Succession`'s
    member beside a frozen group that spans the play, through the argument, dropped and
    captured)."""
    _route(route, request, monkeypatch)
    write, timeline_of = HELD[shape]
    x_, y, hs = _live(write)
    written = "<Dot key='w'>" if write == "argument" else "<Dot key='x'>"
    with pytest.raises(UpdaterRefused, match=_floor(written)):
        scene(*hs, timeline=timeline_of(x_, y)).to_wire()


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


def _pinned_text(pins, written="<Dot key='x'>", upd="the updater at @", h="<Dot key='x'>"):
    """The refusal, facts only, of a stateless write split around holds on a pinned timeline."""
    return _site(f"{upd}, attached to {h} at @, writes {written}'s translation around the holds of {h}'s updaters on a "
                 f"timeline that carries {pins}: this build does not yet place an updater's suspension on a timeline "
                 "with .at or .until.")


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
def test_a_write_whose_path_the_trace_cannot_tell_is_refused_under_a_direct_live_play(
        suspending, route, request, monkeypatch):
    """The floor fails closed on the path: a step that writes x's translation through its
    argument and through a captured name in one call has no one path (`Write.path` None),
    so even a live animation that is a direct member of a root play, an `Indicate` before the
    attachment, holds it."""
    _route(route, request, monkeypatch)
    x_ = dot("x")

    def _both_ways(m, dt):
        m.shift(C.RIGHT * dt)
        x_.shift(C.RIGHT * dt)

    with pytest.raises(UpdaterRefused, match=_floor(upd="the updater _both_ways", g="Indicate")):
        scene(x_, timeline=Sequential(Indicate(x_), AddUpdater(x_, _both_ways), Wait(1))).to_wire()


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_stateless_write_split_on_a_pinned_timeline_is_refused(suspending, route, request, monkeypatch):
    """The last read's sibling-branch gap pair: a follower split around a frozen group on one
    branch while the other branch's `.until(5)` can reverse what the tree orders (it reached the
    timing solve as an infeasible request). Any `.at` or `.until` on the timeline refuses a
    stateless write split around holds, with its facts, on both routes."""
    _route(route, request, monkeypatch)
    x_, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x_.add_updater(lambda m: m.next_to(y, C.UP))
    tl = Sequential(Parallel(Sequential(Wait(1), _holding(x_, 1)), Sequential(Wait(0.5), _hold().until(5))), Wait(1))
    with pytest.raises(UpdaterRefused, match=_pinned_text("the .until of Hold at @")):
        scene(x_, y, timeline=tl).to_wire()


@pytest.mark.parametrize("play", ["FadeIn", "FadeOut", "Indicate", "animate", "Succession"])
def test_a_stateful_write_under_any_live_play_on_its_carrier_is_the_floors(suspending, play):
    """No exemption: four forms of the path classification (which write a play's copies
    carry) failed open under reading, so a stateful write under any suspender of its carrier,
    a direct live member of a root play included, is refused with the floor's facts."""
    x_ = dot("x")
    x_.add_updater(_advance)
    p = {"FadeIn": lambda: FadeIn(x_), "FadeOut": lambda: FadeOut(x_), "Indicate": lambda: Indicate(x_),
         "animate": lambda: x_.animate.set_opacity(0.5), "Succession": lambda: Succession(FadeIn(x_))}[play]()
    with pytest.raises(UpdaterRefused, match=r"^the updater _advance, attached to <Dot key='x'> at .*, steps <Dot "
                                             r"key='x'>'s translation from state it carries from frame to frame, and .* "
                                             r"holds <Dot key='x'>'s updaters: this build does not yet place"):
        scene(x_, timeline=Sequential(p, Wait(1))).to_wire()


def test_a_stateful_write_with_no_suspender_builds(suspending, steps):
    x_ = dot("x")
    x_.add_updater(_advance)
    scene(x_, timeline=Sequential(Wait(1), Wait(1))).to_wire()
    assert len(on(steps, x_.node)) == 1


# -- stateful by structure; the structural walk; routes under live copies --------------

_HELD = r"^.*, steps .* from state it carries from frame to frame, and .* holds .*'s updaters: this build does not yet place"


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


def test_a_follower_of_a_value_an_updater_writes_is_stateful(suspending):
    """A step reads what it reads at the previous frame, so a follower of a tracker an updater
    advances carries that frame's value: stateful, and the floor's under a holder."""
    t, d = _clock(), dot("d")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    with pytest.raises(UpdaterRefused, match=_HELD):
        scene(t, d, timeline=Sequential(Wait(0.5), Indicate(d), Wait(0.5))).to_wire()


@pytest.mark.parametrize("write", ["stateful", "stateless"])
def test_a_succession_naming_the_object_inside_a_group_refuses_every_write(suspending, write):
    """`Succession(Wait(1), group=d)` inside an `AnimationGroup`: V3's read finds no suspender
    of `d` there, the structural walk does (every item at any depth suspends what it names), so
    any write of `d`'s updaters, stateless too, is refused with its facts."""
    d = dot("d")
    d.add_updater(mover() if write == "stateful" else _placing())
    tl = Sequential(Wait(0.5), AnimationGroup(Succession(Wait(1), group=d)), Wait(0.5))
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to <Dot key='d'> at .*, writes <Dot "
                                             r"key='d'>'s translation, and Succession at .* names <Dot key='d'> inside a "
                                             r"group or a Succession, where this build does not read whether it holds"):
        scene(d, timeline=tl).to_wire()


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


_ROUTE = (r"^the updater step writes <Dot key='b'>'s translation, reached neither through its first parameter's family "
          r"nor through a closure variable or global naming <Dot key='b'> itself, while Indicate at .* plays on <Dot "
          r"key='a'>")


def test_a_write_through_a_held_list_under_live_copies_is_refused(suspending):
    """A bound method writing `self.targets[0]` outright, under `Indicate` on its object: the
    play's copies run a copy of the updater, which may reach a copy of what the list holds."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.add_updater(_Targets([b]).step)
    with pytest.raises(UpdaterRefused, match=_ROUTE):
        scene(a, b, timeline=Sequential(Indicate(a), Wait(0.5))).to_wire()


def test_a_write_through_an_attribute_read_first_by_another_updater_is_refused(suspending):
    """The author's object met first through a closure (an updater reading `driver.other`),
    then as a bound method's `self` writing `self.other` outright: the route is the object's
    attribute either way, not one the trace proves."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    driver = _Other(b)
    a.add_updater(lambda m: driver.other)
    a.add_updater(driver.step)
    with pytest.raises(UpdaterRefused, match=_ROUTE):
        scene(a, b, timeline=Sequential(Indicate(a), Wait(0.5))).to_wire()


@pytest.mark.parametrize("play", ["Indicate", "animate", "FadeIn"])
def test_a_captured_write_of_another_object_under_live_copies_is_the_floors(suspending, play):
    """A stateful write the updater makes to another object through a closure, w written by
    an updater on x, under a live play on x: the floor's, as is every stateful write whose
    carrier has a suspender (Manim calls the updater on each of the play's copies of x every
    frame, so its w moves once a copy a frame)."""
    x_, w = dot("x"), dot("w", (0.0, -2.0, 0.0))

    def _other(m, dt):
        w.shift(C.RIGHT * dt)

    x_.add_updater(_other)
    p = {"Indicate": lambda: Indicate(x_, run_time=0.5), "animate": lambda: x_.animate(run_time=0.5).shift(C.UP),
         "FadeIn": lambda: FadeIn(x_, run_time=0.5)}[play]()
    with pytest.raises(UpdaterRefused, match=r"^the updater _other, attached to <Dot key='x'> at .*, steps <Dot "
                                             r"key='w'>'s translation from state it carries from frame to frame"):
        scene(x_, w, timeline=Sequential(p, Wait(0.3))).to_wire()


def test_a_stateless_follower_under_a_group_shorter_than_its_play_builds(suspending, steps):
    """Case (d): a follower carries nothing past the group, follows again from its end, where
    Manim holds it to the play's end, and equals the release from there (a named difference):
    it builds, split around the group."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.next_to(y, C.UP))
    scene(x, y, timeline=_short(x, y)).to_wire()
    assert len(on(steps, x.node)) == 1


def test_a_captured_follower_split_around_a_live_play_shorter_than_its_play_builds(suspending, steps):
    """Case (live-follower): a captured follower of what `Indicate` animates carries nothing
    past the play member, follows again from its end, where Manim holds it to the play's end,
    and equals the release from there (the named difference of case (d), on the live path):
    it builds, split around `Indicate`: one clip, from its end."""
    x_, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x_.add_updater(lambda m: x_.next_to(y, C.UP))
    scene(x_, y, timeline=Sequential(Parallel(Indicate(x_, run_time=1), y.animate(run_time=2).shift(C.RIGHT)),
                                     Wait(1))).to_wire()
    assert len(on(steps, x_.node)) == 1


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
    to no frames: a captured stateful write held under it is refused with its facts all the
    same."""
    e = dot("e")
    e.add_updater(lambda m, dt: e.shift(C.RIGHT * dt))
    with pytest.raises(UpdaterRefused, match=_floor("<Dot key='e'>", "the updater at @", "<Dot key='e'>", "FadeIn")):
        scene(e, timeline=Sequential(Wait(0.5), Parallel(Succession(FadeIn(e, run_time=1), run_time=0.01),
                                                         Succession(FadeIn(e, run_time=1), run_time=0.01)),
                                     Wait(0.5))).to_wire()


def test_an_updater_that_refuses_a_step_of_twice_the_period_builds(suspending):
    """The probe that tells a timed write (twice the frame period) runs only on a write of
    the carrier's family: an updater that refuses so large a step, writing another object,
    builds."""
    other = dot("o")

    def place(m, dt):
        if dt > 1.5 * DT:
            raise ValueError("a step this large is not one of mine")
        other.set_x(1.0)

    e = dot("e")
    e.add_updater(place)
    scene(e, other, timeline=Sequential(Wait(0.5))).to_wire()


def test_live_is_declared_for_an_absolute_write_through_the_argument_only(suspending, monkeypatch):
    """V3's `Compiler.live(node, prop, item)` drops the play's own clip of the property: an
    absolute write through the argument overrides it in Manim, an increment adds to it
    (refused, not declared). The carrier's form (`prop` None) is declared for every live
    play on it: its updaters run through the play's copies. A stateful write under frozen
    copies is refused before anything is declared."""
    from palladion.timeline import compile as K

    told = []
    live = K.Compiler.live

    def record(self, node, prop, item):
        told.append((node, prop, item))
        live(self, node, prop, item)

    monkeypatch.setattr(K.Compiler, "live", record)
    d, other = dot("d"), dot("o", (0.0, 1.0, 0.0))
    s, a = _fading(d, lambda m: other.set_x(1.0))
    s.add(other)
    s.to_wire()
    assert told == [(d.node, None, a)]
    told.clear()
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
        with pytest.raises(UpdaterRefused, match="this build does not yet place an updater's suspension under a play "
                                                 "that holds its object"):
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
    return (f"{upd} at test_updater_emit.py:{line} calls {verb} on {obj} while it steps; the updaters' schedule is "
            "fixed when the scene is built, and Manim honours such a call from the next call.")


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
    assert str(got.value) == _edits(step.__code__.co_firstlineno + 2, verb, "<Dot key='d'>")
    assert d.__dict__["_updaters"] == before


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
    view), a member reached through the argument (a view the family makes), a bound
    `self`'s attribute (a stand-in's view), and a handle a library's object holds, which the
    trace does not rebind (the real handle, whose record the call would edit)."""
    _, on, step, reached, shown, verb = _edit_paths()[case]
    if verb == "remove_updater":
        reached.add_updater(_edited)
    on.add_updater(step)
    before = list(reached.__dict__.get("_updaters", []))
    code = getattr(step, "__func__", step).__code__
    shown_on = (on,) if any(x is reached for x in on.get_family()) else (on, reached)
    with pytest.raises(UpdaterRefused) as got:
        scene(*shown_on, timeline=Sequential(Wait(0.5))).to_wire()
    assert str(got.value) == _edits(code.co_firstlineno + 2, verb, shown)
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


def test_a_function_whose_closure_reaches_itself_is_refused_at_the_capture_and_the_remedy_builds(emitting):
    """A nested function that names itself holds itself in its closure, so the trace's copy
    of it would hold a copy of itself without end (a `RecursionError` before): refused at
    the capture by name. At the module's top level it names itself as a global and
    traces."""
    d = dot("d")

    def spiral(n):
        return 0.0 if n == 0 else 0.1 + spiral(n - 1)

    def step(m, dt):
        m.shift(C.RIGHT * spiral(3) * dt)

    d.add_updater(step)
    line = spiral.__code__.co_firstlineno
    with pytest.raises(UpdaterRefused) as got:
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    assert str(got.value) == (
        f"the updater step reaches spiral (defined at test_updater_emit.py:{line}), whose closure reaches spiral "
        "itself: the trace copies each function it reaches together with what its closure holds, so the copy of "
        "spiral would hold a copy of itself without end. Define spiral at the top level of its module, where it "
        "names itself as a global.")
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
    with pytest.raises(UpdaterRefused, match=r"^the updater step reaches step \(defined at test_updater_emit\.py:"
                                             r"\d+\), whose closure reaches step itself: "):
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()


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
    assert str(got.value) == _edits(line, "clear_updaters", "<Dot key='d'>")
    assert view.__dict__.get("_updaters", []) == before
    d.clear_updaters()
    assert [e.kind for e in updaters._events(d)] == ["clear"]


def test_a_verb_on_another_thread_while_a_trace_runs_is_not_refused(emitting):
    """The running traces are each thread's own: a call on a handle made by another thread
    while a step is being traced is a call in that thread's script, and is recorded."""
    d, other = dot("d"), dot("o")
    started, finished, got = threading.Event(), threading.Event(), []

    def worker():
        started.wait(30)
        try:
            other.add_updater(_edited)
            got.append(None)
        except Exception as e:  # noqa: BLE001 (the assertion names it)
            got.append(e)
        finished.set()

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        started.set()
        finished.wait(30)

    t = threading.Thread(target=worker)
    t.start()
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    t.join(30)
    assert got == [None]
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
    assert str(got.value) == _edits(outer.__code__.co_firstlineno + 3, "clear_updaters", "<Dot key='d'>",
                                    "the updater inner")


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


def test_a_step_that_holds_itself_in_a_container_it_closes_over_builds(emitting):
    """A container is copied once, before its items: a step reached again through a list it
    closes over ends there, and is copied as before."""
    d = dot("d")

    def step(m, dt):
        m.shift(C.RIGHT * len(chain) * dt)

    chain = [step]
    d.add_updater(step)
    scene(d, timeline=Sequential(Wait(0.5))).to_wire()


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
    assert str(got.value) == _edits(step.__code__.co_firstlineno + 2, "clear_updaters", "<Dot key='e'>")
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


def test_a_step_closing_over_a_deeply_nested_list_builds(emitting):
    """The capture copies a container's items by `value` itself, one Python frame for the
    item and one for its container per level: a step that closes over a list nested a few
    hundred levels deep (and only takes its length) builds under the default recursion
    limit."""
    d, tree = dot("d"), []
    for _ in range(_DEEP):
        tree = [tree]

    def step(m, dt):
        m.shift(C.RIGHT * len(tree) * dt)

    d.add_updater(step)
    limit = sys.getrecursionlimit()
    sys.setrecursionlimit(1000)  # the default, whatever the runner set
    try:
        scene(d, timeline=Sequential(Wait(0.5))).to_wire()
    finally:
        sys.setrecursionlimit(limit)
