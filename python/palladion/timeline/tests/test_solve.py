"""Orders from the build's solve (C3 V3, the solve page `2026-12-12-p1-c3-v3-solve-orders.md`;
owner V3): on the default clock the compile asks the build's solver for the timing table once
the intervals and pins are written (`solve.solved_frames`), and the scene-list model orders
each `Parallel` by the solved frames. Tests of the solved route need a solver (`needs_solver`:
skipped on a bare checkout, failed under PALLADION_REQUIRE_PLD_IR=1); those of the windows
route hide it (`windows_route`)."""

from __future__ import annotations

import os
import re
import stat

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.core import timing as T
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.handle import Mobject
from palladion.timeline import compile as C
from palladion.timeline import listpresence as LP
from palladion.timeline import scenelist as SL
from palladion.timeline import owners, solve

from .test_animate import square
from .test_listpresence import _stop_of
from .test_suspension import Fade, _two_followed


def _compiled(monkeypatch, scene, arm=None, **kw):
    """`(wire, compiler)` of one compile of `scene` (the compiler as the end check saw it)."""
    got: dict = {}
    real = C.Compiler.check_solve

    def check(self, wire):
        got["c"] = self
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    wire = scene._to_wire(arm, **kw)
    monkeypatch.setattr(C.Compiler, "check_solve", real)
    return wire, got["c"]


def _events(order, item):
    return {e.kind: e for e in order.events if e.play is not None and any(a.item is item for a in e.play.animations)}


def _before(order, a, b) -> bool:
    return bool(order.anc[b.index] >> a.index & 1)


# -- the prototype's measured cases, on the real route ------------------------------------
def _held_nested():
    a, b, c, d, x = (P.FadeIn(m(), key=k) for m, k in
                     ((P.Square, "A"), (P.Circle, "B"), (P.Dot, "C"), (P.Star, "D"), (P.Triangle, "X")))
    x.at(5.0)
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Parallel(a, b), c), d), x)
    return s, (a, b, c, d, x)


def test_the_held_nested_group_is_ordered_as_the_build_places_it(monkeypatch, needs_solver) -> None:
    """The first read's shape (a group held by a later pin): the solve holds the inner
    Parallel, so D ends (frame 30) before C begins (frame 120); ordered by the solve, the
    model says so, where the tree proves no order between them."""
    s, (a, b, c, d, x) = _held_nested()
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "solved"
    assert (comp.solved_frame(d, "end"), comp.solved_frame(c, "start")) == (30, 120)
    frames = comp.model_frames()
    order = SL._Order(SL.from_timeline(s.timeline, s.core.frame, solved=frames), 30.0, frames)
    assert _before(order, _events(order, d)["end"], _events(order, c)["begin"])
    tree = SL._Order(SL.from_timeline(s.timeline, s.core.frame), 30.0)  # the windows route: no order
    e, b_ = _events(tree, d)["end"], _events(tree, c)["begin"]
    assert not _before(tree, e, b_) and not _before(tree, b_, e)


def _anchored_twin(pinned: bool):
    s_, b, c, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    E, m = P.VGroup(s_, b), P.VGroup(b, c)
    back = P.FadeIn(m)
    if pinned:
        back.at(2.5)
        other = TL.Sequential(back)
    else:
        other = TL.Sequential(TL.Wait(2.5), back)
    sc = TL.Scene(fps=30)
    sc.add(m, E)
    rt = P.ReplacementTransform(s_, t)
    sc.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Wait(1), P.FadeOut(c)), other), rt)
    return sc, E, s_, b, t, m


def test_an_anchored_parallel_decides_as_its_unanchored_twin(monkeypatch, needs_solver) -> None:
    """`FadeOut(c)` from 1 s to 2 s on one branch, `FadeIn(m)` pinned at 2.5 s on the other,
    then a replacement whose write depends on their order: refused by the tree's structure
    (the windows route), and decided by the solve as the same branches written with a wait
    (timed by the tree) decide: the write goes to the top level."""
    sc, E, s_, b, t, m = _anchored_twin(True)
    with pytest.raises(SL.OrderRefused):
        SL.run(SL.SceneList([m, E]), SL.from_timeline(sc.timeline, sc.core.frame))
    _, comp = _compiled(monkeypatch, sc)
    frames = comp.model_frames()
    got = SL.run(SL.SceneList([m, E]), SL.from_timeline(sc.timeline, sc.core.frame, solved=frames), solved=frames)
    twin, E2, s2, b2, t2, m2 = _anchored_twin(False)
    want = SL.run(SL.SceneList([m2, E2]), SL.from_timeline(twin.timeline, twin.core.frame))
    for r, e, bb in ((got, E, b), (want, E2, b2)):
        [w] = r[-1].writes
        assert w.owner is None and r[-1].members(e)[1:] == (bb,)
    assert got[-1].members(E)[0] is s_ and want[-1].members(E2)[0] is s2  # the write went to the top level


def _pinned_on_end(fade_out_first: bool):
    s = TL.Scene(fps=30)
    b = P.Circle()
    s.add(b)
    fade_in, fade_out = P.FadeIn(b, run_time=1).at(1.0), P.FadeOut(b, run_time=1)
    s.timeline = TL.Parallel(*((fade_out, fade_in) if fade_out_first else (fade_in, fade_out)))
    return s, fade_in, fade_out


def _at(item) -> str:
    return f"{item.site[0]}:{item.site[1]}"


@pytest.mark.parametrize("fade_out_first", [False, True])
def test_a_begin_pinned_on_a_siblings_end_frame_meets_the_one_frame_check(beyond_proved, needs_solver, fade_out_first) -> None:
    """The adversarial read's tie: `FadeIn(b)` pinned at 1 s begins on the frame `FadeOut(b)`
    ends, in two branches the tree cannot time (an anchor). Ordered by the solve, P4's
    one-frame check runs on the solved frames: where the begin is authored first the model
    stops (Manim's plays give the clean-up first); the other way it decides."""
    s, fade_in, fade_out = _pinned_on_end(fade_out_first)
    stop = _stop_of(s)
    if fade_out_first:
        assert stop is None
    else:
        assert stop == (f"on one frame the model takes a begin before an end: FadeIn at {_at(fade_in)} (begin) before "
                        f"FadeOut at {_at(fade_out)} (end), where Manim's plays give the clean-up first")


@pytest.mark.parametrize("fade_out_first", [False, True])
def test_on_the_windows_route_the_pinned_begin_has_no_proven_order(beyond_proved, windows_route, fade_out_first) -> None:
    """The same scenes with no solver: the tree times no Parallel with an anchor, so the
    two edits have no proven order and the model stops, either way round."""
    assert (_stop_of(_pinned_on_end(fade_out_first)[0]) or "").startswith("two edits with no proven order")


# -- B2: declarations never change default-clock timing -------------------------------------
def _authored_timing(monkeypatch, scene) -> bytes:
    """The timing table the compile has written at `pins()` (before any derived span), as the
    wire carries it (`Scene.timing_wire`)."""
    got: list = []
    real = C.Compiler._solve_now

    def solve_now(self):
        got.append(self.core.timing_wire())
        return real(self)

    monkeypatch.setattr(C.Compiler, "_solve_now", solve_now)
    scene.to_wire()
    monkeypatch.setattr(C.Compiler, "_solve_now", real)
    [wire] = got
    return wire


def test_b2_an_updaters_declarations_leave_the_authored_timing_byte_for_byte(monkeypatch) -> None:
    """One scene compiled twice on the default clock, once with an updater's declarations
    over a wait (its stepped property and its suspension spans, as the updater emitter
    declares them from `_plan_updaters` on) and once with none: the intervals, constraints,
    cues and weights written up to `pins()` are the same bytes. (No length, hold, pin or cue
    the compile writes on the default clock reads a declaration; the emitter's own spans join
    the final table later, which is expected.)"""
    def scene():
        a, b = _two_followed()
        s = TL.Scene(fps=30)
        s.add(a, b)
        s.timeline = TL.Sequential(Fade(b), TL.Parallel(TL.Wait(1.5), Fade(a, run_time=0.5)), Fade(b))
        return s, a

    s, _ = scene()
    plain = _authored_timing(monkeypatch, s)
    s, a = scene()
    asked: list = []

    def plan(compiler, _reached) -> None:
        compiler.stepped(a.node, "trim_end")

    def emit(compiler, _reached) -> None:
        asked.append(compiler.suspension_spans(a.node, "trim_end"))

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    monkeypatch.setattr(Mobject, "_emit_updaters", staticmethod(emit))
    declared = _authored_timing(monkeypatch, s)
    assert asked and asked[0]  # the declarations were made and read
    assert declared == plain


# -- B3: the end check -------------------------------------------------------------------
def test_b3_an_interval_the_later_requirements_move_is_an_internal_error_naming_both(monkeypatch,
                                                                                     needs_solver) -> None:
    """The end-of-compile solve (the final table, through the same seam) is compared with the
    frames read at step 3; a test hook moves one interval by a frame in the second answer,
    and the compile raises B3's internal error, worded as the page gives it."""
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    fa, fb = P.FadeIn(a, run_time=1), P.FadeIn(b, run_time=2)
    s.timeline = TL.Sequential(TL.Parallel(fa, fb), P.FadeOut(a))
    real, calls = solve.solved_frames, []

    def solved(wire):
        got = real(wire)
        calls.append(got)
        if len(calls) == 2:  # the end check's
            comp = needs_solver[-1]
            k = comp._solved_index[id(comp.intervals[id(fa)])]
            ivs = list(got.intervals)
            ivs[k] = (ivs[k][0] + 1, ivs[k][1] + 1)
            return solve.SolvedFrames(tuple(ivs), got.frames)
        return got

    monkeypatch.setattr(solve, "solved_frames", solved)
    with pytest.raises(RuntimeError) as e:
        s.to_wire()
    site = f"{fa.site[0]}:{fa.site[1]}"
    assert str(e.value) == (f"Internal error: the solve placed FadeIn at {site} on frames 0–30 before the compile's "
                            "later requirements and on 1–31 after them; the scene-list model ordered it by the first.")
    assert len(calls) == 2


def test_b3_the_end_check_asks_nothing_where_no_solve_was_read(monkeypatch, needs_solver) -> None:
    """A scene with no `Parallel` to order asks the solver nothing, at step 3 or at the end
    (the solve page's B6: the structural model asks no solve)."""
    calls: list = []
    real = solve.solved_frames
    monkeypatch.setattr(solve, "solved_frames", lambda w: calls.append(w) or real(w))
    s = TL.Scene(fps=30)
    a = P.Square()
    s.timeline = TL.Sequential(P.FadeIn(a), P.FadeOut(a))
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "none" and calls == []


# -- B4: nothing presence decides reaches timing --------------------------------------------
_DERIVED = ("placement", "presence", "suspension")


_START, _END = fb.TimeAnchorKind.IntervalStart, fb.TimeAnchorKind.IntervalEnd


def _table(core) -> dict:
    """The core's timing table as the wire carries it (`Scene.timing_wire`), decoded: every
    field of every interval and constraint, the root, the cues and the frame rate."""
    pkg = fb.ScenePackage.GetRootAs(container.read(core.timing_wire()).ir, 0)
    comp, t = pkg.Composition(), pkg.Composition().Timing()

    def prov(x):
        p = x.Provenance()
        return None if p is None else (p.File(), p.Line())

    ivs = [{"min": x.Min(), "preferred": x.Preferred(), "max": x.Max(), "weight": x.Weight(), "group": x.Group(),
            "children": tuple(x.ChildrenAsNumpy().tolist()) if x.ChildrenLength() else (), "node": x.Node(),
            "label": (x.Label() or b"").decode(), "site": prov(x)}
           for x in (t.Intervals(i) for i in range(t.IntervalsLength()))]
    cons = [{"a": (c.A().Kind(), c.A().Index()), "b": (c.B().Kind(), c.B().Index()), "lo": c.Lo(), "hi": c.Hi(),
             "label": c.Label(), "site": prov(c)} for c in (t.Constraints(i) for i in range(t.ConstraintsLength()))]
    cues = tuple((c.Name(), c.Time()) for c in (comp.Cues(i) for i in range(comp.CuesLength())))
    return {"rate": (pkg.FrameRate().Num(), pkg.FrameRate().Den()), "root": t.Root(), "intervals": ivs,
            "constraints": cons, "cues": cues}


def _on_interval(p) -> bool:
    return p[0] in (_START, _END)


def _derived_ok(table: dict, k: int, runs: dict) -> bool:
    """B4's shape check of derived row `k` (`_DERIVED`): tied only to the anchor B3 allows
    for its kind, at no cost. A placement or presence step: one equality from an earlier
    interval's edge to its start. A suspension span: one the compile made (`runs`: the
    row of each interval `Compiler._span` returned -> the rows of the run of leaves it was
    given, the earliest first), its start equal to the run's first leaf's start, its ends
    exactly the run's leaves' ends, each at least, with no upper bound (so it orders no two
    of them), its own length unbounded and of weight 0."""
    ivs = table["intervals"]
    iv = ivs[k]
    grouped = {c for x in ivs for c in x["children"]}
    if iv["children"] or k in grouped or not (iv["weight"] == 0 or iv["min"] == iv["max"]):
        return False
    mine = [c for c in table["constraints"] if any(_on_interval(p) and p[1] == k for p in (c["a"], c["b"]))]

    def old(p) -> bool:
        return _on_interval(p) and p[1] != k and ivs[p[1]]["label"] not in _DERIVED

    if iv["label"] in ("placement", "presence"):
        return len(mine) == 1 and mine[0]["b"] == (_START, k) and old(mine[0]["a"]) \
            and (mine[0]["lo"], mine[0]["hi"]) == (0, 0)
    run = runs.get(k)
    if run is None:
        return False
    starts = [c for c in mine if c["b"] == (_START, k)]
    ends = [c for c in mine if c["b"] == (_END, k)]
    return iv["weight"] == 0 and iv["max"] == T.INT64_MAX and len(starts) == 1 \
        and len(starts) + len(ends) == len(mine) \
        and starts[0]["a"] == (_START, run[0]) and (starts[0]["lo"], starts[0]["hi"]) == (0, 0) \
        and sorted(c["a"] for c in ends) == sorted((_END, r) for r in run) \
        and all(c["lo"] == 0 and c["hi"] == T.INT64_MAX for c in ends)


def _kept(table: dict, keep: list) -> dict:
    """`table` with only the intervals `keep` names (indices, in order) and the constraints
    between them, renumbered."""
    new = {k: i for i, k in enumerate(keep)}

    def anchor(p):
        return (p[0], new[p[1]]) if _on_interval(p) else p

    ivs = [{**table["intervals"][k], "children": tuple(new[c] for c in table["intervals"][k]["children"])}
           for k in keep]
    cons = [{**c, "a": anchor(c["a"]), "b": anchor(c["b"])} for c in table["constraints"]
            if all(not _on_interval(p) or p[1] in new for p in (c["a"], c["b"]))]
    return {**table, "root": new[table["root"]], "intervals": ivs, "constraints": cons}


def _b4_table(monkeypatch, scene, verdicts=None) -> dict:
    """The final timing table of `scene` compiled on the model's arm (`arms.MODEL`), with the
    derived rows that pass the shape check removed, decoded (`_table`). `verdicts`, given,
    stands in for `listpresence.verdicts`."""
    from .arms import MODEL

    got: dict = {}
    real = C.Compiler.check_solve
    spans: list = []  # (the span's interval, the leaves' intervals), as `Compiler._span` was given them
    real_span = C.Compiler._span

    def span(self, leaves, solved):
        during = real_span(self, leaves, solved)
        spans.append((during, [iv for _, iv in leaves]))
        return during

    def check(self, wire):
        table = _table(self.core)
        index = {id(iv): i for i, iv in enumerate(self.core.intervals())}
        runs = {index[id(d)]: [index[id(iv)] for iv in leaves] for d, leaves in spans if id(d) in index}
        keep = [k for k, iv in enumerate(table["intervals"])
                if not (iv["label"] in _DERIVED and _derived_ok(table, k, runs))]
        got["table"] = _kept(table, keep)
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    monkeypatch.setattr(C.Compiler, "_span", span)
    if verdicts is not None:
        monkeypatch.setattr(LP, "verdicts", verdicts)
    try:
        scene._to_wire(MODEL)
    finally:
        monkeypatch.setattr(C.Compiler, "check_solve", real)
        monkeypatch.setattr(C.Compiler, "_span", real_span)
    return got["table"]


def _b4_decided():
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.timeline = TL.Sequential(P.FadeIn(a), TL.Parallel(P.FadeIn(b, run_time=1), P.FadeOut(a, run_time=2)))
    return s


def _b4_only_the_solve():
    return _anchored_twin(True)[0]


def _b4_remove(Remove):
    s = TL.Scene(fps=30)
    a, b, x = P.Square(), P.Circle(), P.Dot()
    g = P.VGroup(a, b)
    s.add(g)
    rm = Remove(a)
    s.timeline = TL.Sequential(TL.Parallel(P.Indicate(g), P.FadeIn(x, run_time=2)), rm, P.Indicate(b))
    return s


def _forced(real):
    """A verdict forced to a stop (every B4 scene is one the model decides)."""
    def verdicts(compiler, watch=None):
        out = real(compiler, watch)
        assert out.stop is None, out.stop  # the scene is one the model decides
        return LP.Verdicts(stop="a stop forced by B4's test hook", fact="a forced stop")
    return verdicts


@pytest.mark.parametrize("which", ["decided", "only_the_solve", "remove"])
def test_b4_a_forced_verdict_leaves_the_timing_table_byte_for_byte(beyond_proved, monkeypatch, needs_solver, remove_class,
                                                                   which) -> None:
    """Main's condition 2: each scene compiled on the model's arm as the model answers it and
    with its verdict forced (a stop, where the model decides) by a hook on
    `listpresence.verdicts`; the core's timing tables (intervals, groups, constraints, cues,
    weights, root and grid, as the wire carries them) are the same, field by field, once the derived
    rows B3 names (placement and presence steps, suspension spans) are removed, each after
    its shape check (a row that fails it is compared, not removed)."""
    make = {"decided": _b4_decided, "only_the_solve": _b4_only_the_solve,
            "remove": lambda: _b4_remove(remove_class)}[which]
    answered = _b4_table(monkeypatch, make())
    assert needs_solver[-1].order_route == "solved"
    forced = _b4_table(monkeypatch, make(), _forced(LP.verdicts))
    assert forced == answered


def test_b4_a_verdict_that_writes_a_slack_constraint_fails_the_comparison(monkeypatch, needs_solver) -> None:
    """B4's negative control: a hook that makes the forced verdict add one constraint between
    two earlier intervals, one the optimum already satisfies (no frame moves), is caught."""
    answered = _b4_table(monkeypatch, _b4_decided())
    real = LP.verdicts

    def leaking(compiler, watch=None):
        out = _forced(real)(compiler, watch)
        root = compiler.core.timeline
        compiler.core.constrain(root.start, root.children[-1].start, lo=0, label="slack", site=("leak", 1))
        return out

    leaked = _b4_table(monkeypatch, _b4_decided(), leaking)
    assert leaked != answered


def test_b4_a_verdict_that_writes_a_span_ordering_two_intervals_fails_the_comparison(monkeypatch,
                                                                                     needs_solver) -> None:
    """B4's second negative control, an indirect leak: the forced verdict adds a zero-weight
    row labelled as a suspension span, its start on one interval's start and its end equal
    to one interval's end and at least another's, so it orders those two ends; the optimum
    already satisfies it (no frame moves). Its end's upper bound, and its anchors, which
    are no suspending leaves, fail the shape check, so the row is compared and caught."""
    answered = _b4_table(monkeypatch, _b4_decided())
    real = LP.verdicts

    def leaking(compiler, watch=None):
        out = _forced(real)(compiler, watch)
        core = compiler.core
        short, long_ = core.timeline.children[-1].children  # FadeIn(b) for 1 s, FadeOut(a) for 2 s
        during = core.beat(0, min=0, max=T.Flicks(T.INT64_MAX), weight=0, label="suspension", site=("leak", 1))
        core.constrain(short.start, during.start, lo=0, hi=0, label="suspension", site=("leak", 1))
        core.constrain(long_.end, during.end, lo=0, hi=0, label="suspension", site=("leak", 1))
        core.constrain(short.end, during.end, lo=0, label="suspension", site=("leak", 1))
        return out

    leaked = _b4_table(monkeypatch, _b4_decided(), leaking)
    assert leaked != answered


def test_b4_a_verdict_that_writes_a_span_of_finite_length_fails_the_comparison(monkeypatch, needs_solver) -> None:
    """B4's third negative control: the forced verdict's span has a finite max of 2 s, its
    start on the short fade's start and its end at least the long fade's end (`lo=0`), so it
    imposes long.end - short.start <= 2 s; the optimum satisfies it. No run the compile
    gave `_span` made it, and its length is bounded, so the row is compared and caught."""
    answered = _b4_table(monkeypatch, _b4_decided())
    real = LP.verdicts

    def leaking(compiler, watch=None):
        out = _forced(real)(compiler, watch)
        core = compiler.core
        short, long_ = core.timeline.children[-1].children  # FadeIn(b) for 1 s, FadeOut(a) for 2 s
        during = core.beat(0, min=0, max=2, weight=0, label="suspension", site=("leak", 1))
        core.constrain(short.start, during.start, lo=0, hi=0, label="suspension", site=("leak", 1))
        core.constrain(long_.end, during.end, lo=0, label="suspension", site=("leak", 1))
        return out

    leaked = _b4_table(monkeypatch, _b4_decided(), leaking)
    assert leaked != answered


# -- B6: the edges V5 receives, and solved_frame ---------------------------------------------
def _lists_and_compiler(monkeypatch, scene, *handles):
    got: dict = {}

    def plan(compiler, _reached) -> None:
        for h in handles:
            got[id(h)] = compiler.on_lists(h)

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    _, comp = _compiled(monkeypatch, scene)
    return [got[id(h)] for h in handles], comp


def _held_merged():
    """The held-nested shape with the inner `Parallel`'s leaves taking `a` and `b` off: those
    two leaves are one play, whose parent the solve holds for the pin after it."""
    s = TL.Scene(fps=30)
    a, b, c, d, x = P.Square(), P.Circle(), P.Dot(), P.Star(), P.Triangle()
    s.add(a, b)
    fa, fb = P.FadeOut(a), P.FadeOut(b)
    inner = TL.Parallel(fa, fb)
    late = P.FadeIn(x)
    late.at(5.0)
    s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(inner, P.FadeIn(c)), P.FadeIn(d)), late)
    return s, a, inner, fa


def test_b6_a_merged_play_held_past_its_leaves_reads_its_off_edge_at_the_leaves_end(beyond_proved, monkeypatch,
                                                                                     needs_solver) -> None:
    """`Parallel(FadeOut(a), FadeOut(b))`, all one play, inside the prototype's held group: the
    solve holds that `Parallel` past its leaves' end (frame 30) to frame 120 for the pin after
    it. The merged clean-up is reported at the frame the edit ran, the first leaf's end, never
    at the held Parallel's end."""
    s, a, inner, fa = _held_merged()
    [on_a], comp = _lists_and_compiler(monkeypatch, s, a)
    assert (comp.solved_frame(fa, "end"), comp.solved_frame(inner, "end")) == (30, 120)  # the Parallel is held
    [span] = on_a.spans
    assert span.off.item is fa and span.off.at == "end"
    assert comp.solved_frame(span.off.item, "end") == 30


@pytest.mark.parametrize("shape", ["a later until", "a nested later pin"])
def test_a_parallel_held_past_its_leaves_keeps_the_removal_at_the_leaves_end(monkeypatch, needs_solver, shape) -> None:
    """Presence merges writes the tree puts at one instant, and a Parallel's longest fixed
    leaf ends where the Parallel does only where nothing holds the Parallel: here a later
    `until`, or a pin after the group the Parallel is nested in, holds it past its one-second
    fades, so `a`, taken off at the fades' end, stays off until its FadeIn starts."""
    from .listdiff import Read
    from .wiremodel import Model

    s = TL.Scene(fps=30)
    a, b, d, x = P.Square(), P.Circle(), P.Star(), P.Triangle()
    a.node.key = "a"
    s.add(a, b)
    out, back = P.FadeOut(a), P.FadeIn(a)
    if shape == "a later until":
        back.until(3)
        s.timeline = TL.Sequential(TL.Parallel(out, P.FadeOut(b)), back, P.Wait(1))
    else:
        late = P.FadeIn(x)
        late.at(5.0)
        s.timeline = TL.Sequential(TL.Parallel(TL.Sequential(TL.Parallel(out, P.FadeOut(b)), back), P.FadeIn(d)), late)
    edges: dict = {}
    real = C.Compiler.presence

    def presence(self):  # the solved edges, read while compiling
        edges["off"], edges["on"] = self.solved_frame(out, "end"), self.solved_frame(back, "start")
        return real(self)

    monkeypatch.setattr(C.Compiler, "presence", presence)
    wire = s.to_wire()
    off, on = edges["off"], edges["on"]
    assert (off, on) == ((30, 60) if shape == "a later until" else (30, 120))  # the Parallel is held
    read = Read(Model(wire), dict(enumerate(solve.solved_frames(wire).intervals)))
    i = read.model.node("a")
    assert read.prop(i, fb.PropertyId.Visible, off - 1)[0] == 1.0  # fading out
    assert read.prop(i, fb.PropertyId.Visible, (off + on) // 2)[0] == 0.0  # off until the FadeIn (45 at 30 fps)


def test_b1_the_declaration_pass_on_the_solved_route_reads_the_solved_lists(beyond_proved, needs_solver) -> None:
    """B1's step 5: where a solve is read the declaration pass follows it, so a handle's
    `_declare_steps` that asks `on_lists` gets the solved answer (the merged clean-up at the
    leaves' end), the one presence then finds, not the tree's stop."""
    s, a, inner, fa = _held_merged()
    seen: list = []
    a._declare_steps = lambda c: seen.append(c.on_lists(a))
    s.to_wire()
    assert needs_solver[-1].order_route == "solved"
    [on_a] = seen
    [span] = on_a.spans
    assert span.off.item is fa and span.off.at == "end"


def test_b6_on_the_windows_route_the_merged_clean_up_sits_on_the_parallel(beyond_proved, monkeypatch, windows_route) -> None:
    """The same scene with no solver: the tree proves no order between the branches (a pin
    follows them), so the model stops before the clean-up and the span ends STOPPED."""
    s, a, inner, fa = _held_merged()
    [on_a], comp = _lists_and_compiler(monkeypatch, s, a)
    assert comp.order_route == "windows"
    [span] = on_a.spans
    assert span.off is LP.STOPPED and str(on_a.stop).startswith("two edits with no proven order")


def test_solved_frame_reads_an_on_lists_edge_inside_an_unordered_parallel(beyond_proved, monkeypatch, needs_solver) -> None:
    """`FadeIn(a)` pinned at 1 s in one branch, `FadeOut(b)` after a 0.5 s wait in the other:
    the tree orders neither edge against the other, and `solved_frame` reads each on_lists
    edge's frame (a begin at its item's start, an end at its item's end)."""
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(b)
    fi, fo = P.FadeIn(a), P.FadeOut(b)
    fi.at(1.0)
    s.timeline = TL.Parallel(fi, TL.Sequential(TL.Wait(0.5), fo))
    (on_a, on_b), comp = _lists_and_compiler(monkeypatch, s, a, b)
    [sa], [sb] = on_a.spans, on_b.spans
    assert (sa.on.item, sa.on.at, sb.off.item, sb.off.at) == (fi, "begin", fo, "end")
    assert comp.solved_frame(sa.on.item, "start") == 30
    assert comp.solved_frame(sb.off.item, "end") == 45


def test_solved_frame_asks_start_or_end_of_an_item_with_an_interval(monkeypatch, needs_solver) -> None:
    s, (a, b, c, d, x) = _held_nested()
    _, comp = _compiled(monkeypatch, s)
    with pytest.raises(ValueError, match="`at` is 'start' or 'end'"):
        comp.solved_frame(a, "begin")
    with pytest.raises(ValueError, match="has no interval on the core"):
        comp.solved_frame(P.FadeIn(P.Square()), "start")


# -- the windows route: solved_frame equals the solve wherever the tree proves one frame -----
def _chain():
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.timeline = TL.Sequential(P.FadeIn(a), TL.Wait(0.5), P.FadeIn(b, run_time=2), P.FadeOut(a))
    return s


def _timed_par():
    s = TL.Scene(fps=30)
    a, b, c = P.Square(), P.Circle(), P.Dot()
    s.timeline = TL.Sequential(P.FadeIn(a), TL.Parallel(P.FadeIn(b, run_time=2), TL.Sequential(TL.Wait(1),
                                                                                                P.FadeIn(c))),
                               P.FadeOut(a, run_time=1.5))
    return s


def _root_children():
    s = TL.Scene(fps=24)
    a, b = P.Square(), P.Circle()
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(a, run_time=0.5), P.FadeIn(b)), TL.Wait(1),
                               TL.Parallel(P.FadeOut(a), P.FadeOut(b, run_time=0.25)))
    return s




def _lagged_branches():
    """At 60 fps `LaggedStart(Wait(.5), Succession(Wait(.475)))` is 30 frames by its nominal
    length, but the compile rounds the Succession's offset from 1.5 frames to 2 and its 28.5
    frames to 29, so the group ends at 31; beside `Wait(.25)`, then a fade."""
    s = TL.Scene(fps=60)
    a = P.Square()
    s.timeline = TL.Sequential(TL.Parallel(TL.LaggedStart(TL.Wait(0.5), TL.Succession(TL.Wait(0.475))),
                                           TL.Wait(0.25)), P.FadeIn(a))
    return s


@pytest.mark.parametrize("make", [_chain, _timed_par, _root_children, _lagged_branches],
                         ids=["chain", "timed_par", "root_children", "lagged_branches"])
def test_the_windows_route_answers_only_the_frames_the_solve_gives(monkeypatch, needs_solver, make) -> None:
    """Binding: wherever the windows route answers `solved_frame` (the tree proves exactly
    one frame for the point), its answer is the solved frame. Every point of each scene is
    asked on both routes; the windows route answers at least one."""
    s = make()
    solved, want = _asked_while_compiling(monkeypatch, s)
    assert solved.__dict__.get("_solved") is not None  # read from the solver (at step 3, or when first asked)
    monkeypatch.setattr(solve, "tool", lambda: None)
    s2 = make()
    windows, got = _asked_while_compiling(monkeypatch, s2)
    assert windows.order_route == "windows"  # every point is asked, so a read of the solve found no solver
    answered = 0
    for k, (w, g) in enumerate(zip(want, got, strict=True)):
        if isinstance(g, solve.WindowsRouteUnanswered):
            continue
        answered += 1
        assert g == w, f"point {k}: windows {g}, solved {w}"
    assert answered > 0


def _asked_while_compiling(monkeypatch, scene) -> tuple:
    """`(compiler, answers)`: `solved_frame` of every item's start and end, in tree order, asked
    while compiling (before the table is rolled back); a `WindowsRouteUnanswered` kept as
    the answer where raised."""
    got: dict = {}
    real = C.Compiler.check_solve

    def check(self, wire):
        out = []
        for it in _walk(scene.timeline):
            for at in ("start", "end"):
                try:
                    out.append(self.solved_frame(it, at))
                except solve.WindowsRouteUnanswered as e:
                    out.append(e)
        got["c"], got["a"] = self, out
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    scene.to_wire()
    monkeypatch.setattr(C.Compiler, "check_solve", real)
    return got["c"], got["a"]


def _walk(root) -> list:
    out, stack = [], [root]
    while stack:
        it = stack.pop(0)
        out.append(it)
        stack[:0] = list(getattr(it, "items", ()))
    return out


def test_on_the_windows_route_the_held_group_answers_no_frame(monkeypatch, windows_route) -> None:
    """The prototype's held group: the tree proves no frame here (a pin follows the group),
    so the windows route raises at every point rather than answer a frame the solve would
    not give (the solve holds the inner Parallel to frame 120)."""
    s, items = _held_nested()
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "windows"
    for it in (*_walk(s.timeline), *items):
        for at in ("start", "end"):
            with pytest.raises(solve.WindowsRouteUnanswered, match="on the windows route the tree proves no single"):
                comp.solved_frame(it, at)


# -- suspension clusters: the union of the leaves' solved intervals ------------------------
def _suspension_example():
    """The page's example: `e`'s updaters suspended by two groups in branches the tree leaves
    unordered, from 0 to 2 s and from 0.5 s to 1.5 s (one run, 0 to 2 s)."""
    from palladion.timeline.composition import AnimationGroup

    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    long, short = AnimationGroup(TL.Wait(2), group=a), AnimationGroup(TL.Wait(1), group=a)
    par = TL.Parallel(long, TL.Sequential(TL.Wait(0.5), short))
    return s, a, b, par, long, short


def _recorded_gaps(monkeypatch) -> list:
    """Every span the freeze writes a hold over: `(prop, items, interval)`."""
    written: list = []
    real = C.Compiler._gaps

    def gaps(self, node, prop, holds):
        for items, during in real(self, node, prop, holds):
            written.append((prop, items, during))
            yield items, during

    monkeypatch.setattr(C.Compiler, "_gaps", gaps)
    return written


def test_the_freeze_holds_the_suspension_example_from_0_to_2_s(monkeypatch, needs_solver) -> None:
    """The freeze of `e`'s followed properties over the example's cluster: one hold each, over
    one span whose solved frames are 0 and 60 (0 to 2 s at 30 fps), where the tree, which does
    not prove the two starts equal, gives none."""
    s, a, b, par, long, short = _suspension_example()
    s.timeline = par
    written = _recorded_gaps(monkeypatch)
    _, comp = _compiled(monkeypatch, s)
    assert [(p, items) for p, items, _ in written] == [("trim_start", (long, short)), ("trim_end", (long, short))]
    for _, _, during in written:
        assert (comp.solved_frame(during, "start"), comp.solved_frame(during, "end")) == (0, 60)


def test_on_the_windows_route_the_suspension_example_has_no_span(monkeypatch, windows_route) -> None:
    """With no solver the cluster keeps today's answer: no span (the tree does not prove its
    starts equal), so the freeze holds nothing over it."""
    s, a, b, par, long, short = _suspension_example()
    s.timeline = par
    written = _recorded_gaps(monkeypatch)
    s.to_wire()
    assert written == []


def test_suspension_spans_give_the_suspension_example_one_span_from_0_to_2_s(monkeypatch, needs_solver) -> None:
    """At V5's seam: `suspension_spans` gives the example's cluster one span, its solved frames
    0 and 60, read through `solved_frame` on the span's interval."""
    from .test_emitter_surface import _Asks

    s, a, b, par, long, short = _suspension_example()
    probe = _Asks(b, "_check", lambda c: [(items, c.solved_frame(iv, "start"), c.solved_frame(iv, "end"))
                                          for items, iv in c.suspension_spans(a.node, "trim_end")])
    s.timeline = TL.Sequential(par, probe)
    s.to_wire()
    assert probe.got == [((long, short), 0, 60)]


def _grouped_suspension_example():
    """The example's two suspenders in an AnimationGroup's branches instead of a Parallel's:
    `AnimationGroup(Succession(long), Succession(Wait(.5), short))`."""
    from palladion.timeline.composition import AnimationGroup, Succession

    s, a, b, _, long, short = _suspension_example()
    return s, a, b, AnimationGroup(Succession(long), Succession(TL.Wait(0.5), short)), long, short


def test_the_freeze_holds_the_example_in_an_animation_groups_branches_from_0_to_2_s(monkeypatch,
                                                                                   needs_solver) -> None:
    """Suspenders in an AnimationGroup's branches are unordered by the tree as a Parallel's are:
    step 3 solves (`_needs_solve` sees the group's branches), the route is "solved", and the
    freeze holds each property over one span from 0 to 60."""
    s, a, b, group, long, short = _grouped_suspension_example()
    s.timeline = group
    written = _recorded_gaps(monkeypatch)
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "solved"
    assert [(p, items) for p, items, _ in written] == [("trim_start", (long, short)), ("trim_end", (long, short))]
    for _, _, during in written:
        assert (comp.solved_frame(during, "start"), comp.solved_frame(during, "end")) == (0, 60)


def test_a_build_of_the_example_in_an_animation_groups_branches_with_no_solver_is_refused(monkeypatch,
                                                                                          windows_route) -> None:
    """With no solver, a build of that scene is refused at step 3, as any build whose order
    needs the solve is."""
    s, a, b, group, long, short = _grouped_suspension_example()
    s.timeline = group
    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    with pytest.raises(solve.NoSolverAnswered):
        s.to_wire(for_build=True)


def test_a_lazy_read_of_the_solve_in_a_build_with_no_solver_is_refused(monkeypatch, windows_route) -> None:
    """The backstop: where step 3 asked no solve (`_needs_solve` patched to say none is needed)
    and a later read asks one, a build with no solver is refused all the same, and the
    route is recorded as "windows"."""
    s, a, b, group, long, short = _grouped_suspension_example()
    s.timeline = group
    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    monkeypatch.setattr(C, "_needs_solve", lambda root: False)
    seen = []
    real = C.Compiler._frames

    def frames(self, need=True):
        seen.append(self)
        return real(self, need)

    monkeypatch.setattr(C.Compiler, "_frames", frames)
    with pytest.raises(solve.NoSolverAnswered):
        s.to_wire(for_build=True)
    assert seen and seen[-1].order_route == "windows"


def test_two_disjoint_pinned_suspenders_in_reverse_authored_order_give_two_spans_in_time_order(
        monkeypatch, needs_solver) -> None:
    """Two suspenders of `e` in unordered branches, pinned at 2 s and at 0 s (authored in that
    order), lie apart in time: two spans, in solved order (0 to 30, then 60 to 90), each its
    leaf's own interval, and the freeze holds each property over each span alone, so between
    them (30 to 60) the property follows its expression, as each leaf's own suspension says."""
    from .test_emitter_surface import _Asks

    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    late, early = Fade(a), Fade(a)
    late.at(2.0)
    early.at(0.0)
    probe = _Asks(b, "_check", lambda c: [(items, c.solved_frame(iv, "start"), c.solved_frame(iv, "end"))
                                          for items, iv in c.suspension_spans(a.node, "trim_end")])
    s.timeline = TL.Sequential(TL.Parallel(late, early), probe)
    written = _recorded_gaps(monkeypatch)
    s.to_wire()
    assert probe.got == [((early,), 0, 30), ((late,), 60, 90)]
    held = [(p, items) for p, items, _ in written if items in ((early,), (late,))]
    assert len(held) == 4 and {(p, items) for p, items in held} == {
        ("trim_start", (early,)), ("trim_start", (late,)), ("trim_end", (early,)), ("trim_end", (late,))}


def test_spans_the_tree_orders_need_no_solver_in_a_build(monkeypatch, windows_route) -> None:
    """Two suspenders of `e` in a Sequential: the tree orders their spans, so a build with
    no solver orders them without asking for the solve (it is not refused)."""
    from .test_emitter_surface import _Asks

    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    first, second = Fade(a), Fade(a)
    probe = _Asks(b, "_check", lambda c: [items for items, _ in c.suspension_spans(a.node, "trim_end")])
    s.timeline = TL.Sequential(first, second, probe)
    s.to_wire(for_build=True)
    assert probe.got == [(first,), (second,)]


# -- no solver: the windows route, and a build that refuses it ------------------------------
def _ordering_scene():
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(a, run_time=1), P.FadeIn(b, run_time=2)), P.FadeOut(a))
    return s


def test_a_package_error_that_is_not_the_timings_stays_the_builds(needs_solver) -> None:
    """The end check solves the timing table alone (`Scene.timing_wire`), as step 3 does: a
    scene on the solved route whose whole wire the build refuses for a reason that is not
    its timing (two top nodes with one key) compiles, and its route is not "refused"; the
    whole wire's own solve is what refuses it."""
    s = TL.Scene(fps=30)
    a, b = P.Square(key="dup"), P.Circle(key="dup")
    s.timeline = TL.Sequential(TL.Parallel(P.FadeIn(a, run_time=1), P.FadeIn(b, run_time=2)), P.FadeOut(a))
    wire = s.to_wire()
    assert needs_solver[-1].order_route == "solved"
    with pytest.raises(solve.SolveRefused) as e:
        solve.solved_frames(wire)
    assert e.value.code == "DUPLICATE_NODE_KEY"


def test_a_final_timing_table_the_solve_refuses_is_refused_at_the_end_check(monkeypatch, needs_solver) -> None:
    """The mirror: a requirement written after step 3 that the solve cannot meet (a hook on
    the model's verdicts constrains the root to end before it starts) is refused by the end
    check, as the solve's own refusal, with the route "refused"."""
    real = LP.verdicts

    def conflicting(compiler, watch=None):
        out = real(compiler, watch)
        root = compiler.core.timeline
        compiler.core.constrain(root.end, root.start, lo=1, label="conflict", site=("conflict", 1))
        return out

    monkeypatch.setattr(LP, "verdicts", conflicting)
    with pytest.raises(solve.SolveRefused) as e:
        _ordering_scene().to_wire()
    assert e.value.code == "TIMING_CONFLICT"
    assert needs_solver[-1].order_route == "refused"


def test_no_solve_is_read_under_manims_frame_clock(monkeypatch, needs_solver) -> None:
    """Under `Scene(frame_clock="manim")` no solve is read (the solve page's B1): scenes
    that read one on the default clock (`Parallel`s of plays of several lengths) build
    without asking the solver, with the route "none", and nothing asks it later (`_frames`,
    `require_solve`)."""
    def scenes(clock):
        s1 = TL.Scene(fps=30, frame_clock=clock)
        a, b = P.Square(), P.Circle()
        s1.timeline = TL.Sequential(TL.Parallel(P.FadeIn(a, run_time=1), P.FadeIn(b, run_time=2)), P.FadeOut(a))
        s2 = TL.Scene(fps=30, frame_clock=clock)
        c, d, e = P.Square(), P.Circle(), P.Triangle()
        s2.add(c)
        s2.timeline = TL.Sequential(TL.Parallel(c.animate(run_time=0.5).shift(P.RIGHT), P.FadeIn(d, run_time=1),
                                                P.FadeIn(e, run_time=2)), P.FadeOut(d))
        return s1, s2

    for s in scenes("exact"):  # each reads a solve on the default clock
        s.to_wire()
        assert needs_solver[-1].order_route == "solved"
    asked: list = []
    real = C.Compiler._ask_solver

    def ask(self, wire):
        asked.append(self)
        return real(self, wire)

    monkeypatch.setattr(C.Compiler, "_ask_solver", ask)
    for s in scenes("manim"):
        s.to_wire()
        assert needs_solver[-1].order_route == "none" and needs_solver[-1].model_frames() is None
        with pytest.raises(RuntimeError, match="under Manim's frame clock"):
            needs_solver[-1]._frames()
        assert needs_solver[-1]._frames(need=False) is None
        with pytest.raises(NotImplementedError, match="require_solve under Manim's frame clock"):
            needs_solver[-1].require_solve()
    assert asked == []


def _other_schema(tmp_path) -> str:
    """A stand-in `pld-ir` of another schema: it refuses every wire as the tool refuses a
    package of another schema version (PACKAGE_INVALID)."""
    exe = tmp_path / "pld-ir"
    exe.write_text("#!/bin/sh\n"
                   "echo '{\"code\":\"PACKAGE_INVALID\",\"severity\":\"error\",\"message\":\"schema version 1, this "
                   "build reads 2\",\"fix\":\"\",\"node_id\":\"0000000000000000\"}' >&2\n"
                   "exit 1\n")
    exe.chmod(exe.stat().st_mode | stat.S_IXUSR)
    return str(exe)


def test_a_build_with_no_solver_is_refused_naming_what_was_looked_for(monkeypatch, windows_route) -> None:
    """`to_wire(for_build=True)` on a scene whose order needs the solve, with no solver: the
    refusal states what was looked for and what each answered."""
    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    with pytest.raises(solve.NoSolverAnswered) as e:
        _ordering_scene().to_wire(for_build=True)
    assert str(e.value) == ("No timing solver answered this build. Looked for: the daemon's `solve` job (no daemon "
                            "client); `pld-ir` named by PALLADION_PLD_IR (unset). A build needs one of them to answer.")


def test_a_build_with_no_solver_is_refused_before_the_owners_table_could_refuse_a_valid_scene(
        monkeypatch, windows_route) -> None:
    """test_owners' `shared(placed=True)`: on the windows route the owners' table cannot order
    its two branches (OrderRefused), though the solve does. A build with no solver is
    refused for the missing solver first, so it never tells the author to change the
    scene; a compile that is not a build keeps trunk's precedence (the OrderRefused)."""
    from .test_owners import shared

    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    with pytest.raises(solve.NoSolverAnswered):
        shared(placed=True)[0].to_wire(for_build=True)
    with pytest.raises(SL.OrderRefused):
        shared(placed=True)[0].to_wire()


def test_a_build_with_a_solver_of_another_schema_is_refused_naming_its_refusal(monkeypatch, tmp_path) -> None:
    """A `pld-ir` that refuses the wire (another schema) answered nothing: the build's
    refusal names it and its code, not "not found"."""
    exe = _other_schema(tmp_path)
    monkeypatch.setenv("PALLADION_PLD_IR", exe)
    with pytest.raises(solve.NoSolverAnswered) as e:
        _ordering_scene().to_wire(for_build=True)
    assert str(e.value) == ("No timing solver answered this build. Looked for: the daemon's `solve` job (no daemon "
                            f"client); `pld-ir` named by PALLADION_PLD_IR ({exe} refused the wire: PACKAGE_INVALID). A "
                            "build needs one of them to answer.")


def test_a_solver_of_another_schema_fails_a_compile_and_is_never_taken_for_none(monkeypatch, tmp_path) -> None:
    """B7: outside a build, a solver of another schema is the tool's refusal, raised (a test
    fails on it), never the windows route."""
    monkeypatch.setenv("PALLADION_PLD_IR", _other_schema(tmp_path))
    with pytest.raises(solve.SolveRefused, match="PACKAGE_INVALID: schema version 1, this build reads 2"):
        _ordering_scene().to_wire()


def test_a_build_with_nothing_to_order_needs_no_solver(monkeypatch, windows_route) -> None:
    """A scene with no `Parallel` to order asks no solve: route "none", built without one."""
    s = TL.Scene(fps=30)
    a = P.Square()
    s.timeline = TL.Sequential(P.FadeIn(a), P.FadeOut(a))
    _, comp = _compiled(monkeypatch, s, for_build=True)
    assert comp.order_route == "none"


def test_a_compile_with_no_solver_takes_the_windows_route(monkeypatch, windows_route) -> None:
    _, comp = _compiled(monkeypatch, _ordering_scene())
    assert comp.order_route == "windows" and comp.model_frames() is None


def test_a_runner_build_with_no_solver_is_refused(monkeypatch, windows_route, tmp_path) -> None:
    """The runner's build (`runner.run`) compiles a timeline scene with `for_build=True`: with
    no solver, a scene whose order needs the solve is refused there, before any build job."""
    from palladion import runner

    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    with pytest.raises(solve.NoSolverAnswered, match="No timing solver answered this build"):
        runner.run(_ordering_scene(), ["--out", str(tmp_path / "out")], script=tmp_path / "probe.py")


@pytest.mark.parametrize("route", ["windows", "none"])
def test_under_the_job_a_solver_test_whose_compile_took_the_windows_route_fails(monkeypatch, route) -> None:
    """`needs_solver` under PALLADION_REQUIRE_PLD_IR=1 (`conftest.solver_required`, driven by
    hand, so the test takes no `needs_solver` of its own, which would fail on the windows
    compile it makes): a compile whose route is "windows" fails the test; one whose route is
    "none" passes."""
    from . import conftest as CF

    if solve.tool() is None:
        pytest.skip("no pld-ir to solve with (build the release preset, or set PALLADION_PLD_IR)")
    body = CF.solver_required(monkeypatch, require=True)
    seen = next(body)
    a = P.Square()
    s = _ordering_scene() if route == "windows" else TL.Scene(fps=30)
    if route == "none":
        s.timeline = TL.Sequential(P.FadeIn(a), P.FadeOut(a))
    real = C.Compiler._read_solve
    monkeypatch.setattr(C.Compiler, "_read_solve", lambda self, wire: self.__dict__.update(_solver_missing=True))
    s.to_wire()
    monkeypatch.setattr(C.Compiler, "_read_solve", real)
    assert [c.order_route for c in seen] == [route]
    if route == "windows":
        with pytest.raises(pytest.fail.Exception, match="ordered by the windows route"):
            next(body, None)
    else:
        assert next(body, None) is None


# -- B5: a defaulted Write's count reads no order -------------------------------------------
def _b5_scene(into_e: bool):
    """`E(p, q)` listed; in two branches the tree leaves unordered, `FadeIn(m)`, `m(p, r)`
    (Manim's add breaks `E` apart) and `FadeIn(E)` (its add breaks `m` apart), each pinned;
    then `ReplacementTransform(p, t)` and a defaulted `Write(E)`. Their order decides where
    the replacement writes: `m` then `E` leaves `E` listed, so it writes into `E`
    (`into_e`); `E` then `m` leaves `p` in `m`, so it writes into `m`."""
    p, q, r, t = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    E, m = P.VGroup(p, q), P.VGroup(p, r)
    s = TL.Scene(fps=30)
    s.add(E)
    in_m, in_e = P.FadeIn(m), P.FadeIn(E)
    in_m.at(0.5 if into_e else 1.5)
    in_e.at(1.5 if into_e else 0.5)
    write = P.Write(E)
    s.timeline = TL.Sequential(TL.Parallel(in_m, in_e), P.ReplacementTransform(p, t), write)
    return s, E, write


def test_b5_where_the_solved_order_writes_into_the_written_owner_the_scene_is_refused(monkeypatch,
                                                                                      needs_solver) -> None:
    """Two parallel edits that decide where a later replacement writes, ahead of a defaulted
    `Write` of the owner: the solve orders them so the replacement writes into `E`, and the
    `Write(E)` is refused (AD14's refusal of an owner Manim wrote into), so the scene never
    builds with a count an order decided. (B5's structural rule, where a count reads the
    model, waits for the alignment port: on trunk no count reads the model.)"""
    s, E, write = _b5_scene(into_e=True)
    with pytest.raises(owners.OwnerRefused) as e:
        s.to_wire()
    assert needs_solver[-1].order_route == "solved"
    assert str(e.value).startswith(f"The Write at {write.site[0]}:{write.site[1]} names, as its subject, the VGroup ")


@pytest.mark.parametrize("into_e", [True, False])
def test_b5_a_defaulted_writes_count_is_the_authored_count_in_either_order(monkeypatch, needs_solver,
                                                                           into_e) -> None:
    """The defaulted `Write(E)`'s count, and so its length and lag ratio, is the authored
    count (`creation._drawn_count`, `p` and `q`: 1 s, 0.2) in both orders of the two edits:
    it reads no order the solve decides. Where the scene builds (the replacement writes into
    `m`), the solved length is that count's, 30 frames."""
    from palladion.animation.creation import _drawn_count

    s, E, write = _b5_scene(into_e)
    assert _drawn_count(E) == 2
    try:
        _, comp = _compiled(monkeypatch, s)
    except owners.OwnerRefused:
        assert into_e
    else:
        assert not into_e and comp.solved_frame(write, "end") - comp.solved_frame(write, "start") == 30
    assert (write.length, write.lag_ratio) == (("fixed", 1), 0.2)


def test_b5_on_the_windows_route_the_two_edits_are_refused_for_their_order(windows_route) -> None:
    """With no solver, today's refusal: the tree proves no order between the two edits."""
    s, E, write = _b5_scene(into_e=True)
    with pytest.raises(SL.OrderRefused):
        s.to_wire()


# -- require_solve: the solver's frames, never a windows answer (V5's bake) -----------------
def _sequential_probe(ask):
    """`Sequential(Wait(1), probe)`: nothing to order (route "none"); the probe runs `ask`
    from its `_check`."""
    from .test_emitter_surface import _Asks

    a, b = _two_followed()
    s = TL.Scene(fps=30)
    s.add(a, b)
    wait = TL.Wait(1)
    probe = _Asks(b, "_check", ask)
    s.timeline = TL.Sequential(wait, probe)
    return s, wait, probe


@pytest.mark.parametrize("build", [False, True], ids=["bare", "for_build"])
def test_require_solve_with_no_solver_raises_and_gives_no_windows_answer(monkeypatch, windows_route, build) -> None:
    """With no solver, `require_solve` raises: `SolverMissing` in a compile, `NoSolverAnswered`
    in a build; it never answers from the windows route."""
    monkeypatch.delenv("PALLADION_PLD_IR", raising=False)
    s, wait, probe = _sequential_probe(lambda c: (c.require_solve(), c.solved_frame(wait, "end")))
    with pytest.raises(solve.SolverMissing) as e:
        s.to_wire(for_build=build)
    assert type(e.value) is (solve.NoSolverAnswered if build else solve.SolverMissing)
    assert probe.got is None


def test_require_solve_on_a_scene_with_nothing_to_order_answers_the_solvers_frame(monkeypatch, needs_solver) -> None:
    """On a scene whose route is "none" (no solve read at step 3), `require_solve` reads one,
    `solved_frame` then answers the solver's frame, and asked twice it is the same solve."""
    s, wait, probe = _sequential_probe(lambda c: (c.require_solve(), c.require_solve(), c.order_route,
                                                  c.solved_frame(wait, "end"), c.solved_frame(probe, "start")))
    _, comp = _compiled(monkeypatch, s)
    first, again, route, end, start = probe.got
    assert first is again and route == "none" and (end, start) == (30, 30)


def test_require_solve_writes_nothing(monkeypatch, needs_solver) -> None:
    """A compile that asks `require_solve` writes the wire a compile that does not ask it
    writes (every recorded case keeps its bytes: test_base_outcomes)."""
    s, _, probe = _sequential_probe(lambda c: c.require_solve())
    asked = s.to_wire()
    probe.ask = lambda c: None
    assert s.to_wire() == asked


# -- the solver's refusals: one that cannot read the wire, and every other ------------------
def test_a_timing_table_the_solver_refuses_is_the_scenes_refusal_in_a_build(monkeypatch, needs_solver) -> None:
    """`Parallel(Wait(400000), Wait(1))` reaches beyond 2^48 Flicks: the solver's own
    PACKAGE_INVALID ("timing: ...") refuses the table it read, so a build raises it as
    `SolveRefused` and the route is "refused"; only a wire the solver cannot read at all
    is "no timing solver answered"."""
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.Parallel(TL.Wait(400000), TL.Wait(1)), P.FadeIn(P.Square()))
    with pytest.raises(solve.SolveRefused) as e:
        s.to_wire(for_build=True)
    assert e.value.code == "PACKAGE_INVALID" and e.value.message.startswith("timing: "), str(e.value)
    assert needs_solver[-1].order_route == "refused"


def test_a_wire_of_another_schema_version_the_real_solver_cannot_read_is_no_answer_in_a_build(monkeypatch) -> None:
    """The real `pld-ir`, handed the scene's timing wire with its schema version changed,
    refuses it in the container's version check; a build reads that as no solver
    answering (`solve.unreadable`), naming the tool and its code. (No `needs_solver`: the
    compile it refuses is one no solver answered, which that fixture fails under the job.)"""
    import struct

    if solve.tool() is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir to solve with")
        pytest.skip("no pld-ir to solve with (build the release preset, or set PALLADION_PLD_IR)")

    from palladion.ir import container, schema_fb as fb

    def skewed(wire: bytes) -> bytes:  # the ScenePackage's schema_version, as base_outcomes.versionless finds it
        ir_offset = struct.unpack_from("<4sIIIQQQQ", wire, 0)[4]
        pkg = fb.ScenePackage.GetRootAs(container.read(wire).ir, 0)
        at = ir_offset + pkg._tab.Pos + pkg._tab.Offset(4)
        assert struct.unpack_from("<I", wire, at)[0] == pkg.SchemaVersion()
        return wire[:at] + struct.pack("<I", pkg.SchemaVersion() + 1000) + wire[at + 4:]

    real = solve.solved_frames
    monkeypatch.setattr(solve, "solved_frames", lambda wire: real(skewed(wire)))
    with pytest.raises(solve.NoSolverAnswered) as e:
        _ordering_scene().to_wire(for_build=True)
    assert f"`pld-ir` named by PALLADION_PLD_IR ({solve.tool()} refused the wire: PACKAGE_INVALID)" in str(e.value)
    with pytest.raises(solve.SolveRefused) as e:  # outside a build, the tool's refusal, as worded by the C++
        _ordering_scene().to_wire()
    assert solve.unreadable(e.value) and re.match(r"schema version \d+, this build reads \d+$", e.value.message)


# -- a Parallel whose branches all start after it: no event is its source --------------------
def test_branches_pinned_after_their_parallels_start_decide_in_authored_order(monkeypatch, needs_solver) -> None:
    """`Parallel(Add(a).at(1), FadeIn(b).at(1))`: the Parallel starts at frame 0 and both plays
    begin at 30, so neither begin is the group's source (a source is an event at the
    group's own solved start); on one frame, the solved frames order them as authored: the
    Add's begin, its end, then the fade's begin. The scene builds."""
    from palladion.animation.add import Add

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    add, fade = Add(a).at(1.0), P.FadeIn(b).at(1.0)
    s.timeline = TL.Parallel(add, fade)
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "solved"
    frames = comp.model_frames()
    order = SL._Order(SL.from_timeline(s.timeline, s.core.frame, solved=frames), 30.0, frames)
    ea, ef = _events(order, add), _events(order, fade)
    assert _before(order, ea["begin"], ea["end"]) and _before(order, ea["end"], ef["begin"])


def test_a_succession_finishing_on_the_frame_of_anothers_set_up_keeps_the_solved_order(monkeypatch,
                                                                                       needs_solver) -> None:
    """At 30 fps, `AnimationGroup(Succession(Wait(1)), Succession(Wait(1), FadeIn(a)))` beside
    `FadeIn(b).at(3)`: the first Succession finishes at frame 30, where the second sets up
    its FadeIn. The finish takes its last member's solved end (30), so the play's events
    keep their solved frames and the Parallel is ordered by the solve, not the tree."""
    from palladion.timeline.composition import AnimationGroup, Succession

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    group = AnimationGroup(Succession(TL.Wait(1)), Succession(TL.Wait(1), P.FadeIn(a)))
    late = P.FadeIn(b).at(3.0)
    par = TL.Parallel(group, late)
    s.timeline = par
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "solved"
    frames = comp.model_frames()
    order = SL._Order(SL.from_timeline(s.timeline, s.core.frame, solved=frames), 30.0, frames)
    assert order.solved_pars, "the Parallel fell back to the tree's order"
    eg, el = _events(order, group), _events(order, late)
    assert _before(order, eg["end"], el["begin"])


# -- a play the solve places out of its own order: presence stops by name -------------------
def _off_grid():
    """At 30 fps, two Successions of .52 s and .51 s and a 2 s Wait in one AnimationGroup,
    beside a 1 s ReplacementTransform of `a` (on scene): Manim's loop finishes both
    Successions on tick 16 in member order, but `Succession.clock` rounds them to 16 and
    15, so the solve places the play's events out of its own order."""
    from palladion.timeline.composition import AnimationGroup, Succession

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a)
    group = AnimationGroup(Succession(TL.Wait(.52)), Succession(TL.Wait(.51)), TL.Wait(2))
    s.timeline = TL.Parallel(group, P.ReplacementTransform(a, b, run_time=1))
    return s, group


def _outcome(make, arm=None):
    try:
        return ("built", make()._to_wire(arm))
    except Exception as e:  # noqa: BLE001 - a refusal is an outcome
        return (type(e).__name__, str(e))


def test_a_play_the_solve_places_out_of_its_own_order_stops_presence_by_name_and_builds_as_bare(
        monkeypatch, needs_solver) -> None:
    """Binding (C3's ruling): presence stops by the play's name, with the solved frames as
    the fact, the owners' table orders that Parallel by the tree's windows, and the whole
    outcome on the solved route is the windows route's (the same bytes, or the same
    refusal); the route still reads "solved"."""
    stops = []
    real = LP.verdicts

    def verdicts(compiler, watch=None):
        out = real(compiler, watch)
        stops.append(out.stop)
        return out

    monkeypatch.setattr(LP, "verdicts", verdicts)
    s, group = _off_grid()
    _, comp = _compiled(monkeypatch, s)
    assert comp.order_route == "solved"
    [taken] = comp.owners.scene_list.contradicted
    assert taken.play.item is group
    assert stops and stops[0] == f"the model stops: {taken.text}"
    assert stops[0].startswith(f"the model stops: the build's solve places the events of the play of AnimationGroup "
                               f"at {group.site[0]}:{group.site[1]} out of the play's own order (in that order, on "
                               "frames: begin 0, ")
    solved = _outcome(lambda: _off_grid()[0])
    assert solved[0] == "built", solved
    # the stop draws the scene by the tree's presence, so the solved outcome is the tree's
    # (`listpresence.TREE`) windows-route outcome, byte for byte; on the windows route the model
    # decides the scene (it sees no contradiction there) and draws it (C3 AD17 stage C)
    assert solved == _outcome(lambda: _off_grid()[0], LP.TREE)
    monkeypatch.setattr(solve, "tool", lambda: None)
    assert _outcome(lambda: _off_grid()[0], LP.TREE) == solved


def test_a_scene_the_solve_places_in_order_never_takes_the_trees_order(monkeypatch, needs_solver) -> None:
    """The reverse control: on the solved route, a scene with no play out of its own order
    has no Parallel ordered by the tree's windows (the owners' table and presence alike;
    presence's assertion that they agree runs on every compile)."""
    from palladion.timeline.composition import AnimationGroup, Succession

    def on_grid():  # the off-grid shape with Successions of whole frames (.5 s and .4 s)
        s = TL.Scene(fps=30)
        a, b = P.Square(), P.Circle()
        s.add(a)
        s.timeline = TL.Parallel(AnimationGroup(Succession(TL.Wait(.5)), Succession(TL.Wait(.4)), TL.Wait(2)),
                                 P.ReplacementTransform(a, b, run_time=1))
        return s

    stops = []
    real = LP.verdicts
    monkeypatch.setattr(LP, "verdicts", lambda c, watch=None: stops.append(real(c, watch).stop) or real(c, watch))
    for s in (on_grid(), _anchored_twin(True)[0]):  # each has a replacement, so the owners' table plays it
        _, comp = _compiled(monkeypatch, s)
        assert comp.order_route == "solved" and comp.owners.scene_list is not None
        assert comp.owners.scene_list.contradicted == []
    assert stops and not any(x and "out of the play's own order" in x for x in stops)


# -- the end check classifies the solver's answer as the first read does ---------------------
@pytest.mark.parametrize("build", [False, True], ids=["bare", "for_build"])
def test_a_version_refusal_at_the_end_check_is_classified_as_at_the_first_read(monkeypatch, build) -> None:
    """The solver answers the first read (step 3) and then refuses with the container's
    version text: the end check classifies it as the first read would, NoSolverAnswered in
    a build ("<path> refused the wire"), else the tool's SolveRefused with route "refused"."""
    if solve.tool() is None:
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir to solve with")
        pytest.skip("no pld-ir to solve with (build the release preset, or set PALLADION_PLD_IR)")
    real, calls = solve.solved_frames, []

    def once(wire):
        calls.append(wire)
        if len(calls) == 1:
            return real(wire)
        raise solve.SolveRefused("PACKAGE_INVALID", "schema version 1, this build reads 2")

    monkeypatch.setattr(solve, "solved_frames", once)
    seen = []
    real_check = C.Compiler.check_solve
    monkeypatch.setattr(C.Compiler, "check_solve", lambda self, wire: (seen.append(self), real_check(self, wire)))
    if build:
        with pytest.raises(solve.NoSolverAnswered) as e:
            _ordering_scene().to_wire(for_build=True)
        assert f"({solve.tool()} refused the wire: PACKAGE_INVALID)" in str(e.value)
    else:
        with pytest.raises(solve.SolveRefused) as e:
            _ordering_scene().to_wire()
        assert solve.unreadable(e.value) and seen[-1].order_route == "refused"
    assert len(calls) == 2 and seen and seen[-1].__dict__.get("_solved") is not None  # the first read kept
