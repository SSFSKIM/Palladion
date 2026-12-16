"""The bake's per-call cost (the bake speed page's rows): a call's box served once from its
source (call-local, read finding 3), and the cases the generator watch refused, its warm-site
differential and a library's configuration between the warm calls and the drawing one, now
draws the bake's entropy stream serves (`animation.entropy`): each case (`entropy_cases.py`)
builds and draws the same in two fresh processes."""

from __future__ import annotations

import functools
import json
import random
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from palladion import Square
from palladion.animation import bake, running
from palladion.animation.do import Do
from palladion.animation.updaters import _PKG
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C

from . import entropy_cases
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
# what a Do or a step calls that draws the operating system's entropy: each reseeds or makes a
# generator with no seed
_ENTROPY_CALLEES = {
    "random.seed": lambda: random.seed,
    "numpy.random.seed": lambda: np.random.seed,
    "random.Random": lambda: random.Random,
    "numpy.default_rng": lambda: np.random.default_rng,
    "partial(random.seed)": lambda: functools.partial(random.seed),
    "partial(default_rng, None)": lambda: functools.partial(np.random.default_rng, None),
}


def _warm_ups(d):
    """Harmless callees through the same sites first: an author function, an SDK method bound
    to a handle, a partial of a builtin."""
    return [lambda: None, d.get_x, functools.partial(len, "ab")]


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


# -- the cases, in two fresh processes ------------------------------------------------------------


@pytest.fixture(scope="module")
def two_runs():
    """`entropy_cases.py` run in two fresh interpreters, each case's draw as it printed it."""
    root = str(Path(__file__).resolve().parents[3])
    runs = []
    for _ in range(2):
        out = subprocess.run([sys.executable, entropy_cases.__file__, root], capture_output=True, text=True,
                             timeout=300)
        assert out.returncode == 0, out.stderr[-2000:]
        runs.append(json.loads(out.stdout.strip().splitlines()[-1]))
    return runs


@pytest.mark.parametrize("case", list(entropy_cases._cases()))
def test_a_case_the_watch_refused_builds_and_draws_the_same_in_two_fresh_processes(two_runs, case):
    first, second = two_runs[0][case], two_runs[1][case]
    assert not first.startswith("error"), first
    assert first == second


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
