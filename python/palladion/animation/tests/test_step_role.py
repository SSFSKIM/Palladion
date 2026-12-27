"""A stepped read must never silently sample what an object was before a Transform of it."""

import pytest

import palladion as P
from palladion.animation import bake
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear


def _scene(play, group, when):
    a = P.Square().shift(P.RIGHT)
    watched = P.VGroup(a) if group else a
    dot = P.Dot()

    def follow(m):
        x = watched.get_center()[0]
        if x > 0:
            m.set_x(x)

    s = P.Scene(fps=10)
    if when != "after":
        dot.add_updater(follow)
    s.add(a, dot)
    change = P.Transform(a, P.Square().shift(4 * P.RIGHT), rate_func=linear)
    if when == "before":
        steps = [P.Wait(.5), P.RemoveUpdater(dot, follow), P.Wait(.2), change]
    elif when == "after":
        steps = [change, P.AddUpdater(dot, follow), P.Wait(.3)]
    else:
        steps = [change, P.Wait(.3)]
    if play:
        for step in steps:
            s.play(step)
    else:
        s.timeline = P.Sequential(*steps)
    return s


@pytest.mark.parametrize("play", [False, True])
@pytest.mark.parametrize("group", [False, True])
@pytest.mark.parametrize("when", ["during", "after"])
def test_step_cannot_read_the_box_of_a_changing_shape(play, group, when, pld_ir):
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ.*follow.*anchor box of Square"):
        bake.record(_scene(play, group, when))


def test_a_step_finished_before_the_change_reads_the_box_as_it_was(pld_ir):
    s = _scene(False, True, "before")
    bake.provide(s, bake.record(s))
    s.to_wire()
