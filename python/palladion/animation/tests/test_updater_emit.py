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
from palladion.animation import updaters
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


KEPT_ON_THE_OBJECT = (r"the updater step advances t, a number it keeps on .*, while a play copies .*: Manim clones "
                      r"the number for the play and drops the clone's changes at its end\. Keep t in a "
                      r"ValueTracker the updater reads through a closure\.$")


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
def test_a_number_kept_on_the_object_under_a_copying_play_is_refused_and_the_remedy_builds(keep, suspending):
    d = dot("d")
    s, _ = _fading(d, keep(d))
    with pytest.raises(UpdaterRefused, match=KEPT_ON_THE_OBJECT):
        s.to_wire()
    d, t = dot("d"), ValueTracker(0.0)

    def step(m, dt):
        t.increment_value(4.0 * dt)
        m.set_x(t.get_value())

    d.add_updater(step)
    scene(d, t, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5))).to_wire()


# -- on Manim's scene lists: where the model puts the object (V3's `on_lists`) ---------------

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
        got.update({k: updaters.on_lists(compiler, h) for k, h in objs.items()})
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
    E, S = updaters.Edge, updaters.Span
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
    scene(e, timeline=Sequential(Wait(0.5), Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    assert placed and set(placed) == {(1, Fraction(5, 2))}


def test_an_updater_set_up_at_the_start_on_an_object_faded_in_later(suspending, pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(mover())
    ev = golden.Evaluated(pld_ir, scene(timeline=Sequential(Wait(0.5), Wait(0.5), FadeIn(d), Wait(0.5))), tmp_path)
    assert [x(ev, "d", k) for k in (10, 15, 20)] == pytest.approx([0.0, 2.0, 4.0], abs=1e-9)


def test_an_add_updater_before_its_object_comes_on_starts_with_it(suspending, placed):
    d, f = dot("d"), mover()
    scene(timeline=Sequential(Wait(0.5), AddUpdater(d, f), Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    assert placed == [(1, Fraction(5, 2))]


def test_an_object_never_on_the_scene_writes_nothing_to_another(emitting, steps):
    d, e = dot("d"), dot("e")
    _driving(d, e)
    scene(e, timeline=Sequential(Wait(1))).to_wire()
    assert steps == []


def test_an_object_faded_out_for_good_stops_its_writes_and_its_state(suspending, placed, steps):
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    scene(d, e, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5))).to_wire()
    assert len(on(steps, e.node)) == 1 and sum(s[1] == "value" for s in steps) == 1
    assert set(placed) == {(0, Fraction(3, 2))}


def test_the_span_ends_at_the_edge_the_model_gives(suspending, entering, placed):
    """A `Succession`'s remover member takes its object off at the Succession's end, as the
    model says: the span ends at the edge given, not at the member's end."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    succ = Succession(FadeOut(d), Wait(0.5))
    root = Sequential(Wait(0.5), succ, Wait(0.5))
    E = updaters.Edge
    entering[d] = updaters.OnLists((updaters.Span(E(root.items[0], root, "begin"), E(succ, succ, "end")),), None)
    scene(d, e, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


RETURN = (r"^the updater move, attached to <Dot key='d'> at test_updater_emit\.py:\d+, covers <Dot key='d'> leaving "
          r"the scene at the end of FadeOut at test_updater_emit\.py:\d+ and coming back at the start of FadeIn at "
          r"test_updater_emit\.py:\d+: Manim calls the updater move while <Dot key='d'> is on, not while it is off, "
          r"and again from the return with the state it had when it left\. This build does not carry an updater "
          r"across a return\. Put AddUpdater\(<Dot key='d'>, move\) after FadeIn at test_updater_emit\.py:\d+, the "
          r"child of the scene's root Sequential that brings <Dot key='d'> back on for the last time, in place of "
          r"<Dot key='d'>\.add_updater\(move\) at test_updater_emit\.py:\d+\.$")


def test_an_updater_across_a_return_is_refused_and_the_remedy_builds(suspending, placed):
    d, f = dot("d"), mover()
    d.add_updater(f)
    with pytest.raises(UpdaterRefused, match=RETURN):
        scene(d, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d), AddUpdater(d, f), Wait(0.5))).to_wire()
    assert placed == [(3, Fraction(7, 2))]


def test_the_return_remedy_names_the_last_return_and_builds(suspending, placed):
    d, f = dot("d"), mover()
    d.add_updater(f)

    def plays(d, *after):
        return Sequential(Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d), Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d),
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
    stop = updaters.OnLists((), updaters.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    d, f = dot("d"), mover()
    d.add_updater(f)
    entering[d] = stop
    with pytest.raises(UpdaterRefused, match=STOPPED_FIRST):
        scene(timeline=Sequential(Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    d = dot("d")
    entering.clear()
    entering[d] = stop
    scene(timeline=Sequential(Wait(0.5), AddUpdater(d, f), FadeIn(d), Wait(0.5))).to_wire()
    assert placed == [(Fraction(1, 2), 2)]


def test_a_span_open_at_the_models_stop_steps_to_the_scenes_end(suspending, entering, placed):
    """The named difference past a stop: the model sees no exit after it, so the updater
    steps to its removal or the scene's end, through a `FadeOut` Manim stops it at."""
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    root = Sequential(Wait(0.5), FadeOut(d), Wait(0.5))
    entering[d] = updaters.OnLists((updaters.Span(updaters.Edge(root.items[0], root, "begin"), updaters.STOPPED),),
                                   updaters.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, e, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


def test_an_off_that_is_neither_none_nor_an_edge_is_stopped(suspending, entering, placed):
    """V3's read has its own `STOPPED`: any `off` that is not None and not an `Edge` is a
    span open at the stop, stepped on."""
    class Elsewhere:
        pass

    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    _driving(d, e)
    root = Sequential(Wait(0.5), FadeOut(d), Wait(0.5))
    entering[d] = updaters.OnLists((updaters.Span(updaters.Edge(root.items[0], root, "begin"), Elsewhere()),),
                                   updaters.ModelStops("the model does not port Thing at x.py:1", "stopped"))
    scene(d, e, timeline=root).to_wire()
    assert set(placed) == {(0, 2)}


# Membership per write: a stateful write (its step reads its old value or the frame period,
# or it advances state kept in Python) or a foreign one (outside the carrier's family) is cut
# to the lists; a stateless write of the carrier's own family is emitted over its whole window.
STOP = updaters.ModelStops("the model does not port Thing at x.py:1", "stopped")


def _out_and_back():
    """`d` faded out, then in again; the read knows the exit and stops before the return."""
    d = dot("d")
    w, fo = Wait(0.5), FadeOut(d)
    root = Sequential(w, fo, Wait(0.5), FadeIn(d), Wait(0.5))
    E = updaters.Edge
    return d, root, updaters.OnLists((updaters.Span(E(w, root, "begin"), E(fo, fo, "end")),), STOP)


def _clock():
    t = ValueTracker(0.0)
    t.node.key = "t"
    t.add_updater(lambda m, dt: m.increment_value(dt))
    return t


def _clip(steps_, node, placed_, prop="translation"):
    """The interval of `node`'s one clip of `prop`, in seconds, from `placed`."""
    k = [i for i, s_ in enumerate(steps_) if s_[0] is node and s_[1] == prop]
    assert len(k) == 1, k
    return placed_[k[0]]


def test_a_follower_out_and_back_past_a_stop_is_emitted_over_its_whole_window(suspending, entering, placed, steps):
    t = _clock()
    d, root, lists = _out_and_back()
    d.add_updater(lambda m, dt: m.set_x(t.get_value()))
    entering[d] = lists
    scene(t, d, timeline=root).to_wire()
    assert _clip(steps, d.node, placed) == (0, Fraction(7, 2))


def test_a_follower_out_and_back_past_a_stop_is_right_on_its_return(suspending, entering, pld_ir, tmp_path):
    t = _clock()
    d, root, lists = _out_and_back()
    d.add_updater(lambda m, dt: m.set_x(t.get_value()))
    entering[d] = lists
    ev = golden.Evaluated(pld_ir, scene(t, d, timeline=root), tmp_path)
    for k in (20, 25, 30, 35):
        assert x(ev, "d", k) == pytest.approx(ev.prop("t", "value", k)[0], abs=1e-12)


def test_a_follower_of_an_object_entering_after_a_stop_builds_over_its_whole_window(suspending, entering, placed,
                                                                                     steps):
    t = _clock()
    d = dot("d")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    entering[d] = updaters.OnLists((), STOP)
    scene(t, timeline=Sequential(Wait(0.5), FadeIn(d), Wait(0.5))).to_wire()
    assert _clip(steps, d.node, placed) == (0, 2)


def test_a_dt_holder_that_left_before_a_stop_does_not_step_after_it(suspending, entering, placed):
    d, root, lists = _out_and_back()
    d.add_updater(mover())
    entering[d] = lists
    scene(d, timeline=root).to_wire()
    assert placed == [(0, Fraction(3, 2))]


def test_a_follower_writing_another_object_is_cut_to_the_lists(suspending, placed, steps):
    t = _clock()
    d, e = dot("d"), dot("e", (0.0, 1.0, 0.0))
    d.add_updater(lambda m: e.set_x(t.get_value()))
    scene(t, d, e, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5))).to_wire()
    assert _clip(steps, e.node, placed) == (0, Fraction(3, 2))


def test_one_updater_gets_a_window_per_property_under_one_updater(suspending, entering, placed, steps):
    """One updater with a stateful write (`a`'s shift) and a follower (`b`'s x): the first is
    cut at the exit the read knows, the second runs over the whole window, two clips over two
    intervals under one `Updater`."""
    t = _clock()
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    g = VGroup(a, b)
    w, fo = Wait(0.5), FadeOut(g)
    root = Sequential(w, fo, Wait(0.5), FadeIn(g), Wait(0.5))
    E = updaters.Edge
    g.add_updater(lambda m, dt: (m[0].shift(C.RIGHT * dt), m[1].set_x(t.get_value())))
    entering[g] = updaters.OnLists((updaters.Span(E(w, root, "begin"), E(fo, fo, "end")),), STOP)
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
    scene(d, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5), FadeIn(d), AddUpdater(d, stepper),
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
    scene(d, timeline=Sequential(Wait(0.5), FadeOut(d), Wait(0.5))).to_wire()
    assert _clip(steps, d.node, placed, "stroke_width") == (0, Fraction(3, 2))
    assert _clip(steps, d.node, placed) == (0, 2)


def test_a_real_stop_of_the_model_is_quoted_by_its_fact(hooks, monkeypatch):
    """An empty animation group stops the model where Manim raises, and the scene builds;
    an object first faded in after it, with an updater set up at the start, is refused
    quoting the stop's own fact: a clause with no remedy of its own."""
    seen = []
    real = updaters.on_lists

    def spy(compiler, handle):
        got = real(compiler, handle)
        seen.append(got)
        return got

    monkeypatch.setattr(updaters, "on_lists", spy)
    d = dot("d")
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused) as e:
        scene(timeline=Sequential(AnimationGroup(run_time=1), FadeIn(d), Wait(0.5))).to_wire()
    fact = next(x.stop.fact for x in seen if x.stop is not None)
    assert f"({fact})" in str(e.value)
    assert not fact.endswith(".") and "Write" not in fact and "Put" not in fact


# -- under an animation on the object ---------------------------------------------------

def _fading(d, f=None):
    d.add_updater(f or mover())
    a = FadeOut(d)
    return scene(d, timeline=Sequential(Wait(0.5), a, Wait(0.5))), a


def test_live_copies_step_through_the_play_unsplit(suspending, steps, pld_ir, tmp_path):
    d = dot("d")
    s, _ = _fading(d)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 1
    for k in range(5, 15):
        assert x(ev, "d", k) == pytest.approx(0.4 * k, abs=1e-12)


def test_a_group_member_is_frozen_and_split_around_the_groups_span(suspending, steps, pld_ir, tmp_path):
    """V3's read answers a lagged group's member as the group, over the group's span: the
    object's step clips stop at the group's start and resume from its end."""
    d, o = dot("d"), dot("o", (0.0, -2.0, 0.0))
    d.add_updater(mover())
    g = LaggedStart(Indicate(d), FadeIn(o), lag_ratio=0.5)
    s = scene(d, timeline=Sequential(Wait(0.5), g, Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 2
    start, end = ev.spans[next(k for k in ev.spans if "LaggedStart" in k)] if any(
        "LaggedStart" in k for k in ev.spans) else (None, None)
    del start, end
    held = x(ev, "d", 5)
    assert held == pytest.approx(2.0, abs=1e-12)
    n = len(ev.frames) - 1
    assert x(ev, "d", n - 5) == pytest.approx(held, abs=1e-12)  # through the group's whole span
    assert x(ev, "d", n) == pytest.approx(held + 2.0, abs=1e-12)


def test_a_captured_write_of_the_object_is_frozen_under_live_copies(suspending, steps, pld_ir, tmp_path):
    """The golden's "incremental write through the captured name under Indicate": the
    interpolation overwrites what the updater writes of the suspended object, so it holds
    through the play and resumes from where it stood."""
    d = dot("d")
    d.add_updater(lambda m, dt: d.shift(C.RIGHT * 4 * dt))
    s = scene(d, timeline=Sequential(Wait(0.5), Indicate(d), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(on(steps, d.node)) == 2
    assert all(x(ev, "d", k) == pytest.approx(2.0, abs=1e-12) for k in range(5, 16))
    assert x(ev, "d", 20) == pytest.approx(4.0, abs=1e-12)


def test_a_split_around_two_suspensions_comes_out_in_timeline_order(classing, pld_ir, tmp_path):
    """The split's gaps in timeline order (V3's `suspension_spans` orders them): a captured
    write of the object is frozen under each play on it, the first a remapped `Succession`
    member (a non-linear rate), the second a plain leaf after it, and each piece resumes
    from the value the one before it held."""
    d = dot("d")
    d.add_updater(lambda m, dt: d.shift(C.RIGHT * 4 * dt))
    s = scene(d, timeline=Sequential(Wait(0.5), Succession(Indicate(d), rate_func=lambda p: p * p * (3 - 2 * p)),
                                     Wait(0.5), Indicate(d), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    # frames: wait 0-5, the Succession 5-15, wait 15-20, Indicate 20-30, wait 30-35 (fps 10)
    assert [x(ev, "d", k) for k in (5, 10, 15)] == pytest.approx([2.0] * 3, abs=1e-12)  # held through the first
    assert x(ev, "d", 20) == pytest.approx(4.0, abs=1e-12)  # resumed from 2.0 over the wait
    assert [x(ev, "d", k) for k in (25, 30)] == pytest.approx([4.0] * 2, abs=1e-12)  # held through the second
    assert x(ev, "d", 35) == pytest.approx(6.0, abs=1e-12)


def _shifting_a_member():
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    g = VGroup(a, b)
    a.add_updater(lambda m, dt: b.shift(C.RIGHT * 4 * dt))
    return a, b, scene(g, timeline=Sequential(Wait(0.5), Indicate(g), Wait(0.5)))


def test_a_captured_write_of_the_plays_animated_family_is_frozen(suspending, steps):
    """Frozen is told against the live play's animated family, not the carrier's: `b`,
    shifted through a captured name by its sibling's updater, is what `Indicate(g)`
    animates, so its clip is split around the play and the play's own change of it shows."""
    _, b, s = _shifting_a_member()
    s.to_wire()
    assert len(on(steps, b.node)) == 2


def test_a_captured_write_of_the_plays_animated_family_holds_through_it(suspending, pld_ir, tmp_path):
    _, b, s = _shifting_a_member()
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert x(ev, "b", 5) == pytest.approx(2.0, abs=1e-12)
    assert x(ev, "b", 20) == pytest.approx(4.0, abs=1e-12)


def _shifting_through_the_argument():
    """`a`'s updater shifts `b` through its argument (`m.other`): under `Indicate(a)`,
    Manim's copy of `a` holds a clone of `b`, whose changes the play's end drops."""
    a, b = dot("a"), dot("b", (0.0, 1.0, 0.0))
    a.other = b
    a.add_updater(lambda m, dt: m.other.shift(C.RIGHT * 4 * dt))
    return a, b, scene(a, b, timeline=Sequential(Wait(0.5), Indicate(a), Wait(0.5)))


def test_an_argument_write_outside_the_plays_family_is_split_around_the_play(suspending, steps):
    _, b, s = _shifting_through_the_argument()
    s.to_wire()
    assert len(on(steps, b.node)) == 2


def test_an_argument_write_outside_the_plays_family_holds_through_it(suspending, pld_ir, tmp_path):
    _, b, s = _shifting_through_the_argument()
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert all(x(ev, "b", k) == pytest.approx(2.0, abs=1e-12) for k in range(5, 16))
    assert x(ev, "b", 20) == pytest.approx(4.0, abs=1e-12)


def test_an_introducer_member_of_a_group_is_live_and_declared(suspending, steps, monkeypatch):
    """Manim leaves an introducer's object out of the group it suspends: where every member
    holding the object introduces it and no `group=` is given, its updaters run through the
    member's copies. A member that does not introduce it, or a given `group=`, freezes it."""
    from palladion.timeline import compile as K

    told = []
    live = K.Compiler.live

    def record(self, node, prop, item):
        told.append((node, prop, item))
        live(self, node, prop, item)

    monkeypatch.setattr(K.Compiler, "live", record)
    d, o = dot("d"), dot("o", (0.0, -1.0, 0.0))
    d.add_updater(mover())
    g = AnimationGroup(FadeIn(d), Indicate(o))
    scene(o, timeline=Sequential(Wait(0.5), g, Wait(0.5))).to_wire()
    assert len(on(steps, d.node)) == 1 and told == [(d.node, None, g)]
    for make in (lambda d: AnimationGroup(FadeIn(d), Indicate(d)), lambda d: AnimationGroup(FadeIn(d), group=d)):
        steps.clear()
        told.clear()
        d = dot("d")
        d.add_updater(mover())
        scene(d, timeline=Sequential(Wait(0.5), make(d), Wait(0.5))).to_wire()
        assert len(on(steps, d.node)) == 2 and told == []


# -- the three refusals, each with its remedy applied as worded ---------------------------

def test_a_property_written_both_ways_is_refused_and_the_remedy_builds(suspending):
    d = dot("d")
    s, _ = _fading(d, lambda m, dt: (m.shift(C.RIGHT * dt), d.shift(C.UP * dt)))
    with pytest.raises(UpdaterRefused, match=r"Write translation through the updater's first parameter in every "
                                             r"write\.$"):
        s.to_wire()
    d = dot("d")
    s, _ = _fading(d, lambda m, dt: (m.shift(C.RIGHT * dt), m.shift(C.UP * dt)))
    s.to_wire()


def test_a_refusal_names_the_updater_whose_write_it_is(suspending):
    """Of a handle's updaters, traced together as one call, a refusal names the one that
    wrote what it refuses."""
    d = dot("d")

    def first(m, dt):
        m.shift(C.RIGHT * dt)

    def second(m, dt):
        d.shift(C.UP * dt)

    d.add_updater(first)
    s, _ = _fading(d, second)
    with pytest.raises(UpdaterRefused, match=r"^the updater second writes "):
        s.to_wire()
    d, t, sq = dot("d"), ValueTracker(0.0), Square(0.5)

    def clock(m, dt):
        t.increment_value(dt)

    def move(m, dt):
        m.shift(C.RIGHT * dt)

    d.add_updater(clock)
    d.add_updater(move)
    with pytest.raises(UpdaterRefused, match=r"^the updater move, attached to "):
        scene(d, t, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()


def test_a_trace_that_parts_between_object_and_copy_is_refused_and_the_remedy_builds(suspending):
    d = dot("d")

    def upd(m, dt):
        if m is d:
            m.shift(C.RIGHT * dt)

    s, _ = _fading(d, upd)
    with pytest.raises(UpdaterRefused, match=r"Write the updater to do the same with a copy of .* as its first "
                                             r"parameter as with .* itself\.$"):
        s.to_wire()
    d = dot("d")
    s, _ = _fading(d, lambda m, dt: m.shift(C.RIGHT * dt))
    s.to_wire()


def test_an_animation_of_the_stepped_property_is_refused_and_the_remedy_builds(suspending):
    d = dot("d")
    f = mover()
    d.add_updater(f)
    a = d.animate.shift(C.RIGHT)
    with pytest.raises(UpdaterRefused, match=r"Play .* on .* before the updater move is attached\.$"):
        scene(d, timeline=Sequential(a, Wait(0.5))).to_wire()
    d = dot("d")
    scene(d, timeline=Sequential(d.animate.shift(C.RIGHT), AddUpdater(d, f), Wait(0.5))).to_wire()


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


def test_an_updater_on_a_replaced_source_across_its_play_is_refused_and_the_remedy_builds(suspending):
    d, sq = dot("d"), Square(0.5)
    d.add_updater(mover())
    with pytest.raises(UpdaterRefused, match=REPLACED):
        scene(d, timeline=Sequential(ReplacementTransform(d, sq), Wait(0.5))).to_wire()
    d, sq = dot("d"), Square(0.5)
    scene(d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(sq, mover()), Wait(0.5))).to_wire()


def test_an_updater_on_a_replaced_source_after_its_play_emits_nothing(suspending, steps):
    """The read knows the source left at the replacement's end: Manim never calls an updater
    attached to it after the play, and nothing is emitted."""
    d, sq = dot("d"), Square(0.5)
    scene(d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(d, mover()), Wait(0.5))).to_wire()
    assert steps == []


def test_a_follower_on_a_replaced_source_after_its_play_emits_nothing(suspending, steps):
    """A stateless follower too: the read knows the source left at the replacement's end."""
    t, d, sq = _clock(), dot("d"), Square(0.5)
    scene(t, d, timeline=Sequential(ReplacementTransform(d, sq), AddUpdater(d, lambda m: m.set_x(t.get_value())),
                                    Wait(0.5))).to_wire()
    assert not any(s_[0] is d.node for s_ in steps)


def test_an_updater_on_a_replaced_source_after_its_play_open_at_a_stop_is_refused_and_the_remedy_builds(
        suspending, entering):
    """Where the source's span is open at the model's stop, its window runs on past the
    play, and the refusal stands."""
    def stopped(entering, d, sq, attach):
        stop = updaters.ModelStops("the model does not port Thing at x.py:1", "stopped")
        root = Sequential(Wait(0.5), ReplacementTransform(d, sq), attach, Wait(0.5))
        entering.clear()
        entering[d] = updaters.OnLists((updaters.Span(updaters.Edge(root.items[0], root, "begin"), updaters.STOPPED),),
                                       stop)
        entering[sq] = updaters.OnLists((), stop)
        return scene(d, timeline=root)

    d, sq = dot("d"), Square(0.5)
    with pytest.raises(UpdaterRefused, match=REPLACED):
        stopped(entering, d, sq, AddUpdater(d, mover())).to_wire()
    d, sq = dot("d"), Square(0.5)
    stopped(entering, d, sq, AddUpdater(sq, mover())).to_wire()


# -- reads of what another node draws: refused where a stateful write keeps them ---------

def _site(text: str) -> str:
    """`text` as a whole message, each `@` a site of this file."""
    return "^" + re.escape(text).replace("@", r"test_updater_emit\.py:\d+") + "$"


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


def test_a_carriers_write_of_another_object_is_split_around_its_frozen_group(suspending, steps, pld_ir, tmp_path):
    """Frozen copies (a member of `AnimationGroup`): every clip of the carrier's updater is
    split around the group's span, its captured write of another object included, read
    through V3's `suspension_spans` for the carrier (`prop` None); that object holds through
    the group and resumes from where it stood."""
    e, inc = dot("e"), dot("inc", (0.0, -1.0, 0.0))
    e.add_updater(lambda m, dt: inc.shift(C.RIGHT * dt))
    s = scene(e, inc, timeline=Sequential(Wait(0.5), AnimationGroup(Indicate(e)), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    # frames: wait 0-5, the group 5-15, wait 15-20 (fps 10)
    assert len(on(steps, inc.node)) == 2
    assert [x(ev, "inc", k) for k in (5, 10, 15)] == pytest.approx([0.5] * 3, abs=1e-12)
    assert x(ev, "inc", 20) == pytest.approx(1.0, abs=1e-12)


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


def _held(n):
    """The hold refusal for the updater move on `e`, listing `n` groups."""
    groups = ", ".join(["AnimationGroup at @"] * (n - 1)) + " and AnimationGroup at @"
    return _site(f"the updater move, attached to <Dot key='e'> at @, is held by {groups}: these hold <Dot key='e'>'s "
                 "updaters, and this build places no hold over them. Put the animations listed in one Sequential, in the "
                 "order they should play, with no .at or .until on any of them.")


@pytest.mark.parametrize("case", ["pair", "three", "pinned", "pinned-overlap"])
def test_holds_the_scene_does_not_order_are_refused_listed_and_the_remedy_builds(suspending, case, pld_ir, tmp_path):
    """Groups that hold `e`'s updaters where the compile places no hold over them (their
    starts not proved equal): an overlapping pair, a cluster of three (two starting
    together and a later third), two anchored apart inside a `Parallel`, and two whose
    anchors overlap. Each is refused listing the groups; the groups put in one `Sequential`,
    in the order they should play, with no anchor, build and solve (evaluated). Refused even
    where the solve spans the cluster: Manim finishes every member of one play at the play's
    end (R3 of `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`), but the
    later group written as a `Succession`'s member is finished at its own end, a hand-off that
    resumes the updater before the cluster's latest end while the longer group still plays
    (R5, R1; `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/unplaced_holds.out`)."""
    lengths = {"pair": [2, 1], "three": [2, 2, 1], "pinned": [1, 1], "pinned-overlap": [2, 1]}[case]
    pins = {"pinned": [1, 3], "pinned-overlap": [1, 2]}.get(case)

    def groups(e, pinned):
        gs = [_holding(e, n) for n in lengths]
        return [g.at(t) for g, t in zip(gs, pins)] if pinned and pins else gs

    e = dot("e")
    e.add_updater(mover())
    gs = groups(e, True)
    inner = {"pair": lambda: Parallel(gs[0], Sequential(Wait(0.5), gs[1])),
             "three": lambda: Parallel(gs[0], gs[1], Sequential(Wait(0.5), gs[2]))}.get(case, lambda: Parallel(*gs))()
    with pytest.raises(UpdaterRefused, match=_held(len(gs))):
        scene(e, timeline=Sequential(inner, Wait(0.5))).to_wire()
    e = dot("e")
    e.add_updater(mover())
    ev = golden.Evaluated(pld_ir, scene(e, timeline=Sequential(Sequential(*groups(e, False)), Wait(0.5))), tmp_path)
    assert len(ev.frames) == FPS * (sum(lengths) + 0.5) + 1


# The scenes of `shorter_holder.py` and `shorter_holder_build.py` in
# `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`: x carries the updater, y moves for
# two seconds beside the holder, a wait follows.

def _advance(m, dt):
    m.shift(C.RIGHT * dt)


def _short(x, y, holder=None, shape="play"):
    """`Sequential(Parallel(holder, y's two-second move), Wait(1))`, the holder by default
    `AnimationGroup(Indicate(x, run_time=1))`; `shape` "own play" puts the holder in a play of
    its own (the refusal's remedy)."""
    g = holder if holder is not None else AnimationGroup(Indicate(x, run_time=1))
    move = y.animate(run_time=2).shift(C.RIGHT)
    if shape == "own play":
        return Sequential(g, move, Wait(1))
    return Sequential(Parallel(g, move), Wait(1))


def _short_scene(timeline_of, fn=_advance):
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(fn)
    return scene(x, y, timeline=timeline_of(x, y))


def _short_text(g="AnimationGroup", unordered="", written="<Dot key='x'>", remedy=None):
    """The refusal of a stateful write under frozen holder `g` that Manim finishes at its
    play's end, `unordered` the clause where this build cannot order the two ends."""
    remedy = remedy or f"Put {g} at @ in a play of its own, a child of the scene's root Sequential."
    verdict = "cannot tell that it places" if unordered else "does not yet place"
    return _site(f"the updater _advance, attached to <Dot key='x'> at @, steps {written}'s translation from state it "
                 f"carries from frame to frame, and {g} at @ holds <Dot key='x'>'s updaters, which Manim resumes "
                 f"{'' if unordered else 'only '}at the end of Parallel at @{unordered}: this build {verdict} the "
                 f"updater's suspension where Manim ends it. {remedy}")


def _whole_text(g="AnimationGroup", play="Parallel", written="<Dot key='x'>"):
    """The refusal of a stateful write under holder `g` that this build does not prove plays
    for the whole of its play `play`, with the one remedy."""
    return _site(f"the updater _advance, attached to <Dot key='x'> at @, steps {written}'s translation from state it "
                 f"carries from frame to frame, and {g} at @ holds <Dot key='x'>'s updaters in {play} at @, which "
                 "this build does not prove it plays for the whole of: this build places the updater's suspension "
                 f"only where its holder does. Put {g} at @ in a play of its own, a child of the scene's root "
                 "Sequential.")


def _cannot(kind, holds, pins, written="<Dot key='x'>", upd="the updater _advance", h="<Dot key='x'>", play="Parallel",
            where="those holds"):
    """The refusal, facts only, of a write around holds whose times this build cannot take
    from the tree: `kind` "no solve" (a pin, no solve read), "in play" (the holder's play
    `play` carries the pins) or "moved" (the solve places `where` elsewhere)."""
    base = (f"{upd}, attached to {h} at @, writes {written}'s translation around the holds of {h}'s updaters by "
            f"{holds}")
    end = "this build cannot place the updater's suspension there."
    if kind == "no solve":
        text = (f"{base}, on a timeline whose {pins} can move the times of those holds, and no solve is read here to "
                f"tell where they fall: {end}")
    elif kind == "in play":
        text = (f"{base}, and {play} at @, the play that holds them, carries {pins}, whose times this build does not "
                f"take from the timeline's tree: {end}")
    else:
        text = f"{base}, and the solve places {where} elsewhere than the timeline's tree, moved by {pins}: {end}"
    return _site(text)


def _route(route, request, monkeypatch):
    from palladion.timeline import solve

    if route == "solve":
        request.getfixturevalue("pld_ir")
    else:
        monkeypatch.setattr(solve, "tool", lambda: None)


def test_a_stateful_write_under_a_group_shorter_than_its_play_is_refused_and_the_remedy_builds(
        suspending, pld_ir, tmp_path):
    """Case (c) of the shorter-holder runs: Manim finishes the group only at its play's end,
    2 s, where this build would resume the step from the group's own end, 1 s, and the offset
    never recovers. Refused, with the one remedy; the remedy as worded (case (c-ii)) builds
    and matches the release per frame (`shorter_holder.out`) through the play's end, from
    which Manim's zero step at the wait's entry, a named difference, keeps it a frame
    behind."""
    with pytest.raises(UpdaterRefused, match=_short_text()):
        _short_scene(_short).to_wire()
    ev = golden.Evaluated(pld_ir, _short_scene(lambda x, y: _short(x, y, shape="own play")), tmp_path)
    release = [0.0] * 11 + [round(0.1 * k, 4) for k in range(1, 20)]  # (c-ii), t 0.0 .. 2.9
    assert [round(x(ev, "x", k), 4) for k in range(30)] == release
    assert x(ev, "x", 30) == pytest.approx(2.0, abs=1e-12)  # the release's 1.9: its zero step at the wait


@pytest.mark.parametrize("shape", ["nested group", "lagged", "after a wait inside the play",
                                   "anchored early", "another object's write"])
def test_frozen_holders_manim_finishes_at_their_plays_end_are_refused(suspending, shape, request):
    """Every frozen holder that is no `Succession`'s member is finished at its play's end
    (R3, R4), whatever it is nested in: a group inside a group, a `LaggedStart`, a group after
    a wait in a `Sequential` inside the play, one anchored to end before the play does; and a captured
    write of another object stops with the carrier's updaters all the same. The anchored one's
    pin is in its play, whose times this build does not take from the tree: refused with its
    facts and no remedy (with the solve, which needs `pld-ir`)."""
    if shape == "anchored early":
        request.getfixturevalue("pld_ir")
    def holder(x, y):
        return {"nested group": lambda: AnimationGroup(AnimationGroup(Indicate(x, run_time=1))),
                "lagged": lambda: LaggedStart(Indicate(x), Wait(0.5), lag_ratio=1),
                "anchored early": lambda: AnimationGroup(Indicate(x, run_time=1)).at(0.5)}.get(
            shape, lambda: AnimationGroup(Indicate(x, run_time=1)))()

    g = {"lagged": "LaggedStart"}.get(shape, "AnimationGroup")
    if shape == "after a wait inside the play":
        timeline_of = lambda x, y: Sequential(Parallel(Sequential(Wait(0.5), holder(x, y)),  # noqa: E731
                                                       y.animate(run_time=2).shift(C.RIGHT)), Wait(1))
    else:
        timeline_of = lambda x, y: _short(x, y, holder(x, y))  # noqa: E731
    if shape == "another object's write":
        x, y, inc = dot("x"), dot("y", (-2.0, -1.0, 0.0)), dot("inc", (0.0, -2.0, 0.0))

        def _advance(m, dt):  # the same name, for the same message
            inc.shift(C.RIGHT * dt)

        x.add_updater(_advance)
        with pytest.raises(UpdaterRefused, match=_short_text(written="<Dot key='inc'>")):
            scene(x, y, inc, timeline=timeline_of(x, y)).to_wire()
        return
    text = (_cannot("in play", "AnimationGroup at @", "the .at of AnimationGroup at @") if shape == "anchored early"
            else _short_text(g))
    with pytest.raises(UpdaterRefused, match=text):
        _short_scene(timeline_of).to_wire()


def test_a_hold_of_no_frame_beside_a_longer_member_is_refused_and_the_remedy_builds(suspending, pld_ir, tmp_path):
    """A hold that rounds to no frame (`Compiler.brief`) beside a two-second move: no span
    holds x here, Manim holds it to the play's end. Refused, with the remedy for a hold of no
    frame; the remedy as worded, the hold on its own with a run time of one frame (case
    (brief-1f) of `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/holder_ends.out`
    and `holder_ends_build.out`), builds and matches the release per frame through the move's
    end, from which Manim's zero step at the wait's entry, a named difference, keeps it a frame
    behind."""
    with pytest.raises(UpdaterRefused, match=_short_text(remedy=(
            "Play AnimationGroup at @ on its own, with a run time of one frame (1/10 s)."))):
        _short_scene(lambda x_, y: _short(x_, y, AnimationGroup(Wait(0.01), group=x_))).to_wire()
    ev = golden.Evaluated(pld_ir, _short_scene(lambda x_, y: Sequential(
        AnimationGroup(Wait(0.01), group=x_, run_time=0.1), y.animate(run_time=2).shift(C.RIGHT), Wait(1))), tmp_path)
    release = [0.0, 0.0] + [round(0.1 * k, 4) for k in range(1, 20)]  # (brief-1f), t 0.0 .. 2.0
    assert [round(x(ev, "x", k), 4) for k in range(21)] == release
    assert x(ev, "x", 21) == pytest.approx(2.0, abs=1e-12)  # the release's 1.9: its zero step at the wait


@pytest.mark.parametrize("shape", ["as long as its play", "its own play"])
def test_a_frozen_holder_that_plays_for_the_whole_of_its_play_builds(suspending, shape):
    """The plain shapes: a group given its play's length (case (c-i), which matches the release
    frame for frame) and one in a play of its own are finished where this build resumes the
    step. Each builds, on a checkout with no solver too."""
    timeline_of = {
        "as long as its play": lambda x, y: _short(x, y, AnimationGroup(Indicate(x, run_time=1), run_time=2)),
        "its own play": lambda x, y: _short(x, y, shape="own play")}[shape]
    _short_scene(timeline_of).to_wire()


def test_a_frozen_holder_that_ends_its_play_after_a_wait_is_refused_and_the_remedy_builds(suspending):
    """Outside the plain shapes: a group after a wait inside its play ends with the play, but
    does not play for the whole of it, so it is refused (Manim finishes it at the play's end,
    which this build would resume the step at too; the finer shapes wait for the release's own
    spans). The remedy as worded, the group in a play of its own, builds."""
    g = lambda x: AnimationGroup(Indicate(x, run_time=1))  # noqa: E731
    with pytest.raises(UpdaterRefused, match=_whole_text()):
        _short_scene(lambda x, y: Sequential(Parallel(Sequential(Wait(1), g(x)), y.animate(run_time=2).shift(C.RIGHT)),
                                             Wait(1))).to_wire()
    _short_scene(lambda x, y: Sequential(g(x), Parallel(Sequential(Wait(1)), y.animate(run_time=2).shift(C.RIGHT)),
                                         Wait(1))).to_wire()


@pytest.mark.parametrize("shape", ["first", "last", "a group's member"])
def test_a_frozen_holder_a_succession_hands_off_is_refused_and_the_remedy_builds(suspending, shape):
    """A `Succession` finishes each member at the member's own end, the last included (R5),
    and a group that is its member finishes its own members there (R4), and this build steps
    the write first on the frame after the hand-off where Manim steps it on the hand-off frame
    (`holder_ends.out` and `holder_ends_build.out`, cases (handoff) and (handoff-end), in
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`). Such a holder does not play for
    the whole of its play, so a stateful write under it is refused: a one-second group as a
    `Succession`'s first member, as its last after a wait, and inside a group that is a
    `Succession`'s member, beside a longer move. The remedy as worded, the group in a play of
    its own, builds."""
    g = lambda x: AnimationGroup(Indicate(x, run_time=1))  # noqa: E731
    su = {"first": lambda x: Succession(g(x), Wait(1)),
          "last": lambda x: Succession(Wait(0.5), g(x)),
          "a group's member": lambda x: Succession(AnimationGroup(g(x), Wait(1.5)), Wait(1))}[shape]
    rest = {"first": lambda: Succession(Wait(1)),
            "last": lambda: Succession(Wait(0.5)),
            "a group's member": lambda: Succession(AnimationGroup(Wait(1.5)), Wait(1))}[shape]
    with pytest.raises(UpdaterRefused, match=_whole_text()):
        _short_scene(lambda x, y: Sequential(Parallel(su(x), y.animate(run_time=3).shift(C.RIGHT)), Wait(1))).to_wire()
    _short_scene(lambda x, y: Sequential(g(x), Parallel(rest(), y.animate(run_time=3).shift(C.RIGHT)),
                                         Wait(1))).to_wire()


def test_a_stateless_follower_under_a_group_shorter_than_its_play_builds(suspending, steps):
    """Case (d): a follower carries nothing past the group, follows again from its end, where
    Manim holds it to the play's end, and equals the release from there (a named difference):
    it builds, split around the group."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.next_to(y, C.UP))
    scene(x, y, timeline=_short(x, y)).to_wire()
    assert len(on(steps, x.node)) == 1


def test_a_frozen_holder_whose_end_this_build_cannot_order_against_its_plays_is_refused(suspending, pld_ir,
                                                                                         monkeypatch):
    """A group anchored with `.at` to end with its play (it built with the solve before the
    hold check fell back to the plain shapes): the pin is in the holder's play, whose times
    this build does not take from the tree, so it is refused with its facts and no remedy,
    with the solve and with no solver (the windows route) alike, never building on a guess."""
    from palladion.timeline import solve

    def timeline_of(x, y):
        return _short(x, y, AnimationGroup(Indicate(x, run_time=1)).at(1))

    pins = "the .at of AnimationGroup at @"
    with pytest.raises(UpdaterRefused, match=_cannot("in play", "AnimationGroup at @", pins)):
        _short_scene(timeline_of).to_wire()
    monkeypatch.setattr(solve, "tool", lambda: None)
    with pytest.raises(UpdaterRefused, match=_cannot("no solve", "AnimationGroup at @", pins)):
        _short_scene(timeline_of).to_wire()


def _pinned_play(holder, route, request, monkeypatch):
    """The scene of finding 1: x carries `_advance` (a stateful write of x, or through the
    argument of w), `holder` ("frozen": `AnimationGroup(Wait(1), group=x)`; "live":
    `Indicate(x, run_time=1)`) beside `Wait(1).at(1)`, whose implicit hold ends the play at
    2 s, then a wait. `route` "solve" needs the solver; "windows" has none."""
    from palladion.timeline import solve

    if route == "solve":
        request.getfixturevalue("pld_ir")
    else:
        monkeypatch.setattr(solve, "tool", lambda: None)
    x_, y, hs = _live("argument" if holder == "dropped" else "captured")
    g = AnimationGroup(Wait(1), group=x_) if holder == "frozen" else Indicate(x_, run_time=1)
    return scene(*hs, timeline=Sequential(Parallel(g, Wait(1).at(1)), Wait(1)))


@pytest.mark.parametrize("route", ["solve", "windows"])
@pytest.mark.parametrize("holder", ["frozen", "live", "dropped"])
def test_a_holder_beside_a_pinned_sibling_that_ends_its_play_later_is_refused(suspending, holder, route, request,
                                                                             monkeypatch):
    """A pinned sibling's implicit hold ends the play at 2 s, where Manim resumes the
    updater (R3), while the holder ends at 1 s: the tree's length of the play, which leaves
    the hold out, proves nothing. The pin is in the holder's play, whose times this build does
    not take from the tree: refused by name with its facts on both routes, frozen, live-held
    and live-dropped alike, never resuming at 1 s."""
    g = "AnimationGroup" if holder == "frozen" else "Indicate"
    written = "<Dot key='w'>" if holder == "dropped" else "<Dot key='x'>"
    with pytest.raises(UpdaterRefused, match=_cannot("in play" if route == "solve" else "no solve", f"{g} at @",
                                                     "the .at of Wait at @", written=written)):
        _pinned_play(holder, route, request, monkeypatch).to_wire()


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_holder_behind_a_pin_is_refused_without_a_solver_and_builds_with_one(suspending, route, request, monkeypatch):
    """The known narrowing (the second read's second finding, shipped): a frozen holder as
    long as its play, in a play after a pinned wait. With the solve the holder's frames are its
    play's, as the tree says, and it builds. With no solver (the windows route, which no build
    takes) any pin on the timeline refuses a write around holds, with its facts and no remedy,
    claiming no later finish."""
    _route(route, request, monkeypatch)

    def timeline_of(x_, y):
        return Sequential(Wait(1).at(0), Parallel(AnimationGroup(Wait(1), group=x_), Wait(1)), Wait(1))

    if route == "solve":
        _short_scene(timeline_of).to_wire()
        return
    with pytest.raises(UpdaterRefused, match=_cannot("no solve", "AnimationGroup at @", "the .at of Wait at @")):
        _short_scene(timeline_of).to_wire()


def _live(write):
    """x carries `_advance`, a stateful write of `write` ("captured": x itself through a
    closure; "argument": `m.other`, the Dot w), under `Indicate(x, run_time=1)` beside y's
    two-second move: cases (live) and (dropped) of `holder_ends.py`."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    hs = [x, y]
    if write == "argument":
        w = dot("w", (0.0, -2.0, 0.0))
        x.other = w
        hs.append(w)

        def _advance(m, dt):
            m.other.shift(C.RIGHT * dt)
    else:
        def _advance(m, dt):
            x.shift(C.RIGHT * dt)
    x.add_updater(_advance)
    return x, y, hs


@pytest.mark.parametrize("write", ["captured", "argument"])
def test_a_stateful_write_split_around_a_live_play_shorter_than_its_play_is_refused_and_the_remedy_builds(
        suspending, pld_ir, tmp_path, write):
    """Under live copies the split ends at the play member's own end too: a captured write of
    what `Indicate` animates (the interpolation overwrites it) and a write through the
    argument to another object (Manim's clone takes it). Manim updates the copies, and writes
    x from them, to the play's end, 2 s, where this build would resume the step at 1 s, and
    the offset never recovers (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/
    holder_ends.out` and `holder_ends_build.out`, cases (live) and (dropped)). Refused, with
    the one remedy; the remedy as worded (cases (live-ii), (dropped-ii)) builds and matches the
    release per frame through the play's end, from which Manim's zero step at the wait's entry,
    a named difference, keeps it a frame behind."""
    x_, y, hs = _live(write)
    written = "<Dot key='w'>" if write == "argument" else "<Dot key='x'>"
    with pytest.raises(UpdaterRefused, match=_short_text("Indicate", written=written)):
        scene(*hs, timeline=Sequential(Parallel(Indicate(x_, run_time=1), y.animate(run_time=2).shift(C.RIGHT)),
                                       Wait(1))).to_wire()
    x_, y, hs = _live(write)
    ev = golden.Evaluated(pld_ir, scene(*hs, timeline=Sequential(Indicate(x_, run_time=1),
                                                                 y.animate(run_time=2).shift(C.RIGHT), Wait(1))),
                          tmp_path)
    key = "w" if write == "argument" else "x"
    release = [0.0] * 11 + [round(0.1 * k, 4) for k in range(1, 20)]  # (live-ii), (dropped-ii), t 0.0 .. 2.9
    assert [round(x(ev, key, k), 4) for k in range(30)] == release
    assert x(ev, key, 30) == pytest.approx(2.0, abs=1e-12)  # the release's 1.9: its zero step at the wait


@pytest.mark.parametrize("case", ["brief beside a long holder", "dropped beside a long holder"])
def test_a_short_hold_inside_a_longer_gap_builds_resuming_where_the_release_does(suspending, monkeypatch, case):
    """A holder whose own suspension ends early, inside the gap of a longer holder of x in the
    same play: a hold of no frame (no span of its own) beside `AnimationGroup(Wait(2),
    group=x)`, and a write through the argument dropped under `Indicate(x, run_time=1)` beside
    the same frozen holder. The longer gap holds the write to 2 s, the play's end, where Manim
    resumes the updater (R3): the build resumes there too. Each builds, its one clip from 2 s
    (cases (overlap-brief) and (overlap-dropped) of
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/holder_ends.out`: the release
    holds w from 0.0 to 2.0 s; their frames against this build's await `holder_ends_build.out`
    with a `pld-ir`)."""
    spans = []
    real = updaters._span

    def span(compiler, clock, a, b, fn):
        spans.append((clock.time(a), clock.time(b)))
        return real(compiler, clock, a, b, fn)

    monkeypatch.setattr(updaters, "_span", span)
    if case.startswith("brief"):
        x_ = dot("x")
        x_.add_updater(_advance)
        hs = [x_]
    else:
        x_, _, hs = _live("argument")
    short = AnimationGroup(Wait(0.01), group=x_) if case.startswith("brief") else Indicate(x_, run_time=1)
    scene(*hs, timeline=Sequential(Parallel(short, AnimationGroup(Wait(2), group=x_)), Wait(1))).to_wire()
    assert spans == [(2, 3)]


def _pinned_inside(route, request, monkeypatch, pinned=True):
    """x carries `_advance` through its argument, a stateful write of w, dropped under
    `Indicate(x, run_time=1)` pinned at 0.5 s inside the two-second gap of
    `AnimationGroup(Wait(2), group=x)` in the same play, then a wait (the scene of the second
    read's first finding); `pinned` False plays `Indicate` from the play's start. `route`
    "solve" needs the solver; "windows" has none."""
    from palladion.timeline import solve

    if route == "solve":
        request.getfixturevalue("pld_ir")
    else:
        monkeypatch.setattr(solve, "tool", lambda: None)
    x_, _, hs = _live("argument")
    ind = Indicate(x_, run_time=1)
    return scene(*hs, timeline=Sequential(Parallel(AnimationGroup(Wait(2), group=x_), ind.at(0.5) if pinned else ind),
                                          Wait(1)))


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_live_play_pinned_inside_a_frozen_holders_play_is_refused_by_name(suspending, route, request, monkeypatch):
    """A live play pinned inside a longer frozen holder's play (the second read's first
    finding; case (pinned-dropped) of
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/holder_ends_build.out`, which the
    release draws as the build did before this check fell back): the pin is in the holders'
    play, whose times this build does not take from the tree, so it is refused with its facts
    and no remedy on both routes, never an infeasible-timing error. The same scene without the
    pin (case (overlap-dropped)) builds."""
    s = _pinned_inside(route, request, monkeypatch)
    holds = "AnimationGroup at @ and Indicate at @"
    with pytest.raises(UpdaterRefused, match=_cannot("in play" if route == "solve" else "no solve", holds,
                                                     "the .at of Indicate at @", written="<Dot key='w'>")):
        s.to_wire()
    _pinned_inside(route, request, monkeypatch, pinned=False).to_wire()


def _f1(x_, hs):
    """The last read's first finding: a frozen group after a wait on one branch, and on the
    other a live play whose `.until` the solve meets by holding the branch, so its start is
    later than the tree reads it."""
    return Sequential(Parallel(Sequential(Wait(1), AnimationGroup(Wait(3), group=x_)),
                               Sequential(Parallel(Wait(1)), Indicate(x_, run_time=1).until(3))), Wait(1))


@pytest.mark.parametrize("route", ["solve", "windows"])
def test_a_time_a_pin_in_the_play_moves_is_refused_by_name_and_never_stepped_through(
        suspending, route, request, monkeypatch):
    """The last read's first finding: the tree read both holders' starts as 1 s while the
    solve starts the pinned `Indicate` at 2 s, and the write stepped through the first second
    of the frozen hold. Now refused with its facts, naming the `.until` and its site, on both
    routes."""
    _route(route, request, monkeypatch)
    x_, _, hs = _live("argument")
    with pytest.raises(UpdaterRefused, match=_cannot(
            "in play" if route == "solve" else "no solve", "AnimationGroup at @ and Indicate at @",
            "the .until of Indicate at @", written="<Dot key='w'>")):
        scene(*hs, timeline=_f1(x_, hs)).to_wire()


def test_a_pin_before_the_holders_play_is_refused_by_name_without_a_solver(suspending, monkeypatch):
    """The last read's third finding: with no solver, a write around holds behind a pinned
    wait and a pinned live play; the remedy it was offered (the two in one Sequential) did not
    build. Now refused with its facts and no remedy, naming both pins."""
    from palladion.timeline import solve

    monkeypatch.setattr(solve, "tool", lambda: None)
    x_, _, hs = _live("argument")
    G, I = AnimationGroup(Wait(2), group=x_), Indicate(x_, run_time=1)
    with pytest.raises(UpdaterRefused, match=_cannot(
            "no solve", "AnimationGroup at @ and Indicate at @", "the .at of Wait at @ and the .at of Indicate at @",
            written="<Dot key='w'>")):
        scene(*hs, timeline=Sequential(Wait(1).at(0), Parallel(G, I.at(1.5), Wait(4)), Wait(1))).to_wire()


def _placement(where, x_):
    """A frozen holder of x, `AnimationGroup(Wait(1), group=x)`, with a pin placed `where`:
    "until from outside" an `.until` on an item before the play naming the holder's start;
    "sibling branch" an `.until` on a branch of the holder's own `Parallel`; "after the play"
    a pinned wait after the play, which the solve meets by stretching an elastic hold in it."""
    from palladion.timeline.animation import Hold

    g = AnimationGroup(Wait(1), group=x_)
    if where == "until from outside":
        return Sequential(Hold().until(g.start), Parallel(g, Wait(1)), Wait(1))
    if where == "sibling branch":
        return Sequential(Parallel(g, Sequential(Wait(0.5), Hold().until(2))), Wait(1))
    return Sequential(Parallel(g, Hold()), Wait(1).at(3), Wait(1))


PLACED = {"until from outside": "builds", "sibling branch": "in play", "after the play": "whole"}


@pytest.mark.parametrize("route", ["solve", "windows"])
@pytest.mark.parametrize("where", list(PLACED))
def test_a_pin_outside_or_beside_the_holder_never_builds_a_time_the_solve_moves(
        suspending, where, route, request, monkeypatch):
    """The three placements through which a pin outside a holder can reach a time the tree
    reads as fixed (the design owner's list). With no solver every one is refused with its
    facts, any pin on the timeline being enough. With the solve each is pinned as it comes
    out (`PLACED`): the sibling branch's `.until` is in the holder's play, refused by name; the
    pin after the play stretches the play's elastic hold, so the holder does not play for the
    whole of it, the plain refusal; the `.until` from outside ends an elastic hold where the
    play starts, which moves no time the tree reads, and the holder's solved frames are its
    play's: it builds."""
    _route(route, request, monkeypatch)
    x_ = dot("x")
    x_.add_updater(_advance)
    s = scene(x_, timeline=_placement(where, x_))
    pins = {"until from outside": "the .until of Hold at @", "sibling branch": "the .until of Hold at @",
            "after the play": "the .at of Wait at @"}[where]
    if route == "windows":
        with pytest.raises(UpdaterRefused, match=_cannot("no solve", "AnimationGroup at @", pins)):
            s.to_wire()
        return
    outcome = PLACED[where]
    if outcome == "builds":
        s.to_wire()
    elif outcome == "whole":
        with pytest.raises(UpdaterRefused, match=_whole_text()):
            s.to_wire()
    else:
        with pytest.raises(UpdaterRefused, match=_cannot(outcome, "AnimationGroup at @", pins)):
            s.to_wire()


def test_the_hold_check_does_work_per_write_that_grows_no_faster_than_its_holders(suspending, monkeypatch):
    """A chain of consecutive frozen holders, each a play of its own, ahead of a wait: the
    write is held over one run of their gaps. The runs are taken once per write, and each gap
    is tried first against the holders it names, so the calls of the tree's order
    (`_Clock.le`) grow with the holders, not with their square (counted, not timed): doubling
    the chain at most a little more than doubles them. It counts those calls only: the
    clock's own scans inside them (the root's length, a holder's siblings) and the compile's
    clustering are not counted, and are known to grow faster."""
    calls = [0]
    real = updaters._Clock.le

    def le(self, a, b):
        calls[0] += 1
        return real(self, a, b)

    monkeypatch.setattr(updaters._Clock, "le", le)
    counts = []
    for n in (16, 32, 64):
        calls[0] = 0
        x_ = dot("x")
        x_.add_updater(_advance)
        scene(x_, timeline=Sequential(*[_holding(x_, 1) for _ in range(n)], Wait(1))).to_wire()
        counts.append(calls[0])
    assert all(b <= 2.5 * a for a, b in zip(counts, counts[1:])), counts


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


@pytest.mark.parametrize("after", [True, False], ids=["a wait after", "the scene ends"])
def test_a_succession_hand_off_is_refused_for_a_stateful_write(suspending, after):
    """Cases (handoff) and (handoff-end) of
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/holder_ends.out`: after a
    `Succession` hands a frozen holder off at 1 s, this build would first move the object at
    frame 11, where Manim moves it at frame 10 (`holder_ends_build.out`). The holder does not
    play for the whole of its play, so the stateful write is refused, with a wait after the
    play and where the scene ends with it."""
    def timeline_of(x_, y):
        play = Parallel(Succession(AnimationGroup(Indicate(x_, run_time=1)), Wait(1)),
                        y.animate(run_time=2).shift(C.RIGHT))
        return Sequential(play, Wait(1)) if after else Sequential(play)

    with pytest.raises(UpdaterRefused, match=_whole_text()):
        _short_scene(timeline_of).to_wire()


def _early_text(written="<Dot key='x'>", upd="the updater _advance", remedy=True):
    """The refusal of a stateful write in a play where `Indicate`, a `Succession`'s member,
    finishes before the play's end and resumes x's updaters there, with the one remedy where
    `Indicate` holds the write (`remedy`), else its facts alone."""
    end = (" Put Indicate at @ in a play of its own, a child of the scene's root Sequential." if remedy else "")
    return _site(f"{upd}, attached to <Dot key='x'> at @, steps {written}'s translation from state it carries from "
                 "frame to frame, and Indicate at @ holds <Dot key='x'>'s updaters in Parallel at @, which Manim "
                 "resumes at the end of Indicate at @, before the end of Parallel: this build does not yet place the "
                 f"updater's suspension where Manim ends it.{end}")


def _beside_succession(write):
    """x carries a stateful write: "argument" `m.shift` through the argument (Indicate's
    family: live, `_Planned.live`), "dropped" `m.other.shift` (w, a clone Indicate drops),
    "captured" `x.shift` through a closure (frozen under Indicate's copies); then
    `Parallel(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1)))`
    and a wait (cases (beside-succession) and (beside-succession-dropped) of
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/holder_ends.out`), and the remedy's
    timeline, Indicate in a play of its own."""
    if write == "argument":
        x_, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
        hs = [x_, y]
        x_.add_updater(_advance)
    else:
        x_, _, hs = _live("argument" if write == "dropped" else "captured")

    def timelines():
        return (Sequential(Parallel(AnimationGroup(Wait(2), group=x_), Succession(Indicate(x_, run_time=1), Wait(1))),
                           Wait(1)),
                Sequential(Indicate(x_, run_time=1), Parallel(AnimationGroup(Wait(2), group=x_), Succession(Wait(1))),
                           Wait(1)))
    return x_, hs, timelines


@pytest.mark.parametrize("write", ["argument", "dropped", "captured"])
def test_a_succession_member_that_finishes_inside_a_plain_play_is_refused_and_the_remedy_builds(suspending, write):
    """The release keeps one suspension flag per object, and the first finish of any
    suspender resumes its updaters: beside a frozen group that spans the play, a
    `Succession`'s `Indicate` finishes at 1 s and Manim moves the object from there
    (`holder_ends.out`, (beside-succession) and (beside-succession-dropped)), where holding to
    the group's end would step it a second late. Refused for a write through the argument of
    Indicate's family (a live play, no holder of the write), one through the argument that its
    clone drops, and a captured one. Where Indicate holds the write, the remedy as worded,
    Indicate in a play of its own, builds; where the write steps through it, Indicate in a
    play of its own still writes what the step advances (the refusal of an animation beside
    such a step), so the refusal gives its facts alone."""
    written = "<Dot key='w'>" if write == "dropped" else "<Dot key='x'>"
    x_, hs, timelines = _beside_succession(write)
    with pytest.raises(UpdaterRefused, match=_early_text(written, remedy=write != "argument")):
        scene(*hs, timeline=timelines()[0]).to_wire()
    if write == "argument":
        return
    x_, hs, timelines = _beside_succession(write)
    scene(*hs, timeline=timelines()[1]).to_wire()


def test_the_succession_members_remedy_matches_the_release_frame_for_frame(suspending, pld_ir, tmp_path):
    """Case (beside-succession-dropped-ii): the refusal's remedy for the dropped write,
    `Indicate` in a play of its own and then the group beside what is left of the
    `Succession`, matches the release on every frame it draws: w held through both plays,
    moving from 3 s (`holder_ends.out` and `holder_ends_build.out`)."""
    x_, hs, timelines = _beside_succession("dropped")
    ev = golden.Evaluated(pld_ir, scene(*hs, timeline=timelines()[1]), tmp_path)
    release = [0.0] * 31 + [round(0.1 * k, 4) for k in range(1, 10)]  # t 0.0 .. 3.9
    assert [round(x(ev, "w", k), 4) for k in range(40)] == release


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
def test_brief_holds_under_an_anchored_parent_are_no_holds(suspending, route, request, monkeypatch):
    """Holds of a fixed length that rounds to no frames are no suspension, which the
    compile leaves out, so neither is refused as a hold this build places none over. Under
    an anchored parent the tree fixes no time, but each hold is as long as its play, as
    their solved frames confirm, and with the solve the scene builds; with no solver (the
    windows route, which no build takes), a pin on the timeline refuses it with its facts."""
    from palladion.timeline import solve

    if route == "solve":
        request.getfixturevalue("pld_ir")
    else:
        monkeypatch.setattr(solve, "tool", lambda: None)
    e = dot("e")
    e.add_updater(mover())
    s = scene(e, timeline=Sequential(Wait(1), Parallel(_holding(e, 0.01), _holding(e, 0.01)).at(1), Wait(0.5)))
    if route == "solve":
        s.to_wire()
        return
    with pytest.raises(UpdaterRefused, match=_cannot(
            "no solve", "AnimationGroup at @ and AnimationGroup at @", "the .at of Parallel at @",
            written="<Dot key='e'>", upd="the updater move", h="<Dot key='e'>")):
        s.to_wire()


def test_brief_holds_by_their_compiled_length_are_no_holds(suspending):
    """A `Succession` retimes its one-second member to a hundredth of a second, which rounds
    to no frames: the compiled hold is brief whatever the member's own length, and two of
    them build."""
    e = dot("e")
    e.add_updater(lambda m, dt: e.shift(C.RIGHT * dt))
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
    play on it: its updaters run through the play's copies."""
    from palladion.timeline import compile as K

    told = []
    live = K.Compiler.live

    def record(self, node, prop, item):
        told.append((node, prop, item))
        live(self, node, prop, item)

    monkeypatch.setattr(K.Compiler, "live", record)
    d = dot("d")
    s, a = _fading(d)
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


@pytest.mark.parametrize("name", [_golden_case(n) for n in HEAD_ONE])
def test_the_built_scene_is_the_suspension_golden_within_a_play(name, suspending, pld_ir, tmp_path):
    case = {c["name"]: c for c in golden.load("suspension")}[name]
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
    assert len(set(HEAD_ONE)) == len(HEAD_ONE)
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
