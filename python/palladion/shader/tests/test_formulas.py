"""A function of the script's given to a shader's field: what the package then holds, and what is refused at the line."""

from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import palladion as pl
from palladion.ir import schema_fb as fb
from palladion.shader import formula
from palladion.shader.effects import matter_by

from .test_effects import NUMBERS, Wire

LOOK = Path(__file__).parent / "look" / "formulas.slang"


def flow(way, **fields):
    return pl.ShaderEffect(LOOK, "Flow", **dict(way=way, ink=None, strength=1, when=0) | fields)


def numbers(formula_: formula.Formula, *at) -> list[float]:
    """What a formula of nothing in the scene gives."""
    from palladion.expr import substitute

    return [float(v) for v in substitute(formula_.outputs, dict(enumerate(at)))]


def test_one_rule_moves_a_dot_and_is_the_shaders_too():
    s, spin = pl.Scene(fps=10), pl.ValueTracker(1)

    def way(x, y, t):
        return -spin.get_value() * y + np.sin(t), spin.get_value() * x

    dot, e = pl.Dot(), flow(way, when=pl.time(), ink=lambda v: pl.interpolate_color(pl.RED, pl.BLUE, v))
    s.camera.add_effects(e)
    s.add(dot)
    dot.add_updater(lambda m: m.move_to((*way(1, 0, pl.time()), 0)))
    s.play(spin.animate.set_value(2))
    w = Wire(s)
    (i,) = w.effects
    shader = w.shader(i)
    got = {f.Field().decode(): f for f in (shader.Formulas(k) for k in range(shader.FormulasLength()))}
    assert {k: (f.Takes(), f.Formula().OutputsLength()) for k, f in got.items()} == {"way": (3, 2), "ink": (1, 4)}
    # What it goes by of the scene is a value of the shader; the text of the formula is one, whatever the tracker does.
    names = [w.table(k, fb.ShaderValue).Field().decode() for k, n in enumerate(w.nodes) if n.Parent() == i]
    assert sorted(names) == ["strength", "way.given", "way.given", "when"]
    assert not [n for n, prop in w.tracks if prop == NUMBERS]  # each reads the tracker, and has no track of its own


def test_a_thing_of_copies_has_a_rule_that_goes_by_its_row():
    s, turned = pl.Scene(), pl.ValueTracker(2)
    rows = pl.Rows(place=np.eye(3), grain=[.1, 0, .3])
    s.add(pl.Copies(lambda r: pl.Sphere(material=pl.ShaderMaterial(LOOK, "Paper", tone=lambda x: x * turned.get_value() + np.log(r.grain))), rows))
    s.wait(1)
    w = Wire(s)
    names = [w.table(k, fb.ShaderValue).Field().decode() for k, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.ShaderValue]
    assert names == ["tone.given", "tone.given"]
    assert w.comp.ColumnReadsLength() == 1  # one code for all, and the row's number is a value


def test_what_does_not_hang_on_the_arguments_is_worked_out_once():
    a = pl.ValueTracker(2)
    got = formula.traced(lambda x: x * (np.sin(a.get_value()) ** 2 + 1) + np.exp(-a.get_value()), "way=...", (1, 1))
    assert len(got.given) == 2
    assert numbers(formula.Formula(1, got.outputs, ()), 3.0, .25, .5) == [3 * .25 + .5]
    plain = formula.traced(lambda x, y: (x > y, 2), "way=...", (2, 2))
    assert plain.given == () and numbers(plain, 1.0, 0.0) == [1, 2]
    switched = formula.traced(lambda x: pl.where(a.get_value() > 1, x, -x), "way=...", None)
    assert numbers(formula.Formula(1, switched.outputs, ()), 5.0, 1.0) == [5] and len(switched.given) == 1


def test_one_number_fills_what_the_shader_declares():
    assert numbers(formula.traced(lambda x, y: x, "way=...", (2, 3)), 4.0, 0.0) == [4, 4, 4]
    assert len(formula.traced(lambda x: pl.RED, "ink=...", (1, 3)).outputs) == 3
    assert numbers(formula.traced(np.sqrt, "way=...", (1, 1)), 9.0) == [3]


@pytest.mark.parametrize(("make", "error", "says"), [
    (lambda: flow(lambda x, y: (x, y)), TypeError, "a function of 2 arguments, and the shader asks it at 3"),
    (lambda: flow(lambda x, y, t: (x, y, t)), ValueError, "gives 3 numbers, and the shader's field takes 2"),
    (lambda: flow(lambda x, y, t: "red-ish"), Exception, "red-ish"),
    (lambda: flow(lambda x, y, t: None), TypeError, "gives a number"),
    (lambda: flow(lambda *, x: x), TypeError, "that only a name gives"),
    (lambda: flow(lambda x, y, t: x, strength=None), TypeError, "not NoneType"),
    (lambda: flow(lambda x, y, t: x).set(way=lambda x, y, t: y), ValueError, "holds for the whole film"),
    (lambda: flow(lambda x, y, t: x).way, AttributeError, "it is a function"),
])
def test_what_cannot_be_is_refused_by_name(make, error, says):
    with pytest.raises(error, match=says):
        make()


def test_what_is_looked_up_where_the_shader_asks_is_a_field_of_its_own():
    table = pl.expr.SampledTable(0, 1, np.array([0.0, 1.0, 4.0]))
    with pytest.raises(ValueError, match="Give the shader the numbers themselves"):
        flow(lambda x, y, t: pl.expr.sampled(table, x))
    assert len(formula.traced(lambda x: x * pl.expr.sampled(table, pl.time()), "way=...", (1, 1)).given) == 1


def test_a_copy_has_the_function_too():
    a = pl.ValueTracker(2)
    e = flow(lambda x, y, t: (x * a.get_value(), y))
    s = pl.Scene()
    s.camera.add_effects(e, e.copy())
    w = Wire(s)
    assert [w.shader(i).FormulasLength() for i in w.effects] == [1, 1]
    assert sum(n.KindType() == fb.NodeKind.ShaderValue for n in w.nodes) == 6


def test_the_order_in_which_fields_are_written_changes_nothing():
    a = pl.ValueTracker(2)
    given = dict(way=lambda x, y, t: (x * a.get_value(), y), ink=lambda v: v * a.get_value() ** 2, strength=1, when=0)

    def record(names):
        s = pl.Scene()
        s.camera.add_effects(pl.ShaderEffect(LOOK, "Flow", **{name: given[name] for name in names}))
        return Wire(s).wire.ir

    assert record(["way", "ink", "strength", "when"]) == record(["when", "ink", "strength", "way"])


def test_a_body_is_made_of_functions():
    of = matter_by(color=lambda x, y, z: pl.interpolate_color(pl.RED, pl.BLUE, z), way=lambda x, y, z, depth: pl.where(depth > .1, 0, 1), finest=.01)
    assert of.node.matter and of.finest == .01 and set(of.node.formulas) == {"color", "way"}
    assert [(takes, len(out)) for takes, out in of.node.formulas.values()] == [(4, 3), (4, 3)]
    for wrong, says in ((dict(), "a function for its color"), (dict(color=lambda x: x), "of x, y, z and depth, not of 1"), (dict(way=.1), "is stated of the body")):
        with pytest.raises((TypeError, ValueError), match=says):
            matter_by(**wrong)
