"""The bake's per-call cost (the bake speed page's first row): a call's box served once from
its source (call-local, read finding 3), and the warm-site determinism differential, the
acceptance of any watch that does less than see every call: each refusal below is checked
after the same sites already ran with a harmless callee, the library cases through the
configuration a library offers (a setter, a backend, a mixin's order) between the two."""

from __future__ import annotations

import functools
import random
import sys

import numpy as np
import pytest

from palladion import Square
from palladion.animation import bake, running
from palladion.animation.do import Do
from palladion.animation.updaters import _PKG
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C

from .test_bake import dot


# -- B: a call's box, once from its source -----------------------------------------------------------

def test_a_box_is_computed_once_per_call_and_not_after_it(monkeypatch):
    sq = Square(side_length=0.3)
    computed = []
    real = running._anchor_indices
    monkeypatch.setattr(running, "_anchor_indices", lambda verbs: computed.append(1) or real(verbs))
    reads = running.ConcreteReads(bake._Working(None))
    first = reads.box(sq.node, True)
    assert reads.box(sq.node, True) == first
    assert len(computed) == 1
    reads.box(sq.node, False)  # the box of every control point is another read
    assert len(computed) == 1  # (its points need no anchor indices)
    later = running.ConcreteReads(bake._Working(None))  # the next call reads its source again
    later.box(sq.node, True)
    assert len(computed) == 2


def test_a_step_that_reads_its_box_after_moving_reads_the_moved_box():
    sq = Square(side_length=0.3)
    seen = []

    def step(m):
        seen.append(m.get_center()[0])
        m.shift(C.RIGHT)
        seen.append(m.get_center()[0])
        m.rotate(0.5)
        seen.append(m.get_center()[0])

    bake.Builder(bake._Working(None)).call(sq, [(step, None)], 0)
    assert seen == pytest.approx([0.0, 1.0, 1.0])


# -- W: the warm-site determinism differential -------------------------------------------------------

# what a Do or a step may not call with no seed: each reseeds or makes a generator from the
# operating system's entropy
_ENTROPY = [
    pytest.param(lambda: random.seed, id="random.seed"),
    pytest.param(lambda: np.random.seed, id="numpy.random.seed"),
    pytest.param(lambda: random.Random, id="random.Random"),
    pytest.param(lambda: np.random.default_rng, id="numpy.default_rng"),
    pytest.param(lambda: functools.partial(random.seed), id="partial(random.seed)"),
    pytest.param(lambda: functools.partial(np.random.default_rng, None), id="partial(default_rng, None)"),
]


def _warm_ups(d):
    """Harmless callees through the same sites first: an author function, an SDK method bound
    to a handle, a partial of a builtin."""
    return [lambda: None, d.get_x, functools.partial(len, "ab")]


@pytest.mark.parametrize("entropy", _ENTROPY)
def test_a_do_that_reseeds_after_harmless_dos_is_refused(entropy):
    d = dot("d")
    b = bake.Builder(bake._Working(None))
    for _ in range(3):
        for fn in _warm_ups(d):
            b.run_do(Do(fn))
    state = random.getstate(), np.random.get_state()[1].copy()
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.run_do(Do(entropy()))
    assert random.getstate() == state[0]  # refused before the call: the build's draws are as they were
    assert (np.random.get_state()[1] == state[1]).all()


def test_the_read_case_a_do_of_nothing_then_random_seed_is_refused():
    """The architectural read's case: `Do(lambda: None)` then `Do(random.seed)`."""
    b = bake.Builder(bake._Working(None))
    b.run_do(Do(lambda: None))
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.run_do(Do(random.seed))


# the refusal names the factory the configuration installed: a fixture that stopped routing to
# it would meet random.Random(None) instead, refused under the same code
_FACTORY = r"BAKE_UNSEEDED_GENERATOR.*numpy\.random\.default_rng"


def _sdk_code(src: str) -> dict:
    """Functions compiled as if in a file of the SDK (not the author's), to stand for library
    code that calls what it is given."""
    space: dict = {"random": random, "np": np}
    exec(compile(src, _PKG + "animation/_dispatch_probe.py", "exec"), space)
    return space


_DISPATCH = _sdk_code('''
def passed(f, *args):
    return f(*args)

def kept(o):
    return o.fn()

def closed(f):
    def call():
        return f()
    return call()

def reset(rng, seed):
    rng.seed(seed)

class Maker:
    def __init__(self, factory=None):
        if factory is not None:
            self.make_rng = factory

    def make_rng(self, seed):
        return random.Random(seed)

    def reset(self, seed):
        return self.make_rng(seed)

def chosen(f):
    return (f if f is not None else len)()

def seeded(seed):
    return np.random.default_rng(seed)
''')


class _Holder:
    def __init__(self, fn):
        self.fn = fn


@pytest.mark.parametrize("site", ["passed", "kept", "closed", "chosen"])
@pytest.mark.parametrize("entropy", _ENTROPY)
def test_a_library_site_that_calls_what_it_is_given_stays_watched(site, entropy):
    d = dot("d")
    b = bake.Builder(bake._Working(None))
    dispatch = _DISPATCH[site]

    def through(fn):
        return (lambda: dispatch(_Holder(fn))) if site == "kept" else (lambda: dispatch(fn))

    for _ in range(3):
        for fn in _warm_ups(d):
            b.run_do(Do(through(fn)))
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.run_do(Do(through(entropy())))


def test_a_library_site_that_seeds_what_it_is_given_stays_watched_when_given_the_module():
    """The high read's case: a helper's `rng.seed(seed)` warmed on a private generator (whose
    class gives `seed`), then given the `random` module, whose `seed` reseeds the build's."""
    b = bake.Builder(bake._Working(None))
    for _ in range(3):
        b.run_do(Do(lambda: _DISPATCH["reset"](random.Random(1), 7)))
    state = random.getstate()
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.run_do(Do(lambda: _DISPATCH["reset"](random, None)))
    assert random.getstate() == state


def test_a_method_call_on_self_stays_watched_when_an_instance_holds_a_factory():
    """The re-read's case: a helper's `self.make_rng(seed)` warmed on a default instance (its
    class's method), then on one whose constructor set `make_rng` to numpy's `default_rng`."""
    b = bake.Builder(bake._Working(None))
    plain = _DISPATCH["Maker"]()
    for _ in range(3):
        b.run_do(Do(lambda: plain.reset(7)))
    given = _DISPATCH["Maker"](np.random.default_rng)
    with pytest.raises(DiagnosticError, match=_FACTORY):
        b.run_do(Do(lambda: given.reset(None)))


def test_a_library_site_that_makes_a_seeded_generator_stays_watched_for_an_unseeded_one():
    b = bake.Builder(bake._Working(None))
    for _ in range(3):
        b.run_do(Do(lambda: _DISPATCH["seeded"](7)))
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.run_do(Do(lambda: _DISPATCH["seeded"](None)))


def test_an_author_site_stays_watched_after_harmless_calls():
    sq = Square(side_length=0.3)
    st = {"n": 0}

    def step(m, dt):
        st["n"] += 1
        make = (lambda: 0) if st["n"] < 4 else random.Random
        make()
        m.shift(C.RIGHT * dt)

    b = bake.Builder(bake._Working(None))
    for k in range(3):
        b.call(sq, [(step, 0.1)], k)
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR"):
        b.call(sq, [(step, 0.1)], 3)


def test_the_latch_still_fails_a_call_whose_refusal_the_author_caught_when_warm():
    from .test_bake_callform import _Unknown

    d = dot("d")
    b = bake.Builder(_Unknown("d"))

    def peek():
        try:
            d.get_x()
        except Exception:
            pass

    for _ in range(3):
        b.run_do(Do(lambda: None))
    for _ in range(2):
        with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
            b.run_do(Do(peek))


def test_a_bake_in_another_thread_leaves_this_ones_watch_in_place():
    """Two threads bake at once (each builds, as before the watch kept a tool id): A pauses in
    its step, B makes a call and returns, then A reseeds, which is still refused. A is released
    only once B's call has returned (its guards restored), and only by this thread, on every
    path; the join is then checked, so no worker or patched class outlives the test."""
    import threading

    a_in, b_done = threading.Event(), threading.Event()
    got = {}
    sa, sb = Square(side_length=0.3), Square(side_length=0.3)

    def step_a(m):
        a_in.set()
        b_done.wait()  # set below on every path, after B's call returned
        random.seed()

    def run_a():
        try:
            bake.Builder(bake._Working(None)).call(sa, [(step_a, None)], 0)
            got["a"] = None
        except BaseException as e:  # noqa: BLE001 - handed to the test's thread
            got["a"] = e

    t = threading.Thread(target=run_a)
    t.start()
    started = False
    try:
        started = a_in.wait(60)
        if started:  # B, in this thread, while A is inside its step
            bake.Builder(bake._Working(None)).call(sb, [(lambda m: m.shift(C.RIGHT), None)], 0)
    finally:
        b_done.set()
        t.join(60)
    assert not t.is_alive(), "A did not finish after B's call returned"
    assert started, "A never reached its step"
    assert isinstance(got["a"], DiagnosticError) and "BAKE_UNSEEDED_GENERATOR" in str(got["a"])


# -- a library's configuration between the warm calls and the refused one (the low read's cases) ------


def test_a_singletons_setter_that_installs_a_factory_is_still_watched():
    lib = _sdk_code('''
class Config:
    def make_rng(self, seed):
        return random.Random(seed)

    def use(self, factory):
        self.make_rng = factory

CONFIG = Config()

def draw(seed):
    return CONFIG.make_rng(seed)
''')
    b = bake.Builder(bake._Working(None))
    for _ in range(3):
        b.run_do(Do(lambda: lib["draw"](7)))
    lib["CONFIG"].use(np.random.default_rng)
    with pytest.raises(DiagnosticError, match=_FACTORY):
        b.run_do(Do(lambda: lib["draw"](None)))


@pytest.mark.parametrize("how", ["module", "static"])
def test_a_backend_setter_that_installs_a_factory_is_still_watched(how):
    lib = _sdk_code('''
def make_rng(seed):
    return random.Random(seed)

class Backend:
    @staticmethod
    def make(seed):
        return random.Random(seed)

def set_backend(factory):
    global make_rng
    make_rng = factory
    Backend.make = staticmethod(factory)

def by_module(seed):
    return make_rng(seed)

def by_static(seed):
    return Backend.make(seed)
''')
    draw = lib["by_module" if how == "module" else "by_static"]
    b = bake.Builder(bake._Working(None))
    for _ in range(3):
        b.run_do(Do(lambda: draw(7)))
    lib["set_backend"](np.random.default_rng)
    with pytest.raises(DiagnosticError, match=_FACTORY):
        b.run_do(Do(lambda: draw(None)))


def test_a_mixins_super_call_reaching_a_property_backed_factory_is_still_watched():
    lib = _sdk_code('''
class Base:
    def make_rng(self, seed):
        return random.Random(seed)

class Mixin(Base):
    def make_rng(self, seed):
        return super().make_rng(seed)

class Factory:
    factory = None

    @property
    def make_rng(self):
        return self.factory

class Plain(Mixin, Base):
    pass

class Given(Mixin, Factory, Base):
    pass
''')
    b = bake.Builder(bake._Working(None))
    plain = lib["Plain"]()
    for _ in range(3):
        b.run_do(Do(lambda: plain.make_rng(7)))
    given = lib["Given"]()
    given.factory = np.random.default_rng
    with pytest.raises(DiagnosticError, match=_FACTORY):
        b.run_do(Do(lambda: given.make_rng(None)))
