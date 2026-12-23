"""`Compiler.on_lists` (C3 AD17's model; owner V3; read by V5's updater emitter): where
Manim's scene list holds a handle, read off the scene-list model's run, answered from
`Animation._plan` on, and checked against `presence`'s own run of the model."""

from __future__ import annotations

import re

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject
from palladion.timeline import listpresence as LP

from . import listdiff as LD

Edge, Span, OnLists = LP.Edge, LP.Span, LP.OnLists


def _lists(monkeypatch, scene, *handles):
    """`on_lists` of each handle, asked from the emitter's planning hook."""
    got: dict = {}

    def plan(compiler, _reached) -> None:
        for h in handles:
            got[id(h)] = compiler.on_lists(h)

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    scene.to_wire()
    return [got[id(h)] for h in handles]


def test_a_handle_listed_before_the_timeline_or_in_a_listed_family_is_on_from_the_roots_begin(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    a, p, q = P.Square(), P.Circle(), P.Dot()
    g = P.VGroup(p, q)
    s.add(a, g)
    wait = TL.Wait(1)
    s.timeline = TL.Sequential(wait, P.FadeIn(P.Star()))
    for got in _lists(monkeypatch, s, a, g, q):
        assert got == OnLists((Span(Edge(wait, s.timeline, "begin"), None),), None)


def test_an_introducer_comes_on_at_its_begin_and_a_succession_member_at_its_set_up(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    b, x, y = P.Square(), P.Dot(), P.Triangle()
    fade, fx, fy = P.FadeIn(b), P.FadeIn(x, run_time=1), P.FadeIn(y, run_time=1)
    succession = P.Succession(fx, fy)
    s.timeline = TL.Sequential(TL.Wait(1), fade, succession)
    on_b, on_x, on_y = (got.spans[0].on for got in _lists(monkeypatch, s, b, x, y))
    assert on_b == Edge(fade, fade, "begin")
    assert on_x == Edge(succession, succession, "begin")  # the Succession's begin sets up its first member
    assert on_y == Edge(succession, fy, "setup")  # the second, at its set-up mid-play


def test_a_remover_takes_a_handle_off_at_its_end_and_a_second_span_is_reported(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a, b)
    wait, out, back, gone = TL.Wait(1), P.FadeOut(a), P.FadeIn(a), P.FadeOut(b)
    s.timeline = TL.Sequential(wait, out, back, gone)
    on_a, on_b = _lists(monkeypatch, s, a, b)
    root = s.timeline
    assert on_a == OnLists((Span(Edge(wait, root, "begin"), Edge(out, out, "end")),
                            Span(Edge(back, back, "begin"), None)), None)
    assert on_b == OnLists((Span(Edge(wait, root, "begin"), Edge(gone, gone, "end")),), None)


def test_a_groups_remover_member_goes_off_at_the_groups_end_as_manim_cleans_members_up(monkeypatch) -> None:
    """Manim's `Succession.next_animation` only finishes a member; `clean_up_from_scene`
    runs for every member at the group's end (`AnimationGroup.clean_up_from_scene`)."""
    s = TL.Scene(fps=30)
    a, b, c, d = P.Square(), P.Circle(), P.Dot(), P.Triangle()
    s.add(a, c)
    succession = P.Succession(P.FadeOut(a, run_time=1), P.FadeIn(b, run_time=1))
    lagged = P.LaggedStart(P.FadeOut(c), P.FadeIn(d), lag_ratio=0.5)
    s.timeline = TL.Sequential(succession, lagged)
    on_a, on_c = _lists(monkeypatch, s, a, c)
    assert on_a.spans[0].off == Edge(succession, succession, "end")
    assert on_c.spans[0].off == Edge(lagged, lagged, "end")


def test_a_replacement_takes_its_source_off_and_a_member_it_replaces_in_a_listed_owner(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    a, t, p, q, u = P.Square(), P.Triangle(), P.Dot(), P.Circle(), P.Star()
    g = P.VGroup(p, q)
    s.add(a, g)
    rt, inner = P.ReplacementTransform(a, t), P.ReplacementTransform(p, u)
    s.timeline = TL.Sequential(rt, inner)
    on_a, on_t, on_p, on_u = _lists(monkeypatch, s, a, t, p, u)
    assert on_a.spans[0].off == Edge(rt, rt, "end") and on_t.spans[0].on == Edge(rt, rt, "end")
    assert on_p.spans[0].off == Edge(inner, inner, "end")  # Manim's replace puts u in p's place in g
    assert on_u.spans[0].on == Edge(inner, inner, "end")


def test_never_on_is_no_span_and_no_stop(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    s.timeline = TL.Sequential(TL.Wait(1))
    assert _lists(monkeypatch, s, P.Dot()) == [OnLists((), None)]


def test_where_the_model_stops_a_span_open_there_ends_stopped_and_one_not_begun_is_none(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a)
    wait = TL.Wait(1)
    s.timeline = TL.Sequential(wait, P.SpinInFromNothing(b))  # no recorded case plays it: a stop
    on_a, on_b = _lists(monkeypatch, s, a, b)
    assert on_a.spans == (Span(Edge(wait, s.timeline, "begin"), LP.STOPPED),)
    assert on_b.spans == () and isinstance(on_b.stop, LP.ModelStops)
    assert str(on_b.stop).startswith("SpinInFromNothing is not a class the model plays")
    assert on_b.stop.fact.startswith("SpinInFromNothing is not a class the model plays") and re.search(r", at .+:\d+$",
                                                                                          on_b.stop.fact)


def test_on_lists_before_the_intervals_are_made_is_an_internal_error() -> None:
    from palladion.timeline.compile import Compiler

    with pytest.raises(RuntimeError, match="on_lists is asked before the timeline's intervals are made"):
        Compiler.on_lists(type("C", (), {})(), P.Square())


def test_an_edges_child_is_the_root_child_with_nested_sequentials_flattened(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    b = P.Circle()
    wait, fade = TL.Wait(1), P.FadeIn(b)
    s.timeline = TL.Sequential(TL.Sequential(wait, TL.Sequential(fade)))
    (got,) = _lists(monkeypatch, s, b)
    assert got == OnLists((Span(Edge(fade, fade, "begin"), None),), None)


def test_an_answer_presences_run_does_not_give_is_an_internal_error(monkeypatch) -> None:
    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a)
    s.timeline = TL.Sequential(TL.Wait(1), P.FadeIn(b))
    real, runs = LP.entries, []

    def entries(compiler):
        v, spans = real(compiler)
        runs.append(1)
        return (v, {}) if len(runs) == 2 else (v, spans)  # presence's run loses b

    monkeypatch.setattr(LP, "entries", entries)
    with pytest.raises(RuntimeError, match=r"internal: on_lists\(.*\) answered OnLists\(spans=\(Span\(.* while "
                                           r"planning and OnLists\(spans=\(\), stop=None\) at presence"):
        _lists(monkeypatch, s, b)


def _second_run(monkeypatch, change):
    """`listpresence.entries` whose second run (presence's) is `change(verdicts, spans)`."""
    real, runs = LP.entries, []

    def entries(compiler):
        v, spans = real(compiler)
        runs.append(1)
        return change(v, spans) if len(runs) == 2 else (v, spans)

    monkeypatch.setattr(LP, "entries", entries)


@pytest.mark.parametrize("how", ["item", "at", "stopped", "stop_text"])
def test_the_guard_compares_each_edge_and_the_stop_not_only_the_count(monkeypatch, how) -> None:
    import dataclasses

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a)
    out = P.FadeOut(a)
    s.timeline = TL.Sequential(TL.Wait(1), out, P.SpinInFromNothing(b)) if how == "stop_text" else \
        TL.Sequential(TL.Wait(1), out)

    def change(v, spans):
        moved = {k: [list(x) for x in v_] for k, v_ in spans.items()}
        (on, off), = moved[id(a)]
        if how == "item":  # the same count, the exit at another item
            moved[id(a)] = [[on, (s.timeline, off[1])]]
        elif how == "at":  # the same item, another edge
            moved[id(a)] = [[on, (off[0], "begin")]]
        elif how == "stopped":  # presence's run stops before the exit planning saw
            moved[id(a)] = [[on, None]]
            return dataclasses.replace(v, stop="a stop", fact="a stop"), moved
        else:  # both stop, at another stop
            return dataclasses.replace(v, stop="another stop", fact="another stop"), spans
        return v, moved

    _second_run(monkeypatch, change)
    with pytest.raises(RuntimeError, match=r"internal: on_lists\(.*\) answered .* while planning and .* at presence"):
        _lists(monkeypatch, s, a)


def test_a_wrappers_root_child_has_one_identity_in_every_edge(monkeypatch) -> None:
    from palladion.animation.speedmodifier import ChangeSpeed

    s = TL.Scene(fps=30)
    a, b = P.Square(), P.Circle()
    s.add(a)
    s.timeline = TL.Sequential(ChangeSpeed(P.FadeIn(b), {0: 1}), P.FadeOut(a))
    on_a, on_b = _lists(monkeypatch, s, a, b)
    assert on_a.stop is None and on_a.spans[0].on.child is on_b.spans[0].on.child


def test_a_stops_fact_is_a_clause_another_message_can_quote() -> None:
    """Every stop the model gives over the recorded cases: no final period, no second
    sentence, so it reads inside parentheses."""
    from .test_listpresence import _verdicts_of

    facts = set()
    for case in LD.cases().values():
        try:
            v = _verdicts_of(LD.scene_of(case))
        except (Exception, pytest.fail.Exception):  # noqa: BLE001 (refused by the SDK: no verdicts)
            continue
        if v.stop is not None:
            facts.add(v.fact)
    assert facts and None not in facts
    for fact in facts:
        assert not fact.endswith(".") and ". " not in fact, fact


def test_on_lists_agrees_with_presences_run_over_the_recorded_cases(monkeypatch) -> None:
    """The guard's evidence: every reachable handle of every recorded case the SDK builds,
    asked while planning, is answered as `presence`'s run of the model answers it (an
    internal error otherwise)."""
    asked = cases = spans = stopped = 0

    def plan(compiler, reached) -> None:
        nonlocal asked, spans, stopped
        for h in reached:
            got = compiler.on_lists(h)
            asked += 1
            spans += len(got.spans)
            stopped += got.stop is not None

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    for case in LD.cases().values():
        try:
            LD.scene_of(case).to_wire()
        except RuntimeError as e:
            if "internal: on_lists" in str(e):
                raise
            continue
        except Exception:  # noqa: BLE001 (the SDK refuses the case: nothing compiled)
            continue
        cases += 1
    print(f"on_lists: {cases} cases compiled, {asked} handles asked, {spans} spans, {stopped} answers with a stop")
    assert cases > 300 and asked > cases


def test_on_lists_agrees_with_presences_run_over_the_supported_examples(monkeypatch) -> None:
    """The same over examples/SUPPORTED, compiled as test_supported_bytes compiles them."""
    import sys

    from palladion.mobject import using_measure_provider
    from palladion.narration.narration import UnboundSpeech
    from palladion.tex.structure import TypesetToolProvider, typeset_tool

    from .test_supported_bytes import NAMES, ROOT, _scene

    exe = typeset_tool()
    if exe is None:
        pytest.skip("no pld-measure (build the release preset, or set PALLADION_TYPESET_TOOL)")
    asked = []

    def plan(compiler, reached) -> None:
        for h in reached:
            compiler.on_lists(h)
            asked.append(h)

    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(plan))
    monkeypatch.chdir(ROOT)
    compiled = 0
    with using_measure_provider(TypesetToolProvider(exe)):
        for name in NAMES:
            monkeypatch.setattr(sys, "argv", [str(ROOT / "examples" / name / "scene.py")])
            try:
                _scene(f"examples/{name}/scene.py").to_wire()
            except UnboundSpeech:
                continue
            compiled += 1
    print(f"on_lists: {compiled} supported examples compiled, {len(asked)} handles asked")
    assert compiled and asked


@pytest.mark.parametrize("route", ["solved", "windows"])
def test_a_remover_shorter_than_a_frame_is_one_stop_while_planning_and_at_presence(route, request) -> None:
    """Such a remover is classified once, before anything is planned, so an answer given while
    planning and presence's run of the model see the one stop, whether or not a solver places the
    Parallel of unequal ends beside it."""
    request.getfixturevalue("needs_solver" if route == "solved" else "windows_route")
    seen: list = []

    class Asks(TL.Animation):
        def _plan(self, compiler) -> None:
            super()._plan(compiler)
            seen.append(compiler.on_lists(self.mobject).stop)

    s = TL.Scene(fps=10)
    x, y = P.Square(), P.Circle()
    s.add(x, y)
    s.timeline = TL.Sequential(Asks(y), P.FadeOut(x, run_time=.04), TL.Parallel(TL.Wait(.5), TL.Wait(1)))
    s.to_wire()
    assert len(seen) == 1 and "authored duration is under one frame" in str(seen[0])


def test_the_replay_does_not_run_where_nothing_asks(monkeypatch) -> None:
    runs: list = []
    monkeypatch.setattr(LP, "entries", lambda compiler: runs.append(compiler))
    s = TL.Scene(fps=10)
    x, y = P.Square(), P.Circle()
    s.add(x)
    s.timeline = TL.Sequential(P.FadeIn(y), P.ReplacementTransform(x, P.Star()), P.FadeOut(y))
    s.to_wire()
    assert runs == []
