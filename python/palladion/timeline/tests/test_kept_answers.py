"""What the compile keeps, shares or leaves out, against the plain answer: the solve of the timing table, the families of
the scene list and its top nodes, and what a wire of one frame, or of a scene nothing uses after it, does not do."""

from __future__ import annotations

import contextlib
import dataclasses
import functools
import random
import warnings
from fractions import Fraction
from types import SimpleNamespace

import pytest

import palladion as P
from palladion import rate as R
from palladion.core import Group, Tracker
from palladion.mobject.handle import Mobject
from palladion.timeline import compile as C
from palladion.timeline import listpresence as LP
from palladion.timeline import oneframe, solve
from palladion.timeline import scenelist as SL
from palladion.timeline.animation import Change
from palladion.timeline.composition import _inside

from . import listdiff as LD


def _plays(fps: int = 10, first=()):
    """Plays of several kinds, objects that share edges, and a group whose members lag."""
    s = P.Scene(fps=fps)
    s.add(*first)
    a, b, c = P.Square(.5), P.VGroup(P.Circle(.3), P.Circle(.2)).shift(P.UP), P.Dot(P.DOWN)
    s.play(P.Create(a), P.FadeIn(b))
    s.play(P.LaggedStart(a.animate.shift(P.RIGHT), P.Indicate(b), P.FadeIn(c), lag_ratio=.3))
    s.play(P.FadeOut(a), P.FadeOut(b))
    s.wait(.5)
    s.play(c.animate.shift(P.LEFT))
    s.play(P.FadeOut(c))
    return s


def _wire(s, *args, **kw) -> bytes:
    return s._to_wire(*args, **kw)  # one line: a wire holds its caller's


# -- the timing table and its solve -------------------------------------------------------------------
def _asked(monkeypatch) -> list:
    calls, real = [], solve.solved_frames
    monkeypatch.setattr(solve, "solved_frames", lambda w: calls.append(w) or real(w))
    return calls


@pytest.mark.usefixtures("needs_solver")
def test_the_frames_of_one_frames_compile_are_the_solves(monkeypatch) -> None:
    """Whether the sums say them or an earlier solve and the steps pinned to it since, with no solve of the whole
    table; and the first where the table holds what is neither."""
    seen, real = [], oneframe.interval_frames

    def checked(core, solved, known):
        asked: list = []
        got, end = real(core, lambda: asked.append(1) or solved(), known)
        want = solve.solved_frames(core.timing_wire())
        assert end == want.frames and [got[id(iv)] for iv in core.intervals()] == [tuple(x) for x in want.intervals]
        seen.append(len(asked))
        return got, end

    monkeypatch.setattr(oneframe, "interval_frames", checked)
    _wire(_plays(), at=Fraction(1))
    x, y = P.Dot(), P.Dot(P.UP)
    s = P.Scene(fps=10)  # at an anchor's offset: the sums do not say it
    s.add(x)
    s.timeline = P.Sequential(P.Parallel(P.Indicate(x).at(1), P.FadeIn(y).at(Fraction(5, 2))), P.FadeOut(x))
    _wire(s, at=Fraction(1))
    assert seen == [0, 0]


@pytest.mark.usefixtures("needs_solver")
def test_a_table_that_stands_as_it_was_solved_is_not_solved_again(monkeypatch) -> None:
    calls, got = _asked(monkeypatch), []

    def ask(compiler, wire) -> None:
        core = compiler.core
        first = compiler.table_frames()
        n = len(calls)
        assert compiler.table_frames() is first and len(calls) == n
        iv, end = core.intervals()[0], core.intervals()[0].end
        frames, length, constraints = compiler.known_frames()
        assert (length, constraints) == (first.frames, len(core.constraints()))
        step = core.beat(0)
        assert compiler.known_frames() is not None and compiler.table_frames() is not first and len(calls) == n + 1
        pin = core.constrain(end, step.start, lo=0, hi=0)
        assert compiler.table_frames().intervals[-1][0] == first.intervals[0][1] and len(calls) == n + 2
        for change, back in ((lambda: setattr(iv, "weight", iv.weight + 1), lambda: setattr(iv, "weight", iv.weight - 1)),
                             (lambda: setattr(pin, "hi", core.frame), lambda: setattr(pin, "hi", 0))):
            compiler.table_frames()
            before = len(calls)
            change()
            assert compiler.known_frames() is None
            compiler.table_frames()
            assert len(calls) == before + 1
            back()
        got.append(len(calls))

    monkeypatch.setattr(C.Compiler, "check_solve", ask)
    _wire(_plays())
    assert got


@pytest.mark.usefixtures("needs_solver")
def test_the_end_check_solves_a_table_that_changed_since(monkeypatch) -> None:
    """The first read held, and then a requirement that moves an interval it placed."""
    calls = _asked(monkeypatch)
    x = P.Dot()
    s = P.Scene(fps=10)
    s.add(x)
    s.timeline = P.Sequential(P.Parallel(P.Indicate(x).at(1), P.Wait(4)), P.Wait(.5))
    _wire(s)
    n = len(calls)
    real = C.Compiler.check_solve

    def check(self, wire):
        first = next(iv for iv, (a, b) in zip(self.core.intervals(), self._solved.intervals) if a == 10)
        for c in self.core.constraints():
            if c.b.target is first:
                c.lo, c.hi = c.lo + self.core.frame, c.hi + self.core.frame
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    del calls[:]
    with pytest.raises(RuntimeError, match="Internal error: the solve placed .* on frames 10"):
        _wire(s)
    assert len(calls) == n + 1


# -- the scene list ----------------------------------------------------------------------------------
def _family(sl, m) -> list:
    """Manim's `get_family` of `m`, with nothing kept."""
    return SL._remove_list_redundancies([m, *(y for x in sl.submobjects(m) for y in _family(sl, x))])


def _plain_alone(sl, root):
    """`_Tops.alone` read off the lists as they stand, object by object."""
    whole, parts = set(), {}
    for h in [x for m in SL.list_update(sl.mobjects, sl.foreground_mobjects) for x in _family(sl, m)]:
        n = None if isinstance(h, SL.Made) else getattr(h, "node", None)
        if n is None:
            continue
        top = n
        while top.parent is not None and top.parent is not root:
            top = top.parent
        if top.parent is None and top.type_name == "Scene" and top is not root:
            continue
        whole.add(id(top)) if top is n else parts.setdefault(id(top), (h, top))
    return next((got for tid, got in parts.items() if tid not in whole), None)


def test_the_tops_of_the_lists_are_what_a_walk_of_them_says(monkeypatch) -> None:
    seen, wrong, real = {"asked": 0, "alone": 0, "foreground": 0}, [], LP._Tops.alone

    def of_alone(self):
        got = real(self)
        if got != _plain_alone(self.sl, self.root):
            wrong.append(name)
        seen["asked"] += 1
        seen["alone"] += got is not None
        seen["foreground"] += bool(self.sl.foreground_mobjects)
        return got

    monkeypatch.setattr(LP._Tops, "alone", of_alone)
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda c, _: c.s._handles and c.on_lists(c.s._handles[0])))
    for name, case in LD.cases().items():
        try:
            _wire(LD.scene_of(case))
        except Exception:  # noqa: BLE001 - a case the SDK refuses, asked until then
            pass
    name = "parts"
    parts, dot = [SimpleNamespace(node=Group(), submobjects=[]) for _ in range(3)], P.Dot()
    text = SimpleNamespace(node=Group(*(h.node for h in parts)), submobjects=parts)  # as a Text's letters are
    sl = SL.SceneList()
    tops = LP._Tops(sl, P.Scene(fps=10).core.root)
    for edit in (lambda: sl.add(dot), lambda: sl.add(parts[1], parts[0]), lambda: sl.add_foreground_mobjects(dot),
                 lambda: sl.add(text), lambda: setattr(sl, "mobjects", [parts[1], dot, text]), lambda: sl.remove(text)):
        edit()
        tops.alone()
    assert not wrong, wrong[:9]
    assert seen["asked"] > 1000 and seen["alone"] > 1 and seen["foreground"] > 1, seen


def _runs(monkeypatch, **kw) -> int:
    """How often the scene-list model runs in a compile that asks where a handle is while planning."""
    runs, real = [], LP._verdicts
    with monkeypatch.context() as m:
        m.setattr(LP, "_verdicts", lambda *x, **k: runs.append(1) or real(*x, **k))
        m.setattr(Mobject, "_plan_updaters", staticmethod(lambda c, _: c.on_lists(c.s._handles[0])))
        _wire(_plays(first=[P.Dot(P.UP)]), **kw)
    return len(runs)


def test_the_check_of_the_models_answers_is_the_whole_compiles(monkeypatch) -> None:
    assert _runs(monkeypatch) == 2  # one while planning, and one that holds its answers at the end
    assert _runs(monkeypatch, at=Fraction(1)) == 1


def test_families_kept_across_edits_are_those_read_anew() -> None:
    rng = random.Random(7)
    leaves = [P.Dot() for _ in range(12)]
    groups = [P.VGroup(*rng.sample(leaves, 3)) for _ in range(4)]
    groups += [P.VGroup(groups[0], groups[1], leaves[0]), P.VGroup(groups[2], leaves[5])]
    sl, every = SL.SceneList().add(*groups[3:]), [*leaves, *groups]
    edits = 0
    for _ in range(300):
        a, b = rng.sample(every, 2)
        try:
            rng.choice((sl.add, sl.remove, sl.add_foreground_mobjects))(a) if rng.random() < .3 else sl.replace(a, b)
            edits += 1
        except (SL.ManimRaises, SL.Unported):
            pass
        for x in every:
            assert sl.get_family(x) == (want := _family(sl, x)) and sl.family(x) == set(map(id, want))
            assert sl.holds(x) == (id(x) in sl.get_mobject_family_members())
    assert edits > 60


def test_what_a_play_adds_is_judged_by_the_scene_as_it_begins() -> None:
    """Manim reads the scene's families once: a group the play's own add took apart is not added back."""
    a, b, c = P.Dot(), P.Dot(), P.Dot()
    whole, other = P.VGroup(a, b), P.VGroup(a, c)
    sl = SL.SceneList().add(whole)
    sl.add_mobjects_from_animations([SL.Animation(other), SL.Animation(whole), SL.Animation(c)])
    assert sl.mobjects == [b, other]


# -- one frame's compile -----------------------------------------------------------------------------
@pytest.mark.usefixtures("needs_solver")
def test_steps_of_presence_at_one_edge_are_one_interval_for_a_frame_alone(monkeypatch) -> None:
    def intervals(**kw) -> list:
        got: list = []
        real = C.Compiler.check_solve if not kw else oneframe.OneFrame.leave_the_rest
        owner, name = (C.Compiler, "check_solve") if not kw else (oneframe.OneFrame, "leave_the_rest")

        def look(self, *args):
            compiler = self if isinstance(self, C.Compiler) else self.compiler
            got[:] = [(iv.label, iv.min) for iv in compiler.core.intervals() if iv.label in ("presence", "placement")]
            return real(self, *args)

        with monkeypatch.context() as m:
            m.setattr(owner, name, look)
            _wire(_plays(), **kw)
        return got

    whole, one = intervals(), intervals(at=Fraction(1))
    assert len(one) < len(whole) and {label for label, _ in whole} == {label for label, _ in one}


def test_what_a_group_only_refuses_is_left_to_the_whole_compile() -> None:
    """A member that reads the clock, held by the group outside its window."""
    s = P.Scene(fps=10)
    a, b, x = P.Square(), P.Circle(), P.ValueTracker(0.)
    s.add(a, b, x)
    s.timeline = P.Parallel(P.AnimationGroup(a.animate(run_time=1).set_opacity(x.value), b.animate(run_time=2).shift(P.UP)),
                            x.animate(run_time=2).set_value(1))
    with pytest.raises(Exception, match="reads live"):
        _wire(s)
    assert _wire(s, at=Fraction(1, 2))


@pytest.mark.usefixtures("needs_solver")
def test_the_check_of_edits_the_solve_orders_is_the_whole_compiles(monkeypatch) -> None:
    asked, real = [], SL._check_order
    monkeypatch.setattr(SL, "_check_order", lambda *a: asked.append(1) or real(*a))
    p, q, s = P.Square(), P.Circle(), P.Scene(fps=10)
    s.add(p, q)
    s.timeline = P.Parallel(P.ReplacementTransform(p, P.Triangle()), P.Sequential(P.Wait(.5), P.Indicate(q)))
    _wire(s, at=Fraction(1))
    assert not asked
    _wire(s)
    assert asked


@pytest.mark.parametrize("rate", [P.linear, P.smooth, P.there_and_back, P.rush_into, lambda t: t * .5, lambda t: -t,
                                  lambda t: min(1., 1.01 * t), lambda t: t - .001 * (t == 513 / 1024),
                                  lambda t: t - .002 * (t == 1023 / 1024), P.squish_rate_func(P.smooth, .2, .5)])
def test_a_rate_that_keeps_a_member_inside_is_found_at_every_point(rate) -> None:
    ys = [float(rate(i / 1024)) for i in range(1025)]
    assert _inside(rate) == (ys[0] >= 0 and all(y < 1 for y in ys[:-1]) and all(b >= a for a, b in zip(ys, ys[1:])))


# -- the last use of a scene -------------------------------------------------------------------------
@pytest.mark.parametrize("at", [None, 0, Fraction(3, 2), 5])
def test_the_last_wire_is_the_same_and_leaves_no_scene(at) -> None:
    def ask(**kw) -> tuple:
        s = _plays()
        return s, s.to_wire(at=at, **kw)  # one line

    (s, want), (last, got) = [ask(**kw) for kw in ({}, {"last": True})]
    assert got == want
    again = s.to_wire(at=at)
    assert len(again) == len(want)
    with pytest.raises(RuntimeError, match="unusable.*last"):
        last.to_wire()


def test_a_last_wire_that_is_refused_says_why() -> None:
    s = P.Scene(fps=10)
    s.timeline = P.Sequential(P.Wait(1), P.Indicate(P.Circle()))
    with warnings.catch_warnings(), pytest.raises(ValueError, match="never on screen"):
        warnings.simplefilter("ignore")
        s.to_wire(last=True)


# -- a change of a change ----------------------------------------------------------------------------
def test_a_change_with_another_value_is_what_replace_makes() -> None:
    n = Tracker(key="n")
    c = Change(n, "value", lambda p, cur: cur, stretches=True, by=("x",), finish=lambda cur: cur, deepens=True)
    f = lambda p, cur: (p,)  # noqa: E731
    got, want = c.of(f), dataclasses.replace(c, value=f)
    assert type(got) is type(want) and vars(got) == vars(want) and got is not c and vars(c)["value"] is not f


# -- the rate functions --------------------------------------------------------------------------------
def test_only_this_packages_rate_functions_are_known_to_be_pure() -> None:
    @functools.wraps(R.smooth)
    def wrapped(t):
        return R.smooth(t) * random.random()

    own = [getattr(R, n) for n in R.RATE_FUNCTIONS if n not in ("squish_rate_func", "not_quite_there")]
    made = [R.squish_rate_func(R.smooth, .1, .5), R.not_quite_there(), R.not_quite_there(R.squish_rate_func(R.linear))]
    assert all(map(R._is_pure, own + made))
    theirs = [wrapped, lambda t: t, R.unit_interval(lambda t: t), R.squish_rate_func(wrapped), R.not_quite_there(wrapped),
              functools.partial(R.smooth, inflection=5), R.squish_rate_func(R.smooth, Fraction(1, 3)), print, None, []]
    assert not any(map(R._is_pure, theirs))


@pytest.mark.usefixtures("needs_solver")
@pytest.mark.parametrize("play", [
    lambda g, r: g.animate(rate_func=r).shift(P.RIGHT), lambda g, r: g.animate(rate_func=r, lag_ratio=.2).set_color(P.RED),
    lambda g, r: g.animate(rate_func=r).set_color(P.RED), lambda g, r: P.Rotating(g, rate_func=r),
    lambda g, r: P.FadeIn(g, rate_func=r, shift=P.UP, lag_ratio=.2), lambda g, r: P.Create(g, rate_func=r),
    lambda g, r: P.FadeOut(g, rate_func=r, reverse_rate_function=True, lag_ratio=.1),
], ids=range(7))
def test_an_authors_rate_function_is_called_for_each_member(monkeypatch, play) -> None:
    """One that says something else each time gives each member its own: as often called, and the same wire, as where
    nothing is shared. One of the package's own is shared, to the same wire."""
    def made(own):
        asked = []

        def drawn(t):
            asked.append(t)
            return t * (1 + len(asked) / 8)

        s = P.Scene(fps=10)
        g = P.VGroup(*[P.Square(.2).shift(i * P.RIGHT) for i in range(3)])
        s.add(g)
        s.play(play(g, R.smooth if own else drawn))
        return _wire(s), len(asked)

    kept = [made(own) for own in (False, True)]
    monkeypatch.setattr(C, "rates_kept", contextlib.nullcontext)
    assert kept == [made(own) for own in (False, True)]
    assert kept[0][1] >= 3
