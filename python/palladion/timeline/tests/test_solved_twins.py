"""Solved twins (C3 V3, the solve page): each test of test_owners and test_listpresence whose
verdict the build's solve changes keeps its assertion, pinned to the windows route
(`windows_route`: the route a compile with no solver takes, as before the solve was asked);
its twin here states the solved route's verdict for the same scene (`solved_scenes`). Where
the solve orders the scene, it decides, or the scene reaches its next refusal, which the twin
names as it is given. A twin that decides is checked against the pinned Manim's record where
one exists for the order the solve gives."""

from __future__ import annotations

import os
import runpy
import subprocess

import pytest

from palladion.timeline import compile as C
from palladion.timeline import owners as O
from palladion.timeline import scenelist as SL
from palladion.timeline import solve

from . import arms as A
from . import listdiff as LD
from . import test_owners as TO
from .solved_scenes import SCENES
from .test_listpresence import PROVISIONAL, _shape_a, _stop_of, _verdicts


def _solved(monkeypatch, name, *replaced):
    """`(compiler, handles)` of the scene `name` compiled on the solved route (it builds; or,
    given the words of shape A's refusal, REPLACED_SOURCE_REUSED, it meets that after the
    owners' table, read as the table's refusal is asked)."""
    s, h = SCENES[name]()
    got: dict = {}
    real, real_refuse = C.Compiler.check_solve, O.refuse

    def check(self, wire):
        got["c"] = self
        return real(self, wire)

    def refuse(compiler):
        got["c"] = compiler
        return real_refuse(compiler)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    if replaced:
        monkeypatch.setattr(O, "refuse", refuse)
        _shape_a(s, *replaced)
        monkeypatch.setattr(O, "refuse", real_refuse)
    else:
        s.to_wire()
    monkeypatch.setattr(C.Compiler, "check_solve", real)
    assert got["c"].order_route == "solved"
    return got["c"], h


def _refusal(name, kind=Exception) -> Exception:
    s, h = SCENES[name]()
    with pytest.raises(kind) as e:
        s.to_wire()
    return e.value, h


def _at(item) -> str:
    return f"{item.site[0]}:{item.site[1]}"


# -- the shared case (`owners_manim.json`'s `shared`): where the replacement writes -----------
SHARED = TO.MANIM["shared"]


@pytest.mark.parametrize("name, fade_in_first", [
    ("shared_placed", True),  # both branches after an elastic hold of none: the fade in begins at 0, the fade out ends at 30
    ("pinned_branches", True),  # both pinned at 2 s: the same frames from 60
    ("crossed_anchor", True),  # the fade out anchored to the fade in's start
    ("a5_pinned_leaves", True),  # both leaves pinned at 2 s: the fade in begins at 60, the fade out ends at 90
    ("a4_succession_in_a_parallel", True),  # the rate function sets the fade in up near 1.4 s, the fade out ends at 2 s
    ("order_by_times", False),  # the fade out from 0 s to 1 s, the fade in at 2 s
    ("reads_order_fixed_by_lengths", False),  # the fade out to 1 s, the fade in from 3 s
    ("a3_anchor_from_outside", False),  # the fade out to 2 s, the fade in from 3 s
])
def test_the_solve_orders_the_shared_pair_and_the_replacement_writes_where_manim_writes(monkeypatch, needs_solver,
                                                                                      name, fade_in_first) -> None:
    """The twins of the order refusals over the shared case (`m` and `E` share `b`; a fade
    out of `c` and a fade in of `m` in two branches, then `ReplacementTransform(s, t)`):
    test_edits_the_solve_orders_are_refused_…, test_c13_…, test_p2_9_…, test_a5_…,
    test_a4_…, test_every_refusal_…[order], test_the_reads_cases_… (its first scene) and
    test_a3_…. The solve orders the pair, and the scene builds with the replacement
    written where the pinned Manim writes in that order: into `E` where the fade in's add
    comes first (`written_yx`: `E` is `[t, b]`), at the top level otherwise (`written_xy`:
    `E` stays `[s, b]`)."""
    comp, h = _solved(monkeypatch, name)
    [w] = comp.owners.scene_list.writes
    want = SHARED["written_yx" if fade_in_first else "written_xy"]
    assert (w.owner is h["E"]) == (want["E"] == ["t", "b"])
    assert (w.owner is None) == (want["E"] == ["s", "b"])


def test_the_solve_places_the_three_branches_and_the_scene_builds(monkeypatch, needs_solver) -> None:
    """test_branches_the_solve_places_…'s placed scene: every branch after an elastic hold
    of none, the three edits at frame 0 in authored order (`Add(h)`, the indication's
    begin, `Add(j)`) and the indication's removal of `j` at 30. The replacement then writes
    into `h`, which `FadeOut(j)` does not name: the owners' table refuses nothing. (The
    pinned Manim's record is of the ordered scene, another order.) Shape A refuses it next
    (REPLACED_SOURCE_REUSED): the model stops at a branch's elastic hold, so whether `p` is
    still in Manim's scene after its replacement is not known."""
    comp, h = _solved(monkeypatch, "three_branches_placed", "cannot follow which objects Manim's scene holds past "
                      "the Hold at ")
    [w] = comp.owners.scene_list.writes
    assert w.owner is h["h"]


def test_the_solve_orders_the_three_branches_with_adds_and_the_fade_is_refused_as_ordered(needs_solver) -> None:
    """test_branches_the_solve_places_…'s scene with `Add`s timed by waits: the solve orders it
    as its waits do (1, 3, 5 s), so the fade of `j` meets the refusal the Sequential gets
    (`ordered`: Manim's `j` lost `t`), the order refusal's next one."""
    e, h = _refusal("three_branches_timed_add", O.OwnerRefused)
    assert e.kind == "ordered" and e.owner is h["j"]
    assert str(e).startswith("The FadeOut at ") and "names, as its subject, the VGroup made at " in str(e)


def test_the_solve_places_the_use_beside_both_replacements_and_the_scene_builds(monkeypatch, needs_solver) -> None:
    """test_an_unordered_use_is_ordered_then_remedied_…'s refused scene: the replacement and
    the indication of `g` each after an elastic hold of none, both from frame 0; the
    indication reads `g` at its start, before the replacement's clean-up writes into it, so
    the owners' table refuses nothing and the replacements write into `g`. (Manim's record
    is of the ordered scene.) Shape A refuses it next (REPLACED_SOURCE_REUSED): the model
    stops in a branch, so whether `p` is still in Manim's scene after its replacement is
    not known."""
    comp, h = _solved(monkeypatch, "unordered_use_ordered_then_remedied", "cannot follow which objects Manim's scene "
                      "holds past the Sequential at ")
    assert [w.owner for w in comp.owners.scene_list.writes] == [h["g"], h["g"]]


def test_the_solve_puts_the_anchored_use_at_the_replacements_start_and_the_scene_builds(monkeypatch,
                                                                                       needs_solver) -> None:
    """test_an_unordered_use_states_…: the `.animate` anchored to the replacement's start
    begins on its frame and reads `g` before the replacement's clean-up: it builds."""
    comp, h = _solved(monkeypatch, "unordered_use_ends_before")
    [w] = comp.owners.scene_list.writes
    assert w.owner is h["grp"]


@pytest.mark.parametrize("name, kind, starts", [
    ("a2_pair_the_replay_raises_in", "in_play", "The Indicate at {ind} names, as its subject, the VGroup made at "),
    ("use_pinned_to_the_replacements_start", "in_play", "The FadeOut at {out} names, as its subject, the VGroup made "),
    ("unordered_after_a_write", "ordered", "The .animate at {use} names, as its argument, the VGroup made at "),
    ("p1_1_replay_that_stops", "ordered", "The FadeOut at {E_fade} names, as its subject, the VGroup made at "),
])
def test_the_solve_orders_the_use_and_the_owners_refusal_follows(needs_solver, name, kind, starts) -> None:
    """The twins of test_a2_…, test_an_order_refusal_of_a_use_pinned_…, test_every_refusal_…
    [unordered] and test_p1_1_a_replay_that_stops_…: the solve orders the pair, and the use
    meets the owners' refusal that order gives (its next refusal). test_p1_1's matches the
    pinned Manim (`p1_1_yx`: the fade in of `m` first, `E` is `[t, v]`, written into)."""
    e, h = _refusal(name, O.OwnerRefused)
    assert e.kind == kind
    fill = {k: _at(v) for k, v in h.items() if hasattr(v, "site") and hasattr(v, "length")}
    if name == "p1_1_replay_that_stops":
        fill["E_fade"] = str(e).split("The FadeOut at ", 1)[1].split(" ", 1)[0]
        assert TO.R3["p1_1_yx"] == ["t", "v"] and e.owner is h["E"]
    assert str(e).startswith(starts.format(**fill))


def test_the_solve_orders_the_raise_pair_and_the_morphs_opacity_refusal_follows(needs_solver) -> None:
    """test_a_raise_in_some_orders_…: the solve gives both branches frame 0 to 30 (elastic
    holds of none), the fade of `p` playing while its replacement morphs it: the morph's
    refusal of an opacity that changes during it is the next refusal."""
    e, h = _refusal("raise_in_some_orders", NotImplementedError)
    assert str(e) == (f"ReplacementTransform at {_at(h['rt'])}: FadeOut changes its source's opacity while it plays; "
                      "a morph's opacity changing during it is not supported yet. Fade before the morph, or fade the "
                      "result after it")


def test_the_solve_orders_the_neighbour_and_the_alignment_stop_follows(needs_solver) -> None:
    """test_a_neighbours_possible_stop_…: the solve puts the FadeTransform at the matching's
    start, and the model stops at the FadeTransform's alignment (`unported`), its next
    stop, where the tree left the pair unordered (`neighbour`)."""
    e, h = _refusal("neighbours_possible_stop", O.ModelStopped)
    assert e.kind == "unported"
    assert str(e).startswith(f"The FadeTransform at {_at(h['ft'])} plays from the Triangle made at ")


def test_the_solve_refuses_pins_it_cannot_meet_with_the_builds_own_conflict(needs_solver) -> None:
    """test_a_neighbours_stop_names_no_anchor_…'s ordered scene with its anchors kept, which
    the build refuses: the compile's solve now refuses it, with the build's own code and
    text (TIMING_CONFLICT)."""
    from palladion import Dot, FadeIn, ReplacementTransform, Square, Star, Succession, TransformMatchingShapes
    from palladion import VGroup
    from palladion.timeline import Parallel, Scene, Sequential, Wait

    piece, tgt, dot, src, star = Square(), Square(), Dot(), Dot(), Star()
    s = Scene(fps=30)
    s.add(piece, src)
    tm = TransformMatchingShapes(piece, tgt, run_time=2)
    fade = FadeIn(VGroup(piece, dot))
    sg = Succession(Wait(.5), fade)
    w = Wait(1).at(fade.start).until(1.5)
    s.timeline = Sequential(Parallel(Sequential(tm, sg), w), ReplacementTransform(src, star))
    with pytest.raises(solve.SolveRefused) as e:
        s.to_wire()
    assert e.value.code == "TIMING_CONFLICT" and needs_solver[-1].order_route == "refused"
    text = str(e.value)
    wait, match = (f"{os.path.relpath(x.site[0])}:{x.site[1]}" for x in (w, tm))  # sites as a wire names them
    assert text.startswith(f"{wait}: TIMING_CONFLICT: these timing requirements contradict each other:")
    assert f"constraint 'Wait.until' ({wait})" in text and f"interval 'TransformMatchingShapes' ({match}) lasts at " \
        "least 2 s" in text


def test_the_solve_orders_the_neighbour_into_a_group_member_and_the_stop_stays(needs_solver) -> None:
    """test_a_neighbours_stop_names_no_anchor_…'s refused scene: on the solved route the stop
    is the same kind, naming the Succession."""
    e, h = _refusal("neighbours_stop_into_a_group_member", O.ModelStopped)
    assert e.kind == "neighbour" and e.taker is h["sg"]


def test_the_raise_in_every_order_leaves_the_solved_pair_unjudged_and_it_builds(monkeypatch, needs_solver) -> None:
    """test_events_not_proven_after_a_raise_…: the solve orders the shared pair, so it is no
    pair to judge; Manim raises at the replacement of `p` by its group in every order, and
    the scene builds with what follows it unjudged, as test_a_raise_in_every_order_passes_…."""
    comp, _ = _solved(monkeypatch, "events_not_proven_after_a_raise")
    assert isinstance(comp.owners.stopped, SL.ManimRaises)


def test_own0455_with_its_parallels_ordered_by_the_solve_is_refused_by_the_raise_rule(tmp_path, monkeypatch,
                                                                                       needs_solver) -> None:
    """test_a_raise_in_every_order_with_writes_before_it_…: with the tree's windows off, the
    solve orders own0455's Parallels, so no pair is left unordered before the raise for
    the part rule to refuse, and the scene reaches shape A's refusal (REPLACED_SOURCE_REUSED):
    its second ReplacementTransform moves a group that holds the first's source while the
    first morphs it."""
    monkeypatch.setattr(SL, "_TIMED", False)
    path = tmp_path / "own0455.py"
    path.write_text(TO.Script(TO._recorded("own0455")).source()[0])
    s = runpy.run_path(str(path))["s"]
    _shape_a(s, "while that play runs, as its source")


# -- the scene-list model's verdicts (test_listpresence) ---------------------------------------
@pytest.mark.parametrize("name", ["edits_whatever_they_reach", "two_introductions_of_one_shape"])
def test_the_solve_orders_the_native_edits_and_the_model_decides(beyond_proved, needs_solver, name) -> None:
    """test_edits_with_no_proven_order_… (the Indicate pinned at 1.5 s falls in the FadeOut's
    frames, 30 to 60, apart from every other edit) and test_two_introductions_… (one at 1 s,
    the other at 5 s): ordered by the solve, the model decides."""
    assert _stop_of(SCENES[name]()[0]) is None


def test_the_solve_orders_a_wait_beside_edits_and_the_model_draws_manims_lists(beyond_proved, monkeypatch, needs_solver) -> None:
    """test_a_wait_beside_edits_…: the Wait pinned at 0.5 s begins before the FadeOut's
    clean-up at 30, so the Wait's add comes first, and the pinned Manim's lists for that
    order hold `p` (['p', 'Mobject', 'f']): the model decides and keeps `p` on."""
    from palladion.mobject.handle import Mobject

    s, h = SCENES["wait_beside_edits_with_a_foreground"]()
    got: dict = {}
    monkeypatch.setattr(Mobject, "_plan_updaters", staticmethod(lambda c, _r: got.update(p=c.on_lists(h["p"]))))
    s.to_wire()
    assert got["p"].stop is None and [sp.off for sp in got["p"].spans] == [None]


def test_the_zero_length_adds_are_decided_by_the_solve_as_manims_one_play(tmp_path, monkeypatch, needs_solver) -> None:
    """test_an_add_of_no_length_beside_…'s four rows on the solved route: the solve puts the
    `Add` of no length on the frame the animation beside it begins, which reached P4's
    one-frame stop (the begin before the `Add`'s end) before C3 AD17 stage C's fix wave. The
    two begins are one (`scenelist._CoBegin`, Manim's one play) and the `Add`'s end edits
    nothing, so the model decides each, with Manim's lists after every play."""
    import palladion.timeline.owners as owners

    monkeypatch.setattr(owners, "table", lambda compiler: owners.Owners())
    monkeypatch.setattr(owners, "refuse", lambda compiler: None)
    stops = {}
    for case in TO.ROWS["zero"]:
        path = tmp_path / f"{case['name']}.py"
        path.write_text(TO.Script(case).source()[0])
        stops[case["name"]] = _stop_of(runpy.run_path(str(path))["s"])
    assert len(stops) == 4 and not any(stops.values()), stops
    for case in TO.ROWS["zero"]:
        TO._compiled_as_in_manim(case, tmp_path)


def test_own0789_ordered_by_the_solve_reaches_the_one_frame_stop(needs_solver) -> None:
    """test_where_manim_raises_or_…[own0789]: a member's set-up on the frame a FadeOut ends
    (the census's half of the one-frame stops a set-up meets). That stop leaves unknown whether
    its replaced `x1` is still in Manim's scene after the replacement, so shape A refuses the
    scene (REPLACED_SOURCE_REUSED); its verdicts are read with that set aside."""
    v = _verdicts(LD.cases()["own0789"], replaced=True)
    assert v.stop is not None and v.stop.startswith("on one frame the model takes a begin before an end: Succession at "
                                                    "<own0789>:17 (frame) before FadeOut at <own0789>:18 (end)")


# The recorded cases the solve decides where the tree's windows did not (the census's six); a
# change shows here as a diff. gen0204 left the set with trunk's 544194cd0 (Scene.remove before
# the timeline takes off by identity at the top level), which decides it on the windows route too.
# own0120, own0348 and own0890 left it with shape A, which refuses each on the solved route
# (REPLACED_SOURCE_REUSED), so the model decides it on neither route here.
NEWLY_DECIDED = {"gen0079", "own0577", "own0863"}
# Decided cases whose model's-arm wire the engine rejects on the solved route (as
# `PROVISIONAL`): none since stage B' writes one rank step per solved frame (own0643's two rank
# steps of one node solve to one frame: `test_rank_steps_of_one_node_on_one_solved_frame_are_one_step`).
PROVISIONAL_SOLVED: dict = {}


@pytest.fixture(scope="module")
def decided_by_route():
    """The recorded cases the model decides, on each route: `(solved, windows)`."""
    def decided():
        out = set()
        for n, case in LD.cases().items():
            try:
                v = _verdicts(case)
            except Exception:  # noqa: BLE001 - refused: decided on neither route
                continue
            if v.stop is None:
                out.add(n)
        return out

    if solve.tool() is None:
        return None
    solved = decided()
    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(solve, "tool", lambda: None)
        windows = decided()
    return solved, windows


def test_every_case_the_solve_decides_builds_and_draws_manims_record(decided_by_route, needs_solver, pld_ir) -> None:
    """test_every_case_the_model_decides_builds_and_draws_manims_record's solved twin: every
    recorded case the model decides on the solved route draws the pinned Manim's record at
    every boundary on the model's arm and builds (but where the provisional order writer
    cannot build it, `PROVISIONAL` and `PROVISIONAL_SOLVED`, or the tree's arm is rejected
    too); the cases it newly decides are exactly `NEWLY_DECIDED`, and none it decided is lost."""
    solved, windows = decided_by_route
    assert solved - windows == NEWLY_DECIDED and windows <= solved
    tmp = pld_ir.tmp

    def build(wire: bytes) -> bool:
        (tmp / "case.wire").write_bytes(wire)
        return subprocess.run([pld_ir.exe, "build", str(tmp / "case.wire"), "-o", str(tmp / "case.pldn")],
                              capture_output=True).returncode == 0

    cases = LD.cases()

    def tree_rejected(n: str) -> bool:  # built on the tree's arm here, not read from a list the model's arm wrote
        return LD.reading(cases[n], build, A.TREE) == {"rejected": True}

    wrong = {}
    for n in sorted(solved):
        got = LD.reading(cases[n], build, A.MODEL)
        if got is None or got == {"rejected": True} and (n in PROVISIONAL or n in PROVISIONAL_SOLVED
                                                         or tree_rejected(n)):
            continue
        wrong[n] = got
    assert wrong == {}


@pytest.mark.parametrize("name", ["own0120", "own0643"])
def test_rank_steps_of_one_node_on_one_solved_frame_are_one_step(name, needs_solver, pld_ir) -> None:
    """The model's arm (AD17 stage B') writes a node's `paint_rank` steps one per solved frame:
    in these two recorded cases a node is placed at edges the tree leaves apart and the solve
    puts on one frame (own0120: 60 and 90; own0643: 32), which as two steps would be two
    writers at one instant (the engine's AMBIGUOUS_PREDECESSOR). The wire builds, and no node
    has two `paint_rank` clips that start on one frame. own0120 no longer has a wire: shape A
    refuses its TransformFromCopy into a group that holds `x0`, after the replacement of
    `x0`'s group, which Manim draws in that replacement's target's shape (REPLACED_SOURCE_REUSED)."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    if name == "own0120":
        _shape_a(LD.scene_of(LD.cases()[name]), "and the TransformFromCopy at ")
        return
    wire = LD.scene_of(LD.cases()[name])._to_wire(A.MODEL)
    (pld_ir.tmp / "case.wire").write_bytes(wire)
    p = subprocess.run([pld_ir.exe, "build", str(pld_ir.tmp / "case.wire"), "-o", str(pld_ir.tmp / "case.pldn")],
                       capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    model = Model(wire)
    spans = LD.solve(model, 30)
    R = fb.PropertyId.PaintRank
    for i in range(model.comp.NodesLength()):
        starts = [spans[c.interval][0] for c in model.clips(i, R)]
        assert len(starts) == len(set(starts)), (model.keys[i], starts)


def _compiled_with(monkeypatch, scene, arm=None):
    """`(compiler, asks)`: the compile of `scene` on `arm`, and how many times it asked the
    solver (`Compiler._ask_solver`: a read, and the end check's re-solve)."""
    got, asks = {}, []
    real_check, real_ask = C.Compiler.check_solve, C.Compiler._ask_solver

    def check(self, wire):
        got["c"] = self
        return real_check(self, wire)

    def ask(self, wire):
        asks.append(None)
        return real_ask(self, wire)

    monkeypatch.setattr(C.Compiler, "check_solve", check)
    monkeypatch.setattr(C.Compiler, "_ask_solver", ask)
    scene._to_wire(arm)
    return got["c"], len(asks)


def _replaced_twice(**kw):
    """A plain `Sequential` (no `Parallel`, so no order asks a solve) that places a square
    again twice: its rank steps are at instants the tree proves on distinct frames."""
    import palladion as P
    from palladion import timeline as TL

    s = TL.Scene(fps=30, **kw)
    a, b = P.Square(key="a"), P.Circle(key="b")
    s.add(a, b)
    s.timeline = TL.Sequential(P.FadeOut(a), P.FadeIn(a), TL.Wait(0.5), P.FadeOut(a), P.FadeIn(a))
    return s


def test_rank_steps_the_tree_settles_read_no_solve(monkeypatch, needs_solver) -> None:
    """A compile pays for a solve only where a result depends on it (AD17 stage B'): the
    rank steps of a node the tree proves on distinct frames need none, so a compile with
    no order to ask reads none, and its wire still steps the rank."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    s = _replaced_twice()
    c, asks = _compiled_with(monkeypatch, s)
    assert asks == 0 and c.order_route == "none"
    m = Model(s.to_wire())
    assert m.clips(m.node("a"), fb.PropertyId.PaintRank)


def test_under_manims_frame_clock_a_rank_reads_no_solve(monkeypatch, needs_solver) -> None:
    """The solve page's B1: no solve is read under `frame_clock="manim"`, a rank's frame
    included."""
    s = _replaced_twice(frame_clock="manim")
    _, asks = _compiled_with(monkeypatch, s)
    assert asks == 0


def test_a_rank_step_the_tree_leaves_unsettled_reads_the_solve_as_step_three_does(monkeypatch, needs_solver) -> None:
    """gen0124 asks no order (its route is "none"), and a node's two rank steps fall at
    instants the tree does not settle: the rank's frame reads the solve, through the step-3
    read's entry (`_read_solve`), and the end check re-solves the table and holds what was
    read (B3), the rank being the compile's first reader."""
    case = LD.cases()["gen0124"]
    c, asks = _compiled_with(monkeypatch, LD.scene_of(case))
    assert c.order_route == "none" and c.model_frames() is None
    assert c.__dict__.get("_solved") is not None and asks == 2  # the rank's read, then the end check's


def _rank_frames_of(wire) -> dict:
    """`key -> [start frame of each paint_rank clip]` for every node with one, laid out by the
    tree (`listdiff.solve`)."""
    from palladion.ir import schema_fb as fb

    from .wiremodel import Model

    m = Model(wire)
    clips = {m.keys[i] or i: cs for i in range(m.comp.NodesLength()) if (cs := m.clips(i, fb.PropertyId.PaintRank))}
    if not clips:
        return {}
    spans = LD.solve(m, 30)
    return {k: [spans[c.interval][0] for c in cs] for k, cs in clips.items()}


@pytest.fixture
def counted_solver(monkeypatch):
    """A solver that is found and is never to be asked: every `_ask_solver` is recorded and
    answers as a missing one would (no frames), so a test can assert that none was made."""
    asks: list = []
    monkeypatch.setattr(solve, "tool", lambda: "/nonexistent/pld-ir")
    monkeypatch.setattr(C.Compiler, "_ask_solver", lambda self, wire: asks.append(None))
    return asks


def _squares(*keys):
    import palladion as P

    return [P.Square(key=k).shift(P.RIGHT * i) for i, k in enumerate(keys)]


def test_a_grouped_placements_window_is_the_groups(counted_solver) -> None:
    """The high read's case: a grouped animation's clean-up sits on the group's interval while
    its event names the member, so the tree's proved window is the group's (`_edge_owner`):
    `AnimationGroup(FadeTransform(a, b))`, a wait, then `FadeTransform(b, c)` places b at
    frames 30 and 60, which the tree proves, and no solver is asked."""
    import palladion as P
    from palladion import timeline as TL

    a, b, c = _squares("a", "b", "c")
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(TL.AnimationGroup(P.FadeTransform(a, b)), TL.Wait(1), P.FadeTransform(b, c))
    got = _rank_frames_of(A.wire(s, A.TREE))  # the tree's writer (since C3 AD17's stage C not the default)
    assert counted_solver == [] and got["b"] == [30, 60]


def test_a_grouped_placement_and_the_next_on_one_proved_frame_are_one_step(windows_route) -> None:
    """With the group in a `Parallel` and no wait, the group's clean-up and the next transform's
    start both place b on frame 30, which the tree proves: one step, on the windows route too."""
    import palladion as P
    from palladion import timeline as TL

    a, b, c, d = _squares("a", "b", "c", "d")
    s = TL.Scene(fps=30)
    s.add(a, d)
    s.timeline = TL.Sequential(TL.Parallel(TL.AnimationGroup(P.FadeTransform(a, b)), P.Indicate(d)),
                               P.FadeTransform(b, c), TL.Wait(1))
    got = _rank_frames_of(s.to_wire())
    assert all(len(v) == len(set(v)) for v in got.values()), got


def test_an_unchanged_model_rank_asks_no_frame(counted_solver) -> None:
    """The high read's case: on the model's arm one square with `Indicate(square).at(1)` keeps
    its place at every boundary, so its rank has no change, asks the solver nothing and is
    written as no clip (the model's values are reduced to changes before frames are asked)."""
    import palladion as P
    from palladion import timeline as TL

    (a,) = _squares("a")
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(P.Indicate(a).at(1))
    got = _rank_frames_of(A.wire(s, A.MODEL))
    assert counted_solver == [] and got == {}


def _anchored_handoff():
    """The high read's case for a build: b placed at the end of `FadeTransform(a, b)` and at
    the start of `FadeTransform(b, c).at(1)`, which only the solve puts on one frame (an
    anchor: the tree proves neither), in a compile no order asks a solve of."""
    import palladion as P
    from palladion import timeline as TL

    a, b, c = _squares("a", "b", "c")
    s = TL.Scene(fps=30)
    s.add(a)
    s.timeline = TL.Sequential(P.FadeTransform(a, b), P.FadeTransform(b, c).at(1), TL.Wait(1))
    return s


@pytest.mark.parametrize("solver", ["missing", "no answer", "another schema"])
def test_a_build_whose_rank_needs_a_solve_none_answers_is_refused(monkeypatch, tmp_path, solver) -> None:
    """A compile for a build never returns a wire whose rank steps rest on a comparison no
    solver answered: it raises `NoSolverAnswered`, as an order's does, whether no solver is
    found, the one found answers nothing, or it is of another schema. A compile not built
    from keeps the tree's frames and returns its wire."""
    from .test_solve import _other_schema

    if solver == "missing":
        monkeypatch.setattr(solve, "tool", lambda: None)
    elif solver == "no answer":
        monkeypatch.setattr(solve, "tool", lambda: "/nonexistent/pld-ir")

        def none(wire):
            raise solve.SolverMissing("the stand-in answers nothing")

        monkeypatch.setattr(solve, "solved_frames", none)
    else:
        monkeypatch.setenv("PALLADION_PLD_IR", _other_schema(tmp_path))
    with pytest.raises(solve.NoSolverAnswered):  # the tree's writer (since C3 AD17's stage C not the default)
        _anchored_handoff()._to_wire(A.TREE, for_build=True)
    if solver != "another schema":  # outside a build another schema's refusal is raised (B7)
        _anchored_handoff()._to_wire(A.TREE)


def _clean_up_then_handoff(clock: str):
    """The high read's case under the option: the first transform's clean-up and the second's
    start both place b on frame 30, at instants the tree keeps apart."""
    import palladion as P
    from palladion import timeline as TL

    a, b, c, d = _squares("a", "b", "c", "d")
    s = TL.Scene(fps=30, frame_clock=clock)
    s.add(a, d)
    s.timeline = TL.Sequential(TL.Parallel(P.FadeTransform(a, b), P.Indicate(d)), P.FadeTransform(b, c), TL.Wait(1))
    return s


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_rank_steps_of_one_node_on_one_frame_are_one_step_under_either_clock(clock, pld_ir) -> None:
    """Under `frame_clock="manim"` the frames are the option's own arithmetic (the fixed
    interval tree, F1), read with no solve; under the default clock the solve's or the tree's.
    Either way b has one rank step on frame 30, and the engine builds the wire."""
    for arm in (A.TREE, None):  # the tree's writer, which steps b there, and the default (the model's)
        wire = A.wire(_clean_up_then_handoff(clock), arm)
        got = _rank_frames_of(wire)
        assert all(len(v) == len(set(v)) for v in got.values()), (arm, got)
        assert arm is None or got["b"] == [30], got
        (pld_ir.tmp / "case.wire").write_bytes(wire)
        p = subprocess.run([pld_ir.exe, "build", str(pld_ir.tmp / "case.wire"), "-o",
                            str(pld_ir.tmp / "case.pldn")], capture_output=True, text=True)
        assert p.returncode == 0, (arm, p.stderr)
