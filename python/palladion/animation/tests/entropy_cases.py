"""The cases the generator watch refused (its warm-site differential and a library's
configuration between the warm calls and the drawing one), as draws: under the bake's
entropy stream (`animation.entropy`) each builds, and `test_bake_watch` runs this file in two
fresh processes and asserts each case drew the same. Run as a script (its first argument the
repository's `python/` directory), it prints `{case: value}` as one JSON line."""

from __future__ import annotations

import functools
import json
import random
import sys

import numpy as np


def _sample(got, module: str = "random") -> str:
    """What a case drew: a generator's next value, or, for a reseed (None), the next value of the
    module generator it reseeded (`module`), the key and position for numpy's (its legacy
    `seed()` keeps the position)."""
    if got is None:
        if module == "numpy":
            key, pos = np.random.get_state()[1:3]
            return repr((key[:4].tolist(), int(pos)))
        return repr(random.random())
    if isinstance(got, np.random.Generator):
        return repr(float(got.random()))
    return repr(got.random())


def _cases() -> dict:
    from palladion import Square
    from palladion.animation import bake
    from palladion.animation.do import Do
    from palladion.animation.tests.test_bake import dot
    from palladion.animation.tests.test_bake_watch import _DISPATCH, _ENTROPY_CALLEES, _Holder, _sdk_code
    from palladion.animation.tests.test_bake_watch import _warm_ups
    from palladion.theme import constants as C

    cases: dict = {}

    def drawn(warm, last, module="random"):
        """Runs `warm`'s callables as Dos, then `last` as one, and samples what `last` gave."""
        b = bake.Builder(bake._Working(None))
        for _ in range(3):
            for fn in warm:
                b.run_do(Do(fn))
        out = []
        b.run_do(Do(lambda: out.append(last())))
        return _sample(out[0], module)

    for name, callee in _ENTROPY_CALLEES.items():
        module = "numpy" if "numpy" in name else "random"

        def warm_do(callee=callee, module=module):
            return drawn(_warm_ups(dot("d")), callee(), module)
        cases[f"do after warm Dos: {name}"] = warm_do
        for site in ("passed", "kept", "closed", "chosen"):
            def through_site(site=site, callee=callee, module=module):
                dispatch = _DISPATCH[site]

                def through(fn):
                    return (lambda: dispatch(_Holder(fn))) if site == "kept" else (lambda: dispatch(fn))

                return drawn([through(fn) for fn in _warm_ups(dot("d"))], through(callee()), module)
            cases[f"library site {site}: {name}"] = through_site

    def read_case():  # `Do(lambda: None)` then `Do(random.seed)`, the callee the Do itself
        b = bake.Builder(bake._Working(None))
        b.run_do(Do(lambda: None))
        b.run_do(Do(random.seed))
        return _sample(None)
    cases["Do(random.seed) after Do(lambda: None)"] = read_case

    cases["a helper's rng.seed given the module"] = lambda: drawn(
        [lambda: _DISPATCH["reset"](random.Random(1), 7)], lambda: _DISPATCH["reset"](random, None))

    def maker():
        plain, given = _DISPATCH["Maker"](), _DISPATCH["Maker"](np.random.default_rng)
        return drawn([lambda: plain.reset(7)], lambda: given.reset(None))
    cases["self.make_rng set to a factory by the constructor"] = maker

    cases["a library site's seeded generator given None"] = lambda: drawn(
        [lambda: _DISPATCH["seeded"](7)], lambda: _DISPATCH["seeded"](None))

    def author_site():
        sq, st, out = Square(side_length=0.3), {"n": 0}, []

        def step(m, dt):
            st["n"] += 1
            if st["n"] >= 4:
                out.append(random.Random())
            m.shift(C.RIGHT * dt)

        b = bake.Builder(bake._Working(None))
        for k in range(4):
            b.call(sq, [(step, 0.1)], k)
        return _sample(out[0])
    cases["an author site after harmless calls"] = author_site

    def singleton():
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
        out = []
        b.run_do(Do(lambda: out.append(lib["draw"](None))))
        return _sample(out[0])
    cases["a singleton's setter installs a factory"] = singleton

    for how in ("module", "static"):
        def backend(how=how):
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
            out = []
            b.run_do(Do(lambda: out.append(draw(None))))
            return _sample(out[0])
        cases[f"a backend setter installs a factory ({how})"] = backend

    def mixin():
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
        out = []
        b.run_do(Do(lambda: out.append(given.make_rng(None))))
        return _sample(out[0])
    cases["a mixin's super call reaches a property-backed factory"] = mixin
    return cases


def run() -> dict:
    got = {}
    for name, case in _cases().items():
        try:
            got[name] = case()
        except Exception as e:  # noqa: BLE001 - reported by name, the test fails on it
            got[name] = f"error: {type(e).__name__}: {e}"
    return got


if __name__ == "__main__":
    sys.path.insert(0, sys.argv[1])
    print(json.dumps(run()))
