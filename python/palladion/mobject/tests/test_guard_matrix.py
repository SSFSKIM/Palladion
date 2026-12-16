"""Root I1's guard matrix on the SDK's values (C3 AD3; parent-level acceptance item 4).

A case is a value the SDK hands out that has no number in Python yet, with the code a
concrete read of it raises; a control is a value that must read as a number. Every
operation below is a concrete read an author writes (`float()`, `int()`, `bool()`,
`round()`, a format spec, an index, a `range`, numpy as numbers), and each must raise at
the author's line, here the operation's own line, with the reactive form in the message.
A read the SDK holds (a narration's length with no bound asset) raises at the read.

V3 builds the mechanism (`palladion.mobject.guards`) with K1's two cases, the speech
duration and the first two controls. The others join as one row each, with their case
registered in `guards`: the container read and a child's box in a finished container
(V8, in `layout/tests/test_container_guard.py`), the external-TeX width and a constant `MathTex`'s size (V6). V10 runs the whole
matrix in the production SDK as A5's evidence.
"""

from __future__ import annotations

import contextlib
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import Scene as CoreScene
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup, VMobject, guards
from palladion.timeline import Scene

SQUARE = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0), (-1, -1, 0)]


def _square() -> VMobject:
    return VMobject().set_points_as_corners(SQUARE)


def _moved(by) -> VMobject:
    """A square whose position is an expression: its points and centre are too."""
    return _square().shift([by, 0, 0])


def _slider():
    return CoreScene(30).runtime_input("x")


def _unbound_narration():
    s = Scene(fps=30)
    s.lock_dir = Path("absent.lock")
    return s.narrate("narr/absent", "Nothing is bound here.", voice="v")


T = "TIME_VARYING_READ"
R = "RUNTIME_INPUT_READ"
# A case: (id, code, the value). Each value is one the SDK hands out.
CASES = [
    ("time: a coordinate", T, lambda: _moved(X.time()).get_x()),
    ("time: a point", T, lambda: _moved(X.time()).get_center()),
    ("time: control points", T, lambda: _moved(X.time()).points),
    ("time: a group's edge", T, lambda: VGroup(_square(), _moved(X.time())).get_right()),
    ("time: Bezier tuples", T, lambda: _moved(X.time()).get_cubic_bezier_tuples()),
    ("time: anchors", T, lambda: _moved(X.time()).get_anchors()),
    ("time: a subpath", T, lambda: _moved(X.time()).get_subpaths()[0]),
    ("time: all points of a group", T, lambda: VGroup(_moved(X.time())).get_all_points()),
    ("time: a reduction of control points", T, lambda: np.add.reduce(_moved(X.time()).points, axis=0)),
    ("time: a ufunc into an out array", T,
     lambda: np.add(_moved(X.time()).get_center(), 1, out=_moved(X.time()).get_center().copy())),
    ("time: a ufunc of object dtype", T, lambda: np.add(_moved(X.time()).get_center(), 0, dtype=object)),
    ("runtime input: a coordinate", R, lambda: _moved(_slider()).get_x()),
    ("runtime input: a point", R, lambda: _moved(_slider()).get_center()),
    ("runtime input: a group's width", R, lambda: VGroup(_square(), _moved(_slider())).width),
]

# A concrete read: (id, the read). Each is written on one line, which is the line the
# diagnostic must name.
OPERATIONS = [
    ("float()", lambda v: float(v)),
    ("int()", lambda v: int(v)),
    ("bool()", lambda v: bool(v)),
    ("an if", lambda v: 1 if v else 0),
    ("round()", lambda v: round(v)),
    ("a format spec", lambda v: f"{v:.2f}"),
    ("complex()", lambda v: complex(v)),
    ("a list index", lambda v: [0, 1, 2, 3][v]),
    ("a member by index", lambda v: VGroup(_square(), _square())[v]),
    ("a range", lambda v: range(v)),
    ("numpy as numbers", lambda v: np.asarray(v, dtype=float)),
]
# The reads Python gives no hook for on the core's scalar Expr until C1's (`__format__`,
# `__round__`, which come with `add_escape_case`): a scalar case's refusal there awaits it.
_CORE_PENDING = set() if hasattr(X, "add_escape_case") else {"round()", "a format spec"}

# A read the SDK holds, raising where it is read: (id, code, the read on one line).
READS = [
    ("speech: a narration's length", "UNMATERIALIZED_SPEECH_DURATION", lambda n: n.duration),
    ("speech: a narration's length in flicks", "UNMATERIALIZED_SPEECH_DURATION", lambda n: n.duration_flicks),
]

# An index that varies, into an array the SDK hands out: (id, the array, the indexing).
INDEXED = [
    ("control points by a moving index", lambda: _moved(X.time()).points, lambda a: a[X.time()]),
    ("a point by a moving index", lambda: _moved(X.time()).get_center(), lambda a: a[X.time() * 0 + 1]),
    ("a row and a moving column", lambda: _moved(X.time()).points, lambda a: a[0, X.time()]),
]

# A control: (id, the value, the number it reads as).
CONTROLS = [
    ("a Constant", lambda: X.const(2.0), 2.0),
    ("a static shape's width", lambda: _square().width, 2.0),
    ("a static shape's centre", lambda: _square().shift([3, 0, 0]).get_center()[0], 3.0),
    ("a static shape's control point", lambda: _square().points[0][1], -1.0),
    ("a static shape's Bezier tuple", lambda: _square().get_cubic_bezier_tuples()[0, 0, 0], -1.0),
    ("the width of a shape an expression moves", lambda: _moved(X.time()).width, 2.0),
]


def _assert_raises_at(op, code, *args):
    with pytest.raises(DiagnosticError) as info:
        op(*args)
    e = info.value
    assert e.code == code, str(e)
    assert (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    return e


@pytest.mark.parametrize("op_id, op", OPERATIONS, ids=[o[0] for o in OPERATIONS])
@pytest.mark.parametrize("case_id, code, make", CASES, ids=[c[0] for c in CASES])
def test_a_concrete_read_of_a_case_raises_its_code_at_the_authors_line(case_id, code, make, op_id, op):
    value = make()
    if op_id in _CORE_PENDING and isinstance(value, X.Expr):
        pytest.xfail("round() and a format spec of a scalar Expr: the core's __round__/__format__ (C1)")
    e = _assert_raises_at(op, code, value)
    shown = op_id in ("round()", "a format spec") and (not isinstance(value, X.Expr) or hasattr(X, "set_reactive_form"))
    reactive = "DecimalNumber" if shown else "where()/select()"
    assert reactive in str(e), str(e)


@pytest.mark.parametrize("read_id, code, read", READS, ids=[r[0] for r in READS])
def test_a_read_the_sdk_holds_raises_at_the_read(read_id, code, read):
    n = _unbound_narration()
    e = _assert_raises_at(read, code, n)
    assert "narr/absent" in str(e) and "palladion-materializer materialize" in str(e) and "narration.cue(" in str(e)


@pytest.mark.parametrize("index_id, make, index", INDEXED, ids=[i[0] for i in INDEXED])
def test_a_moving_index_raises_before_numpy_reads_it(index_id, make, index):
    _assert_raises_at(index, "TIME_VARYING_READ", make())


@pytest.mark.parametrize("control_id, make, number", CONTROLS, ids=[c[0] for c in CONTROLS])
def test_a_control_reads_as_a_number(control_id, make, number):
    v = make()
    assert float(v) == number
    assert int(v) == int(number)
    assert bool(v) is bool(number)
    assert (1 if v else 0) == int(bool(number))
    assert float(np.asarray(v, dtype=float)) == number


def test_a_constant_indexes_and_ranges():
    two = X.const(2.0)
    assert [0, 1, 2, 3][two] == 2 and list(range(two)) == [0, 1]
    assert VGroup(_square(), _square(), _square())[two] is not None


def test_a_point_of_expressions_still_computes():
    """The guard is on concrete reads only: arithmetic, indexing by a number, iteration
    and numpy's traced ufuncs give expressions, as AD3 says."""
    c = _moved(X.time()).get_center()
    x, y, z = c
    assert isinstance(x, X.Expr) and (y, z) == (0.0, 0.0)
    assert isinstance((c * 2 + 1)[0], X.Expr) and isinstance(np.sin(c)[0], X.Expr)
    assert len(c) == 3
    out = c.copy()
    assert np.add(c, 1, out=out) is out and isinstance(out[0], X.Expr) and out[1] == 1.0
    assert isinstance(np.add.reduce(_moved(X.time()).points, axis=0)[0], X.Expr)


def test_numpy_keywords_without_a_form_are_refused_by_name():
    c = _moved(X.time()).get_center()
    with pytest.raises(TypeError, match="dtype"):
        np.add(c, 1, dtype=float)
    with pytest.raises(TypeError, match="where"):
        np.add(c, 1, where=[True, False, True])


def test_the_speech_duration_and_the_wire_carry_one_code():
    from palladion.narration import UnboundSpeech
    from palladion.timeline import Parallel

    n = _unbound_narration()
    n.scene.timeline = Parallel(n)
    with pytest.raises(UnboundSpeech) as info:
        n.scene.to_wire()
    assert info.value.code == "UNMATERIALIZED_SPEECH_DURATION" and info.value.ids == ("narr/absent",)
    assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"].applies(n)


_SENTINEL = object()


@contextlib.contextmanager
def _case(case):
    """Registers `case` for the block, then puts back what was registered under its code
    (V8's container case lives for the whole session)."""
    previous = guards.CASES.get(case.code)
    guards.register(case, replace=True)
    try:
        yield case
    finally:
        if previous is None:
            guards.CASES.pop(case.code, None)
        else:
            guards.register(previous, replace=True)


def test_a_registered_scalar_case_reaches_float_of_an_expr():
    """A case registered with `scalar=True` refines the core's own refusal of an
    expression it applies to (here a runtime input of a sentinel owner, so no other test
    meets it)."""
    with _case(guards.Case(
            "UNFINISHED_LAYOUT_READ",
            lambda e: any(leaf.op == X.Op.RuntimeInput and getattr(leaf, "owner", None) is _SENTINEL
                          for leaf in X.leaves(e)),
            "is a bound placed by a container still open", "read it once the container is built", scalar=True)):
        v = X.runtime_input(0, _SENTINEL) + 1
        _assert_raises_at(lambda e: float(e), "UNFINISHED_LAYOUT_READ", v)


def test_format_and_round_of_a_scalar_name_the_decimal_number_form():
    """The core cannot name an SDK class: `guards` gives it the sentence for `format()`
    and `round()` (a number on screen is a `DecimalNumber` following the value)."""
    for op in (lambda e: format(e, ".2f"), lambda e: round(e, 2)):
        with pytest.raises(DiagnosticError) as info:
            op(X.time() * 2)
        assert info.value.code == "TIME_VARYING_READ" and "DecimalNumber" in str(info.value), str(info.value)


def test_a_registered_case_takes_precedence_over_k1s_two_on_a_composite_read():
    """The SDK's cases are asked before K1's broad two, as the core asks them on a
    scalar: a layout read that also varies with time reports the layout case."""
    with _case(guards.Case(
            "UNFINISHED_LAYOUT_READ", lambda c: isinstance(c, X.Expr) and c.has_time,
            "is a bound placed by a container still open", "read it once the container is built")):
        p = _moved(X.time()).get_center()
        _assert_raises_at(lambda v: float(v), "UNFINISHED_LAYOUT_READ", p)
        _assert_raises_at(lambda v: f"{v}", "UNFINISHED_LAYOUT_READ", p)


@pytest.mark.parametrize("index_id, make, index", [
    ("a time index into a static path's points", lambda: _square().points, lambda: X.time()),
    ("a point index into a moving path's points", lambda: _moved(X.time()).points,
     lambda: _moved(X.time()).get_center()),
    ("a time index into a static centre", lambda: _square().get_center(), lambda: X.time()),
    ("a tuple with a time index into static points", lambda: _square().points, lambda: (X.time(), 0)),
])
def test_an_sdk_array_indexed_by_a_moving_value_raises_the_guard(index_id, make, index):
    a, i = make(), index()
    _assert_raises_at(lambda a, i: a[i], "TIME_VARYING_READ", a, i)


def test_a_static_array_indexes_as_numpy_does():
    pts = _square().points
    assert pts[1][0] == pts[1, 0] and len(pts[1:3]) == 2 and pts[[0, 2]].shape == (2, 3)
    assert pts[pts[:, 0] > 0].shape[1] == 3 and pts[..., 0].shape == (len(pts),)
    assert pts[np.int64(2)].shape == (3,) and pts[X.const(2)].shape == (3,)


def test_a_moving_result_is_not_written_into_a_plain_array():
    c = _moved(X.time()).get_center()
    with pytest.raises(TypeError, match="write into a Vector"):
        np.add(c, 1, out=np.empty(3, dtype=object))
    still = np.empty(3, dtype=object)
    np.add(_square().get_center().astype(object), 1, out=still)  # a constant result may go anywhere
    assert list(still) == [1.0, 1.0, 1.0]
    import pickle

    assert np.array_equal(pickle.loads(pickle.dumps(_square().points)), _square().points)


def test_bool_of_a_moving_point_names_the_three_branch_forms_in_order():
    with pytest.raises(DiagnosticError) as info:
        bool(_moved(X.time()).get_center())
    m = str(info.value)
    i, j, k = m.find("maximum(a, b)"), m.find("where(condition, a, b)"), m.find(".visible = ")
    assert 0 <= i < j < k, m


def test_bool_of_a_scalar_names_the_branch_forms():
    with pytest.raises(DiagnosticError) as info:
        max(X.time(), 1.0)
    assert "maximum(a, b)" in str(info.value) and ".visible = " in str(info.value), str(info.value)


def test_the_branch_forms_are_in_the_vocabulary():
    import palladion

    for name in ("where", "select", "maximum", "minimum", "floor", "ceil", "logical_and", "logical_or",
                 "logical_not"):
        assert getattr(palladion, name) is getattr(X, name), name
    assert float(palladion.maximum(2.0, 3.0)) == 3.0


def test_the_matrix_leaves_a_registered_case_as_it_found_it():
    """V8 registers UNFINISHED_LAYOUT_READ for the whole session; the tests that
    register their own case under that code restore V8's when they end."""
    theirs = guards.Case("UNFINISHED_LAYOUT_READ", lambda c: False, "is V8's", "V8's form")
    previous = guards.CASES.get("UNFINISHED_LAYOUT_READ")
    guards.CASES["UNFINISHED_LAYOUT_READ"] = theirs
    try:
        test_a_registered_case_takes_precedence_over_k1s_two_on_a_composite_read()
        try:
            test_a_registered_scalar_case_reaches_float_of_an_expr()
        except BaseException:  # its strict xfail until C1's hook is on trunk
            pass
        assert guards.CASES.get("UNFINISHED_LAYOUT_READ") is theirs
    finally:
        if previous is None:
            guards.CASES.pop("UNFINISHED_LAYOUT_READ", None)
        else:
            guards.CASES["UNFINISHED_LAYOUT_READ"] = previous


_TWO_COPIES = """
import importlib, sys
from pathlib import Path

sys.path.insert(0, {root!r})  # `python.palladion...`, the name pytest's importlib mode gives a second copy
first, second = {order!r}
importlib.import_module(first)
importlib.import_module(second)
from palladion.mobject import guards
from palladion.narration import Narration
from palladion.timeline import Scene

assert "palladion.narration.narration" in sys.modules and "python.palladion.narration.narration" in sys.modules
s = Scene(fps=30)
s.lock_dir = Path("absent.lock")
n = s.narrate("narr/absent", "Nothing is bound here.", voice="v")
assert type(n) is Narration
found = guards.case_of(n)
assert found is not None and found[0].code == "UNMATERIALIZED_SPEECH_DURATION", found
assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"].applies(n)
print("ok")
"""


@pytest.mark.parametrize("order", [("palladion.narration.narration", "python.palladion.narration.narration"),
                                   ("python.palladion.narration.narration", "palladion.narration.narration")],
                         ids=["the SDK's copy first", "the second copy first"])
def test_a_second_copy_of_a_registering_module_leaves_the_sdks_guard(order):
    """pytest's importlib mode imports a second copy of an SDK module during collection
    (`python.palladion.narration.narration` beside `palladion.narration.narration`). The
    copy's case is the same case: whichever copy registers last, the guard applies to the
    SDK's own narration, whose class the copy's case does not know."""
    import subprocess
    import sys

    root = str(Path(__file__).resolve().parents[4])
    run = subprocess.run([sys.executable, "-c", _TWO_COPIES.format(root=root, order=order)], cwd=root,
                         capture_output=True, text=True)
    assert run.returncode == 0 and run.stdout.strip() == "ok", run.stderr


def test_a_conflicting_registration_of_a_code_is_refused():
    """A second case under a code another module registered is refused, naming both, and
    leaves the first in place; a test that stands in for a case says so (`replace=True`)."""
    import importlib

    importlib.import_module("palladion.narration.narration")  # registers the case, whatever ran before here

    held = guards.CASES["UNMATERIALIZED_SPEECH_DURATION"]
    other = guards.Case("UNMATERIALIZED_SPEECH_DURATION", lambda c: False, "is another", "another form")
    with pytest.raises(ValueError, match=r"UNMATERIALIZED_SPEECH_DURATION.*palladion\.narration\.narration"):
        guards.register(other)
    assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"] is held
    assert guards.register(held) is held  # the same case again changes nothing
    with _case(other):
        assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"] is other
    assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"] is held


_ALIAS = """
import importlib.util, sys

import palladion.narration.narration as real
from palladion.mobject import guards

spec = importlib.util.spec_from_file_location("palladion.narration.second_copy", real.__file__)
copy = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = copy
spec.loader.exec_module(copy)
assert guards.CASES["UNMATERIALIZED_SPEECH_DURATION"] is real.SPEECH_DURATION
assert copy.SPEECH_DURATION is real.SPEECH_DURATION
print("ok")
"""

_IN_MEMORY = """
import types

from palladion.mobject import guards

guards.CASES.pop("UNFINISHED_LAYOUT_READ", None)  # the test's own in this process, whoever registered it at import
source = ("from palladion.mobject import guards\\n"
          "guards.register(guards.Case('UNFINISHED_LAYOUT_READ', lambda c: False, 'is {name}', 'form'))\\n")
first, second = types.ModuleType("first_in_memory"), types.ModuleType("second_in_memory")
exec(source.format(name="first"), first.__dict__)
try:
    exec(source.format(name="second"), second.__dict__)
except ValueError as e:
    assert "first_in_memory" in str(e) and "second_in_memory" in str(e), e
    assert guards.CASES["UNFINISHED_LAYOUT_READ"].reads == "is first"
    print("ok")
"""


@pytest.mark.parametrize("script", [_ALIAS, _IN_MEMORY], ids=["another name in the SDK's package for its file",
                                                               "two modules with no source file"])
def test_a_registering_module_is_known_by_its_file_and_canonical_name(script):
    """The SDK's copy of a file is the one under the name its path gives in the package
    (not any name under `palladion.`); a module with no source file is known by its name,
    so two such modules are two modules, and the second's case is refused."""
    import subprocess
    import sys

    root = str(Path(__file__).resolve().parents[4])
    run = subprocess.run([sys.executable, "-c", script], cwd=root, capture_output=True, text=True)
    assert run.returncode == 0 and run.stdout.strip() == "ok", run.stderr + run.stdout


def test_bool_of_an_equality_names_where_and_the_identity_forms():
    # `in` over a list truth-tests each `==`, which is a condition: the refusal says so, and
    # gives `is` and the identity form of membership
    x, y = X.time(), X.time() * 2.0
    with pytest.raises(DiagnosticError) as info:
        x in [y]  # noqa: B015 (the read under test)
    m = str(info.value)
    assert "pass it to `where`" in m and "use `is`" in m and "any(x is item for item in seq)" in m, m
