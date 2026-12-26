"""What an animation keeps of where things stand it learns when its turn comes (`ScriptState.played`): the same in a play and in a declared
timeline, whatever the tree it is in."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.rig.acting import Act
from palladion.rig.reads import now
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.tracker import ValueTracker


class Told(Act):
    """An act that notes what it is told, and what its own value and those of others are then."""

    def __init__(self, name, v, poses, notes, watched=(), **how):
        super().__init__(v, poses, **how)
        self.__dict__["_told"] = name, notes, (v, *watched)

    def _note(self, what, *more):
        name, notes, values = self._told
        for x in values:
            try:
                more += (round(float(now([x.value], "a value")[0]), 6),)
            except DiagnosticError:  # not known, as after what is put in no order
                more += (None,)
        notes.append((what, name, *more))

    def _in_play(self, play, later, about):
        self._told[1].append(("in", self._told[0], round(later, 6)))

    def _starts_here(self, state):
        super()._starts_here(state)
        self._note("starts")

    def _has_played(self):
        self._note("over")


def told(tree, declared: bool) -> list:
    s, notes = P.Scene(fps=20), []
    v, w = ValueTracker(0), ValueTracker(0)
    s.add(P.Dot().shift(v.value * P.RIGHT + w.value * P.UP))
    of = {"v": v, "w": w}

    def act(name, to, long=1.0, on="v", **how):
        return Told(name, of[on], {long: to}, notes, [x for x in (v, w) if x is not of[on]], **how)

    item = tree(act, v, w)
    if declared:
        s.timeline = item
        s.to_wire()
        s.to_wire()  # the same again
        half = len(notes) // 2
        assert notes[:half] == notes[half:]
        return notes[:half]
    s.play(item)
    return notes


one_after_another = [("starts", "a", 0, 0), ("starts", "b", 1, 0), ("starts", "c", 3, 0)]
#: A tree, when each act starts at the least, and what each is told as it starts: its value, and the other.
TREES = {
    "a sequence": (lambda act, v, w: P.Sequential(act("a", 1), act("b", 3), act("c", 0)), (0, 1, 2), one_after_another),
    "a succession": (lambda act, v, w: P.Succession(act("a", 1), act("b", 3), act("c", 0)), (0, 1, 2), one_after_another),
    "a succession of another length": (lambda act, v, w: P.Succession(act("a", 1), act("b", 3), act("c", 0), run_time=6), (0, 2, 4), one_after_another),
    "a succession at a pace that changes": (lambda act, v, w: P.Succession(act("a", 1), act("b", 3), act("c", 0), rate_func=P.smooth), (0, 1, 2), one_after_another),
    "a group one after another": (lambda act, v, w: P.AnimationGroup(act("a", 1), act("b", 3), act("c", 0), lag_ratio=1), (0, 1, 2), one_after_another),
    "groups in a sequence": (lambda act, v, w: P.Sequential(P.AnimationGroup(act("a", 1)), P.Parallel(P.Wait(.5), P.Sequential(act("b", 3))), P.Succession(act("c", 0))), (0, 1, 2),
                             one_after_another),
    "side by side": (lambda act, v, w: P.Parallel(act("a", 1), act("b", 2, on="w")), (0, 0), [("starts", "a", 0, 0), ("starts", "b", 0, 0)]),
    "side by side in a group": (lambda act, v, w: P.AnimationGroup(act("a", 1), act("b", 2, on="w")), (0, 0), [("starts", "a", 0, 0), ("starts", "b", 0, 0)]),
    "later in the tree and sooner in time": (lambda act, v, w: P.Parallel(P.Sequential(P.Wait(1.5), act("a", 1)), act("b", 2, on="w")), (1.5, 0),
                                             [("starts", "b", 0, 0), ("starts", "a", 0, 2)]),
    "while another goes on": (lambda act, v, w: P.Parallel(act("a", 1, 4), P.Sequential(act("b", 2, on="w"), act("c", 5, on="w"))), (0, 0, 1),
                              [("starts", "a", 0, 0), ("starts", "b", 0, 0), ("starts", "c", 2, 0)]),
    "after one that began later": (lambda act, v, w: P.Parallel(P.Sequential(P.Wait(1), act("a", 1, .5), P.Wait(2)), P.Sequential(act("b", 2, 2, on="w"), act("c", 4, on="w"))), (1, 0, 2),
                                   [("starts", "b", 0, 0), ("starts", "a", 0, 0), ("starts", "c", 2, 1)]),
    "one that lags": (lambda act, v, w: P.LaggedStart(act("a", 1), act("b", 2, on="w"), lag_ratio=.5), (0, .5), [("starts", "a", 0, 0), ("starts", "b", 0, 0)]),
    "what no act does between": (lambda act, v, w: P.Sequential(act("a", 1), v.animate.set_value(7), act("b", 3)), (0, 2), [("starts", "a", 0, 0), ("starts", "b", 7, 0)]),
    "beside what the build puts in no order": (lambda act, v, w: P.Sequential(act("a", 1), P.Parallel(act("b", 3), w.animate.set_value(1))), (0, 1),
                                               [("starts", "a", 0, 0), ("starts", "b", 1, 0)]),
}


@pytest.mark.parametrize("declared", [False, True], ids=["played", "declared"])
@pytest.mark.parametrize("which", TREES)
def test_each_starts_from_what_those_before_it_left(which, declared) -> None:
    tree, later, says = TREES[which]
    notes = told(tree, declared)
    names, comes = zip(*((x[1], x[2]) for x in notes if x[0] == "in"))
    assert comes == later
    assert notes[len(names):len(names) + len(says)] == says
    assert [x[:2] for x in notes[len(names) + len(says):]] == [("over", n) for n in names]


@pytest.mark.parametrize("first", [True, False])
def test_a_step_that_takes_no_time_is_made_before_what_starts_with_it(first) -> None:
    def tree(act, v, w):
        step, a = w.animate(run_time=0).set_value(9), act("a", 1)
        return P.Parallel(step, a) if first else P.Parallel(a, step)

    for declared in (False, True):
        assert ("starts", "a", 0, 9) in told(tree, declared)
