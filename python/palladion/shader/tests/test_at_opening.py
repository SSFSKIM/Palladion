"""`P.at_opening`: a value held as the frame's shutter opens, among a shader's numbers, which otherwise follow each instant."""

from __future__ import annotations

import json
import subprocess

import pytest

import palladion as pl
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.ir import schema_fb as fb

from .test_effects import Wire, smear


class Held(Wire):
    """The trackers of a wire that are worked out at a frame's opening, and the reads of them."""

    def opening(self, i) -> bool:
        while i >= 0:
            if self.nodes[i].AtOpening():
                return True
            i = self.nodes[i].Parent()
        return False

    def held(self) -> list[int]:
        return [i for i, n in enumerate(self.nodes) if n.KindType() == fb.NodeKind.Tracker and self.opening(i)]

    def read(self) -> set[int]:
        return {self.comp.Reads(i).Node() for i in range(self.comp.ReadsLength())}


def effect(**fields):
    s = pl.Scene(fps=10)
    e = smear(**fields)
    s.camera.add_effects(e)
    return s, e


def test_a_number_is_what_it_was():
    two = X.lift(2.0)
    assert pl.at_opening(3.5) == 3.5 and pl.at_opening(two) is two
    assert pl.at_opening((1, 2)) == (1, 2)


def test_a_shader_reads_a_tracker_of_the_opening_that_the_author_never_adds():
    s, e = effect(radius=pl.at_opening(X.sin(X.time())))
    s.wait(1)
    w = Held(s)
    (one,) = w.held()
    assert one in w.read()


def test_a_point_has_a_tracker_for_each_of_its_numbers_that_changes():
    x, y, z = pl.at_opening((X.time(), 2.0, X.time() * 2))
    assert y == 2.0 and x.owner.node is not z.owner.node


def test_one_held_value_is_taken_of_another_and_of_what_the_timeline_says():
    s, x = pl.Scene(fps=10), pl.ValueTracker(0)
    e = smear()
    s.camera.add_effects(e)
    dot = pl.Dot()
    s.add(dot)
    e.set(radius=pl.at_opening(pl.at_opening(x.value) + X.ago(X.sin(X.time()), .2) + X.time(since=.5)))
    s.play(dot.animate.shift(pl.UP), x.animate.set_value(1))
    w = Held(s)
    assert len(w.held()) == 2 and set(w.held()) <= w.read()


def test_what_is_so_or_not_is_held_too():
    before = pl.at_opening(X.time() < 1)
    assert before.type == X.Type.Bool
    s, e = effect(radius=X.where(before, .1, .2))
    s.wait(1)
    assert len(Held(s).held()) == 1


@pytest.mark.parametrize("factor", [1, X.time()])
def test_a_formula_parameter_is_not_one_number_in_a_frame(factor):
    with pytest.raises(ValueError, match="at_opening.*parameter"):
        X.trace(lambda u: (pl.at_opening(u * factor),), 1)


@pytest.mark.parametrize("factor", [1, X.time()])
def test_a_free_loop_index_or_state_cannot_leave_its_body(factor):
    with pytest.raises(ValueError, match="at_opening.*loop"):
        X.summation(3, lambda k: pl.at_opening(k * factor))
    with pytest.raises(ValueError, match="at_opening.*loop"):
        X.loop(3, 0.0, lambda k, total: pl.at_opening(total * factor))


def test_a_completed_sum_can_be_held():
    s, _ = effect(radius=pl.at_opening(X.summation(3, lambda k: k * X.time())))
    s.wait(1)
    w = Held(s)
    (one,) = w.held()
    assert one in w.read()


def test_a_hold_cannot_adopt_an_unshown_drawable():
    with pytest.raises(TypeError, match="of"):
        pl.at_opening(X.time(), of=pl.Square())


def test_what_would_go_on_changing_unheld_is_refused():
    with pytest.raises(TypeError, match="value"):
        pl.at_opening(pl.ValueTracker(1))


# -- the sea's foam: which moment is drawn of what folded is chosen as the shutter opens --------------------------------------
def sea_scene(*more):
    s = pl.Scene(fps=10)
    sea = pl.Sea(wind=6, size=(40, 40))
    s.add(sea, *more)
    s.wait(1)
    return s, sea


def output(w, node, component):
    prop = w.nodes[node].Properties(0)
    assert prop.ValueType() == fb.Value.ExprRef
    ref = fb.ExprRef()
    ref.Init(prop.Value().Bytes, prop.Value().Pos)
    return w.comp.Expr().Nodes(ref.Outputs(component))


def inputs(w, expr):
    """The direct reads and live time in a scalar expression on the wire."""
    if expr.Op() == X.Op.Read:
        return {w.comp.Reads(expr.Index()).Node()}
    if expr.Op() == X.Op.Time:
        return {"time"}
    return set().union(*(inputs(w, w.comp.Expr().Nodes(i)) for i in (expr.A(), expr.B(), expr.C()) if i != 2**32 - 1))


def check_foam(w):
    (moment,) = w.held()
    assert output(w, moment, 0).Op() == X.Op.Floor
    # The receiver supplies its time to both shaders. The hold must not apply that map a second time.
    i = moment
    while i >= 0:
        assert w.nodes[i].OwnTime() is None
        i = w.nodes[i].Parent()

    def field(shader, name):
        return next(i for i, n in enumerate(w.nodes) if n.KindType() == fb.NodeKind.ShaderValue
                    and w.shader(n.Parent()).TypeName() == shader and (v := w.table(i, fb.ShaderValue)).Field() == name
                    and v.Element() == 0)

    assert inputs(w, output(w, field(b"Water", b"clock"), 0)) == {moment, "time"}
    assert moment in inputs(w, output(w, field(b"Before", b"sets"), 1))


def test_a_late_sea_shares_one_choice_with_its_texture_even_after_another_play():
    s, sea = sea_scene()
    sea.node.own_time = lambda t: t - .2
    s.play(sea.animate(run_time=1).set(wind=12))
    check_foam(Held(s))


def test_the_engine_accepts_the_wire_when_a_play_brings_the_sea_in(pld_ir, tmp_path):  # noqa: F811
    s = pl.Scene(fps=10)
    s.wait(1)
    s.play(pl.FadeIn(pl.Sea(wind=6, size=(40, 40))), run_time=1)
    check_foam(Held(s))
    wire = tmp_path / "sea.wire"
    s.write_wire(wire)
    solved = subprocess.run([pld_ir, "solve", wire], check=True, stdout=subprocess.PIPE)
    assert json.loads(solved.stdout)["frames"] == 20


def test_the_sea_is_handed_over_twice_alike_and_leaves_nothing_behind():
    s, sea = sea_scene()
    before = list(sea.node.children)
    first = s.to_wire()
    assert list(sea.node.children) == before
    assert s.to_wire() == first
    check_foam(Held(s))


def test_each_sea_has_a_moment_of_its_own_and_a_copy_is_not_made_again():
    other = pl.Sea(wind=8, size=(40, 40), at=(100, 0))
    s, sea = sea_scene(other)
    copy = sea.copy()
    assert len(Held(s).held()) == 2 and len(Held(s).held()) == 2
    assert not copy.node.children and not other.node.children
