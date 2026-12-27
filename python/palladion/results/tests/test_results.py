"""`@P.cached`: what counts is whether the marked function is entered, by Python's own word (`sys.setprofile`)."""

from __future__ import annotations

import collections
import os
import subprocess
import sys
import time
import types
import warnings

import numpy as np
import pytest

from palladion import results
from palladion.results import contents
from palladion.results.store import Packed, Store

SHARED = """\
GAIN = 2.0
SPARE = 5
def light_at(x):
    return x * fall(x)
def fall(x):
    return x + 1
"""
SCENE = """\
import functools, math
import numpy as np
import palladion as P
import shared
from shared import light_at

LEVEL = 3
UNUSED = 1
TAGS = {"one", "two", "three"}

class Box:
    half = 2.0
    def __init__(self, w):
        self.w = w
    def area(self):
        return self.w * self.half

def helper(x):
    '''Words.'''
    return x * LEVEL          # a remark

@functools.cache
def far(x):
    return x - 7

@P.cached
def heavy(n, box=Box(2)):
    a = np.arange(n, dtype=float)
    seen = [helper(a) + light_at(a) + shared.GAIN, math.tau * box.area(), far(2), sorted(TAGS), Box(5)]
    return seen, P.interpolate_color(P.BLUE, P.RED, .5)

out = heavy(4)
"""


class Given:
    seen: dict = {}


class Bench:
    """Runs a script as a process of its own would: its module, its helpers and what this module remembers are new."""

    def __init__(self, home, monkeypatch):
        self.home, self.patch, self.store = home, monkeypatch, home / "cache" / "results"
        monkeypatch.setenv("PALLADION_CACHE_DIR", str(home / "cache"))
        monkeypatch.syspath_prepend(str(home))
        monkeypatch.setattr(sys, "argv", [str(home / "scene.py")])
        monkeypatch.setattr(sys, "dont_write_bytecode", True)

    def run(self, scene: str, shared: str = SHARED) -> types.ModuleType:
        """The module, with `entered`: how often each function of the scripts was."""
        (self.home / "scene.py").write_text(scene)
        (self.home / "shared.py").write_text(shared)
        sys.modules.pop("shared", None)
        main = types.ModuleType("__main__")
        main.__file__ = str(self.home / "scene.py")
        self.patch.setitem(sys.modules, "__main__", main)
        contents._given.clear()
        results.begin()
        np.random.seed()
        entered = collections.Counter()

        def watch(frame, event, _):
            if event == "call" and frame.f_code.co_filename.startswith(str(self.home)):
                entered[frame.f_code.co_name] += 1

        sys.setprofile(watch)
        try:
            exec(compile(scene, main.__file__, "exec"), main.__dict__)
        finally:
            sys.setprofile(None)
            main.entered = entered
        return main

    def why(self) -> list[str]:
        """What `run` says and the reasons in its report."""
        return [r for row in results.end().get("cached", ()) for r in row["refused"]]


@pytest.fixture
def bench(tmp_path, monkeypatch):
    return Bench(tmp_path, monkeypatch)


def test_a_function_is_entered_once_and_gives_the_same_again(bench):
    first, second = bench.run(SCENE), bench.run(SCENE)
    assert (first.entered["heavy"], second.entered["heavy"], second.entered["fall"]) == (1, 0, 0)
    (a, *rest, box), colour = first.out
    (b, *again, other), same = second.out
    assert a.tobytes() == b.tobytes() and rest == again and colour == same and type(colour) is type(same)
    assert type(other) is second.Box and other.w == box.w == 5
    plain = bench.run(SCENE.replace("@P.cached\n", "")).out
    assert plain[0][0].tobytes() == a.tobytes() and plain[0][1:4] == rest and plain[1] == colour


@pytest.mark.parametrize("old, new, changed", [
    ("LEVEL = 3", "LEVEL = 4", "LEVEL"), ("x * LEVEL", "x + LEVEL", "helper"), ("half = 2.0", "half = 3.0", "the class Box"),
    ("self.w * self.half", "self.w + self.half", "the class Box"), ("heavy(4)", "heavy(5)", "the argument n"),
    ("box=Box(2)", "box=Box(3)", "its code"), ('"three"', '"four"', "TAGS"), ("P.BLUE", "P.GREEN", "its code"),
    ("x - 7", "x - 8", "far"), ("math.tau", "math.pi", "its code"), ("GAIN = 2.0", "GAIN = 2.5", "shared.GAIN"),
    ("x + 1", "x + 2", "shared.fall"), ("x * fall(x)", "x - fall(x)", "light_at"),
    ("LEVEL = 3", "LEVEL = 3\nnp.seterr(over='raise')", "NumPy's error settings"),
    ("LEVEL = 3", "LEVEL = 3\nimport dataclasses\nP.set_theme(dataclasses.replace(P.current_theme(), frame_height=9.))",
     "the theme"),
])
def test_an_edit_in_what_it_reaches_computes_it_again(bench, old, new, changed):
    from palladion.theme import current_theme, set_theme

    assert (old in SCENE) != (old in SHARED)
    theme = current_theme()
    with np.errstate():
        bench.run(SCENE)
        try:
            again = bench.run(SCENE.replace(old, new), SHARED.replace(old, new))
        finally:
            set_theme(theme)
    assert again.entered["heavy"] == 1
    assert changed in results.end()["cached"][0]["changed"]


@pytest.mark.parametrize("old, new", [
    ("UNUSED = 1", "UNUSED = 2"), ("import functools", "\n\nimport functools"), ("# a remark", "# another"),
    ("'''Words.'''", "'''More words.'''"), ("SPARE = 5", "SPARE = 6"), ("out =", "def later():\n    return 1\nout ="),
    ("a = np.arange(n, dtype=float)\n    seen = [helper(a) + light_at(a)",
     "b = np.arange(n, dtype=float)\n    seen = [helper(b) + light_at(b)"),
    ("LEVEL = 3\nUNUSED = 1\n", "UNUSED = 1\nLEVEL = 3\n"),
])
def test_an_edit_elsewhere_does_not(bench, old, new):
    assert (old in SCENE) != (old in SHARED)
    bench.run(SCENE)
    assert bench.run(SCENE.replace(old, new), SHARED.replace(old, new)).entered["heavy"] == 0


HEAD = """\
import datetime, os, random, threading, time
import numpy as np
import palladion as P
from palladion import expr as X
SEEN, RNG, LOCK, COUNT = [], np.random.default_rng(3), threading.Lock(), 0
SCENE, DOT, DATA = P.Scene(fps=30), P.Dot(), np.zeros(3)
def heavy(x=1):
    y = np.ones(3)
"""


@pytest.mark.parametrize("body, call, why", [
    ("time.perf_counter()", "heavy()", "the clock (time.perf_counter)"),
    ("datetime.datetime.now()", "heavy()", "the clock (datetime.datetime.now)"),
    ("os.environ.get('HOME')", "heavy()", "the system (os.environ)"),
    ("hash('a')", "heavy()", "hash()"), ("globals()", "heavy()", "globals()"),
    ("open('data.txt').read()", "heavy()", "it reads data.txt"), ("np.load('data.npy')", "heavy()", "it reads data.npy"),
    ("os.path.join('a', 'b'); np.savetxt('other.txt', y)", "heavy()", "it reads other.txt"),
    ("np.random.rand(3)", "heavy()", "NumPy's shared generator"), ("np.random.seed(4)", "heavy()", "NumPy's shared generator"),
    ("random.random()", "heavy()", "random's shared generator"), ("RNG.random(3)", "heavy()", "it draws from RNG"),
    ("np.random.default_rng().random()", "heavy()", "a new seed at every run: give default_rng a number"),
    ("SEEN.append(1)", "heavy()", "it changes SEEN"), ("DATA[0] += 1", "heavy()", "it changes DATA"),
    ("x[0] = 1", "heavy(np.zeros(3))", "it changes the argument x"),
    ("global COUNT; COUNT = 1", "heavy()", "it sets the global COUNT"),
    ("np.seterr(over='raise')", "heavy()", "it changes NumPy's error settings"),
    ("LOCK.locked()", "heavy()", "LOCK is a lock, whose content can't be read"),
    ("SCENE", "heavy()", "SCENE is a P.Scene"), ("DOT.get_center()", "heavy()", "DOT is a P.Dot"),
    ("P.Dot()", "heavy()", "it uses P.Dot, which is of scenes"), ("X.sin(1.)", "heavy()", "it uses P.expr.sin, which is of scenes"),
    ("1", "heavy(X.time())", "the argument x is an expression"),
    ("return (i for i in range(3))", "heavy()", "what it gives can't be written down"),
    ("return x", "heavy([P.Dot])", "it uses P.Dot"),
])
def test_what_cannot_be_kept_runs_as_if_unmarked_and_is_named(bench, capfd, body, call, why):
    (bench.home / "data.txt").write_text("1")
    np.save(bench.home / "data.npy", np.ones(2))
    text = f"{HEAD}    {body}\n    return y\n".replace("def heavy", "@P.cached\ndef heavy") + f"out = {call}\n"
    bench.patch.chdir(bench.home)
    for _ in range(2):  # neither run keeps anything
        with np.errstate():
            main = bench.run(text)
        assert main.entered["heavy"] == 1
        reasons = bench.why()
        assert len(reasons) == 1 and why in reasons[0], reasons
        said = capfd.readouterr().err
        assert "P.cached can't keep heavy (scene.py:7): " in said and why in said
        if type(main.out) is np.ndarray:
            main.out[0] = 5  # its own array, not a kept one


@pytest.mark.parametrize("body", [
    "np.random.default_rng(3).random(3)", "random.Random(3).random()", "os.path.join('a', 'b')",
    "from scipy import ndimage; ndimage.gaussian_filter(np.eye(4), 1.)", "P.smooth(.5)", "P.config.frame_width",
    "import math; math.sin(1.)", "np.linalg.svd(np.eye(3))", "float('nan')", "threading.get_ident",
    "from decimal import Decimal; Decimal(1) / 3", "np.array2string(np.ones(2) / 3, precision=2)", "sorted([3, 1], key=lambda v: -v)",
])
def test_what_only_computes_is_kept(bench, body):
    text = f"{HEAD}    {body}\n    return y\n".replace("def heavy", "@P.cached\ndef heavy") + "out = heavy()\n"
    bench.run(text)
    assert bench.why() == []
    assert bench.run(text).entered["heavy"] == 0


def test_a_name_that_is_not_there_is_met_when_the_function_runs(bench):
    text = HEAD.replace("def heavy", "@P.cached\ndef heavy") + "    return P.config.quality if x else y\n"
    assert bench.run(text + "out = heavy(0)\n").out.tolist() == [1, 1, 1]
    assert bench.why() == ["it reads P.config.quality, which is not there"]
    with pytest.raises(Exception, match="quality"):
        bench.run(text + "out = heavy(1)\n")


def test_modules_of_every_kind_count_by_the_values_read_of_them(bench):
    """One in a directory without an `__init__`, one the script makes, and a setting of a package's."""
    (bench.home / "no_init").mkdir()
    (bench.home / "no_init" / "common.py").write_text("import shared\nWIDTH = shared.GAIN * 2\n")
    text = ("import types, warnings\nimport numpy as np\nimport palladion as P\nimport no_init.common\nMADE = types.ModuleType('made')\n"
            "MADE.depth = 1\nwarnings.level = 1\n@P.cached\ndef heavy():\n    return no_init.common.WIDTH + MADE.depth + warnings.level\n"
            "out = heavy()\n")

    def run(text, shared=SHARED):
        sys.modules.pop("no_init.common", None)
        main = bench.run(text, shared)
        assert bench.why() == []
        return main.entered["heavy"], main.out

    try:
        assert [run(text), run(text)] == [(1, 6.0), (0, 6.0)]
        assert run(text, SHARED.replace("GAIN = 2.0", "GAIN = 3.0")) == (1, 8.0)
        assert run(text.replace("depth = 1", "depth = 2")) == (1, 7.0)
        assert run(text.replace("level = 1", "level = 5")) == (1, 10.0)
    finally:
        del warnings.level


START = "import contextlib, dataclasses, functools, importlib, os, pathlib, sys, time, warnings\nimport numpy as np\nimport palladion as P\n"
MARKED = "@P.cached\ndef heavy({}):\n"


@pytest.mark.parametrize("text, old, new", [
    ("@np.errstate(divide='ignore')\ndef shade(x):\n    return x * 2.0\n" + MARKED.format("") + "    return shade(1.)\n", "2.0", "3.0"),
    ("@contextlib.contextmanager\ndef level():\n    yield 2.0\n" + MARKED.format("") + "    with level() as a:\n        return a\n", "2.0", "3.0"),
    ("@functools.singledispatch\ndef size(x):\n    return 1.\n@size.register\ndef _(x: float):\n    return 5.0\n"
     + MARKED.format("") + "    return size(1.)\n", "5.0", "6.0"),
    ("EASE = P.squish_rate_func(P.linear, .2, .8)\n" + MARKED.format("") + "    return EASE(.5)\n", ".8", ".6"),
    (MARKED.format("f") + "    return f(.5).tolist()\nheavy = functools.partial(heavy, P.bezier([np.zeros(3), np.ones(3) * 2.0]))\n", "2.0", "3.0"),
    ("def scaled(f):\n    @functools.wraps(f)\n    def g():\n        return f() * 2.0\n    return g\n@scaled\n@P.cached\ndef maps():\n"
     "    return 1.\n" + MARKED.format("") + "    return maps()\n", "2.0", "3.0"),
    ("def scaled(f):\n    @functools.wraps(f)\n    def g():\n        return f() * 2.0\n    return g\n@P.cached\n@scaled\n@P.cached\n"
     "def heavy():\n    return 1.\n", "2.0", "3.0"),
    ("@P.cached\ndef maps():\n    return np.arange(1200.)\nm = maps()\nm.shape = (30, 40)\n" + MARKED.format("m")
     + "    return m.shape\nheavy = functools.partial(heavy, m)\n", "(30, 40)", "(40, 30)"),
    ("class Field(np.ndarray):\n    pass\nF = np.zeros(3).view(Field)\nF.spacing = .1\n" + MARKED.format("") + "    return F.spacing\n", ".1", ".2"),
    ("class G:\n    def __getstate__(self):\n        return {}\nA = G()\nA.k = 2\n" + MARKED.format("") + "    return A.k\n", "k = 2", "k = 3"),
    ("def pine(k):\n    return k\nKINDS = [pine]\n" + MARKED.format("") + "    return [k.__name__ for k in KINDS]\n", "pine", "spruce"),
    (MARKED.format("") + "    return importlib.import_module('shared').GAIN\n", "GAIN = 2.0", "GAIN = 3.0"),
    ("class Shape:\n    pass\nclass Disc(Shape):\n    size = 2\n" + MARKED.format("")
     + "    return [c.size for c in Shape.__subclasses__()]\n", "size = 2", "size = 3"),
    ("import night as shared\nfrom shared import light_at, wide\n" + MARKED.format("") + "    return shared.GAIN, wide()\n", "GAIN = 2.0", "GAIN = 9.0"),
    ("S = {1, 9}\n" + MARKED.format("") + "    return list(S)\n", "{1, 9}", "{9, 1}"),
    ("@dataclasses.dataclass\nclass Q:\n    a: float = dataclasses.field(default=1., metadata={'unit': 10})\n" + MARKED.format("")
     + "    return dataclasses.fields(Q)[0].metadata['unit']\n", "10", "20"),
    ("Made = dataclasses.make_dataclass('Made', [('x', float, 3.0)])\n" + MARKED.format("") + "    return Made().x\n", "3.0", "4.0"),
    ("HUGE = 10**6000 // 7\n" + MARKED.format("") + "    return HUGE % 1000\n", "// 7", "// 9"),
])
def test_an_edit_that_hides_behind_something_is_not_missed(bench, text, old, new):
    """Behind a library's wrapper, a made function, a pickle, a name used twice, an order: found again or refused, never stale."""
    (bench.home / "night.py").write_text("GAIN = 1.0\n")
    shared = SHARED + "def wide():\n    return GAIN\n"

    def run(text, shared):
        return bench.run(START + text + "out = heavy()\n", shared).out

    edited, theirs = (text.replace(old, new), shared) if old in text else (text, shared.replace(old, new))
    unmarked = [run(t.replace("@P.cached\n", ""), s) for t, s in ((text, shared), (edited, theirs))]
    assert unmarked[0] != unmarked[1]
    assert [run(text, shared), run(text, shared), run(edited, theirs), run(edited, theirs)] == [unmarked[0]] * 2 + [unmarked[1]] * 2


def test_a_function_of_many_names_is_read_as_any_other(bench):
    """More than 255 names or constants give an instruction before each: it is not taken for the one before."""
    names = "".join(f"N{i} = {i}\n" for i in range(300))
    uses = "    a = " + " + ".join(f"N{i}" for i in range(300)) + "\n    b = [" + ", ".join(f"{i}.5" for i in range(300)) + "]\n"
    text = START + names + "import shared\n" + MARKED.format("") + uses + "    from math import tau\n    return a + b[7] + tau + shared.GAIN{}\nout = heavy()\n"
    assert [bench.run(text.format("")).entered["heavy"] for _ in range(2)] == [1, 0] and bench.why() == []
    bench.run(text.format(" + time.time()"))
    assert "the clock (time.time)" in bench.why()[0]


@pytest.mark.parametrize("text, why", [
    ("class Atom:\n    pass\n@P.cached\ndef heavy(atoms):\n    return [(a, atoms[0]) for a in atoms]\nATOMS = [Atom(), Atom()]\n"
     "out = {a: 1 for a in ATOMS}[heavy(ATOMS)[0][0]]\n", "it gives back a Atom that it was given, and a copy is not equal to it"),
    ("EMPTY = object()\n@P.cached\ndef heavy():\n    return [EMPTY, 1, EMPTY]\nout = sum(c is EMPTY for c in heavy()) - 1\n",
     "it gives back a object that it was given"),
    ("class Field(np.ndarray):\n    pass\n@P.cached\ndef heavy():\n    f = np.zeros(3).view(Field)\n    f.k = 1\n    return f\nout = heavy().k\n",
     "it gives a Field, of which a pickle leaves out a part"),
    ("@P.cached\ndef heavy():\n    sys.setrecursionlimit(5000)\n    return 1\nout = heavy()\n", "the process (sys.setrecursionlimit)"),
    ("@P.cached\ndef heavy():\n    warnings.filterwarnings('ignore', 'x')\n    return 1\nout = heavy()\n", "it changes the filters of warnings"),
    ("import types\nS = types.SimpleNamespace(peak=None, _n=None)\n@P.cached\ndef heavy():\n    S.peak = 1\nheavy()\nout = S.peak\n", "it changes S"),
    ("import types\nS = types.SimpleNamespace()\n@P.cached\ndef heavy():\n    S._n = 1\nheavy()\nout = S._n\n", "it changes S"),
    ("from scipy.spatial import Delaunay\nD = Delaunay([(0, 0), (1, 0), (0, 1)])\n@P.cached\ndef heavy():\n    D.mine = 1\nheavy()\nout = D.mine\n",
     "it changes D"),
    ("@P.cached\ndef heavy():\n    class Coarse(UserWarning):\n        pass\n    warnings.warn('x', Coarse)\n    return 1\nout = heavy()\n",
     "what it warns of can't be written down"),
    ("@P.cached\ndef heavy():\n    try:\n        from nowhere.fast import go\n    except ImportError:\n        return 1\nout = heavy()\n", ""),
])
def test_what_a_copy_would_not_be_or_a_skip_would_leave_undone_is_refused(bench, text, why):
    with warnings.catch_warnings(record=True):
        assert bench.run(START + text).out == 1
    assert [why in r for r in bench.why()] == [True] * bool(why)


@pytest.mark.parametrize("body, value, call", [
    ("return norm.pdf(np.arange(3.)).tolist()", "None", "heavy()"), ("return SHADE(np.arange(3.)).tolist()", "None", "heavy()"),
    ("return spsolve(V, np.ones(4)).tolist()", "csr_matrix(np.diag([4., 1, 2, 3]))", "heavy()"),
    ("return V(.2, .2).tolist()", "LinearNDInterpolator([(0, 0), (1, 0), (0, 1), (1, 1)], [0., 1, 2, 4])", "heavy()"),
    ("return V.find_simplex([(.2, .2)]).tolist()", "Delaunay([(0, 0), (1, 0), (0, 1), (1, 1)])", "heavy()"),
    ("return v.normals", "Mesh(3)", "[V.normals, heavy(V)]"), ("return V.exists(2)", "Mesh(3)", "heavy()"),
    ("return [Atom(float(i)) for i in range(3)] == V", "[Atom(float(i)) for i in range(3)]", "heavy()"),
    ("return v.k", "chain(3000)", "heavy(V)"), ("return V.sines", "Table()", "[V.sines, heavy()]"),
    ("return float(V.query([.1, .2])[0])", "KDTree(np.random.default_rng(1).random((500, 2)))", "heavy()"), ("return np.trapz(np.ones(3))", "setattr(np, 'trapz', lambda y: float(y.sum()))", "heavy()"),
])
def test_what_a_packages_object_keeps_for_itself_is_no_change(bench, body, value, call):
    text = START + ("from scipy.stats import norm\nfrom scipy.sparse import csr_matrix\nfrom scipy.sparse.linalg import spsolve\n"
                    "from scipy.interpolate import LinearNDInterpolator\nfrom scipy.spatial import Delaunay, KDTree\n"
                    "SHADE = np.vectorize(lambda x: x * 2, otypes=[float])\n"
                    "class Mesh:\n    def __init__(self, k):\n        self.k = k\n    @functools.cached_property\n    def normals(self):\n"
                    "        return self.k + 1\n    def exists(self, i):\n        return i < self.k\n"
                    "class Table:\n    N = 9\n    @functools.cached_property\n    def sines(self):\n        return self.N\n"
                    "@dataclasses.dataclass(frozen=True, slots=True)\nclass Atom:\n    x: float\n"
                    "def chain(n):\n    last = None\n    for i in range(n):\n        m = Mesh(i)\n        m.next, last = last, m\n    return last\n"
                    f"V = {value}\n@P.cached\ndef heavy(v=None):\n    {body}\nout = {call}\n")
    first = bench.run(text)
    assert first.entered["heavy"] == 1 and bench.why() == []
    again = bench.run(text)
    assert again.entered["heavy"] == 0 and again.out == first.out
    if "trapz" in body:
        assert bench.run(text.replace("y.sum()", "y.sum() * 2")).out == 2 * first.out
        del np.trapz


def test_what_is_set_on_a_tree_counts_and_a_property_first_read_inside_is_named(bench):
    text = START + ("from scipy.spatial import KDTree\nT = KDTree(np.eye(3))\nT.heights = 2.0\n@P.cached\ndef heavy():\n    return T.heights\nout = heavy()\n")
    assert [bench.run(t).out for t in (text, text, text.replace("2.0", "3.0"))] == [2., 2., 3.]
    text = START + ("class Mesh:\n    @functools.cached_property\n    def normals(self):\n        return np.array([3., 4.])\nM = Mesh()\n"
                    "@P.cached\ndef heavy():\n    n = M.normals\n    n /= 5\n    return 1\nheavy()\nout = M.normals.tolist()\n")
    for _ in range(2):
        assert bench.run(text).out == [.6, .8]
        assert bench.why() == ["it is the first to read .normals of M, a cached_property: read that once before you call it"]
    bench.run(text.replace("heavy()\nout", "M.normals\nheavy()\nout"))
    assert bench.why() == ["it changes M, which a run that read its result would not"]


def test_what_is_set_on_a_marked_function_counts(bench):
    text = START + "@P.cached\ndef heavy():\n    return heavy.K\n@P.cached\ndef top():\n    return heavy.K + 1\nheavy.K = 2\nout = heavy(), top()\n"
    assert [bench.run(t).out for t in (text, text, text.replace("K = 2", "K = 3"))] == [(2, 3), (2, 3), (3, 4)]
    bench.run(START + "@P.cached\ndef heavy():\n    heavy.steps = 6\n    return 1\nheavy.steps = 0\nheavy()\nout = heavy.steps\n")
    assert bench.why() == ["it changes an attribute set on it, which a run that read its result would not"]


def test_a_set_of_numbers_comes_back_in_its_own_order_or_is_refused(bench):
    text = START + ("@P.cached\ndef heavy(seed):\n    rng = np.random.default_rng(seed)\n    s = set()\n    for a, b in rng.integers(0, 90, (40, 2)).tolist():\n"
                    "        s.add((a, b))\n    return s\nout = [list(heavy(k)) for k in range(12)]\n")
    plain = bench.run(text.replace("@P.cached\n", "")).out
    assert bench.run(text).out == plain == bench.run(text).out
    assert bench.why() == ["it gives a set of numbers whose order a copy would not have: give a sorted list"]


def test_the_clock_behind_an_import_inside_is_seen(bench):
    for line, read in (("from datetime import datetime", "datetime.now()"), ("import datetime as dt", "dt.date.today()")):
        bench.run(START + f"@P.cached\ndef heavy():\n    {line}\n    return str({read})\nheavy()\n")
        assert "it reads the clock" in bench.why()[0]


def test_a_thread_is_heard_by_the_function_that_started_it_alone(bench, capfd):
    """Not by one that runs beside it: a pool's thread between two calls, or the script's own."""
    (bench.home / "notes.txt").write_text("1")
    text = START + ("import threading\nfrom concurrent.futures import ThreadPoolExecutor\n"
                    "@P.cached\ndef heavy(k):\n    t = threading.Thread(target=lambda: print(f'inner {k}\\n', end=''))\n    t.start(), t.join()\n"
                    "    [np.sin(np.ones(300000)) for _ in range(9 * k)]\n    return k\n"
                    "def shot(k):\n    heavy(k)\n    print(f'after {k}\\n', end='')\n    return k\n"
                    "pool = ThreadPoolExecutor(3)\nwork = pool.map(shot, [1, 3, 5])\n"
                    f"open({str(bench.home / 'notes.txt')!r}).read()\nprint('main\\n', end='')\nout = list(work)\n")
    said = []
    for entered in (3, 0):
        main = bench.run(text)
        assert main.out == [1, 3, 5] and bench.why() == []
        said.append(sorted(capfd.readouterr().out.split("\n")))
    assert said[0] == said[1] == ["", "after 1", "after 3", "after 5", "inner 1", "inner 3", "inner 5", "main"]


def test_what_a_functions_threads_read_is_its_own_whatever_else_they_call(bench):
    """After an inner marked call, in an inner marked function, and in threads that take a finished one's place."""
    text = START + ("from concurrent.futures import ThreadPoolExecutor\n@P.cached\ndef base(k):\n    return k * 2.\n"
                    "def after(k):\n    base(k)\n    return float(np.load('gain.npy'))\n@P.cached\ndef inner(k):\n    return float(np.load('gain.npy'))\n"
                    "@P.cached\ndef one():\n    with ThreadPoolExecutor(2) as ex:\n        return list(ex.map(after, range(3)))\n"
                    "@P.cached\ndef two():\n    with ThreadPoolExecutor(2) as ex:\n        return list(ex.map(inner, range(3)))\n"
                    "@P.cached\ndef three():\n    with ThreadPoolExecutor(2) as ex:\n        list(ex.map(np.sin, range(4)))\n    return one()\n"
                    "out = one(), two(), three()\n")
    bench.patch.chdir(bench.home)
    for gain in (1., 100.):
        np.save("gain.npy", gain)
        assert bench.run(text).out == ([gain] * 3,) * 3
        assert sorted(set(bench.why())) == ["it reads gain.npy: read it outside and pass what it holds"]


def test_many_threads_at_once(bench, capfd):
    text = START + ("import threading\n@P.cached\ndef heavy(n):\n    done = []\n    def one(k):\n        for i in range(20):\n            print(end=f't {k} {i}\\n')\n"
                    "        done.append(k)\n    ts = [threading.Thread(target=one, args=(k,)) for k in range(n)]\n    for t in ts: t.start()\n    for t in ts: t.join()\n"
                    "    return len(done)\nout = heavy(150)\n")
    for entered in (1, 0):
        main = bench.run(text)
        assert (main.out, main.entered["heavy"], capfd.readouterr().out.count("\n")) == (150, entered, 3000)


def test_a_marked_function_in_a_pool_is_kept(bench):
    """A key is made under a higher recursion limit, which is no function's change."""
    text = START + ("from concurrent.futures import ThreadPoolExecutor\n@P.cached\ndef heavy(a):\n    return float(np.sin(a).sum())\n"
                    "with ThreadPoolExecutor(4) as ex:\n    out = list(ex.map(heavy, [np.full(10**5 * (i % 3 + 1), i) for i in range(24)]))\n")
    limit = sys.getrecursionlimit()
    for computed in (24, 0):
        bench.run(text)
        row, = results.end()["cached"]
        assert (row["computed"], row["refused"], sys.getrecursionlimit()) == (computed, [], limit)


def test_threads_that_call_a_marked_function_hear_only_themselves(bench, capfd):
    text = START + ("from concurrent.futures import ThreadPoolExecutor\n@P.cached\ndef heavy(k):\n    print(f'did {k}\\n', end='')\n    [np.sin(np.ones(200000)) for _ in range(9)]\n"
                    "    print(f'end {k}\\n', end='')\n    return k\nout = list(ThreadPoolExecutor(3).map(heavy, range(3)))\n")
    streams = sys.stdout, sys.stderr, warnings.showwarning
    said = []
    for entered in (3, 0):
        assert bench.run(text).out == [0, 1, 2]
        assert (sys.stdout, sys.stderr, warnings.showwarning) == streams
        said.append(sorted(capfd.readouterr().out.split("\n")))
    assert said[0] == said[1] and len(said[0]) == 7


VALUES = """\
import collections, dataclasses, enum, fractions, functools, operator, pathlib, re
import numpy as np
import palladion as P
from scipy.special import erf

@dataclasses.dataclass(frozen=True)
class Plan:
    size: float
    rows: list = dataclasses.field(default_factory=list)
class Kind(enum.Enum):
    A = 1
    B = 2
class Slots:
    __slots__ = ("x",)
    def __init__(self, x):
        self.x = x
class Lazy:
    @functools.cached_property
    def whole(self):
        return 3
    @staticmethod
    def one():
        return 1
Point = collections.namedtuple("Point", "x y")
def curve(x, k=2):
    return x * k
curve.table = [1, 2]
def outer(k):
    return lambda x: x * k
@P.cached
def heavy(v):
    return 1
VALUE = {}
out = heavy(VALUE)
"""


@pytest.mark.parametrize("one, other", [
    ("Plan(1., [1])", "Plan(1., [2])"), ("Plan", "Kind"), ("Kind.A", "Kind.B"), ("Slots(1)", "Slots(2)"), ("Point(1, 2)", "Point(1, 3)"),
    ("collections.deque([1, 2], 5)", "collections.deque([1, 2], 6)"), ("collections.Counter('aab')", "collections.Counter('abb')"),
    ("collections.defaultdict(list, a=[1])", "collections.defaultdict(set, a=[1])"), ("{'a': 1, 'b': 2}", "{'b': 2, 'a': 1}"),
    ("fractions.Fraction(1, 3)", "fractions.Fraction(2, 3)"), ("range(3)", "range(4)"), ("slice(1, 2)", "slice(1, 3)"),
    ("re.compile('a')", "re.compile('a', re.I)"), ("pathlib.Path('a')", "pathlib.Path('b')"), ("1", "1.0"), ("0.0", "-0.0"),
    ("True", "1"), ("np.float32(1)", "np.float64(1)"), ("(1, 2)", "[1, 2]"), ("'a'", "b'a'"), ("1 + 2j", "1 + 3j"),
    ("[0] * 40", "[0.] * 40"), ("[0.] * 40", "[-0.] * 40"), ("[2**70] * 40", "[2**71] * 40"), ("{1, (2, 'a')}", "{1, (2, 'b')}"),
    ("np.zeros(3)", "np.zeros(3, np.float32)"), ("np.zeros((2, 3))", "np.zeros((3, 2))"),
    ("np.eye(3)", "np.asfortranarray(np.eye(3))"), ("np.array([1, 'a'], object)", "np.array([1, 'b'], object)"),
    ("np.ma.array([1, 2], mask=[0, 1])", "np.ma.array([1, 2], mask=[1, 0])"), ("np.float32", "np.float64"), ("np.sin", "np.cos"),
    ("erf", "np.sin"), ("operator.add", "operator.sub"), ("np.vectorize(curve)", "np.vectorize(outer(2))"),
    ("functools.partial(curve, k=2)", "functools.partial(curve, k=3)"), ("outer(1)", "outer(2)"), ("Lazy().one", "Slots(3).__init__"),
    ("np.poly1d([1, 2])", "np.poly1d([1, 3])"), ("P.BLUE", "P.RED"), ("P.smooth", "P.linear"), ("curve", "outer"),
    ("[curve, setattr(curve, 'table', 1)]", "[curve, None]"), ("np.random.PCG64(3)", "np.random.PCG64(4)"),
])
def test_values_count_by_their_whole_content(bench, one, other):
    def run(value):
        main = bench.run(VALUES.replace("VALUE = {}", f"VALUE = {value}"))
        assert bench.why() == [], value
        return main.entered["heavy"]

    assert [run(one), run(other), run(one), run(other)] == [1, 1, 0, 0]


def test_what_it_gives_cannot_be_written_to_on_any_run(bench):
    text = ("import numpy as np\nimport palladion as P\nBASE = np.arange(6.)\n@P.cached\ndef heavy(a):\n"
            "    return {'same': a, 'view': BASE[2:], 'list': [1, 2]}\nARG = np.ones(3)\nout = heavy(ARG)\n")
    for entered in (1, 0, 0):
        main = bench.run(text)
        assert main.entered["heavy"] == entered
        for name in ("same", "view"):
            with pytest.raises(ValueError, match="read-only"):
                main.out[name][0] = 7
            with pytest.raises(ValueError):
                main.out[name].flags.writeable = True
        assert main.out["list"] == [1, 2]
        main.out["list"].append(3)  # the script's own; the kept one stays
        main.ARG[0], main.BASE[2] = 9, 9  # nor is it what the function was given
        assert main.out["same"].tolist() == [1, 1, 1] and main.out["view"].tolist() == [2, 3, 4, 5]


def test_what_it_prints_and_warns_of_is_said_again(bench, capfd):
    text = ("import sys\nimport warnings\nimport numpy as np\nimport palladion as P\n@P.cached\ndef heavy():\n"
            "    print('energy', 3)\n    print('late', file=sys.stderr)\n    warnings.warn('coarse')\n    print('end')\n"
            "    return np.log(np.zeros(2))\nout = heavy()\n")
    said = []
    for entered in (1, 0):
        with warnings.catch_warnings(record=True) as warned:
            warnings.simplefilter("always")
            assert bench.run(text).entered["heavy"] == entered
        said.append((capfd.readouterr(), [(str(w.message), w.category, os.path.basename(w.filename), w.lineno) for w in warned]))
    assert said[0] == said[1]
    assert said[0] == (("energy 3\nend\n", "late\n"), [("coarse", UserWarning, "scene.py", 9), (
        "divide by zero encountered in log", RuntimeWarning, "scene.py", 11)])
    assert sys.stdout.__class__.__name__ != "_Heard"


def test_kept_functions_that_use_each_other(bench):
    text = ("import numpy as np\nimport palladion as P\nGAIN = 2\n@P.cached\ndef maps(n):\n    print(n)\n    return [np.full(9000, i) for i in range(n)]\n"
            "class Sky:\n    def __init__(self, k):\n        self.k = k\n    @P.cached\n    def shade(self, m):\n        return m * self.k\n"
            "@P.cached\ndef heavy(ms):\n    return sum(Sky(GAIN).shade(m).sum() for m in ms) + len(maps(2))\nout = heavy(maps(3))\n")
    assert bench.run(text).entered["shade"] == 3
    read, was = [], contents.as_it_lies
    bench.patch.setattr(contents, "as_it_lies", lambda a: read.append(a.nbytes) or was(a))
    again = bench.run(text)
    assert not again.entered["heavy"] + again.entered["maps"] + again.entered["shade"]
    assert [n for n in read if n > 4096] == []  # what a kept function gave is known without reading it
    other = bench.run(text.replace("GAIN = 2", "GAIN = 3"))
    assert (other.entered["heavy"], other.entered["shade"], other.entered["maps"]) == (1, 3, 0)


@pytest.mark.parametrize("a", [
    np.arange(24.).reshape(2, 3, 4), np.asfortranarray(np.arange(6.).reshape(2, 3)), np.arange(24).reshape(2, 3, 4).transpose(1, 0, 2),
    np.arange(24.)[::3], np.arange(24.).reshape(4, 6)[::-1, ::2], np.array(3.5), np.zeros((0, 3), np.float32), np.arange(3, dtype=">i4"),
    np.array([(1, 2.)], [("i", int), ("x", float)]), np.array(["a", "bcd"]), np.array([1, None, "x"], object), np.ones((1, 1)),
    np.ones(5000, bool), np.broadcast_to(np.arange(3.), (4, 3)),
])
def test_an_array_comes_back_with_its_type_shape_and_order_in_memory(a):
    b, same = Packed.of([a, a], Given).result()
    assert b is same or a.dtype == object
    assert (b.dtype, b.shape) == (a.dtype, a.shape) and np.array_equal(a, b)
    assert b.strides == a.strides and (a.dtype == object or not b.flags.writeable)
    if a.dtype == object:
        return
    contents._given.clear()
    assert contents.of_array(b) == contents.of_array(a) != contents.of_array(np.r_[b.reshape(-1), b.reshape(-1)])


def test_a_script_that_writes_into_a_result_is_told_what_made_it_read_only(tmp_path):
    (tmp_path / "scene.py").write_text("import numpy as np\nimport palladion as P\n@P.cached\ndef f():\n    return np.zeros(3)\n"
                                       "f()[0] = 1\n")
    p = subprocess.run([sys.executable, "scene.py"], cwd=tmp_path, capture_output=True, text=True,
                       env={**os.environ, "PALLADION_CACHE_DIR": str(tmp_path / "cache")})
    assert p.returncode == 1 and p.stderr.endswith("read-only\nWhat a function marked @P.cached gives can't be written to: "
                                                   ".copy() it first.\n")


def test_two_processes_with_other_hashes_of_text_find_each_others_results(tmp_path):
    """Two at once, then one: a set's order and `hash` differ from process to process."""
    (tmp_path / "shared.py").write_text(SHARED)
    (tmp_path / "scene.py").write_text(SCENE + "from palladion import results\nprint(results.end()['cached'][0]['computed'])\n")

    def start(seed):
        return subprocess.Popen([sys.executable, "scene.py"], cwd=tmp_path, stdout=subprocess.PIPE, text=True,
                                env={**os.environ, "PYTHONHASHSEED": str(seed), "PALLADION_CACHE_DIR": str(tmp_path / "cache")})

    together = [start(1), start(2)]
    assert [p.communicate()[0].strip() in "01" and p.returncode for p in together] == [0, 0]
    assert start(3).communicate()[0].strip() == "0"
    assert len(list((tmp_path / "cache" / "results").iterdir())) == 1


def test_the_store_holds_so_much_and_drops_what_was_used_longest_ago(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_RESULTS_GB", "0.0001")  # 100 kB
    store = Store(tmp_path / "results")
    big = Packed.of(np.zeros(4000), Given)  # 32 kB
    for i, name in enumerate("abc"):
        store.save(store.path(name, "k"), big, {}, 1., [])
        os.utime(store.path(name, "k"), (i, i))
    assert store.load(store.path("a", "k"))  # used now
    store.save(store.path("d", "k"), big, {}, 1., [])
    assert sorted(p.name for p in store.root.iterdir()) == ["a-k", "c-k", "d-k"]
    with pytest.raises(contents.Refused, match="the store holds 0.0001"):
        store.save(store.path("e", "k"), Packed.of(np.zeros(20000), Given), {}, 1., [])


def test_a_file_cut_short_is_computed_again(bench):
    bench.run(SCENE)
    file, = bench.store.iterdir()
    for size in (0, 10, 200, file.stat().st_size - 1):
        os.truncate(file, size)
        assert bench.run(SCENE).entered["heavy"] == 1
        assert bench.run(SCENE).entered["heavy"] == 0


def test_no_cache_neither_reads_nor_writes(bench):
    bench.patch.setattr(sys, "argv", ["scene.py", "--no-cache"])
    assert [bench.run(SCENE).entered["heavy"] for _ in range(2)] == [1, 1] and not bench.store.exists()
    with pytest.raises(ValueError, match="read-only"):  # and the script meets the same arrays
        bench.run(SCENE).out[0][0][0] = 1


def test_check_computes_every_kept_result_again_and_compares_the_bytes(bench):
    now = SCENE.replace("LEVEL = 3", "LEVEL = 3\nimport logging").replace("far(2)", "logging.makeLogRecord({}).created")  # what no digest sees
    bench.run(SCENE), bench.run(now)
    bench.patch.setenv("PALLADION_CACHED", "check")
    assert bench.run(SCENE).entered["heavy"] == 1
    with pytest.raises(results.ResultDiffers, match=r"heavy \(scene.py:\d+\) computed again from the same inputs gives another"):
        bench.run(now)


def test_what_the_run_says(bench, capfd):
    bench.run(SCENE)
    told, = results._told.values()
    for how, line in [
            ({"saved": 28.2, "found": 1, "computing": 0.}, "palladion: cached: heavy 28.2 s saved\n"),
            ({"computing": 3.7, "changed": ["LEVEL", "a", "b", "c"]},
             "palladion: cached: heavy 3.7 s computed because LEVEL, a, b and 1 more changed\n"),
            ({"computing": 0.01}, ""),
            ({"looking": 30., "found": 20000, "computed": 0, "saved": 2., "computing": 0.},
             "palladion: P.cached costs heavy (scene.py:26) more than it saves: its first 20000 calls take 2.0 s to "
             "compute and took 30.0 s to look up, so the others were just made. Mark what calls it instead\n")]:
        results._told["f"] = results._Told(**{**vars(told), **how})
        results._told.pop(next(iter(results._told))) if len(results._told) > 1 else None
        capfd.readouterr()
        row, = results.end()["cached"]
        assert capfd.readouterr().err == line and row["at"] == "scene.py:26"
    assert results.end() == {}


def test_a_function_that_costs_more_to_look_up_is_just_called(bench):
    main = bench.run(SCENE)
    told, = results._told.values()
    told.looking = 9.
    assert main.heavy(4)[0][0].flags.writeable and (told.found, told.computed) == (0, 1)


@pytest.mark.parametrize("wrong", [3, np.sin, types.SimpleNamespace])
def test_the_mark_is_for_functions(wrong):
    with pytest.raises(TypeError, match="right above its def"):
        results.cached(wrong)


PICTURE = """\
import sys
import palladion as P
from palladion.shader import source
runs = []
by_ffmpeg = source._by_ffmpeg
source._by_ffmpeg = lambda *a: runs.append(a) or by_ffmpeg(*a)
paint = P.ImagePaint("it.png")
print(len(runs), paint.pixels[0, 0].tolist(), paint.pixels.flags.writeable)
"""


def test_a_picture_s_file_is_decoded_once_for_all_runs(tmp_path):
    from palladion.three_d.tests.gltf_maker import png

    (tmp_path / "scene.py").write_text(PICTURE)

    def run(*flags, **env) -> str:
        done = subprocess.run([sys.executable, "scene.py", *flags], cwd=tmp_path, capture_output=True, text=True,
                              env={**os.environ, "PALLADION_CACHE_DIR": str(tmp_path / "cache"),
                                   "PALLADION_BLOB_ROOT": str(tmp_path / "blobs"), **env})
        assert done.returncode == 0, done.stderr
        return done.stdout.strip()

    def picture(red: int) -> None:
        pixels = np.full((4, 6, 4), 255, np.uint8)
        pixels[..., 0] = red
        (tmp_path / "it.png").write_bytes(png(pixels))

    picture(10)
    assert run() == "1 [10, 255, 255, 255] False"
    assert run() == "0 [10, 255, 255, 255] False"
    assert run("--no-cache") == "1 [10, 255, 255, 255] False"
    assert run(PALLADION_CACHED="check") == "1 [10, 255, 255, 255] False"
    picture(20)
    assert run() == "1 [20, 255, 255, 255] False"
    picture(10)
    assert run() == "0 [10, 255, 255, 255] False"
    for kept in (tmp_path / "cache").rglob("pictures-*"):
        kept.write_bytes(kept.read_bytes()[:-1])  # cut short: as good as none
    assert run() == "1 [10, 255, 255, 255] False"


def test_a_picture_saved_while_it_is_read_is_kept_as_what_was_read(tmp_path, monkeypatch):
    from palladion.shader import source
    from palladion.three_d.tests.gltf_maker import png

    def picture(red: int) -> bytes:
        return png(np.full((4, 6, 4), (red, 0, 0, 255), np.uint8))

    file, by_ffmpeg = tmp_path / "it.png", source._by_ffmpeg
    store = Store(tmp_path / "cache" / "results")
    monkeypatch.setattr(results, "_store", lambda f=None: store)
    monkeypatch.setattr(source, "_by_ffmpeg", lambda *a: file.write_bytes(picture(20)) and by_ffmpeg(*a))
    file.write_bytes(picture(10))
    assert source.decoded(file, "it")[0, 0, 0] == 10
    file.write_bytes(picture(10))
    assert source.decoded(file, "it")[0, 0, 0] == 10
    assert len(list((tmp_path / "cache" / "pictures").iterdir())) == 1 and not store.root.exists()


def test_several_are_made_at_once_and_those_that_do_not_fit_push_none_out(tmp_path, monkeypatch):
    asked = []
    monkeypatch.setattr(results, "_store", lambda f=None: store)
    monkeypatch.setenv("PALLADION_RESULTS_GB", str(4 * 2.5 * 8000 / 1e9))  # two and a half of them, in a folder that has a quarter

    def make(which):
        asked.append(list(which))
        return [np.full(1000, k, np.float64) for k in which]

    def run(keys, **how) -> list:
        asked.clear()
        got = dict(results.each_by_content("numbers", list(keys), make, **how))
        assert [got[k][0] for k in range(len(keys))] == list(range(len(keys)))
        return asked[:]

    store = Store(tmp_path / "cache" / "results")
    assert [run("abcd") for _ in range(3)] == [[[0, 1, 2, 3]], [[0, 1]], [[0, 1]]]
    monkeypatch.setattr(results, "_AT_ONCE", 20)
    assert run("vwxyz", sizes=[9, 9, 9, 30, 1]) == [[0, 1], [2], [3], [4]]
    held = [Store(tmp_path / "cache" / "results") for _ in range(3)]  # of three scripts
    for store in held:
        time.sleep(.02)  # a file's time goes by the kernel's clock, whose steps are a few ms
        store.beside("numbers", .25)._held = 0
        run([f"{id(store)}-{k}" for k in range(2)])
    assert sum(f.stat().st_size for f in (tmp_path / "cache" / "numbers").iterdir()) <= 2.5 * 8000
    monkeypatch.setenv("PALLADION_CACHED", "check")
    last = [f"{id(store)}-{k}" for k in range(2)]
    assert run(last) == [[0, 1]] and run([*last, "one more"]) == [[0, 1, 2]] and run([*last, "one more"]) == [[0, 1, 2]]
    with pytest.raises(results.ResultDiffers):
        list(results.each_by_content("numbers", last[1:], make))
    monkeypatch.delenv("PALLADION_CACHED")
    with pytest.raises(ValueError, match="1 numbers were made of 2"):
        list(results.each_by_content("numbers", ["p", "q"], lambda which: make(which)[:1]))
