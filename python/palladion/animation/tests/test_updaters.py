"""`UpdateFromFunc` and `MaintainPositionRelativeTo` (C3 V5): their idiom rows (V3's,
`compat/table.py`) raise MANIM_IDIOM, and the forms the rows mean, `always` and an
expression of `.live` reads, build and give Manim's frames (golden `v5_updaters`:
each Manim class played beside a move of the object it follows, listed after it, so
it reads the move's frame; listed before it, Manim's follower lags a frame, which these
forms never do).

Each rewrite replaces the Manim class with a base edit of the follower made before the
timeline, and plays the move alone; the move freezes only its own subject's family, so
the follower keeps following while it plays.
"""

from __future__ import annotations

import numpy as np
import pytest

from palladion.ir.diagnostics import DiagnosticError

from . import golden

CASES = {c["name"]: c for c in golden.load("v5_updaters")}
FOLLOW = "UpdateFromFunc keeping a circle next to a square that moves"
OFFSET = "MaintainPositionRelativeTo keeping a circle's offset from a square that moves"
UP = np.array([0.0, 1.0, 0.0])


def follow_always(dot, sq):
    """`UpdateFromFunc(dot, lambda m: m.next_to(sq, UP))` as continuous anchoring."""
    dot.always.next_to(sq, UP)


def follow_live(dot, sq):
    """The same as an expression of what it reads: the method run once on `sq.live`."""
    dot.next_to(sq.live, UP)


def offset_always(dot, sq):
    """`MaintainPositionRelativeTo(dot, sq)`: Manim's constructor takes the offset of the
    centres as they stand; the centre then follows `sq`'s at that offset."""
    diff = dot.get_center() - sq.get_center()
    dot.always.move_to(sq).shift(diff)


def offset_live(dot, sq):
    diff = dot.get_center() - sq.get_center()
    dot.move_to(sq.live.get_center() + diff)


def rewritten(case: dict, rewrite) -> list:
    """The case's program with the Manim class replaced by `rewrite(dot, sq)` before the
    timeline, playing the move (named as the case plays its group)."""
    steps = case["steps"]
    move = next(i for i, s in enumerate(steps) if s[:2] == ["let", "sb"])
    last = next(i for i, s in enumerate(steps) if s[:2] == ["let", "mv"])
    return steps[:move] + [["new", "_", "rewrite", "$dot", "$sq"]] + steps[move:last] + [["let", "g", *steps[last][2:]]]


@pytest.mark.parametrize("name, rewrite", [(FOLLOW, follow_always), (FOLLOW, follow_live), (OFFSET, offset_always),
                                           (OFFSET, offset_live)], ids=lambda x: getattr(x, "__name__", x))
def test_the_named_form_builds_and_equals_manim_at_every_frame(name, rewrite, pld_ir, tmp_path) -> None:
    case = CASES[name]
    golden.compare(case, pld_ir, tmp_path, steps=rewritten(case, rewrite), extra={"rewrite": rewrite})


@pytest.mark.parametrize("name", [FOLLOW, OFFSET])
def test_the_manim_class_raises_its_idiom(name) -> None:
    case = CASES[name]
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        golden.PROGRAMS.run(case["steps"], golden.Namespace(follower=lambda mob: (lambda m: m)), golden.Color,
                            lambda step, v: None)


@pytest.mark.xfail(strict=True, reason="V3's idiom rows for UpdateFromFunc and MaintainPositionRelativeTo "
                                       "(compat/table.py) describe the form without naming `always` or `.live`, "
                                       "which V5's execution file says they name")
@pytest.mark.parametrize("name", [FOLLOW, OFFSET])
def test_the_idiom_names_always_and_the_expression_form(name) -> None:
    case = CASES[name]
    with pytest.raises(DiagnosticError) as raised:
        golden.PROGRAMS.run(case["steps"], golden.Namespace(follower=lambda mob: (lambda m: m)), golden.Color,
                            lambda step, v: None)
    assert "always" in str(raised.value) and ".live" in str(raised.value)
