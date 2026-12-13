"""The scenes of the tests whose verdict the build's solve changes (C3 V3, the solve page),
each as its test builds it, for the solved twins (`test_solved_twins.py`): name -> a
function returning `(scene, handles)`, `handles` the items and objects a twin names."""

from __future__ import annotations

import runpy

import palladion as P
import palladion.timeline as TL
from palladion import (Circle, Dot, FadeIn, FadeOut, FadeTransform, Indicate, ReplacementTransform, Square, Star,
                       Succession, TransformFromCopy, TransformMatchingShapes, Triangle, VGroup)
from palladion import rate as R
from palladion.animation import Add
from palladion.timeline import Hold, Parallel, Sequential, Wait

from . import test_owners as TO

SCENES: dict = {}


def scenario(fn):
    SCENES[fn.__name__] = fn
    return fn


@scenario
def unordered_use_ordered_then_remedied():
    p, r, t, u = Square(), Circle(), Triangle(), Star()
    g = VGroup(p, r)
    rt, ind, ru = ReplacementTransform(p, t), Indicate(g), ReplacementTransform(t, u)
    first, second = Sequential(Hold(), rt), Sequential(Hold(), ind)
    return TO.scene(g, timeline=Sequential(Parallel(first, second), ru)), dict(rt=rt, ind=ind, ru=ru, g=g, t=t, r=r)


@scenario
def three_branches_placed():
    s, h = TO.three_branches("placed")
    return s, h


@scenario
def three_branches_timed_add():
    s, h = TO.three_branches("timed_add")
    return s, h


@scenario
def shared_placed():
    s, (first, second) = TO.shared(placed=True)
    return s, dict(TO.shared.handles, first=first, second=second)


@scenario
def pinned_branches():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = Sequential(Hold(), FadeOut(c)).at(2), Sequential(Hold(), FadeIn(m)).at(2)
    return TO.scene(m, E, timeline=Sequential(Parallel(out, back), ReplacementTransform(s_, t))), \
        dict(out=out, back=back, E=E)


@scenario
def a2_pair_the_replay_raises_in():
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    ind = Indicate(g, scale_factor=1, remover=True, run_time=.98)
    return TO.scene(g, timeline=Parallel(rt, Sequential(Wait(.02), Wait(.02), ind))), dict(rt=rt, ind=ind, g=g)


@scenario
def p1_1_replay_that_stops():
    a, z, b, v, c, p, t = Square(), Dot(), Square(), Circle(), Dot(), Square(), Triangle()
    m, E = VGroup(v, c), VGroup(p, v)
    tms = TransformMatchingShapes(a, b)
    s = TO.scene(m, E, a, timeline=Sequential(
        Parallel(Sequential(Wait(2), Hold(), FadeIn(VGroup(a, z))), tms),
        Parallel(Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))),
        ReplacementTransform(p, t), FadeOut(E)))
    return s, dict(tms=tms, E=E)


@scenario
def raise_in_some_orders():
    p, r, t, z = Square(), Circle(), Triangle(), Dot()
    g = VGroup(p, r)
    fade, rt = FadeOut(p), ReplacementTransform(p, t)
    s = TO.scene(g, z, timeline=Sequential(Parallel(Sequential(Hold(), fade), Sequential(Hold(), rt)), FadeOut(g)))
    return s, dict(fade=fade, rt=rt, g=g)


@scenario
def neighbours_possible_stop():
    x0, x1, x2, t2, t3 = Dot(), Square(), Triangle(), Dot(), Star()
    g0, t1 = VGroup(x2), VGroup(t2)
    s = TL.Scene(fps=30)
    s.add(x2)
    tms = TransformMatchingShapes(g0, t1)
    branch = Sequential(Hold(), tms)
    ft = FadeTransform(x2, t3)
    ft.at(tms.start)
    s.timeline = Sequential(TransformFromCopy(x0, x2), ReplacementTransform(x1, x0), Parallel(branch, ft))
    return s, dict(tms=tms, ft=ft)


@scenario
def unordered_use_ends_before():
    src, rest, tgt, dot = Square(), Circle(), Triangle(), Dot()
    grp = VGroup(src, rest)
    rt = ReplacementTransform(src, tgt)
    use = dot.animate.next_to(grp)
    return TO.scene(grp, dot, timeline=Parallel(rt, use.at(rt.start))), dict(rt=rt, use=use, grp=grp)


@scenario
def neighbours_stop_into_a_group_member():
    piece, tgt, dot, src, star = Square(), Square(), Dot(), Dot(), Star()
    s = TL.Scene(fps=30)
    s.add(piece, src)
    tm = TransformMatchingShapes(piece, tgt, run_time=2)
    fade = FadeIn(VGroup(piece, dot))
    sg = Succession(Wait(.5), fade)
    w = Wait(1).at(fade.start).until(1.5)
    s.timeline = Sequential(Parallel(tm, sg, w), ReplacementTransform(src, star))
    return s, dict(tm=tm, sg=sg, w=w)


@scenario
def unordered_after_a_write():
    s, h, (rb, use) = TO._unordered_after_a_write()
    return s, dict(h, rb=rb, use=use)


@scenario
def order_by_times():
    s, h, (out, back) = TO._order_by_times()
    return s, dict(h, out=out, back=back)


@scenario
def reads_order_fixed_by_lengths():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = FadeOut(c), FadeIn(m)
    return TO.scene(m, E, timeline=Sequential(Parallel(out, Sequential(Wait(3), back), Hold()),
                                              ReplacementTransform(s_, t))), dict(out=out, back=back, E=E)


@scenario
def events_not_proven_after_a_raise():
    p, s_, b, c, t = Square(), Square(), Circle(), Dot(), Triangle()
    g, E, m = VGroup(p), VGroup(s_, b), VGroup(b, c)
    s = TO.scene(g, m, E, timeline=Parallel(
        Sequential(Hold(), ReplacementTransform(p, g)),
        Sequential(Parallel(Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))),
                   ReplacementTransform(s_, t))))
    return s, dict(E=E)


@scenario
def crossed_anchor():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = Sequential(Hold(), FadeOut(c)), Sequential(Hold(), FadeIn(m))
    out.at(back.start)
    return TO.scene(m, E, timeline=Sequential(Parallel(out, back), ReplacementTransform(s_, t))), \
        dict(out=out, back=back, E=E)


@scenario
def a3_anchor_from_outside():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    first, second = Sequential(Wait(1), FadeOut(c)), Sequential(Wait(3), FadeIn(m))
    s = TO.scene(m, E, timeline=Sequential(Parallel(Parallel(first, second), Hold().until(first.end)),
                                           ReplacementTransform(s_, t)))
    return s, dict(E=E)


@scenario
def a4_succession_in_a_parallel():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    s = TO.scene(m, E, timeline=Sequential(Parallel(Sequential(Wait(1), FadeOut(c)),
                                                    Succession(Wait(3), FadeIn(m), rate_func=R.rush_from)),
                                           ReplacementTransform(s_, t)))
    return s, dict(E=E)


@scenario
def a5_pinned_leaves():
    s_, b, c, t = Square(), Circle(), Dot(), Triangle()
    E, m = VGroup(s_, b), VGroup(b, c)
    out, back = FadeOut(c).at(2), FadeIn(m).at(2)
    return TO.scene(m, E, timeline=Sequential(Parallel(out, back), ReplacementTransform(s_, t))), \
        dict(out=out, back=back, E=E)


@scenario
def use_pinned_to_the_replacements_start():
    p, r, t = Square(), Circle(), Triangle()
    g = VGroup(p, r)
    rt = ReplacementTransform(p, t)
    out = FadeOut(g)
    return TO.scene(g, timeline=Parallel(rt, out.at(rt.start))), dict(rt=rt, out=out, g=g)


# -- the scene-list model's verdicts (test_listpresence) --------------------------------------
@scenario
def edits_whatever_they_reach():
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Dot()
    s.add(c)
    s.timeline = TL.Parallel(TL.Wait(3), TL.Sequential(P.FadeIn(a), P.FadeOut(b)), P.Indicate(c).at(1.5))
    s.add(b)
    return s, dict(a=a, b=b, c=c)


@scenario
def two_introductions_of_one_shape():
    s = TL.Scene(fps=30)
    a = P.Square()
    late, early = P.FadeIn(a, run_time=0.5).at(5.0), P.FadeIn(a, run_time=0.5).at(1.0)
    s.timeline = TL.Parallel(late, early)
    return s, dict(a=a, late=late, early=early)


@scenario
def wait_beside_edits_with_a_foreground():
    s = TL.Scene(fps=30)
    p, f = P.Square(), P.Circle()
    s.add_foreground_mobject(f)
    g = P.VGroup(p, f)
    s.add(g)
    wait, out = TL.Wait(3).at(0.5), P.FadeOut(g)
    s.timeline = TL.Parallel(wait, out)
    return s, dict(p=p, f=f, g=g)
