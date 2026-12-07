"""Root I1's guard matrix on the SDK's values (C3 AD3; parent-level acceptance item 4).

A case is a value the SDK hands out that has no number in Python yet, with the code a
concrete read of it raises; a control is a value that must read as a number. Every
operation below is a concrete read an author writes (`float()`, `int()`, `bool()`, an
index, a `range`, numpy as numbers), and each must raise at the author's line, here
the operation's own line, with the reactive form in the message.

V3 builds the mechanism (`palladion.mobject.guards`) with K1's two cases and the first
two controls. The other cases join as one row each, with their case registered in
`guards`: the container read and a child's box in a finished container (V8), the
speech duration (the narration vocabulary), the external-TeX width and a constant
`MathTex`'s size (V6). V10 runs the whole matrix in the production SDK as A5's evidence.
"""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import Scene as CoreScene
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import VGroup, VMobject

SQUARE = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0), (-1, -1, 0)]


def _square() -> VMobject:
    return VMobject().set_points_as_corners(SQUARE)


def _moved(by) -> VMobject:
    """A square whose position is an expression: its points and centre are too."""
    return _square().shift([by, 0, 0])


def _slider():
    return CoreScene(30).runtime_input("x")


# A case: (id, code, the value, what the message names as the reactive form).
CASES = [
    ("time: a coordinate read", "TIME_VARYING_READ", lambda: _moved(X.time()).get_x(), "where()/select()"),
    ("time: a point read", "TIME_VARYING_READ", lambda: _moved(X.time()).get_center(), "where()/select()"),
    ("time: control points", "TIME_VARYING_READ", lambda: _moved(X.time()).points, "where()/select()"),
    ("time: an edge of a group", "TIME_VARYING_READ", lambda: VGroup(_square(), _moved(X.time())).get_right(),
     "where()/select()"),
    ("runtime input: a coordinate read", "RUNTIME_INPUT_READ", lambda: _moved(_slider()).get_x(),
     "where()/select()"),
    ("runtime input: a point read", "RUNTIME_INPUT_READ", lambda: _moved(_slider()).get_center(), "where()/select()"),
    ("runtime input: the width of a group", "RUNTIME_INPUT_READ", lambda: VGroup(_square(), _moved(_slider())).width,
     "where()/select()"),
]

# A concrete read: (id, the read). Each is written on one line, which is the line the
# diagnostic must name.
OPERATIONS = [
    ("float()", lambda v: float(v)),
    ("int()", lambda v: int(v)),
    ("bool()", lambda v: bool(v)),
    ("an if", lambda v: 1 if v else 0),
    ("a list index", lambda v: [0, 1, 2, 3][v]),
    ("a member by index", lambda v: VGroup(_square(), _square())[v]),
    ("a range", lambda v: range(v)),
    ("numpy as numbers", lambda v: np.asarray(v, dtype=float)),
]

# A control: (id, the value, the number it reads as).
CONTROLS = [
    ("a Constant", lambda: X.const(2.0), 2.0),
    ("a static shape's width", lambda: _square().width, 2.0),
    ("a static shape's centre", lambda: _square().shift([3, 0, 0]).get_center()[0], 3.0),
    ("a static shape's control point", lambda: _square().points[0][1], -1.0),
    ("the width of a shape an expression moves", lambda: _moved(X.time()).width, 2.0),
]


@pytest.mark.parametrize("op_id, op", OPERATIONS, ids=[o[0] for o in OPERATIONS])
@pytest.mark.parametrize("case_id, code, make, reactive", CASES, ids=[c[0] for c in CASES])
def test_a_concrete_read_of_a_case_raises_its_code_at_the_authors_line(case_id, code, make, reactive, op_id, op):
    value = make()
    with pytest.raises(DiagnosticError) as info:
        op(value)
    e = info.value
    assert e.code == code, str(e)
    assert (e.file, e.line) == (__file__, op.__code__.co_firstlineno), str(e)
    assert reactive in str(e), str(e)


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
