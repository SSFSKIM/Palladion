"""Every geometry constructor classifies each of its parameters (C3 V4, AD4 item 4), and a
parameter that decides structure, given a value that varies, raises AD3's guard at the
author's line."""

from __future__ import annotations

import inspect

import pytest

import palladion.geometry as G
from palladion import expr as X
from palladion.geometry import arc, shapes, tips
from palladion.geometry._params import params_of
from palladion.ir.diagnostics import DiagnosticError

# Those of `shapes` are made once from other shapes, and refuse one that varies themselves (test_shapes.py).
CLASSES = sorted({*(getattr(G, n) for n in G.__all__ if n not in shapes.__all__), arc.TipableVMobject, tips.ArrowTip},
                 key=lambda c: c.__name__)


@pytest.mark.parametrize("cls", [c for c in CLASSES if "__init__" in c.__dict__], ids=lambda c: c.__name__)
def test_each_parameter_of_a_constructor_is_classified_once(cls) -> None:
    params = params_of(cls)
    assert params is not None, f"{cls.__name__}.__init__ is not classified"
    own = [p.name for p in list(inspect.signature(cls.__init__).parameters.values())[1:]
           if p.kind is not inspect.Parameter.VAR_KEYWORD]
    assert sorted(params.names()) == sorted(own)


@pytest.mark.parametrize("build", [
    lambda v: G.RegularPolygon(n=v),
    lambda v: G.Arc(num_components=v),
    lambda v: G.Star(5, density=v),
    lambda v: G.DashedVMobject(G.Circle(), num_dashes=v),
    lambda v: G.Rectangle(grid_xstep=v),
], ids=["RegularPolygon n", "Arc num_components", "Star density", "DashedVMobject num_dashes", "Rectangle grid"])
def test_a_structural_parameter_that_varies_raises_at_the_authors_line(build) -> None:
    with pytest.raises(DiagnosticError, match="decides .* fixed when the shape is built") as e:
        build(3 + X.floor(X.time()))
    assert e.value.code == "TIME_VARYING_READ" and e.value.file == __file__



def test_a_structural_parameter_given_a_constant_expression_builds_from_its_number() -> None:
    assert len(G.RegularPolygon(n=X.const(5.0) + 1).get_vertices()) == 6
    assert len(G.Star(X.const(5.0), density=X.const(2.0)).get_vertices()) == 10


def test_a_dashed_lines_dash_length_is_a_number() -> None:
    # Ends that vary reach the count once Line builds from expression ends (B, on V3's kernel).
    assert G.DashedLine((0, 0, 0), (3, 0, 0), dash_length=X.const(0.4), dashed_ratio=0.6).node.dash.count == 5
    with pytest.raises(DiagnosticError, match="dash length the engine counts"):
        G.DashedLine((0, 0, 0), (3, 0, 0), dash_length=0.4 + X.time())
