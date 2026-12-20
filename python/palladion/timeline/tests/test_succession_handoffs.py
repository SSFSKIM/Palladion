"""A Succession's members hand over ownership and visibility at their own solved times,
as the same members written as a native `Sequential` do (C3 V3): a replacement made by an
earlier member is what a later member's group edit and removal reach, and an instant
removal and re-introduction inside a Succession nested in a group keep their order."""

from __future__ import annotations

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.animation.tests.golden import Evaluated


def _box(ev, key, f):
    pts = ev.points(key, f)[:, :2]
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    return [round(float(v), 9) for v in (*(lo + hi) / 2, *(hi - lo))]


def _frames(ev):
    """Per frame, per keyed node: visible, and then its drawn box and opacity."""
    return [[(k, ev.visible(k, f), *((_box(ev, k, f), round(float(ev.style(k, f)[7]), 9))
                                     if ev.visible(k, f) else ())) for k in sorted(ev.ids)]
            for f in range(len(ev.frames))]


def _scene(timeline, *added):
    s = TL.Scene(fps=10)
    s.add(*added)
    s.timeline = timeline
    return s


def _replace_then_shift(form, then_fade=False):
    a = P.Square(key="a")
    c = P.Triangle(key="c").shift(P.LEFT * 3)
    b = P.Circle(key="b").shift(P.RIGHT * 2)
    g = P.VGroup(a, c)
    members = [P.ReplacementTransform(a, b), g.animate.shift(P.UP)]
    if then_fade:
        members.append(P.FadeOut(g))
    play = P.Succession(*members) if form == "succession" else TL.Sequential(*members)
    return _scene(TL.Sequential(play, TL.Wait(0.5)), g)


@pytest.mark.parametrize("then_fade", [False, True], ids=["shift", "shift_fade"])
def test_a_group_edit_after_a_replacement_in_a_succession_reaches_the_target(pld_ir, tmp_path, then_fade):
    """`g = VGroup(a, c)`; a Succession of `ReplacementTransform(a, b)` and `g.animate.shift(UP)`
    (then `FadeOut(g)`): the shift moves b and c, not the replaced a, and the fade takes b and c
    off, frame for frame as the same members in a Sequential."""
    seq = Evaluated(pld_ir.exe, _replace_then_shift("sequential", then_fade), tmp_path, name="seq")
    suc = Evaluated(pld_ir.exe, _replace_then_shift("succession", then_fade), tmp_path, name="suc")
    assert _frames(suc) == _frames(seq)
    # the reference itself: at the shift's end (2 s) b and c have risen by 1, a is off
    assert not seq.visible("a", 20)
    assert _box(seq, "b", 20)[:2] == pytest.approx([2, 1])
    assert _box(seq, "c", 20)[1] == pytest.approx(_box(seq, "c", 0)[1] + 1)
    if then_fade:
        assert not seq.visible("b", len(seq.frames) - 1) and not seq.visible("c", len(seq.frames) - 1)


def _instant_readd(form):
    d = P.Square(key="d")
    steps = [TL.Wait(1), P.FadeOut(d, run_time=0), P.Add(d), TL.Wait(1)]
    inner = P.Succession(*steps) if form == "succession" else TL.Sequential(*steps)
    play = P.AnimationGroup(inner, TL.Wait(2)) if form == "succession" else TL.Parallel(inner, TL.Wait(2))
    return _scene(TL.Sequential(play, TL.Wait(0.5)), d)


def test_an_instant_removal_and_readd_in_a_nested_succession_keep_their_order(pld_ir, tmp_path):
    """A Succession of Wait(1), an instant FadeOut of d, Add(d) and Wait(1), in a group beside
    Wait(2): d is on screen throughout, as in the same steps in a Sequential branch."""
    seq = Evaluated(pld_ir.exe, _instant_readd("sequential"), tmp_path, name="seq")
    suc = Evaluated(pld_ir.exe, _instant_readd("succession"), tmp_path, name="suc")
    assert all(seq.visible("d", f) for f in range(len(seq.frames)))
    assert _frames(suc) == _frames(seq)


@pytest.mark.parametrize("form", ["default", "remover", "manim"])
def test_only_the_default_clocks_plain_succession_hands_the_replacement_over_early(form):
    """What `g` holds as the Indicate after the replacement begins, in the owners' table: the
    target on the default clock; the authored members where the Succession is a remover
    (its members cleaned up together at its end) or the scene runs on Manim's frame clock
    (every member's clean-up at the Succession's end)."""
    from palladion.timeline.compile import Compiler

    p, r, t, x = P.Square(), P.Circle(), P.Triangle(), P.Dot()
    g = P.VGroup(p, r)
    rt, ind = P.ReplacementTransform(p, t), P.Indicate(x)
    succession = P.Succession(rt, ind)
    if form == "remover":
        succession.remover = True
    s = TL.Scene(fps=30, frame_clock="manim" if form == "manim" else "exact")
    s.add(g, x)
    s.timeline = TL.Sequential(succession, TL.Wait(1))
    held = Compiler(s).owners.held(ind, g)
    if form == "default":
        assert held.members == (t, r)
    else:
        assert held is None


def _beside(order, form):
    """`g = VGroup(a, c)`; beside `ReplacementTransform(a, b)` then Wait(1), a shift of `g`
    that begins at 1 s: both as Successions, the shift pinned there, or both as native
    Sequentials."""
    a = P.Square(key="a")
    c = P.Triangle(key="c").shift(P.LEFT * 3)
    b = P.Circle(key="b").shift(P.RIGHT * 2)
    g = P.VGroup(a, c)
    group = TL.Sequential if form == "sequential" else P.Succession
    shift = g.animate.shift(P.UP).at(1) if form == "pinned" else group(TL.Wait(1), g.animate.shift(P.UP))
    replace = group(P.ReplacementTransform(a, b), TL.Wait(1))
    branches = (shift, replace) if order == "shift_first" else (replace, shift)
    return _scene(TL.Sequential(TL.Parallel(*branches), TL.Wait(0.5)), g)


@pytest.mark.parametrize("form", ["succession", "pinned", "sequential"])
@pytest.mark.parametrize("order", ["shift_first", "replace_first"])
def test_a_replacement_ending_beside_a_shift_starting_on_its_frame_is_handed_over_first(pld_ir, tmp_path, order,
                                                                                        form):
    """The replacement's end and the shift's start fall on one frame in two branches: every
    branch's ending clean-up is applied before any start reads `g`, in either branch order,
    so the shift moves b and c and not the replaced (hidden) a."""
    ev = Evaluated(pld_ir.exe, _beside(order, form), tmp_path, name=f"{order}_{form}")
    end = len(ev.frames) - 1
    assert not ev.visible("a", end)
    assert _box(ev, "b", end)[:2] == pytest.approx([2, 1])
    assert _box(ev, "c", end)[1] == pytest.approx(_box(ev, "c", 0)[1] + 1)
    assert _box(ev, "a", end)[1] == pytest.approx(_box(ev, "a", 0)[1])  # the replaced a is not moved


@pytest.mark.parametrize("order", ["shift_first", "replace_first"])
@pytest.mark.parametrize("before, cut", [(.92, 9), (.98, 10)])
def test_an_instant_edit_in_a_shared_play_reads_the_owner_at_its_solved_cut(
        pld_ir, tmp_path, order, before, cut):
    """The 1.54 s branches share one play. At 10 fps the .92 s shift lands a frame
    before the replacement ends, even though replay samples both at frame 10.
    At .98 s the solved cuts really coincide, so the replacement goes first."""
    a, b, c = P.Square(key="a"), P.Circle(key="b"), P.Triangle(key="c")
    g = P.VGroup(a, c)
    edit = g.animate(run_time=0, key="shift").shift(P.UP)
    shift = P.Succession(TL.Wait(before), edit, TL.Wait(1.54 - before))
    replace = P.Succession(P.ReplacementTransform(a, b, key="replace"), TL.Wait(.54))
    branches = (shift, replace) if order == "shift_first" else (replace, shift)
    ev = Evaluated(pld_ir.exe, _scene(TL.Parallel(*branches), g), tmp_path)
    assert ev.spans["shift"] == (cut, cut)
    assert ev.spans["replace"] == (0, 10)
    moved = (1, 0, 1) if cut < 10 else (0, 1, 1)
    for f in (cut - 1, cut, 11):
        y = tuple(ev.prop(key, "translation", f)[1] for key in ("a", "b", "c"))
        assert y == ((0, 0, 0) if f < cut else moved), f
