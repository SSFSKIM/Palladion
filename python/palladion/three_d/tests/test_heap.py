"""Sand, snow, mud (`P.Heap`): what a script says of them and what the package then holds. What the engine makes of it is
cpp/sim/tests/liquid_gpu_test.cpp's."""

import pytest

import palladion as P
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.three_d import heap

from .test_cloth import own_store  # noqa: F401  (a store of its own for each test)
from .test_liquid import poured


def test_a_heap_is_a_liquid_of_other_stuff():
    layer, ground, boot = P.Box(1, .6, .2).shift((0, 0, .1)), P.Box(4, 4, .1).shift((0, 0, -.05)), P.Box(.1, .1, .1).shift((0, 0, .4))
    p = poured(ground, boot, P.Heap(layer, "snow", whole=True, touches=[ground, boot]))
    solver = p.table(fb.LiquidSolver, p.of("Bake")[1].Solver())
    stuff, said = solver.Heap(), heap.KINDS["snow"]
    assert solver.Weight() == said.weight and solver.Tension() == 0 and solver.Fills(0).Whole()
    assert (stuff.Friction(), stuff.Cohesion(), stuff.Pull(), stuff.Cap(), stuff.Hard()) == (.5, 450, 220, 2200, 8)
    water = poured(box := P.Cube(side_length=.5), P.Liquid(box, whole=True))
    assert water.table(fb.LiquidSolver, water.of("Bake")[1].Solver()).Heap() is None


def test_each_kind_has_its_look_and_a_script_may_say_another():
    for kind, said in heap.KINDS.items():
        h = P.Heap(P.Cube(side_length=.5), kind, whole=True)
        assert h.node.shader is not None and h.clear is None, kind
        assert said.heap.friction >= 0 and (said.heap.pull <= said.heap.cohesion), kind
    red, plain = P.Heap(P.Cube(side_length=.5), "sand", whole=True, color=P.RED), P.Heap(P.Cube(side_length=.5), whole=True)
    assert red.node.base("base_color") != plain.node.base("base_color")
    with pytest.raises((DiagnosticError, ValueError), match="sand"):
        P.Heap(P.Cube(side_length=.5), "custard")
