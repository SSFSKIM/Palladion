"""Scenes of a remover for test_remover_restore's emission checks (c3/v1-remover-restore).
Their wires are pinned by digest, compiled from the repository's root, and a wire's sites
name lines of this file: add a scene at the end, and move no line above it."""

from __future__ import annotations

import palladion as P
from palladion import timeline as TL


def _scene(plays):
    x = P.Square(color=P.PURE_RED, fill_opacity=1, stroke_width=0)
    z = P.Triangle(color=P.PURE_BLUE).shift(3 * P.RIGHT)
    s = TL.Scene(fps=30)
    s.add(z, x)
    s.timeline = TL.Sequential(*plays(x), z.animate(run_time=0.1).shift(P.UP))
    return s


def own_end_last_member():
    """A remover that is the last member of a Succession: removed at its own end."""
    return _scene(lambda x: [P.Succession(TL.Wait(0.1), P.FadeOut(x, run_time=0.2, shift=P.UP))])


def own_end_no_succession():
    """A remover with no Succession: removed at its own end."""
    return _scene(lambda x: [P.FadeOut(x, run_time=0.2, shift=P.UP)])


def own_end_group_member():
    """A short remover in a group: its clip is the group's, over the group's interval."""
    return _scene(lambda x: [P.AnimationGroup(P.FadeOut(x, run_time=0.2, shift=P.UP), TL.Wait(0.4))])


def moved():
    """A remover that is not the last member: removed at the Succession's clean-up."""
    return _scene(lambda x: [P.Succession(P.FadeOut(x, run_time=0.2, shift=P.UP), TL.Wait(0.2))])


def moved_of_no_length_known():
    """A member of no length (FadeOut of 0.001 s after a Wait of 0.01 s: both close on frame 0,
    a folded run) whose begin is known at compile."""
    return _scene(lambda x: [P.Succession(TL.Wait(0.01), P.FadeOut(x, run_time=0.001), TL.Wait(0.2))])


def moved_of_no_length_unknown():
    """A member of no length whose begin is not known at compile: FadeIn(x) writes x's
    opacity in a branch the tree does not order against it, so its emission is today's."""
    return _scene(lambda x: [TL.Parallel(P.Succession(TL.Wait(0.01), P.FadeOut(x, run_time=0.001), TL.Wait(0.3)),
                                         TL.Sequential(TL.Wait(0.1), P.FadeIn(x, run_time=0.1)))])


def paint_writer_after():
    """A remover with a later member writing the faded node's fill opacity (removers_fallback (c)):
    its end value on the node's opacity would hide that write, so its emission is today's."""
    return _scene(lambda x: [P.Succession(P.FadeOut(x, run_time=0.2), x.animate(run_time=0.2).set_fill(opacity=0.3),
                                          TL.Wait(0.1))])


def paint_writer_beside():
    """A remover with a writer of the faded node's fill opacity in another branch of its group
    (removers_review E3): the tree does not order it, so the emission is today's."""
    return _scene(lambda x: [P.AnimationGroup(P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.2)),
                                              P.Succession(TL.Wait(0.2), x.animate(run_time=0.2).set_fill(opacity=0.3)))])


def paint_writer_nested():
    """A writer of the faded node's fill opacity inside a nested group of a later member."""
    return _scene(lambda x: [P.Succession(P.FadeOut(x, run_time=0.2),
                                          P.AnimationGroup(P.AnimationGroup(x.animate(run_time=0.2).set_opacity(0.5))),
                                          TL.Wait(0.1))])


def paint_writer_parallel():
    """A writer of the faded node's fill opacity in a Parallel branch of the play."""
    return _scene(lambda x: [TL.Parallel(P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.4)),
                                         TL.Sequential(TL.Wait(0.3), x.animate(run_time=0.2).set_fill(opacity=0.3)))])


def paint_writer_on_a_child():
    """FadeOut of a group, and a later member writing the stroke opacity of one of its members."""
    def plays(x):
        c = P.Circle(radius=0.3, color=P.PURE_GREEN, fill_opacity=1, stroke_width=0).shift(P.LEFT)
        g = P.VGroup(x, c)
        return [P.Succession(P.FadeOut(g, run_time=0.2), c.animate(run_time=0.2).set_stroke(opacity=0.5),
                             TL.Wait(0.1))]
    return _scene(plays)


def opacity_writer_after():
    """A later member writing the faded node's own opacity (a FadeIn): it takes over at its
    start, so the restore still moves."""
    return _scene(lambda x: [P.Succession(P.FadeOut(x, run_time=0.2), P.FadeIn(x, run_time=0.2), TL.Wait(0.1))])


def turn_after():
    """A later member turning the faded node (the review's finding 5): no paint, so the
    restore moves."""
    return _scene(lambda x: [P.Succession(P.FadeOut(x, run_time=0.2), TL.Wait(0.1), P.Rotate(x, P.PI / 2, run_time=0.2))])


def via():
    """S07_StableName's via(): a dot in, along a leg, out; a second dot likewise; the first's
    FadeOut is the third of seven members, its earlier FadeIn writes its own opacity."""
    def plays(x):
        d1 = P.Dot(radius=0.14, color=P.WHITE).move_to(2 * P.LEFT)
        d2 = P.Dot(radius=0.14, color=P.WHITE).move_to(0.5 * P.RIGHT)
        leg1 = P.Line(2 * P.LEFT, 0.3 * P.LEFT)
        leg2 = P.Line(0.7 * P.RIGHT, 2.5 * P.RIGHT)
        return [P.Succession(P.FadeIn(d1, run_time=0.08), P.MoveAlongPath(d1, leg1, run_time=0.64, rate_func=P.linear),
                             P.FadeOut(d1, run_time=0.08), P.FadeIn(d2, run_time=0.08),
                             P.MoveAlongPath(d2, leg2, run_time=0.64, rate_func=P.linear), TL.Wait(0.2),
                             P.FadeOut(d2, run_time=0.1))]
    return _scene(plays)
