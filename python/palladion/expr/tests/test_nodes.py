"""The two makers of expression nodes (`palladion.expr._nodes`): the compiled one and Python's build the same graphs,
refuse the same things, and keep a node no longer than what holds it."""

import gc
import json
import os
import subprocess
import sys
import types
import weakref

import numpy as np
import pytest

from palladion import expr as X
from palladion.expr import Expr, Op, Type, _nodes, const, lift, param, read, time

# Every operator on every kind of operand, then a thousand random nodes over what came out: printed as the graph's bytes,
# the reprs, and what was refused with which words.
PROGRAM = r"""
import hashlib, json, operator, random, sys
import numpy as np
from palladion import expr as X
from palladion.expr import Expr, Graph, Op, Type
t, p, q = X.time(), X.param(0), X.param(1)
operands = {"expr": t * 2, "bool expr": t < 1, "float": 1.5, "minus zero": -0.0, "nan": float("nan"), "int": 3, "big": 10**400,
            "true": True, "np.float64": np.float64(2.5), "np.float32": np.float32(.1), "np.int64": np.int64(7),
            "np.bool_": np.bool_(True), "0-d": np.array(4.0), "0-d object": np.array(p, dtype=object), "1-d": np.array([1.0, 2.0]),
            "objects": np.array([p, 2.0], dtype=object), "list": [1.0], "none": None, "text": "a", "complex": 1j}
operators = {n: getattr(operator, n) for n in ("add", "sub", "mul", "truediv", "pow", "mod", "floordiv", "eq", "ne", "lt", "le", "gt",
                                               "ge", "and_", "or_")}
g, seen, said = Graph(), [], []
def note(label, f):
    try:
        with np.errstate(all="ignore"):
            r = f()
    except Exception as e:
        said.append([label, type(e).__name__, str(e)]); return
    said.append([label, type(r).__name__, repr(r)])
    for x in (r.flat if isinstance(r, np.ndarray) else r if isinstance(r, tuple) else (r,)):
        if isinstance(x, Expr):
            seen.append(x); g.index(x)
            said.append([x.has_time, x.has_param, x.has_loop, x.op, x.type, x.index, len(x.args), repr(x.value)])
for name, f in operators.items():
    for k, v in operands.items():
        note(f"p {name} {k}", lambda: f(p, v)); note(f"{k} {name} p", lambda: f(v, p))
for name, f in (("neg", operator.neg), ("pos", operator.pos), ("abs", abs), ("invert", operator.invert), ("float", float), ("bool", bool),
                ("lift", X.lift), ("const", X.const), ("sin", X.sin)):
    for k, v in operands.items(): note(f"{name} {k}", lambda: f(v))
note("loop", lambda: X.loop(5, (0.0, p), lambda k, a, b: (a + k * t, X.where(a < b, X.loop(3, b, lambda j, s: s + j * k), b))))
table = lambda: X.SampledTable(0., 1., [1., 2., 4.])
note("tables", lambda: (X.sampled(table(), t), X.sampled(table(), t)))
r = random.Random(3); pool = [e for e in seen if e.type == Type.F64 and not e.has_loop]
for i in range(1000):
    a, b = r.choice(pool), r.choice([r.choice(pool), r.random(), r.randrange(5)])
    f = r.choice([operator.add, operator.sub, operator.mul, operator.truediv, operator.pow, X.minimum, X.where])
    e = X.where(a < b, a, b) if f is X.where else f(a, b); pool.append(e); g.index(e)
print(json.dumps({"nodes": X._nodes.report()["nodes"], "count": len(g.nodes),
                  "graph": hashlib.sha256(g.to_bytes({t: i for i, t in enumerate(g.tables)})).hexdigest(), "said": said}))
"""


def compiled() -> None:
    module, why = _nodes.compiled()
    if module is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(why)
        pytest.skip(why)


def test_both_build_the_same_graph_and_refuse_the_same_operands():
    compiled()
    got = []
    for which in ("python", "compiled"):
        p = subprocess.run([sys.executable, "-c", PROGRAM], capture_output=True, text=True,
                           env={**os.environ, "PALLADION_EXPR_NODES": which})
        assert p.returncode == 0, p.stderr
        got.append(json.loads(p.stdout))
        assert got[-1].pop("nodes") == which
    python, native = got
    assert [x for x in zip(python.pop("said"), native.pop("said"), strict=True) if x[0] != x[1]] == []
    assert python["count"] > 200 and python == native


# A graph's numbers and bytes, and what it refuses, with what a scene has least of: equal targets and tables, loops in
# loops, a loop variable kept, numbers no field takes.
GRAPHS = r"""
import hashlib, json, random
from palladion import expr as X
from palladion.expr import Expr, Graph, Op, Type
from palladion.ir import schema_fb as fb
from palladion.ir.builder import builder, report
class Target:
    def __init__(self, k): self.k = k
    def __hash__(self): return hash(self.k)
    def __eq__(self, other): return self.k == other.k
    def __repr__(self): return f"target {self.k}"
t, p, kept, said = X.time(), X.param(0), [], []
def said_of(f):
    try: said.append(f())
    except Exception as e: said.append([type(e).__name__, str(e)])
def written(g, *exprs, tables={}, force=True):
    b = builder(1); b.ForceDefaults(force)
    refs = [g.write_ref(b, e) for e in exprs]
    graph = g.write(b, tables)
    fb.CompositionStart(b); fb.CompositionAddExpr(b, graph); b.Finish(fb.CompositionEnd(b))
    return [refs, hashlib.sha256(bytes(b.Output())).hexdigest(), len(g.nodes), [repr(x) for x in (g.reads, g.tables, g.unbound)]]
x = X.read(Target(1)) * X.read(Target(2)) + X.read(Target(1))
deep = X.loop(4, (0., p, t), lambda k, a, b, c: (a + k * b, X.loop(3, b, lambda j, s: s + j * k * c), X.where(a < c, a, c)))
table = lambda k: X.SampledTable(0., 1., [[1., k], [2., 4.], [k, 8.]])
s = [X.Expr(Op.Sampled, Type.F64, (t * i,), 0., i % 2, table(i // 2)) for i in range(4)]
for force in (True, False):
    said_of(lambda: written(Graph(), (x, t), [*deep, x], (), force=force))
    said_of(lambda: written(Graph(), s, tables={table(0): 7, table(1): 2**32 - 1}, force=force))
    said_of(lambda: written(Graph(), force=force))
said_of(lambda: written(Graph(), s, tables={table(0): 7}))
said_of(lambda: written(Graph(), s, tables=None))
X.loop(4, 0., lambda k, a: kept.extend((k, a)) or a + k)
said_of(lambda: written(Graph(), (x, kept[1] + 1, kept[0])))
def after_a_kept_variable():
    g = Graph(); g.index(kept[1] * kept[0]); return [repr(g.unbound), g.unbound is kept[1]]
said_of(after_a_kept_variable)
for i in (-1, 2**32 - 1, 2**32, 2**62): said_of(lambda: written(Graph(), (X.param(i),)))
said_of(lambda: written(Graph(), (Expr(Op.Add, Type.F64, (t, p, x, t)), Expr(Op.Loop, Type.Tuple, ()), Expr(Op.Neg, Type.F64, (t,), -0.0, 9))))
r = random.Random(5); pool = [t, p, x, *deep, X.const(-0.0), X.const(float("nan"))]
for i in range(3000): pool.append(r.choice(pool[-40:]) * r.choice(pool) + r.random())
said_of(lambda: written(Graph(), *(r.sample(pool, 3) for _ in range(200))))
print(json.dumps([X._nodes.report()["nodes"], report()["writer"], said]))
"""


def test_a_graph_is_the_same_from_either_nodes_and_either_writer():
    compiled()
    got = {}
    for nodes in ("python", "compiled"):
        for writer in ("python", "compiled"):
            p = subprocess.run([sys.executable, "-c", GRAPHS], capture_output=True, text=True,
                               env={**os.environ, "PALLADION_EXPR_NODES": nodes, "PALLADION_WIRE_WRITER": writer})
            assert p.returncode == 0, p.stderr
            *which, got[nodes, writer] = json.loads(p.stdout)
            assert which == [nodes, writer]
    want = got.pop(("python", "python"))
    names = [said[0] for said in want if isinstance(said[0], str)]
    assert names == ["KeyError", "ValueError", "ValueError", *names[3:]] and "outside its loop" in str(want)
    for which, said in got.items():
        for i, (a, b) in enumerate(zip(want, said, strict=True)):
            assert a == b, (which, i)


# Whole lists at once, against the elementwise arithmetic they stand for: every pair of operands, every operation.
LISTS = r"""
import itertools, json
import numpy as np
from palladion import expr as X
from palladion.expr import Op
from palladion.mobject import frame, values
np.seterr(all="ignore")
t, p, kept = X.time(), X.param(0), []
X.loop(3, 0., lambda k, a: kept.extend((k, a)) or a + k)
pool = [0.0, -0.0, 1.0, -1.0, 2.5, float("nan"), float("inf"), -float("inf"), 0, 1, 3, np.float64(0.0),
        np.float64(1.0), np.float64(-0.0), t, t * 2, p, p * 2, kept[0], kept[1], kept[0] * t, X.const(0.0),
        X.const(1.0), X.const(-0.0), X.const(4.0), X.sin(X.const(2.0)), X.const(2.0) + 1]
def same(a, b):
    if isinstance(a, X.Expr) or isinstance(b, X.Expr): return a is b
    return repr(float(a)) == repr(float(b))
said, short = [], []
xs, ys = map(list, zip(*itertools.product(pool, pool)))
for op, ufunc, folding, want in ((Op.Mul, np.multiply, False, None), (Op.Add, np.add, False, None),
                                 (Op.Sub, np.subtract, False, None), (Op.Mul, None, True, frame.mul), (Op.Add, None, True, frame.add)):
    want = want or (lambda a, b: values._apply(ufunc, X.UFUNCS[ufunc], (a, b)))
    asked = []
    def other(a, b): asked.append((a, b)); return want(a, b)
    got = X.pairwise(op, xs, ys, other, folding)
    wrong = [(op, folding, repr(a), repr(b), repr(g)) for a, b, g in zip(xs, ys, got, strict=True) if not same(g, want(a, b))]
    assert not wrong, wrong[:5]
    short.append(len(xs) - len(asked))
    said.append([repr(g) for g in got])
    # What is one object, an operand among them: not two from one kind of nodes and one from the other.
    first, own = {}, [g for a, b, g in zip(xs, ys, got) if not any(a is x and b is y for x, y in asked)]
    said.append([first.setdefault(id(v), i) for i, v in enumerate([*xs, *ys, *own])])
    for a, b in itertools.product([t < 1, True, False, *pool], repeat=2):  # what a boolean is refused with, or comes to
        try: alone = want(a, b)
        except TypeError as e: alone = str(e)
        try: got, = X.pairwise(op, [a], [b], want, folding)
        except TypeError as e: got = str(e)
        assert got == alone if isinstance(alone, str) else same(got, alone), (op, folding, a, b, got, alone)
for vs in [*([v] for v in pool), [True], [t < 1], pool, [1.0, 2.0], [1.0, t], []]:
    out, varies, plain = X.folded(vs, values.fold)
    assert all(same(a, values.fold(v)) and type(a) is type(values.fold(v)) for a, v in zip(out, vs, strict=True)), vs
    assert varies == any(isinstance(v, X.Expr) for v in out), vs
    assert plain == all(isinstance(v, X.Expr) or type(v) is float and np.isfinite(v) for v in out), vs
    said.append([repr(out), varies, plain])
a, b = X.read("a"), X.read("b")
deep = X.loop(2, 0., lambda k, s: s + b * k)
said.append([X.reads_in(r) for r in ([], [p, X.const(1.0)], [a * a + a], [a, a + t], [deep, a, X.sin(b)], [deep], [a * b + a, X.sin(a)],
                                      [(a + X.read("c")) * (b + a)])])
def refused(f):
    try: f()
    except Exception as e: return [type(e).__name__, str(e)]
def fails(*given): raise LookupError(str(given))
said.append([refused(f) for f in (lambda: X.pairwise(Op.Add, [1.0], [], None, False), lambda: X.pairwise(Op.Div, [1.0], [1.0], None, False),
             lambda: X.pairwise(Op.Sub, [1.0], [1.0], None, True), lambda: X.pairwise(Op.Add, [1.0, 2], [1.0, 3], fails, True),
             lambda: X.folded([1.0, None], fails), lambda: X.reads_in([a, 1.0]))])
def numpys(rows, width):  # what `packed` may answer for, as numpy reads it
    try: a = np.asarray(rows)
    except (ValueError, OverflowError): return None
    if a.dtype not in (np.int64, np.float64) or a.size == 0: return None
    return (a.dtype == np.int64, a.shape, a.tobytes())
big, taken = 2**63, 0
for rows in ([1.0, -0.0, float("nan")], [1, 2, -big, big - 1], [1, 2.5, 2**53 + 1], [[1, 2], [3, 4]], [(1.0, 2), [3, 4.0]], [[1, 2, 3]],
             [], [[]], [big], [big, 1.0], [-big - 1], [True, False], [1, True], [1.0, True], ["1"], [None], [1.0, None], [[1, 2], [3]],
             [[1, 2], 3], [1, [2, 3]], [1j], [np.float64(1.0), 2.0], [np.arange(2), [1, 2]], [[[1, 2]]], (1.0, 2.0), np.ones(2), [t]):
    for width in (0, 1, 2, 3):
        got = X.packed(rows, width)
        said.append(got and [got[0].hex(), got[1], got[2]])
        if got:
            data, ints, in_rows = got
            assert type(data) is bytearray
            shape = (len(rows), width) if in_rows else (len(rows),)
            assert (ints, shape, bytes(data)) == numpys(rows, width), (rows, width)
            taken += 1
assert taken == 3 * 3 + 2 + 1, taken
print(json.dumps([X._nodes.report()["nodes"], short, said[:-108], said[-108:]]))
"""


def test_whole_lists_are_what_their_pairs_are():
    """`pairwise`, `folded` and `reads_in` from both makers, and the pairs they answer themselves the same ones."""
    compiled()
    got = []
    for which in ("python", "compiled"):
        p = subprocess.run([sys.executable, "-c", LISTS], capture_output=True, text=True,
                           env={**os.environ, "PALLADION_EXPR_NODES": which})
        assert p.returncode == 0, p.stderr
        got.append(json.loads(p.stdout))
        assert got[-1].pop(0) == which
    short, said, _ = got[0]
    assert min(short) > 100 and said[-2] == [[], [], ["a"], ["a"], ["b", "a"], ["b"], ["a", "b"], ["a", "b", "c"]]
    assert [name for name, _ in said[-1]] == ["ValueError"] * 3 + ["LookupError"] * 2 + ["TypeError"]
    assert got[0] == got[1]


def test_a_graph_ends_with_what_holds_it():
    e = time()
    for i in range(200_000):
        e = e + 1.0
    g = X.Graph()
    assert g.index(e) == 200_001 and g.index(e) == 200_001 and g.nodes[-1] is e and g.nodes[0].op == Op.Time
    g.mine = g  # a ring
    gone = [weakref.ref(e), weakref.ref(g)]
    del e, g
    gc.collect()
    assert [r() for r in gone] == [None, None]


def test_one_node_for_one_key():
    x = time() * 2 + param(0)
    assert time() * 2 + param(0) is x and Expr(x.op, x.type, list(x.args)) is x
    assert const(0.0) is not const(-0.0) and const(1.0) is not const(True) and const(1) is const(1.0)
    assert Expr(op=Op.Param, type_=Type.F64, index=3) is param(3)
    a, b = object(), object()
    k = Expr(Op.LoopIndex, Type.F64, owner=a)
    assert Expr(Op.LoopIndex, Type.F64, owner=a) is k and Expr(Op.LoopIndex, Type.F64, owner=b) is not k


def test_a_number_too_large_for_a_node_is_refused():
    for call in (lambda: Expr(Op.Time + 2**32, Type.F64), lambda: Expr(Op.Time, 2**70), lambda: Expr(-1, 0), lambda: param(2**70)):
        with pytest.raises(ValueError, match="its index has 64 bits"):
            call()
    assert param(-2**63).index == -2**63


def test_a_node_is_immutable():
    e = time() + 1
    for change in (lambda: setattr(e, "value", 2.0), lambda: setattr(e, "other", 2), lambda: delattr(e, "args")):
        with pytest.raises(AttributeError, match="an Expr is immutable"):
            change()


def test_a_node_lives_as_long_as_what_holds_it():
    e = time() * 123.25
    gone = [weakref.ref(e), weakref.ref(e.args[1])]
    del e
    assert [r() for r in gone] == [None, None]
    assert (time() * 123.25).args[1].value == 123.25

    if _nodes.report()["nodes"] != "compiled":
        return  # Python's table holds its keys, a read's target among them: this ring stays

    class Target:  # what a read's target is: it holds nodes, and a node holds it
        pass

    target = Target()
    target.value = read(target) + 1
    gone = weakref.ref(target)
    del target
    gc.collect()
    assert gone() is None


def test_nodes_come_and_go_by_the_thousand():
    """The table finds what lives, whatever died around it."""
    kept = {}
    for i in range(20000):
        e = param(i % 97) * float(i)
        if i % 7 == 0:
            kept[i] = e
        if i % 11 == 0:
            kept.pop(i - 770, None)
    assert all(param(i % 97) * float(i) is e for i, e in kept.items())


@pytest.mark.skipif(_nodes.report()["nodes"] != "compiled", reason="Python's dict searches again for ever here")
def test_a_target_whose_equality_makes_nodes():
    class Target:
        def __init__(self, k):
            self.k = k

        def __hash__(self):
            return 5

        def __eq__(self, other):
            made = [param(i) + self.k for i in range(3000)]  # the table grows and shrinks under the search
            return len(made) == 3000 and self.k == other.k

    reads = [read(Target(i)) for i in range(5)]
    assert all(read(Target(i)) is r for i, r in enumerate(reads))


def test_a_deep_chain_ends_without_the_stack():
    e = time()
    for i in range(200_000):
        e = e + 1.0
    del e
    assert X.time().has_time


def test_the_choice(tmp_path, monkeypatch):
    module, why = _nodes.compiled(tmp_path)
    assert module is None and "build the release preset" in why
    monkeypatch.setenv("PALLADION_EXPR_NODES", "fast")
    with pytest.raises(_nodes.ExprNodesUnavailable, match="it is `python`, `compiled` or unset"):
        _nodes.choose()


def test_a_second_import_has_nodes_of_its_own():
    """What a script gets that puts another checkout first on its path: both SDKs work, apart."""
    program = """
import sys
from palladion import expr as first
a = first.time() + 1
for name in [n for n in sys.modules if n.startswith('palladion')]: del sys.modules[name]
from palladion import expr as second
b = second.time() + 1
assert first.Expr is not second.Expr and type(a) is first.Expr and type(b) is second.Expr
assert type(a * 2) is first.Expr and type(2 * b) is second.Expr and first.time() + 1 is a and second.time() + 1 is b
for f in (lambda: a + b, lambda: b * a, lambda: a < b):
    try: f()
    except TypeError as e: assert 'is not a number or an Expr' in str(e), e
    else: raise SystemExit('two SDKs in one expression')
"""
    subprocess.run([sys.executable, "-c", program], check=True)


def test_a_float_that_says_what_it_is():
    class Odd(float):
        def __float__(self):
            return 42.0

    x = Odd(11.0)
    assert {const(x).value, lift(x).value, (time() + x).args[1].value, (x * time()).args[0].value} == {42.0}
    assert Expr(Op.Const, Type.F64, (), x).value == 42.0 and Expr(Op.Const, Type.F64, (), 11.0).value == 11.0
    assert const(v=2.0) is const(2.0) is lift(v=2.0)


def test_a_subclass_that_overrides_an_operator():
    class Mine(Expr):
        __slots__ = ()

        def __eq__(self, other):
            return "mine"

        def __mul__(self, other):
            return ("mul", super().__mul__(other))

        __hash__ = Expr.__hash__

    e = Mine(Op.Sin, Type.F64, (param(41),))
    assert (e == 3) == "mine" and (e + 1).args == (e, const(1)) and (1 - e).args == (const(1), e)
    assert (e * 3)[1].args == (e, const(3)) and (3 * e).args == (const(3), e)


def test_the_compiled_module_by_itself_refuses():
    module, why = _nodes.compiled()
    if module is None:
        pytest.skip(why)
    assert isinstance(module, types.ModuleType)
    for call in (lambda: module.const(1.0), lambda: module.lift(np.float32(1)), lambda: module.Node(0, 0)):
        with pytest.raises(RuntimeError):
            call()
    with pytest.raises(TypeError, match="derived from this module's Node"):
        module.setup(int, Op, Type, None, None)
    gone = weakref.ref(module.Node)
    del module, call
    gc.collect()
    assert gone() is None


@pytest.mark.parametrize("nodes", ["python", "compiled"])
def test_a_reload_keeps_the_two_apart(nodes):
    """importlib.reload(palladion.expr): what was made before stays a node of the class before."""
    compiled()
    program = """
import gc, importlib, os, numpy as np
from palladion import expr as X
t, lift, before = X.time(), X.lift, X.Expr
importlib.reload(X)
for mix in (lambda: t + X.time(), lambda: X.time() + t, lambda: X.lift(t), lambda: X.Expr(X.Op.Sin, X.Type.F64, (t,))):
    try: mix()
    except TypeError: pass
    else: raise SystemExit('nodes of two classes in one expression')
assert X.time() is not t and type(X.time()) is X.Expr and X.Expr is not before and type(t) is before
os.environ['PALLADION_EXPR_NODES'] = 'python'
importlib.reload(X)
try: r = lift(np.float32(1.25))
except TypeError: pass
try: t + np.float32(1.25)
except TypeError: pass
del t, lift, before
for _ in range(3): gc.collect()
assert (X.time() + np.float32(1.25)).args[1].value == 1.25
"""
    subprocess.run([sys.executable, "-c", program], check=True, env={**os.environ, "PALLADION_EXPR_NODES": nodes})


def _constants(rng) -> list:
    """Expressions that read nothing: every operation, over numbers and what they made."""
    special = [0.0, -0.0, 1.0, -1.0, 2.0, 0.5, float("inf"), float("-inf"), float("nan"), 1e308, 5e-324]
    pool = [const(v) for v in special] + [const(v) for v in rng.uniform(-4, 4, 20)]
    unary = [X.sin, X.cos, X.tan, X.arcsin, X.arccos, X.arctan, X.sinh, X.cosh, X.tanh, X.exp, X.log, X.sqrt, X.floor, X.ceil,
             abs, lambda a: -a]
    binary = [lambda a, b: a + b, lambda a, b: a - b, lambda a, b: a * b, lambda a, b: a / b, lambda a, b: a**b, X.arctan2,
              X.minimum, X.maximum, X.mod]
    tests = [lambda a, b: a < b, lambda a, b: a <= b, lambda a, b: a == b, lambda a, b: a != b,
             lambda a, b: X.logical_and(a < b, b < 1), lambda a, b: X.logical_or(a < b, a < 1)]
    pick = lambda of: of[rng.integers(len(of))]  # noqa: E731
    table = X.SampledTable(-1.0, 1.0, [0.0, 2.0, 1.0])
    out = []
    for _ in range(3000):
        a, b = pick(pool), pick(pool)
        kind = rng.integers(20)
        e = pick(unary)(a) if kind < 8 else pick(binary)(a, b) if kind < 16 else pick(tests)(a, b) if kind == 16 else \
            X.where(pick(tests)(a, b), a, b) if kind == 17 else X.sampled(table, a) if kind == 18 else \
            X.loop(3, a, lambda k, s: s * b + k)
        out.append(e)
        if e.type == Type.F64:
            pool.append(e)
    return out


def test_values_worked_out_together_are_each_ones_own_to_the_bit() -> None:
    expressions = _constants(np.random.default_rng(1))
    with np.errstate(all="ignore"):
        want = np.array([float(X._Eval().value(e, None)) for e in expressions])
    got = np.array(X._numbers(expressions))
    same = got.view(np.uint64) == want.view(np.uint64)
    assert (same | np.isnan(got) & np.isnan(want)).all(), [
        (e, a, b) for e, a, b, s in zip(expressions, got, want, same) if not s and not (a != a and b != b)][:3]
    assert all(float(e) == v or v != v for e, v in zip(expressions[:200], got))


def test_values_worked_out_together_are_numbers_a_float_holds() -> None:
    x = const(2.0) + 1
    assert X._numbers([x, 1, 2.5, np.float64(.1), -0.0]) == [3.0, 1.0, 2.5, .1, 0.0]
    assert all(type(v) is float for v in X._numbers([x, 1, np.float64(.1)])) and X._numbers([]) == []
    for other in (time(), param(), True, 2**53 + 1, 10**400, "1", None, np.int64(1), np.array(1.0), time() * 0):
        assert X._numbers([x, other]) is None


def test_a_deep_expression_has_a_value() -> None:
    if _nodes.report()["nodes"] != "compiled":
        pytest.skip("Python's own evaluation goes as deep as Python calls")
    e = const(0.0)
    for _ in range(100_000):
        e = e + 1.0
    assert float(e) == 100_000.0
