"""A follow under a play Manim draws from copies (C3 V5's copies class, `animation/copies.py`).

Manim's `Animation.begin` copies the play's object (a transform its target too) before it
suspends it, and each frame runs the copies' updaters before drawing the object from them, so
an `.always` (or a number that follows a value) keeps following through its own play wherever
a copy the play reads is born live. This build draws the play from the object's values, the
follow held by the play's freeze, so such a play is refused by name (`FOLLOW_ON_PLAY_COPY`)
where the follow may draw other than the freeze: the play itself writes a channel the follow
writes (i), or what the follow reads may change over the play (ii). Everything else builds
and is Manim's frame. The scenes here are the findings of the
first attempt's review, each with its outcome; the release's values are
`tests/parity/goldens/play_copies.json` (`tests/parity/generators/play_copies.py`, the same
scenes in Manim CE 0.20.1, read at the middle frame of the play, j = 15 at 30 fps). Frames are
evaluated with `pld-ir` (skipped without it); the refusals need none."""

from __future__ import annotations

import gc
import json
import re
import weakref
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import (AnimationGroup, ApplyPointwiseFunction, Circle, Create, Dot, FadeIn, FadeOut, FadeToColor,
                       Indicate, Line, ReplacementTransform, ResumeUpdating, Rotating, Square, SuspendUpdating,
                       ValueTracker, VGroup, Wiggle, Write)
from palladion.animation import copies
from palladion.animation.updaters import Attachment, ClearUpdaters, UpdaterRefused, _events
from palladion.ir.diagnostics import DiagnosticError, registry
from palladion.theme import constants as C
from palladion.theme.colors import BLUE, RED, WHITE
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.animation import Animation

from . import golden

CODE = "FOLLOW_ON_PLAY_COPY"
FPS, MID = 30, 15
CLOCKS = [None, "manim"]
GOLDENS = [Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens" / f"{name}.json"
           for name in ("play_copies", "play_copies_keywords", "play_copies_subjects")]  # the generator's `FILES`
GOLDEN = GOLDENS[0]


def _cases() -> list:
    """Every entry of the golden's three files, in order."""
    out = []
    for path in GOLDENS:
        doc = json.loads(path.read_text())
        assert doc["manim"] == "0.20.1" and doc["fps"] == FPS and doc["frame"] == MID
        out += doc["cases"]
    return out


def release() -> dict:
    return {c.get("class") or c["case"]: c for c in _cases()}


def keyed(m, key):
    m.node.key = key
    return m


def scene(*handles, timeline, clock=None):
    s = Scene(fps=FPS) if clock is None else Scene(fps=FPS, frame_clock=clock)
    s.add(*handles)
    s.timeline = timeline
    return s


def refused(s) -> str:
    with pytest.raises(DiagnosticError) as got:
        s.to_wire()
    assert got.value.code == CODE, str(got.value)
    text = str(got.value)
    assert text.endswith(f"Fix: {registry()[CODE].fix}")
    assert "SuspendUpdating(obj) before the play and ResumeUpdating(obj) after it" in text
    assert "changes what Manim draws" in text
    return text


def around(obj, play):
    """The remedy as the refusal words it."""
    return Sequential(SuspendUpdating(obj), play, ResumeUpdating(obj))


def opacity_follower(value=None):
    t = keyed(ValueTracker(0.8), "t")
    sq = keyed(Square(0.5), "sq")
    sq.always.set_opacity(t.live.get_value() if value is None else value)
    return sq, t


def mover():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot)
    return sq, dot


def probe(ev, key, k) -> list:
    """The square's centre x, y and its fill and stroke opacity as drawn (`play_copies.json`'s)."""
    p = ev.points(key, k)
    c = (p.min(axis=0) + p.max(axis=0)) / 2
    st = ev.style(key, k)
    return [c[0], c[1], st[3], st[7]]


# -- the record --------------------------------------------------------------------------------

def test_always_records_an_attachment_in_its_carriers_log():
    sq, dot = mover()
    (e,) = [e for e in _events(sq) if e.kind == "add"]
    a = e.fn
    assert isinstance(a, Attachment) and a.form == "expr" and e.call
    assert a.name == "move_to" and a.args[0] is dot  # held by identity, never a view or a copy
    assert a.carrier() is sq
    assert {(p, prop) for p, prop, _ in a.writes} == {((), "translation")}
    assert a.reads_self  # move_to reads the square's own centre


def test_a_constant_and_a_same_value_write_are_writes():
    """Finding 1: the record is the call's writes, not a diff of bases."""
    sq = Square(0.5)
    sq.set_opacity(0.8)
    sq.always.set_opacity(0.8)
    (a,) = [e.fn for e in _events(sq) if e.kind == "add"]
    assert {prop for _, prop, _ in a.writes} >= {"fill_opacity", "stroke_opacity"}


def test_a_partial_setter_writes_its_own_components():
    """Finding 4: `match_x` writes x alone; a base edit after it changes nothing of the record."""
    dot = Dot(C.LEFT * 2)
    sq = Square(0.5)
    sq.always.match_x(dot)
    sq.scale(2)  # finding 3
    (a,) = [e.fn for e in _events(sq) if e.kind == "add"]
    assert a.writes == {((), "translation", 0)}


def test_an_edge_anchored_follow_reads_its_own_state():
    dot = Dot()
    sq = Square(0.5)
    sq.always.move_to(dot, aligned_edge=C.LEFT)
    (a,) = [e.fn for e in _events(sq) if e.kind == "add"]
    assert a.reads_self


def test_a_group_follow_is_one_event_on_the_group():
    """Finding 15: `g.always.move_to(dot)` is the group's, its writes over the members' paths."""
    a, b = Square(0.5), Square(0.5)
    g = VGroup(a, b)
    g.always.move_to(Dot())
    assert not [e for x in (a, b) for e in _events(x)]
    (att,) = [e.fn for e in _events(g) if e.kind == "add"]
    assert {p for p, _, _ in att.writes} <= {(), (0,), (1,)}


def test_a_following_number_is_recorded():
    from palladion.mobject import using_measure_provider
    from palladion.tex import DecimalNumber
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        t = ValueTracker(2.5)
        d = DecimalNumber(t.live.get_value(), num_decimal_places=1)
        (a,) = [e.fn for e in _events(d) if e.kind == "add"]
        assert a.name == "set_value" and a.form == "expr" and a.reads_self


def test_a_refused_always_leaves_no_event():
    """The event is appended once the base edit returns: a call the method refuses records
    nothing."""
    sq = Square(0.5)
    with pytest.raises(Exception):
        sq.always.set_opacity("not an opacity")
    assert not [e for e in _events(sq) if e.kind == "add"]


def test_the_record_holds_no_strong_reference_outside_its_carrier():
    """Finding 18: follower and target both collected once discarded."""
    a, b = Square(0.5), Dot()
    a.always.next_to(b, C.UP)
    ra, rb = weakref.ref(a), weakref.ref(b)
    del a, b
    gc.collect()
    assert ra() is None and rb() is None


# -- refused: a live copy that the play reads runs the attachment ------------------------------

@pytest.mark.parametrize("same", [False, True], ids=["constant", "same value"])
def test_finding_1_a_constant_follow_under_a_fade_is_refused(same):
    sq = keyed(Square(0.5), "sq")
    if same:
        sq.set_opacity(0.8)
    sq.always.set_opacity(0.8)
    text = refused(scene(sq, timeline=Sequential(FadeOut(sq, run_time=1))))
    assert re.search(r"FadeOut at test_play_copies\.py:\d+ draws <Square key='sq'> from its (starting copy|copy of "
                     r"its target), made as the play begins, which is not suspended then and carries "
                     r"<Square key='sq'>\.always\.set_opacity\(\.\.\.\), attached at test_play_copies\.py:\d+", text), \
        text
    assert "fill_opacity" in text and "stroke_opacity" in text and "which FadeOut reads from that copy" in text


def test_finding_2_provenance_is_the_carriers_alone():
    t = keyed(ValueTracker(0.8), "t")
    v = t.live.get_value()
    a, b = keyed(Square(0.5), "a"), keyed(Square(0.5).shift(C.RIGHT), "b")
    a.always.set_opacity(v)
    b.set_opacity(v)
    refused(scene(a, b, t, timeline=Sequential(FadeOut(a, run_time=1))))


def test_finding_2_a_shared_expression_on_another_object_keeps_its_play(pld_ir, tmp_path):
    """b's opacity is the same expression, set as a value (the redraw form): b's own fade shows."""
    t = keyed(ValueTracker(0.8), "t")
    v = t.live.get_value()
    a, b = keyed(Square(0.5), "a"), keyed(Square(0.5).shift(C.RIGHT), "b")
    a.always.set_opacity(v)
    b.set_opacity(v)
    ev = golden.Evaluated(pld_ir, scene(b, t, timeline=Sequential(b.animate(run_time=1).set_opacity(0))), tmp_path)
    assert ev.style("b", MID)[3] < 0.8 - 1e-3  # b's clip of its fade is kept


def test_finding_3_the_record_survives_a_later_base_edit():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    a = keyed(Square(0.5), "a")
    a.always.move_to(dot)
    a.scale(2)
    text = refused(scene(dot, a, timeline=Sequential(Parallel(a.animate(run_time=1).set_color("#FF0000"),
                                                              dot.animate(run_time=1).shift(C.RIGHT)))))
    assert "translation" in text


def test_finding_4a_a_partial_follow_beside_a_redraw_is_refused_under_a_shift():
    dot, t = keyed(Dot(C.LEFT * 2), "dot"), keyed(ValueTracker(1.0), "t")
    a = keyed(Square(0.5), "a")
    a.always.match_x(dot)
    a.set_y(t.live.get_value())
    text = refused(scene(dot, a, t, timeline=Sequential(a.animate(run_time=1).shift(C.UP))))
    assert "translation (x)" in text


def test_finding_4b_a_follow_to_a_point_names_what_it_writes():
    t = keyed(ValueTracker(1.0), "t")
    a = keyed(Square(0.5).shift(C.RIGHT + C.UP), "a")
    a.always.move_to([t.live.get_value(), 0, 0])
    text = refused(scene(a, t, timeline=Sequential(a.animate(run_time=1).shift(C.UP))))
    # the call's own writes: x as an expression, the rest of the move through the square's points
    assert "writes the copy's points, translation (x)," in text, text


@pytest.mark.parametrize("play", [lambda sq: Indicate(sq, run_time=1), lambda sq: sq.animate(run_time=1).scale(2)],
                         ids=["Indicate", "animate.scale"])
def test_finding_5_the_text_names_what_is_written_and_claims_no_motion(play):
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.match_x(dot)
    facts = refused(scene(dot, sq, timeline=Sequential(play(sq)))).split(" Fix:")[0]
    assert "writes the copy's translation (x)," in facts
    assert not re.search(r"\bmov(e|es|ing)\b|\b(y|z)\b", facts.replace("move_to", "")), facts


@pytest.mark.parametrize("fade", [FadeIn, FadeOut])
def test_finding_6_an_opacity_follow_under_a_fade_is_refused(fade):
    sq, t = opacity_follower()
    handles = (t,) if fade is FadeIn else (sq, t)
    refused(scene(*handles, timeline=Sequential(Parallel(fade(sq, run_time=1),
                                                         t.animate(run_time=1).set_value(0.1)))))


@pytest.mark.parametrize("play", [lambda sq: Rotating(sq, angle=np.pi, about_point=C.LEFT, run_time=1),
                                  lambda sq: Wiggle(sq, run_time=1),
                                  lambda sq: ApplyPointwiseFunction(lambda p: p + C.RIGHT, sq, run_time=1)],
                         ids=["Rotating", "Wiggle", "ApplyPointwiseFunction"])
def test_findings_8_and_9_a_place_follow_under_a_turn_a_wiggle_or_a_pointwise_function_is_refused(play):
    """Refused on the copies' rule; a point function with no form at all, as its suspension would
    draw the frame after it off the follow (`POINT_FUNCTIONS`, the `q2_` rows)."""
    sq, dot = mover()
    p = play(sq)
    s = scene(dot, sq, timeline=Sequential(p))
    if isinstance(p, ApplyPointwiseFunction):
        assert "with the object where the function left it" in unmodelled(s)
        return
    text = refused(s)
    assert "translation" in text


def test_finding_10_an_edge_anchored_follow_under_a_scale_is_refused():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.move_to(dot, aligned_edge=C.LEFT)
    refused(scene(dot, sq, timeline=Sequential(sq.animate(run_time=1).scale(2))))


def test_finding_11_an_introducers_copy_in_a_group_is_live():
    """Live, and drawn as the freeze while the dot is still (Create draws from its starting
    copy as made: `n_i_create_still`); refused where the dot moves in the group."""
    sq, dot = mover()
    scene(dot, timeline=Sequential(AnimationGroup(Create(sq, run_time=1)))).to_wire()
    sq, dot = mover()
    text = refused(scene(dot, timeline=Sequential(AnimationGroup(Create(sq, run_time=1),
                                                                 dot.animate(run_time=1).shift(C.RIGHT * 2)))))
    assert "Create at" in text and "starting copy" in text and "writes while the play may run" in text


def test_finding_11_the_box_read_refusal_resolves_the_member():
    """R2 through a group: an updater that reads its own box under its introducer's Create."""
    label = keyed(Square(0.5).shift(C.LEFT), "label")
    sq = keyed(Square(0.5), "sq")
    sq.add_updater(lambda m: m.next_to(label, C.RIGHT))
    text = refused(scene(label, timeline=Sequential(AnimationGroup(Create(sq, run_time=1)))))
    assert "reads the box of Square['sq']" in text and "partly drawn" in text


def test_finding_12_a_construction_target_in_a_group_is_live():
    sq, t = opacity_follower()
    text = refused(scene(sq, t, timeline=Sequential(AnimationGroup(sq.animate(run_time=1).set_opacity(0)))))
    assert ("copy of its target, made as the play begins from its target, which was made at the play's line, "
            "before it begins,") in text, text


def test_finding_13b_a_finished_play_resumes_before_the_fade():
    sq, t = opacity_follower()
    text = refused(scene(sq, t, timeline=Sequential(
        SuspendUpdating(sq), Indicate(sq, run_time=1), Parallel(FadeOut(sq, run_time=1),
                                                                t.animate(run_time=1).set_value(0.1)))))
    assert text.split(":", 2)[-1].lstrip().startswith(f"{CODE}: FadeOut")


def test_finding_14_begin_order_among_same_instant_plays(monkeypatch):
    """The shift's copies are born live (refused, named); FadeToColor begins after the shift
    suspended the square, so its copies are born suspended."""
    seen = []
    real = copies.replay

    def replay(compiler, handles=None):
        got = real(compiler, handles)
        seen.append(got)
        return got

    monkeypatch.setattr(copies, "replay", replay)
    sq, t = opacity_follower()
    shift = sq.animate(run_time=1).shift(C.UP)
    recolour = FadeToColor(sq, "#FF0000", run_time=1)
    text = refused(scene(sq, t, timeline=Sequential(Parallel(t.animate(run_time=1).set_value(0.2), shift,
                                                             recolour))))
    assert re.search(r"FOLLOW_ON_PLAY_COPY: <Square key='sq'>\.animate\.shift\(\.\.\.\) at", text), text
    births = [b for b in seen[-1].births if b.play is recolour]
    assert births and all(b.suspended for b in births)
    assert any(not b.suspended for b in seen[-1].births if b.play is shift)


def test_finding_15_an_uncopied_group_carrier_is_refused():
    a, b = keyed(Square(0.5).shift(C.UP * 0.5), "a"), keyed(Square(0.5).shift(C.DOWN * 0.5), "b")
    dot = keyed(Dot(), "dot")
    g = VGroup(a, b)
    g.always.move_to(dot)
    text = refused(scene(dot, g, timeline=Sequential(a.animate(run_time=1).shift(C.UP))))
    assert "is not suspended by the play" in text and "Manim copies only <Square key='a'>" in text


def test_a_place_follow_under_phaseflow_is_refused_and_the_remedy_builds():
    """V10's B1: PhaseFlow copies nothing and leaves its object's updating running, so Manim
    runs the follow on the object after each step of the flow (the flow's translation erased,
    its turn kept)."""
    from palladion import PhaseFlow

    def scene_of(remedy: bool):
        c = keyed(Dot(C.LEFT * 2), "c")
        x = keyed(Square(0.8).next_to(c, C.UP), "x")
        x.always.next_to(c, C.UP)
        flow = PhaseFlow(lambda p: [-p[1] + 0.5, p[0], 0.0], x, run_time=1)
        return scene(c, x, timeline=around(x, flow) if remedy else Sequential(flow))

    text = refused(scene_of(False))
    assert re.search(r"PhaseFlow at test_play_copies\.py:\d+ moves the points of <Square key='x'> itself each frame "
                     r"and leaves its updating running, and <Square key='x'> carries <Square key='x'>\.always\."
                     r"next_to\(\.\.\.\)", text), text
    scene_of(True).to_wire()


# -- a follow Manim stops outside a SuspendUpdating item ---------------------------------------

def stopped_scene(how: str, remedy: bool, clock=None):
    """`sq.always.move_to(dot)`, then stopped (`how`), while the dot moves; with `remedy`, the
    stop written as `SuspendUpdating(sq)` where it stood."""
    sq, dot = mover()
    kids = [dot.animate(run_time=1).shift(C.RIGHT * 2)]
    if how == "clear_updaters" and not remedy:
        sq.clear_updaters()
    elif how == "suspend_updating" and not remedy:
        sq.suspend_updating()
    elif how == "ClearUpdaters":
        kids = [Wait(0.5), ClearUpdaters(sq) if not remedy else SuspendUpdating(sq), *kids]
    if remedy and how != "ClearUpdaters":
        kids = [SuspendUpdating(sq), *kids]
    return scene(dot, sq, clock=clock, timeline=Sequential(*kids))


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
@pytest.mark.parametrize("how", ["clear_updaters", "suspend_updating", "ClearUpdaters"])
def test_a_follow_stopped_outside_a_suspension_item_is_refused(how, clock):
    with pytest.raises(DiagnosticError) as got:
        stopped_scene(how, False, clock).to_wire()
    e = got.value
    assert e.code == "FOLLOW_STOPPED", str(e)
    text = str(e)
    verb = "suspends its updating" if how == "suspend_updating" else "clears its updaters"
    assert re.search(rf"<Square key='sq'> carries <Square key='sq'>\.always\.move_to\(\.\.\.\), attached at "
                     rf"test_play_copies\.py:\d+, and the line at test_play_copies\.py:\d+ {verb}: Manim stops that "
                     rf"follow there, so <Square key='sq'> stays as it was while <Dot key='dot'>\.animate\.shift",
                     text), text
    assert text.endswith(f"Fix: {registry()['FOLLOW_STOPPED'].fix}")


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
@pytest.mark.parametrize("how", ["clear_updaters", "suspend_updating", "ClearUpdaters"])
def test_the_remedy_of_a_stopped_follow_holds_it(pld_ir, tmp_path, how, clock):
    """As the remedy words it: `SuspendUpdating(sq)` where the follow stopped. Manim's square
    then stays where the follow left it, at the dot's place before it moves."""
    ev = golden.Evaluated(pld_ir, stopped_scene(how, True, clock), tmp_path)
    last = len(ev.frames) - 1
    for k in (MID, last):
        assert probe(ev, "sq", k)[:2] == pytest.approx([-2.0, 0.0], abs=1e-6), k


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_a_stopped_follow_with_a_later_play_on_its_object(pld_ir, tmp_path, clock):
    """The remedy changes what Manim draws where a later play animates the object (its text
    says so): that play's finish resumes the follow, which `clear_updaters` had ended. As
    worded, Manim holds the square through the dot's move and its own play, and at that play's
    finish the resume's call puts it on the dot again."""
    sq, dot = mover()
    s = scene(dot, sq, clock=clock, timeline=Sequential(
        SuspendUpdating(sq), dot.animate(run_time=1).shift(C.RIGHT * 2), sq.animate(run_time=1).set_color("#FF0000"),
        Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    want = release()["stopped_remedy_later_play"]["each"]  # the two plays' middles, then after the second
    for k, w in zip((MID, FPS + MID, 2 * FPS), want, strict=True):
        assert probe(ev, "sq", k)[:2] == pytest.approx(w[:2], abs=1e-6), k
    for k in range(FPS, 2 * FPS):  # one hold over the dot's move and the square's own play
        assert probe(ev, "sq", k)[:2] == pytest.approx(want[0][:2], abs=1e-6), k


# -- a number that follows a value (Manim's `add_updater(lambda m: m.set_value(...))`) ------------

def _numbers():
    from palladion.mobject import using_measure_provider
    from palladion.tex.tests.conftest import FakeStructures

    return using_measure_provider(FakeStructures())


def _following(how: str):
    from palladion.tex import DecimalNumber, Variable

    t = keyed(ValueTracker(2.5), "t")
    if how == "DecimalNumber":
        d = DecimalNumber(t.live.get_value(), num_decimal_places=1)
    elif how == "set_value":
        d = DecimalNumber(1.0, num_decimal_places=1)
        d.set_value(t.live.get_value())
    else:
        v = Variable(2.5, "x", num_decimal_places=1)
        return v.value, v, v.tracker
    return d, d, t


@pytest.mark.parametrize("how", ["DecimalNumber", "set_value", "Variable"])
def test_a_following_number_under_its_own_fade_is_refused_and_the_remedy_builds(how):
    with _numbers():
        d, top, t = _following(how)
        text = refused(scene(top, t, timeline=Sequential(Parallel(FadeOut(d, run_time=1),
                                                                  t.animate(run_time=1).set_value(3.5)))))
        assert "following" in text and "FadeOut at" in text
    with _numbers():
        d, top, t = _following(how)
        scene(top, t, timeline=around(d, Parallel(FadeOut(d, run_time=1),
                                                  t.animate(run_time=1).set_value(3.5)))).to_wire()


def _number_drawn(ev, key, k) -> tuple:
    """The number's fill (alpha as drawn, its ancestors' opacity in it) on its first member
    drawn, and whether any is drawn: a member with a path, or a leaf (a number the daemon's
    typeset stage binds draws its glyphs from its own node)."""
    kids: dict = {}
    for n in ev.nodes:
        kids.setdefault(str(n["parent"]), []).append(str(n["id"]))
    stack = [(ev.ids[key], 1.0)]
    while stack:
        nid, above = stack.pop(0)
        n = ev.frames[k][nid]
        if not n["visible"]:
            continue
        alpha = above * float.fromhex(n["opacity"])
        if (n.get("geometry") or {}).get("kind") in ("Path", "PathResource") or not kids.get(nid):
            return float.fromhex(n["properties"]["fill_opacity"][0]) * alpha, True
        stack = [(c, alpha) for c in kids[nid]] + stack
    return 0.0, False


@pytest.fixture
def built(monkeypatch):
    """`(pld-ir, typesetting tool)`, with a runtime directory for the run's daemon (short: a
    socket's path has a limit): a following number's glyphs are bound by the daemon's typeset
    stage, which `pld-ir build` alone lacks."""
    import os
    import shutil

    from palladion.glyphs.tests.test_reveal_built import _needed

    tools = _needed()
    rt = Path("/tmp") / f"pldrt-copies-{os.getpid()}"
    rt.mkdir(mode=0o700, exist_ok=True)
    monkeypatch.setenv("PALLADION_RUNTIME_DIR", str(rt))
    yield tools
    from palladion.client import Client

    Client().stop(wait=10)
    shutil.rmtree(rt, ignore_errors=True)


@pytest.mark.parametrize("fade", ["n_num_fadein", "n_num_fadeout"])
@pytest.mark.parametrize("how", ["DecimalNumber", "set_value", "Variable"])
def test_a_number_following_a_still_value_under_its_own_fade_builds_as_the_release_draws_it(
        built, tmp_path, how, fade):
    """A fade changes the number and every member alike, and the copies' `set_value` restates
    the number's own style on its members (`init_colors()`, numbers.py:308): the release's live
    and held frames agree, and this build's freeze draws its fill and presence each frame."""
    from palladion import runner
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    pld_ir, tool = built
    want = release()[fade]
    assert apart(want) <= 1e-9
    with using_measure_provider(TypesetToolProvider(tool)):
        d, top, t = _following(how)
        d.node.key = "d"
        play = FadeIn if fade == "n_num_fadein" else FadeOut
        shown = (top, t) if play is FadeOut else (t,)
        s = scene(*shown, timeline=Sequential(play(d, run_time=1), Wait(1 / FPS)))
        out = tmp_path / "out"
        assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "number.py") == runner.EXIT_OK
    ev = golden.Evaluated(pld_ir, None, tmp_path, package=out / "number.pldn")
    for k, (rec,) in enumerate(want["frames"]):
        fill, present = _number_drawn(ev, "d", k)
        assert present == rec[2], k
        if present:
            assert fill == pytest.approx(rec[1][3], abs=1e-4), k


# A whole Variable (`Variable(1, "x")`, its number following its still tracker) under each play the `n_var_*` rows
# made of it, as this build writes it (the rows' `shift` is `_MethodAnimation`; FadeIn and Write over it unshown)
VARIABLE_PLAYS = {"FadeIn": lambda v: FadeIn(v, run_time=1), "FadeOut": lambda v: FadeOut(v, run_time=1),
                  "Write": lambda v: Write(v, run_time=1), "Unwrite": lambda v: P.Unwrite(v, run_time=1),
                  "Indicate": lambda v: WHOLE_CHANGES["indicate"](v),
                  "_MethodAnimation": lambda v: WHOLE_CHANGES["shift"](v),
                  **{k: (lambda k: lambda v: WHOLE_CHANGES[k](v))(k) for k in (  # `WHOLE_CHANGES`' other plays
                      "move_to", "next_to", "align_to", "to_edge", "to_corner", "set_x", "set_y", "set_z", "scale",
                      "FadeToColor", "set_color", "set_fill", "set_stroke", "set_opacity", "fade")}}


def _variable_scene(name, tool, act):
    """`act` of the scene of a whole Variable under `VARIABLE_PLAYS[name]`, the number keyed "d", typeset by `tool`."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import Variable

    with using_measure_provider(TypesetToolProvider(tool)):
        v = Variable(1, "x")
        v.value.node.key = "d"
        shown = (v.tracker,) if name in ("Write", "FadeIn") else (v, v.tracker)
        return act(scene(*shown, timeline=Sequential(VARIABLE_PLAYS[name](v), Wait(1 / FPS))))


def test_the_variable_rows_are_the_plays_admitted_over_a_variable():
    """Each `n_var_*` row is one play of `VARIABLE_PLAYS`, and the admission's Variable subject is the rows'."""
    rows = sorted(r for r in release() if r.startswith("n_var_"))
    assert rows == sorted(f"n_var_{k}" for k in VARIABLE_PLAYS)
    admitted = sorted(r for subjects in copies.SUBJECTS.values() for r in subjects.get((copies._VARIABLE, None), ()))
    assert admitted == sorted(set(rows) - {"n_var_Unwrite"})


@pytest.mark.parametrize("name", sorted(set(VARIABLE_PLAYS) - {"Write", "Unwrite"}))
def test_a_variable_played_whole_builds_where_the_release_draws_it_as_the_freeze(built, name):
    """The release's live and held frames agree for every watched object (`n_var_<play>`): the copies' `set_value`
    restates the number's own place, size and style, so the freeze draws the play as Manim does, and this build
    admits it over the Variable as a whole (main builds it too)."""
    assert apart(release()[f"n_var_{name}"]) <= 1e-9
    _variable_scene(name, built[1], lambda s: s.to_wire())


@pytest.mark.parametrize("play", ["FadeIn", "FadeOut"])
def test_a_variable_faded_whole_draws_the_numbers_fill_and_presence_as_the_release(built, tmp_path, play):
    from palladion import runner

    pld_ir, tool = built
    want = release()[f"n_var_{play}"]
    out = tmp_path / "out"
    ran = _variable_scene(play, tool, lambda s: runner.run(s, ["--build", "--out", str(out)],
                                                         script=tmp_path / "variable.py"))
    assert ran == runner.EXIT_OK
    ev = golden.Evaluated(pld_ir, None, tmp_path, package=out / "variable.pldn")
    for k, (_, rec) in enumerate(want["frames"]):  # the watched Variable, then its number
        fill, present = _number_drawn(ev, "d", k)
        assert present == rec[2], k
        if present:
            assert fill == pytest.approx(rec[1][3], abs=1e-4), k


def _typeset(tool, make):
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    with using_measure_provider(TypesetToolProvider(tool)):
        return copies.shape(make())


@pytest.mark.parametrize("row", sorted(f"n_var_{k}" for k in VARIABLE_PLAYS) + ["n_mtex_FadeIn", "n_mtex_group_FadeIn"])
def test_an_undeclared_equation_reads_as_the_tree_manim_made_of_the_same_arguments(built, row):
    """The SDK's MathTex declares its parts on demand (a Variable's label holds only its "="), and its shape reads
    them as Manim's MathTex makes them of the same arguments (`copies._parts_undeclared`): equal, kind for kind, to
    the subject every `n_var_*` row played (`Variable(1, "x")`), to a MathTex of three arguments (`n_mtex_FadeIn`:
    `MathTex("a", "=", "b")`), and to one whose leading `{{ }}` group Manim splits off (`n_mtex_group_FadeIn`:
    `MathTex("{{a}}=b")`; the SDK's split is Manim's, `tex.source.split_double_braces`)."""
    from palladion.tex import MathTex, Variable

    make = {"n_mtex_FadeIn": lambda: MathTex("a", "=", "b"),
            "n_mtex_group_FadeIn": lambda: MathTex("{{a}}=b")}.get(row, lambda: Variable(1, "x"))
    assert _typeset(built[1], make) == _shape(release()[row]["played"][0]["subject"])


@pytest.mark.parametrize("how", ["substrings_to_isolate", "tex_to_color_map", "a group after a sign",
                                 "control sequence", "space"])
def test_an_equation_whose_parts_its_arguments_do_not_fix_keeps_what_it_holds(how):
    """Where Manim would split an argument further (an isolated substring, a colour map's key), or an argument
    holds a character Manim may draw as no path (a control sequence, a space, the braces a `{{` keeps where it
    opens no group), the shape reads only what the equation holds, adding no part of its own."""
    from palladion.mobject.membership import members_now
    from palladion.tex import MathTex

    make = {"substrings_to_isolate": lambda: MathTex("a=b", substrings_to_isolate=["a"]),
            "tex_to_color_map": lambda: MathTex("a=b", tex_to_color_map={"b": RED}),
            "a group after a sign": lambda: MathTex("a={{b}}"), "control sequence": lambda: MathTex(r"\alpha"),
            "space": lambda: MathTex("a", "= b")}[how]
    with _numbers():
        m = make()
        assert not copies._parts_undeclared(m, members_now(m))


def test_a_variable_written_or_unwritten_whole_is_refused(built):
    """The release's Write and Unwrite of a Variable draw from an outline whose copied number Manim restyles
    (`n_var_Write`, `n_var_Unwrite`: live and held apart), where the freeze draws it: the Write is the copies' own
    refusal, with its remedy, and the Unwrite, which no row admits, is refused by name."""
    assert apart(release()["n_var_Write"]) >= 1.0 and apart(release()["n_var_Unwrite"]) >= 1.0
    text = _variable_scene("Write", built[1], refused)
    assert "Write at" in text and "outline" in text, text
    assert "Unwrite at" in _variable_scene("Unwrite", built[1], unmodelled)


@pytest.mark.parametrize("how", ["Variable"])  # a DecimalNumber's own per-glyph reveal is refused before
def test_a_number_following_a_still_value_under_its_own_write_is_refused(how):
    """The release's Write of such a number draws no outline (`n_num_write`: its copies'
    `set_value` ends in `init_colors`, which puts the number's own stroke back on the
    outline's digits), where the freeze draws it."""
    assert apart(release()["n_num_write"]) >= 1.0
    with _numbers():
        d, top, t = _following(how)
        text = refused(scene(t, timeline=Sequential(Write(d, run_time=1))))
        assert "Write at" in text and "outline" in text, text


# -- built: no live copy the play reads carries an attachment; Manim's frame -------------------

def test_finding_7_an_opacity_follow_under_create_is_the_objects_own_paint(pld_ir, tmp_path):
    sq, t = opacity_follower()
    s = scene(sq, t, timeline=Sequential(Parallel(Create(sq, run_time=1), t.animate(run_time=1).set_value(0.1))))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert probe(ev, "sq", MID)[2] == pytest.approx(release()["f7_create_opacity"]["mid"][2], abs=1e-6)


@pytest.mark.parametrize("how", ["suspend_updating", "clear_updaters", "ClearUpdaters"])
def test_finding_13a_updaters_held_or_cleared_before_a_fade(pld_ir, tmp_path, how):
    sq, t = opacity_follower()
    before = []
    if how == "suspend_updating":
        sq.suspend_updating()
    elif how == "clear_updaters":
        sq.clear_updaters()
    else:
        before = [ClearUpdaters(sq)]
    s = scene(sq, t, timeline=Sequential(*before, Parallel(FadeOut(sq, run_time=1),
                                                           t.animate(run_time=1).set_value(0.1))))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    want = release()["f13a_suspend_updating" if how == "suspend_updating" else "f13a_clear_updaters"]["mid"]
    assert probe(ev, "sq", MID)[2] == pytest.approx(want[2], abs=1e-6)


# -- the remedy, as the refusal words it, on both clocks ---------------------------------------

@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_finding_16_the_remedy_of_a_fade_builds_on_both_clocks(pld_ir, tmp_path, clock):
    sq, t = opacity_follower()
    s = scene(sq, t, clock=clock, timeline=around(sq, Parallel(FadeOut(sq, run_time=1),
                                                               t.animate(run_time=1).set_value(0.1))))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert probe(ev, "sq", MID)[2:] == pytest.approx(release()["f6_remedy_fadeout"]["mid"][2:], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_a_constant_follow_builds(pld_ir, tmp_path, clock):
    sq, _ = opacity_follower(0.8)
    ev = golden.Evaluated(pld_ir, scene(sq, clock=clock, timeline=around(sq, FadeOut(sq, run_time=1))), tmp_path)
    assert probe(ev, "sq", MID)[2:] == pytest.approx(release()["f1_remedy_constant"]["mid"][2:], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_a_place_follow_under_a_shift_builds(pld_ir, tmp_path, clock):
    sq, dot = mover()
    s = scene(dot, sq, clock=clock, timeline=around(sq, Parallel(sq.animate(run_time=1).shift(C.UP),
                                                                 dot.animate(run_time=1).shift(C.RIGHT * 2))))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert probe(ev, "sq", MID)[:2] == pytest.approx(release()["f4_remedy_shift"]["mid"][:2], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_a_place_follow_under_rotating_builds(pld_ir, tmp_path, clock):
    sq, dot = mover()
    s = scene(dot, sq, clock=clock, timeline=around(sq, Rotating(sq, angle=np.pi, about_point=C.LEFT, run_time=1)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert probe(ev, "sq", MID)[:2] == pytest.approx(release()["f8_remedy_rotating"]["mid"][:2], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_an_introducers_create_builds(pld_ir, tmp_path, clock):
    sq, dot = mover()
    play = AnimationGroup(Create(sq, run_time=1), dot.animate(run_time=1).shift(C.RIGHT * 2))
    ev = golden.Evaluated(pld_ir, scene(dot, clock=clock, timeline=around(sq, play)), tmp_path)
    assert probe(ev, "sq", MID)[:2] == pytest.approx(release()["f11_remedy_group_create"]["mid"][:2], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_the_remedy_of_an_uncopied_group_carrier_builds(pld_ir, tmp_path, clock):
    a, b = keyed(Square(0.5).shift(C.UP * 0.5), "a"), keyed(Square(0.5).shift(C.DOWN * 0.5), "b")
    dot = keyed(Dot(), "dot")
    g = VGroup(a, b)
    g.always.move_to(dot)
    ev = golden.Evaluated(pld_ir, scene(dot, g, clock=clock, timeline=around(g, a.animate(run_time=1).shift(C.UP))),
                          tmp_path)
    got = [probe(ev, "a", MID)[1], probe(ev, "b", MID)[1]]
    assert got == pytest.approx(release()["f15_remedy"]["mid"], abs=1e-6)


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_finding_17_a_suspended_points_follow_holds_its_points(pld_ir, tmp_path, clock):
    a, b = keyed(Dot(C.LEFT), "a"), keyed(Dot(C.RIGHT), "b")
    line = keyed(Line(C.LEFT, C.RIGHT, expression_points=True), "line")
    line.always.put_start_and_end_on([a.live.get_x(), a.live.get_y(), 0], [b.live.get_x(), b.live.get_y(), 0])
    ev = golden.Evaluated(pld_ir, scene(a, b, line, clock=clock, timeline=around(line, a.animate(run_time=1)
                                                                                 .shift(C.UP))), tmp_path)
    p = ev.points("line", MID)
    got = [p[0][0], p[0][1], p[-1][0], p[-1][1]]
    assert got == pytest.approx(release()["f17_points_held"]["mid"], abs=1e-6)


# -- the consumption table, pinned by the release ------------------------------------------------

def test_the_consumption_table_is_the_releases():
    """Per class: a channel whose middle value differs between the copies born live and born
    suspended is one the class's interpolation reads from a live copy (`play_copies.json`)."""
    rows = {k: v for k, v in release().items() if "class" in v}
    assert rows
    wrong = []
    for name, row in rows.items():
        live, held = np.array(row["live"]), np.array(row["held"])
        seen = set()
        if np.abs(live[:2] - held[:2]).max() > 1e-6:
            seen.add("points")
        if np.abs(live[2:] - held[2:]).max() > 1e-6:
            seen.add("paint")
        reads, recorded = copies.consumes(name)
        table = set().union(*reads.values()) if reads else set()
        if not row["suspends"]:  # the square is not suspended by it: its own follow runs, and no copy is read
            assert not table and seen == {"points", "paint"}, name
            seen = set()
        if not recorded or table != seen:
            wrong.append((name, sorted(table), sorted(seen)))
    assert not wrong, wrong


# -- the narrowed boundary: refused only where the follow may draw other than the freeze ---------

def _next_to():
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.always.next_to(dot, C.UP)
    return sq, dot


NARROWING = {
    "n_i_admit_set_color": lambda: (lambda sq, dot: scene(dot, sq, timeline=Sequential(
        sq.animate(run_time=1).set_color(RED), Wait(1 / FPS))))(*_next_to()),
    "n_ii_admit_still": lambda: (lambda sq, dot: scene(dot, sq, timeline=Sequential(
        sq.animate(run_time=1).set_color(RED), Wait(1 / FPS))))(*mover()),
    "n_i_fadeout_still": lambda: (lambda sq, dot: scene(dot, sq, timeline=Sequential(
        FadeOut(sq, run_time=1), Wait(1 / FPS))))(*_next_to()),
}


def _target_follows():
    dot = keyed(Dot(C.RIGHT * 2), "dot")
    sq = keyed(Square(0.5).move_to(C.LEFT * 2), "sq")
    circ = keyed(Circle(0.4), "circ")
    circ.always.next_to(dot, C.UP)
    return scene(dot, sq, timeline=Sequential(ReplacementTransform(sq, circ, run_time=1), Wait(1 / FPS)))


# the release draws these as the freeze does too (live and held agree), where this side's frames
# are not read point for point (a reveal's trim, a morph's own node)
BUILT = {
    "n_i_create_still": lambda: (lambda sq, dot: scene(dot, sq, timeline=Sequential(Create(sq, run_time=1))))(
        *_next_to()),
    "n_i_replace_given_still": lambda: (lambda sq, dot: scene(dot, sq, timeline=Sequential(ReplacementTransform(
        sq, Circle(0.4).move_to(C.RIGHT * 2), run_time=1))))(*_next_to()),
    "n_i_replace_target_follows_still": _target_follows,
}


def apart(case) -> float:
    """How far the release's live frames are from its held ones (box and paint, every frame,
    every watched object), or 1 where presence or the members differ."""
    out = 0.0
    for lives, helds in zip(case["frames"], case["held"], strict=True):
        for live, held in zip(lives, helds, strict=True):
            if live[2:] != held[2:]:
                return 1.0
            out = max(out, float(np.max(np.abs(np.r_[live[0], live[1]] - np.r_[held[0], held[1]]))))
    return out


def drawn(ev, key, k) -> tuple:
    p = ev.points(key, k)
    return [*p[:, :2].min(axis=0), *p[:, :2].max(axis=0)], ev.style(key, k), ev.visible(key, k)


@pytest.mark.parametrize("case", sorted(NARROWING))
def test_a_follow_on_copies_that_draws_as_the_freeze_builds_and_is_the_releases_frame(pld_ir, tmp_path, case):
    """Neither predicate holds (the play writes the square's paint, the follow its place, and
    the dot is still): the copies' follow puts back what is there, so the freeze is Manim's
    frame, every frame of the play and the one after it: box, paint and presence."""
    want = release()[case]
    ev = golden.Evaluated(pld_ir, NARROWING[case](), tmp_path)
    assert len(want["frames"]) == FPS + 1
    assert apart(want) <= 1e-9  # the release's own: the copies' follow changes nothing
    for k, (rec,) in enumerate(want["frames"]):
        box, style, present = drawn(ev, "sq", k)
        assert present == rec[2], k
        if present:
            assert box == pytest.approx(rec[0], abs=1e-6), k
            assert list(style) == pytest.approx(rec[1], abs=1e-4), k


@pytest.mark.parametrize("case", sorted(BUILT))
def test_a_follow_on_copies_the_release_draws_as_the_freeze_builds(case):
    assert apart(release()[case]) <= 1e-9
    BUILT[case]().to_wire()


@pytest.mark.parametrize("case", ["n_i_refuse_shift", "n_ii_refuse_moving", "n_i_indicate_still"])
def test_where_the_release_draws_other_than_the_freeze_the_follow_is_refused(case):
    """The release's live and held frames part here: the boundary refuses each."""
    assert apart(release()[case]) >= 0.04
    sq, dot = _next_to() if case != "n_ii_refuse_moving" else mover()
    play = {"n_i_refuse_shift": lambda: Sequential(sq.animate(run_time=1).shift(C.RIGHT)),
            "n_ii_refuse_moving": lambda: Parallel(sq.animate(run_time=1).set_color(RED),
                                                   dot.animate(run_time=1).shift(C.RIGHT * 2)),
            "n_i_indicate_still": lambda: Sequential(Indicate(sq, run_time=1))}[case]
    refused(scene(dot, sq, timeline=play()))


def test_i_the_play_writes_the_channel_the_follow_writes():
    sq, dot = _next_to()
    text = refused(scene(dot, sq, timeline=Sequential(sq.animate(run_time=1).shift(C.RIGHT))))
    assert re.search(r"\.animate\.shift\(\.\.\.\) itself writes <Square key='sq'>'s translation, in the place and "
                     r"shape "
                     r"the follow writes over on the copy each frame\.", text), text


def test_ii_what_the_follow_reads_is_written_over_the_play():
    sq, dot = mover()
    text = refused(scene(dot, sq, timeline=Parallel(sq.animate(run_time=1).set_color(RED),
                                                    dot.animate(run_time=1).shift(C.RIGHT * 2))))
    assert re.search(r"The follow reads <Dot key='dot'>'s translation, which "
                     r"<Dot key='dot'>\.animate\.shift\(\.\.\.\) at "
                     r"test_play_copies\.py:\d+ writes while the play may run\.", text), text


def test_ii_a_writer_ordered_before_the_play_leaves_what_it_reads_still():
    sq, dot = mover()
    scene(dot, sq, timeline=Sequential(dot.animate(run_time=1).shift(C.RIGHT * 2),
                                       sq.animate(run_time=1).set_color(RED))).to_wire()


def test_ii_the_scene_s_time_changes_over_the_play():
    from palladion import expr as X

    sq = keyed(Square(0.5), "sq")
    sq.always.set_x(X.time())
    text = refused(scene(sq, timeline=Sequential(sq.animate(run_time=1).set_color(RED))))
    assert "The follow reads the scene's time, which changes over the play." in text, text


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_a_refused_compile_leaves_nothing_behind(clock):
    """The refusal is asked at emit, after the plan's declarations: a refused compile leaves no
    hold, declaration or plan state, so the scene's next compile is its first's, byte for byte."""
    sq, dot = _next_to()
    remedy = Sequential(SuspendUpdating(sq), sq.animate(run_time=1).shift(C.RIGHT), ResumeUpdating(sq))
    s = scene(dot, sq, clock=clock, timeline=remedy)
    first = s.to_wire()
    s.timeline = Sequential(sq.animate(run_time=1).shift(C.RIGHT))
    refused(s)
    s.timeline = remedy
    assert s.to_wire() == first


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_a_play_no_frame_shows_past_its_start_is_asked_as_any_other(clock):
    """A play no longer than a frame builds only by its class's row, as any other play does: the
    release draws it at its first frame only, from its copies as made, where live and held agree
    for a 0.025 s shift, one with its input moving in it, and a shift of exactly a frame, but this
    build does not work out that first frame from CE's copies, so each is refused as a longer play
    of it is (a loss this build takes where Manim's frames are right); a hair over a frame shows a
    second frame inside the play, where they part (`c_hair_over_a_frame_shift`)."""
    for case in ("c_brief_shift", "c_brief_moving_input", "c_one_frame_shift"):
        assert apart(release()[case]) <= 1e-9, case
    assert apart(release()["c_hair_over_a_frame_shift"]) >= 0.5
    for run_time in (0.025, 1 / FPS):
        sq, dot = _next_to()
        refused(scene(dot, sq, clock=clock, timeline=Sequential(sq.animate(run_time=run_time).shift(C.RIGHT),
                                                                Wait(1 / FPS))))
    sq, dot = mover()
    refused(scene(dot, sq, clock=clock, timeline=Sequential(Parallel(sq.animate(run_time=0.025).set_color(RED),
                                                                     dot.animate(run_time=0.025).shift(C.RIGHT * 2)),
                                                            Wait(1 / FPS))))
    sq, dot = _next_to()
    refused(scene(dot, sq, clock=clock, timeline=Sequential(sq.animate(run_time=1 / FPS + 1e-6).shift(C.RIGHT))))


WHOLE_CHANGES = {
    "shift": lambda d: d.animate(run_time=1).shift(C.UP),
    "indicate": lambda d: Indicate(d, run_time=1),
    "move_to": lambda d: d.animate(run_time=1).move_to(C.RIGHT * 2),
    "next_to": lambda d: d.animate(run_time=1).next_to(C.RIGHT * 2, C.UP),
    "align_to": lambda d: d.animate(run_time=1).align_to(C.RIGHT * 2, C.LEFT),
    "to_edge": lambda d: d.animate(run_time=1).to_edge(C.LEFT),
    "to_corner": lambda d: d.animate(run_time=1).to_corner(C.UP + C.LEFT),
    "set_x": lambda d: d.animate(run_time=1).set_x(2.0),
    "set_y": lambda d: d.animate(run_time=1).set_y(1.0),
    "set_z": lambda d: d.animate(run_time=1).set_z(0.5),
    "scale": lambda d: d.animate(run_time=1).scale(2.0),
    "FadeToColor": lambda d: FadeToColor(d, RED, run_time=1),
    "set_color": lambda d: d.animate(run_time=1).set_color(RED),
    "set_fill": lambda d: d.animate(run_time=1).set_fill(RED, opacity=0.5),
    "set_stroke": lambda d: d.animate(run_time=1).set_stroke(RED, width=2),
    "set_opacity": lambda d: d.animate(run_time=1).set_opacity(0.5),
    "fade": lambda d: d.animate(run_time=1).fade(0.5),
}


# changes the number's glyph slots do not serve (`tex/changing.py`), refused there before the copies are asked
GLYPH_REFUSED = {"FadeToColor", "fade", "set_fill", "set_stroke"}


@pytest.mark.parametrize("change", sorted(WHOLE_CHANGES))
def test_a_still_following_number_changed_as_a_whole_builds(change):
    """The release's `set_value` restates the copy's own place, height-read size and style
    (numbers.py:296, :140, :308): each family of change made to the number as a whole draws
    as the freeze (`c_number_<change>`: live and held agree), so the copies refuse none of
    them; those the number's glyph slots do not serve stay refused there."""
    assert apart(release()[f"c_number_{change}"]) <= 1e-9
    with _numbers():
        d, top, t = _following("DecimalNumber")
        s = scene(top, t, timeline=Sequential(WHOLE_CHANGES[change](d)))
        if change in GLYPH_REFUSED:
            with pytest.raises(NotImplementedError, match="animates the glyphs of <DecimalNumber>"):
                s.to_wire()
        else:
            s.to_wire()


def test_a_still_following_number_rotated_is_refused():
    """A turn is no change `set_value` restates (it reads the size from the height): refused,
    as are a stretch and any method off the measured list."""
    with _numbers():
        d, top, t = _following("DecimalNumber")
        refused(scene(top, t, timeline=Sequential(d.animate(run_time=1).rotate(0.5))))


def _s06(cleared: bool, moving: bool = False, clock=None):
    """ladderval-u1c02-elimination S06_Singular.py:149's shape: three numbers following a tracker,
    after its slide, each morphed to a digit in one play (Manim's `Transform`, written here
    `ReplacementTransform`); with `cleared`, their updaters cleared first, as that scene does;
    with `moving`, the tracker moving over the play."""
    from palladion.tex import DecimalNumber, MathTex

    c = keyed(ValueTracker(11.0), "c")
    nums = [DecimalNumber(c.live.get_value(), num_decimal_places=1),
            DecimalNumber(c.live.get_value(), num_decimal_places=1).shift(C.LEFT * 3),
            DecimalNumber(c.live.get_value() - 3, num_decimal_places=1).shift(C.LEFT * 3 + C.DOWN)]
    play = [ReplacementTransform(n, MathTex(digit).move_to(n), run_time=0.8) for n, digit in zip(nums, "303")]
    if moving:
        play.append(c.animate(run_time=0.8).set_value(1.0))
    before = [ClearUpdaters(n) for n in nums] if cleared else []
    return scene(c, *nums, clock=clock,
                 timeline=Sequential(c.animate(run_time=1).set_value(3.0), *before, Parallel(*play), Wait(1)))


@pytest.mark.parametrize("cleared,clock", [(True, None), (False, None), (False, "manim")],
                         ids=["cleared", "running", "running-manim"])  # no updater item on Manim's clock
def test_a_still_following_number_morphed_builds_cleared_and_is_refused_running(cleared, clock):
    """As the owner's scene writes it (its numbers' updaters cleared before the morph), the
    release draws the play as the freeze does (`c_number_*_s06_cleared`: live and held agree,
    every frame and after it), and it builds. With the updaters left running the release cannot
    draw it at all: each start copy's `set_value` re-lays the digits the morph aligned to its
    target, and the interpolation raises (`c_number_*_s06`). No row draws a number morphed into
    a MathTex, so it is refused by name, the tracker still or moving over the morph."""
    rows = release()
    for name in ("transform", "replacement"):
        assert apart(rows[f"c_number_{name}_s06_cleared"]) <= 1e-9
        assert rows[f"c_number_{name}_s06"]["raises"].startswith("ValueError: operands could not be broadcast")
    if cleared:
        with _numbers():
            _s06(True, clock=clock).to_wire()
        return
    for moving in (False, True):
        with _numbers():
            text = unmodelled(_s06(False, moving=moving, clock=clock))
        assert "ReplacementTransform's copies" in text and "this play draws a DecimalNumber of" in text, text


GROUP_FORMS = ("In Manim, .animate makes this target at its line, before the group begins and suspends the object, so "
               "Manim's own frame follows during the play, and the remedy freezes it there. Written as ApplyMethod, "
               "the target is made as the group begins, once it has suspended the object, so Manim's frame is the "
               "play alone already, and the remedy leaves it so.")


@pytest.mark.parametrize("clock", CLOCKS, ids=["default", "manim"])
def test_a_group_member_s_refusal_says_what_the_remedy_changes_for_either_manim_form(clock):
    """Inside an AnimationGroup, which suspends its members' objects as it begins, Manim's
    ApplyMethod form of the play makes its target after that and draws the play alone, its
    `.animate` form before and follows: the text says so (the composition golden's
    AnimationGroup row is the ApplyMethod form). Beside the play in a Parallel, no group
    suspends the object first, and the text does not."""
    def text(group) -> str:
        sq, dot = mover()
        # under Manim's clock a member shorter than its play is refused first, by G1
        # (`test_a_refusal_the_suspension_remedy_would_meet_comes_before_the_copies_refusal`)
        return refused(scene(dot, sq, clock=clock, timeline=Sequential(group(
            sq.animate(run_time=0.5 if clock is None else 1).set_fill(opacity=0.5),
            dot.animate(run_time=1).shift(C.RIGHT * 2)))))

    assert GROUP_FORMS in text(AnimationGroup)
    assert "ApplyMethod" not in text(Parallel)


# -- the fail-closed boundaries: main's silent wrong frames --------------------------------------

def _fade_transform_scene(cls, carrier: str, remedy: bool = False):
    import palladion

    a = keyed(Square(0.5).shift(C.LEFT * 2), "a")
    b = keyed(Circle(0.4).shift(C.RIGHT * 2), "b")
    (b if carrier == "b" else a).always.set_opacity(0.8)
    play = getattr(palladion, cls)(a, b, run_time=1)
    held = b if carrier == "b" else a
    return scene(a, timeline=Sequential(SuspendUpdating(held), play, ResumeUpdating(held)) if remedy else
                 Sequential(play))


UNMODELLED_FIX = "No form of this play on an object or target that carries an updater builds yet."


def unmodelled(s) -> str:
    with pytest.raises(DiagnosticError) as got:
        s.to_wire()
    assert got.value.code == "PLAY_COPIES_UNMODELLED", str(got.value)
    assert registry()["PLAY_COPIES_UNMODELLED"].fix == UNMODELLED_FIX
    text = str(got.value)
    assert text.endswith(f"Fix: {UNMODELLED_FIX}")
    return text


@pytest.mark.parametrize("remedy", [False, True], ids=["live", "suspended"])
@pytest.mark.parametrize("carrier", ["a", "b"])
@pytest.mark.parametrize("cls", ["FadeTransform", "FadeTransformPieces"])
def test_a_fade_transform_of_a_follower_is_refused_until_a_row_places_it(cls, carrier, remedy):
    """FadeTransform draws `Group(mobject, target.copy())` (transform.py:846) from copies that
    run what they carry; the release draws a target following a constant opacity opaque from
    the play's first frame where its copies are born live, faded in where held
    (`x_fade_transform_target_follows`, `x_fade_transform_pieces_target_follows`). No row
    places these copies, suspended or not (a suspended target's ghost travels from the source
    in Manim, faded in at the target here): refused by name, no form of the play building
    yet, wherever the object or its target carries an updater."""
    row = release()[f"x_{'fade_transform' if cls == 'FadeTransform' else 'fade_transform_pieces'}_target_follows"]
    assert apart(row) > 0.1
    text = unmodelled(_fade_transform_scene(cls, carrier, remedy=remedy))
    assert f"{cls} at" in text and f"has not compared the copies {cls} makes with Manim CE" in text


@pytest.mark.parametrize("cls", ["FadeTransform", "FadeTransformPieces"])
def test_a_fade_transform_of_an_object_with_a_stepped_updater_is_refused(cls):
    """An `add_updater` callback is run on the copies as an `.always` is
    (`x_fade_transform_pieces_stepped`: the ending copy undoes the ghost's fill fade): the same
    refusal, whatever the updater."""
    import palladion

    assert apart(release()["x_fade_transform_pieces_stepped"]) > 0.1
    a = keyed(Square(0.5).shift(C.LEFT * 2), "a")
    b = keyed(Circle(0.4).shift(C.RIGHT * 2), "b")
    a.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
    text = unmodelled(scene(a, timeline=Sequential(getattr(palladion, cls)(a, b, run_time=1))))
    assert "attached at test_play_copies.py:" in text


def _copied_follower(remedy: bool = False, resumed: bool = False):
    a = keyed(Square(0.5).shift(C.LEFT * 2), "a")
    a.always.set_opacity(0.8)
    if resumed:  # suspended and resumed on the original, before the copy
        a.suspend_updating()
        a.resume_updating()
    b = keyed(a.copy().shift(C.RIGHT * 4), "b")
    play = FadeOut(b, run_time=1)
    return scene(a, b, timeline=around(b, play) if remedy else Sequential(play))


def test_a_copy_of_a_follower_carries_the_follow_and_is_refused_under_its_fade():
    """Manim's `copy` keeps the updater list, so the copy's fade is drawn from copies that
    restore its opacity each frame (`x_copy_of_follower_fadeout`: live and held apart, 0.80):
    the copy carries the attachment, bound to it, and is refused by name; the remedy builds."""
    assert apart(release()["x_copy_of_follower_fadeout"]) > 0.5
    text = refused(_copied_follower())
    assert "<Square key='b'>.always.set_opacity(...)" in text, text
    _copied_follower(remedy=True).to_wire()


def test_a_copy_of_a_follower_resumed_before_the_copy_is_live_as_manims():
    """Manim's copy keeps the updating flag as it stands (live, the original resumed), not the
    calls that set it: the copy's fade is drawn from copies that run its follow
    (`x_copy_of_resumed_follower_fadeout`, as `x_copy_of_follower_fadeout`), refused by name; the
    copy read as suspended was a silent frame. The remedy builds."""
    assert apart(release()["x_copy_of_resumed_follower_fadeout"]) > 0.5
    text = refused(_copied_follower(resumed=True))
    assert "<Square key='b'>.always.set_opacity(...)" in text, text
    _copied_follower(remedy=True, resumed=True).to_wire()


def test_a_one_frame_play_drawn_from_its_starting_copy_as_its_follow_leaves_it_is_refused():
    """A play no frame shows past its start still draws that start, from its starting copy
    after the copy's updaters ran (scene.py:1691-1694): FadeIn's faded copy is put back at 0.8
    by the follow (`x_one_frame_fadein_opacity`), where this build starts the fade at 0.
    Refused by name; a one-frame shift's starting copy carries nothing and still builds
    (`c_one_frame_shift`)."""
    want = release()["x_one_frame_fadein_opacity"]
    assert want["frames"][0][0][1][3] == pytest.approx(0.8) and want["held"][0][0][1][3] == pytest.approx(0.0)
    sq, t = opacity_follower(0.8)
    refused(scene(sq, t, timeline=Sequential(FadeIn(sq, run_time=1 / FPS))))


def _stepped_fill_group(remedy: bool):
    sq = keyed(Square(0.5), "sq")
    sq.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
    group = AnimationGroup(sq.animate(run_time=1).set_fill(opacity=0))
    return scene(sq, timeline=around(sq, group) if remedy else Sequential(group))


def test_a_stepped_updater_on_a_group_members_target_made_at_its_line_is_refused(pld_ir, tmp_path):
    """Inside an AnimationGroup the `.animate` target is made at the play's line, before the
    group suspends the square, and its copy runs the `add_updater` callback every frame
    (`x_group_member_stepped_fill`: the fill held at 0.8 live, faded where suspended first),
    where this build's step is frozen over the group: refused by name. The remedy, as the
    refusal words it, builds and draws the release's suspended frames over the play. (The frame
    at the resume is the stepped emitter's: Manim's resume calls the callback at once, which
    this build's step does from the next frame; not this refusal's.)"""
    want = release()["x_group_member_stepped_fill"]
    assert apart(want) > 0.5
    text = refused(_stepped_fill_group(False))
    assert "a member of a group that suspends <Square key='sq'>" in text
    ev = golden.Evaluated(pld_ir, _stepped_fill_group(True), tmp_path)
    for k, (rec,) in enumerate(want["held"][:FPS]):
        assert drawn(ev, "sq", k)[1][3] == pytest.approx(rec[1][3], abs=1e-6), k


class _MyFade(FadeOut):
    """An author's subclass of FadeOut that changes nothing."""


def test_an_authors_subclass_that_changes_nothing_is_not_its_base():
    """An author's subclass of FadeOut that changes nothing (`x_subclass_fadeout`: the copies
    restore a constant opacity each frame, 0.80) is not FadeOut: Manim draws it from what its own
    code does with the copies, which no CE row records, so it is refused by name, naming FadeOut
    as the nearest of the SDK's classes it derives from."""
    assert apart(release()["x_subclass_fadeout"]) > 0.5
    sq, _ = opacity_follower(0.8)
    text = unmodelled(scene(sq, timeline=Sequential(_MyFade(sq, run_time=1))))
    assert "_MyFade at" in text and "_MyFade is an author's subclass of FadeOut" in text


def test_the_sdks_alias_of_apply_matrix_is_refused_as_apply_matrix():
    """`MatrixTransform` is the SDK's name for Manim's ApplyMatrix, whose made target's copy
    the place follow moves back each frame (`x_apply_matrix_place`, 2.0)."""
    from palladion import MatrixTransform

    assert apart(release()["x_apply_matrix_place"]) > 1.0
    sq, dot = mover()
    assert "MatrixTransform at" in refused(scene(dot, sq, timeline=Sequential(
        MatrixTransform([[0, -1], [1, 0]], sq, run_time=1))))


def test_a_class_no_row_places_is_refused_where_its_object_carries_a_follow():
    """Unknown is not empty: a play of a class of the vocabulary (`ManimAnimation`) no row
    places is refused by name where its object's family carries an updater, the copies it makes
    being unknown (no release row decides it: none exists), and no form of it builds yet: the
    suspension is not proved to draw as Manim does for a class with no row. An author's own play on the
    timeline's `Animation`, which draws its `changes()` alone, is not Manim's base `Animation`
    either (`manim_class`): refused the same way, naming Animation as the nearest SDK class."""
    from palladion.animation._base import ManimAnimation
    from palladion.timeline.animation import Change

    def glow(base):
        return type("Glow", (base,), {"changes": lambda self: [Change(n, "opacity", lambda p, cur: (p,))
                                                                 for n in self.subjects()]})

    for base in (ManimAnimation, Animation):
        sq, _ = opacity_follower(0.8)
        text = unmodelled(scene(sq, timeline=Sequential(glow(base)(sq, run_time=1))))
        assert "Glow at" in text and "Glow is an author's subclass of Animation" in text


def test_a_play_nested_in_a_play_is_refused_where_what_it_holds_carries_a_follow():
    """A Parallel inside a Parallel: the leaves inside it are not placed, so a fade of an
    opacity follower there (which the release draws from copies restoring the opacity each
    frame, `x_subclass_fadeout`'s FadeOut, 0.80) is refused by name."""
    sq, _ = opacity_follower(0.8)
    dot = keyed(Dot(C.LEFT * 2), "dot")
    assert apart(release()["x_subclass_fadeout"]) > 0.5
    text = refused(scene(sq, dot, timeline=Parallel(Parallel(FadeOut(sq, run_time=1),
                                                             dot.animate(run_time=1).shift(C.RIGHT)), Wait(1))))
    assert "the copies the plays inside Parallel make" in text


def test_a_followed_object_the_timeline_steps_varies_over_every_later_play():
    """`AddUpdater(dot, ...)` steps the dot each frame from its instant: the square's copies
    under its own recolour follow the moving dot (`x_added_updater_moves_input`, 0.93),
    refused by name (ii)."""
    from palladion import AddUpdater

    assert apart(release()["x_added_updater_moves_input"]) > 0.5
    sq, dot = mover()
    text = refused(scene(dot, sq, timeline=Sequential(Wait(0.5), AddUpdater(dot, lambda m, dt: m.shift(C.RIGHT * dt)),
                                                     sq.animate(run_time=1).set_color(RED))))
    assert "an updater steps each frame" in text


@pytest.mark.parametrize("where", ["timeline", "handle"])
def test_an_updater_stepping_what_a_follow_does_not_read_leaves_it_still(pld_ir, tmp_path, where):
    """An updater on the dot that writes its fill steps no input of the square's place follow:
    the dot's place is still, and the square's recolour is the release's (`n_ii_admit_still`,
    the same square beside a dot that does not move), on the timeline (`AddUpdater`) or the
    handle alike. Only what the updater's trace writes varies."""
    from palladion import AddUpdater

    sq, dot = mover()
    fill = lambda m: m.set_fill(opacity=0.5)  # noqa: E731
    if where == "handle":
        dot.add_updater(fill)
    kids = [AddUpdater(dot, fill)] if where == "timeline" else []
    ev = golden.Evaluated(pld_ir, scene(dot, sq, timeline=Sequential(
        *kids, sq.animate(run_time=1).set_color(RED), Wait(1 / FPS))), tmp_path)
    for k, (rec,) in enumerate(release()["n_ii_admit_still"]["frames"]):
        box, style, _ = drawn(ev, "sq", k)
        assert box == pytest.approx(rec[0], abs=1e-6) and style[:3] == pytest.approx(rec[1][:3], abs=1e-6), k


def _cleared_then_new(remedy: bool):
    sq, dot = keyed(Square(0.5), "sq"), keyed(Dot(C.LEFT * 2), "dot")
    if remedy:  # the cleared call made once, as the refusal words it
        sq.move_to(dot)
    else:
        sq.always.move_to(dot)
        sq.clear_updaters()
    sq.always.set_opacity(0.8)
    return scene(dot, sq, timeline=Sequential(dot.animate(run_time=1).shift(C.RIGHT * 2), Wait(1 / FPS)))


def test_a_follow_cleared_before_a_later_one_is_stopped_and_its_plain_call_draws_the_release(pld_ir, tmp_path):
    """Manim's clear stops the place follow, so the square stays while the dot moves, the
    later opacity follow going on (`x_cleared_then_new_follow`): this build's expression of
    the cleared follow would go on following, refused by name; the plain call the text names
    builds and draws the release's square every frame."""
    want = release()["x_cleared_then_new_follow"]
    with pytest.raises(DiagnosticError) as got:
        _cleared_then_new(False).to_wire()
    assert got.value.code == "FOLLOW_STOPPED"
    assert "attached after the clear, goes on in Manim" in str(got.value)
    ev = golden.Evaluated(pld_ir, _cleared_then_new(True), tmp_path)
    for k, (rec,) in enumerate(want["frames"]):
        box, style, _ = drawn(ev, "sq", k)
        assert box == pytest.approx(rec[0], abs=1e-6), k
        assert style[3] == pytest.approx(rec[1][3], abs=1e-6), k


def test_a_still_following_number_flipped_is_refused():
    """A negative scale flips the copy, and the copies' rebuilt digits are upright
    (`x_number_scale_negative`, 0.41): not a change made as a whole."""
    assert apart(release()["x_number_scale_negative"]) > 0.1
    with _numbers():
        d, top, t = _following("DecimalNumber")
        refused(scene(top, t, timeline=Sequential(d.animate(run_time=1).scale(-1))))


def test_a_refusal_the_suspension_remedy_would_meet_comes_before_the_copies_refusal():
    """The copies' refusal names a suspension, which leaves the play as it is; a check that
    refuses the play itself comes first, so the refusal raised last names a remedy that builds.
    Under Manim's clock a play shorter than its group on a follower is refused by G1 whether
    suspended or not (compile.py `_guard`), and so is the plain form."""
    sq, dot = mover()
    other = keyed(Square(0.5), "other")
    with pytest.raises(NotImplementedError) as got:
        scene(dot, sq, other, clock="manim", timeline=Sequential(Parallel(
            Indicate(sq, run_time=0.5), Indicate(other, run_time=1)))).to_wire()
    assert not isinstance(got.value, DiagnosticError) and "Give `Indicate` its play's run time" in str(got.value)
    sq, dot = mover()
    other = keyed(Square(0.5), "other")  # with G1's remedy taken, the copies' refusal, and its remedy builds
    refused(scene(dot, sq, other, clock="manim", timeline=Sequential(Parallel(
        Indicate(sq, run_time=1), Indicate(other, run_time=1)))))
    sq, dot = mover()
    other = keyed(Square(0.5), "other")
    scene(dot, sq, other, clock="manim", timeline=Sequential(SuspendUpdating(sq), Parallel(
        Indicate(sq, run_time=1), Indicate(other, run_time=1)), ResumeUpdating(sq))).to_wire()


# -- a suspension's hold into a later play, and a constant put back at a resume -----------------

HELD_FIX = "No form of this span builds while what the follow reads may move before that play; it builds where nothing does."
CONSTANT_FIX = "No form of a play that changes a property a constant .always sets builds yet."


def coded(s, code: str, fix: str) -> str:
    with pytest.raises(DiagnosticError) as got:
        s.to_wire()
    assert got.value.code == code, str(got.value)
    assert registry()[code].fix == fix
    text = str(got.value)
    assert text.endswith(f"Fix: {fix}")
    return text


def _held_into(moves: bool, member: bool, resume: bool = False):
    """The square's place follow held by `SuspendUpdating`, the dot moved (or recoloured), then
    the square's own shift: a root child after the dot's play, or (`member`) the second member of
    one `Succession` with it."""
    from palladion.timeline import Succession

    sq, dot = mover()
    first = dot.animate(run_time=1).shift(C.RIGHT) if moves else dot.animate(run_time=1).set_color(RED)
    shift = sq.animate(run_time=1).shift(C.UP)
    plays = [Succession(first, shift)] if member else [first, *([ResumeUpdating(sq)] if resume else []), shift]
    return scene(dot, sq, timeline=Sequential(SuspendUpdating(sq), *plays, Wait(0.5)))


def _frames(want):
    """`(frame, record)` of an `every` row: each 1 s play's frames j = 0 .. 29, then what the
    frame after the last play shows."""
    recs = want["frames"]
    plays = (len(recs) - 1) // (FPS + 1)
    return [(i * FPS + j, recs[i * (FPS + 1) + j][0]) for i in range(plays) for j in range(FPS)] + \
        [(plays * FPS, recs[-1][0])]


def _succession_frames(want):
    """`(frame, record)` of an `every` row whose first play is a 2 s `Succession`: its frames
    j = 0 .. 59 and the one after it (the wait after it records one frame, left out)."""
    return [(j, want["frames"][j][0]) for j in range(2 * FPS + 1)]


@pytest.mark.parametrize("member", [False, True], ids=["root", "member"])
def test_a_hold_into_a_later_play_of_what_it_holds_is_refused_where_the_follow_moves(member):
    """Manim holds the square through the dot's move, starts the square's own shift from the held
    place, and follows again at its finish (`z_hold_split_at_writer`; as one `Succession`, the
    shift begun at its hand-off, `z_held_into_succession_member`). The engine cannot feed a play
    from a hold and drop the hold after it: refused by name, at the shift. No other form draws
    Manim's frames: a resume before the shift leaves its target's copy following, refused on its
    copies."""
    if member:
        want = dict(_succession_frames(release()["z_held_into_succession_member"]))
    else:
        want = dict(_frames(release()["z_hold_split_at_writer"]))
    assert want[FPS - 1][0][:2] == pytest.approx([-2.25, -0.25], abs=1e-6)  # held through the dot's move
    assert want[FPS + MID][0][1] > -0.25 and want[2 * FPS][0][0] == pytest.approx(-1.25, abs=1e-6)
    text = coded(_held_into(True, member), "FOLLOW_HELD_INTO_PLAY", HELD_FIX)
    assert "starts the play from it, and runs the follow again at the play's finish" in text
    assert "The follow reads <Dot key='dot'>'s translation, which <Dot key='dot'>.animate.shift(...)" in text
    assert "writes before that play" in text
    if not member:
        refused(_held_into(True, member, resume=True))


@pytest.mark.parametrize("member", [False, True], ids=["root", "member"])
def test_a_hold_of_a_still_follow_into_a_later_play_is_manims_frames(pld_ir, tmp_path, member):
    """The same span with the dot recoloured, not moved: the follow's value is the held one up to
    the shift, and every frame is Manim's (`z_hold_still_into_writer`,
    `z_held_still_into_succession_member`)."""
    ev = golden.Evaluated(pld_ir, _held_into(False, member), tmp_path)
    frames = _succession_frames(release()["z_held_still_into_succession_member"]) if member else \
        _frames(release()["z_hold_still_into_writer"])
    for k, rec in frames:
        assert drawn(ev, "sq", k)[0] == pytest.approx(rec[0], abs=1e-6), k


def test_a_hold_over_a_succession_whose_later_member_suspends_the_follower_is_manims_frames(pld_ir, tmp_path):
    """A `Succession` begins its members one at a time, so its recolour of the square suspends it
    only from the hand-off; the span's hold, not the recolour's freeze, keeps the square's place
    through the dot's move, and the follow shows again at the Succession's finish
    (`z_held_over_succession_recolour`)."""
    from palladion.timeline import Succession

    sq, dot = mover()
    s = scene(dot, sq, timeline=Sequential(SuspendUpdating(sq), Succession(
        dot.animate(run_time=1).shift(C.RIGHT), sq.animate(run_time=1).set_color(RED)), Wait(0.5)))
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    frames = _succession_frames(release()["z_held_over_succession_recolour"])
    assert dict(frames)[FPS - 1][0][:2] == pytest.approx([-2.25, -0.25], abs=1e-6)
    for k, rec in frames:
        assert drawn(ev, "sq", k)[0] == pytest.approx(rec[0], abs=1e-6), k


@pytest.mark.parametrize("form", ["own", "span"])
def test_a_play_of_what_a_constant_follow_sets_is_refused_where_a_resume_puts_it_back(form):
    """Manim's resume runs the square's `set_opacity(0.8)` again, so its fade to 0 is undone at
    the span's resume (`z_constant_restored_at_resume`), and with the square suspended first at
    the play's finish (`x_constant_restored_by_finish`'s held frames); unsuspended, its copies
    hold it at 0.8 throughout (the row's live frames). This build keeps the play's 0. Refused by
    name in either form, ahead of the copies' refusal, whose suspension remedy meets it."""
    own, span = release()["x_constant_restored_by_finish"], release()["z_constant_restored_at_resume"]
    assert all(r[0][1][3] == pytest.approx(0.8, abs=1e-6) for r in own["frames"])
    assert own["held"][MID][0][1][3] < 0.5 and own["held"][-1][0][1][3] == pytest.approx(0.8, abs=1e-6)
    assert span["frames"][-1][0][1][3] == pytest.approx(0.8, abs=1e-6)
    sq, t = opacity_follower(0.8)
    fade = sq.animate(run_time=1).set_opacity(0)
    text = coded(scene(sq, t, timeline=Sequential(fade, Wait(0.5)) if form == "own" else around(sq, fade)),
                 "FOLLOW_CONSTANT_RESTORED", CONSTANT_FIX)
    assert "sets it to a value that follows nothing" in text
    assert "at the play's finish" in text  # its own finish resumes it, inside the span too
    assert ("while the play itself suspends" if form == "own" else "while SuspendUpdating(<Square key='sq'>)") in text


def test_a_tracker_set_to_a_constant_and_played_under_its_suspension_is_refused():
    """The same for a number: `t.always.set_value(0.8)`, its value played to 0 between a
    suspension and a resume of it, is put back to 0.8 by Manim's resume."""
    t = keyed(ValueTracker(0.8), "t")
    sq = keyed(Square(0.5), "sq")
    t.always.set_value(0.8)
    sq.always.set_opacity(t.live.get_value())
    text = coded(scene(sq, t, timeline=Sequential(SuspendUpdating(t), t.animate(run_time=1).set_value(0),
                                                  ResumeUpdating(t), Wait(0.5))),
                 "FOLLOW_CONSTANT_RESTORED", CONSTANT_FIX)
    assert "value" in text


def test_a_constant_follow_faded_out_and_added_back_is_manims_frames(pld_ir, tmp_path):
    """Manim's resume at the fade's finish runs the call on the square while it is off, so an
    `Add` that brings it back draws it at 0.8 (`x_constant_faded_out_then_added`, suspended
    first, as the copies' remedy words it); this build draws the object's base there, 0.8 too,
    so a play that takes the object off is not refused for it, whatever comes after."""
    from palladion.animation import Add

    held = release()["x_constant_faded_out_then_added"]["held"]  # fade 0..29, off at 30, Add 31..45, after
    assert not held[FPS][0][2] and held[-1][0][1][3] == pytest.approx(0.8, abs=1e-6)
    sq, t = opacity_follower(0.8)
    ev = golden.Evaluated(pld_ir, scene(sq, t, timeline=Sequential(
        SuspendUpdating(sq), FadeOut(sq, run_time=1), ResumeUpdating(sq), Add(sq), Wait(0.5))), tmp_path)
    want = [(k, held[k][0]) for k in range(FPS)] + [(k, held[k + 1][0]) for k in range(FPS, FPS + MID)]
    for k, rec in want + [(len(ev.frames) - 1, held[-1][0])]:
        assert drawn(ev, "sq", k)[1][3] == pytest.approx(rec[1][3], abs=1e-6), k


def test_a_constant_follow_faded_out_and_faded_in_is_refused_on_the_fade_ins_copies():
    """Brought back by a FadeIn instead, the square is live again (the fade's finish resumed it),
    so the FadeIn's starting copy runs the call and holds it at 0.8 throughout
    (`x_constant_faded_out_then_faded_in`): the copies' refusal, as for any fade of it."""
    held = release()["x_constant_faded_out_then_faded_in"]["held"]  # fade 0..29, off at 30, FadeIn 31..60
    assert all(held[k][0][1][3] == pytest.approx(0.8, abs=1e-6) for k in range(FPS + 1, 2 * FPS + 2))
    sq, t = opacity_follower(0.8)
    refused(scene(sq, t, timeline=Sequential(SuspendUpdating(sq), FadeOut(sq, run_time=1), ResumeUpdating(sq),
                                             FadeIn(sq, run_time=1))))


def test_a_constant_follow_faded_out_under_its_suspension_builds():
    """A fade that takes the square off leaves nothing for the resume to draw: not refused (the
    remedy's frames are `f1_remedy_constant`'s, `test_the_remedy_of_a_constant_follow_builds`)."""
    sq, t = opacity_follower(0.8)
    scene(sq, t, timeline=around(sq, FadeOut(sq, run_time=1))).to_wire()


def test_a_constant_follow_cleared_before_the_play_is_not_put_back():
    """Cleared on the timeline before its play, the call is gone: no resume runs it again, so the
    play is not refused for it (a later wait meets the clear's own refusal, `FOLLOW_STOPPED`)."""
    sq, t = opacity_follower(0.8)
    scene(sq, t, timeline=Sequential(ClearUpdaters(sq), sq.animate(run_time=1).set_opacity(0))).to_wire()


# -- the plain rule: one record of what is attached; a play builds on its class's CE row --------

def test_the_placed_classes_are_the_releases_rows():
    """A class is placed only by a per-class row of the release's golden (`CE_ROWS`), each of
    which `test_the_consumption_table_is_the_releases` holds the model's row to."""
    rows = {k for k, v in release().items() if "class" in v}
    assert copies.CE_ROWS == rows - copies.UNMODELLED


def test_a_stepped_updater_added_on_the_timeline_is_read_from_the_one_record():
    """A callback the timeline adds (`AddUpdater`), with no updater on any handle, is in the
    scene's one record of what is attached, so the group member's target made at its line is
    refused as the handle's callback is (`x_group_member_added_stepped_fill`: the fill held at 0.8
    live, faded where suspended first)."""
    from palladion import AddUpdater

    assert apart(release()["x_group_member_added_stepped_fill"]) > 0.5
    sq = keyed(Square(0.5), "sq")
    text = refused(scene(sq, timeline=Sequential(
        AddUpdater(sq, lambda m: m.set_fill(opacity=0.8)), AnimationGroup(sq.animate(run_time=1).set_fill(opacity=0)))))
    assert "a member of a group that suspends <Square key='sq'>" in text


def test_a_one_frame_play_reversed_is_refused_as_unrecorded():
    """A play of one frame builds only by its class's row, as any other does: reversed, a FadeOut
    of one frame draws its first frame at progress 1 (`x_one_frame_reversed_fadeout`: 0.8, the
    follow on the faded copy undone by the reversal), and FadeOut's row was made unreversed:
    refused by name, no form of it building yet."""
    want = release()["x_one_frame_reversed_fadeout"]
    assert want["frames"][0][0][1][3] == pytest.approx(0.8, abs=1e-6)
    sq, t = opacity_follower(0.8)
    text = unmodelled(scene(sq, t, timeline=Sequential(FadeOut(sq, run_time=1 / FPS, reverse_rate_function=True))))
    assert ("FadeOut's copies with Manim CE only for reverse_rate_function=False, and this play has "
            "reverse_rate_function=True") in text


class _BackwardsFade(FadeOut):
    """An author's FadeOut whose rate function defaults to 1 - t (`x_one_frame_backwards_subclass`)."""

    def __init__(self, mobject, rate_func=lambda t: 1 - t, **kwargs):
        super().__init__(mobject, rate_func=rate_func, **kwargs)


def test_a_one_frame_play_of_an_authors_subclass_with_its_own_default_rate_is_refused():
    """The rate function is the one on the instance, never an author's constructor's default:
    an author's FadeOut whose rate defaults to 1 - t draws its one frame at progress 1, where the
    follow's 0.8 stands (`x_one_frame_backwards_subclass`), and is refused by name, as its own
    class, not FadeOut."""
    rec = release()["x_one_frame_backwards_subclass"]["frames"][0][0]
    assert rec[1][3] == pytest.approx(0.8, abs=1e-6)
    sq, t = opacity_follower(0.8)
    text = unmodelled(scene(sq, t, timeline=Sequential(_BackwardsFade(sq, run_time=1 / FPS))))
    assert "_BackwardsFade is an author's subclass of FadeOut" in text


def test_a_one_frame_play_at_a_lag_ratio_other_than_its_rows_is_refused():
    """A one-frame FadeOut of a group at lag ratio -0.5 starts its second member half way
    (`x_one_frame_negative_lag_fadeout`: that member, following a constant opacity, drawn at
    0.8): FadeOut's row was made at lag ratio 0, so the play is refused by name."""
    want = release()["x_one_frame_negative_lag_fadeout"]["frames"][0][0]
    assert want[1][3] == pytest.approx(0.8, abs=1e-6)
    a = keyed(Square(0.5).move_to(C.LEFT), "a")
    b = keyed(Square(0.5).move_to(C.RIGHT), "b")
    b.always.set_opacity(0.8)
    g = VGroup(a, b)
    text = unmodelled(scene(g, timeline=Sequential(FadeOut(g, lag_ratio=-0.5, run_time=1 / FPS))))
    assert "FadeOut's copies with Manim CE only for lag_ratio=0.0, and this play has lag_ratio=-0.5" in text


@pytest.mark.parametrize("given", ["rate_func", "lag_ratio", "reverse_rate_function", "suspend_mobject_updating",
                                   "remover", "introducer"])
def test_a_keyword_other_than_its_rows_is_refused(given):
    """Each of Manim's keywords the class's row was made with (`copies.PROVED`), read from the
    instance: any other value is refused by name, naming it."""
    from palladion.rate import linear

    value = {"rate_func": linear, "lag_ratio": 0.5, "reverse_rate_function": True,
             "suspend_mobject_updating": False, "remover": True, "introducer": True}[given]
    sq, t = opacity_follower(0.8)
    text = unmodelled(scene(sq, t, timeline=Sequential(Indicate(sq, run_time=1, **{given: value}))))
    assert "Indicate's copies with Manim CE only for" in text
    assert ("rate.there_and_back, and this play has another, linear" if given == "rate_func"
            else f"has {given}={value!r}") in text


def test_the_proved_keywords_are_the_releases():
    """`copies.PROVED` is each per-class row's own keywords as the release made it
    (`play_copies.json` `params`), Write's lag ratio the one counted from its square's one member,
    and Add's suspension what its begin does (the row's `suspends`), not the flag it reports."""
    rows = {k: v for k, v in release().items() if "class" in v and k in copies.CE_ROWS}
    assert set(rows) == set(copies.CE_ROWS)
    for name, row in rows.items():
        want = dict(copies.PROVED[name])
        if want["lag_ratio"] == copies._FROM_LENGTH:
            want["lag_ratio"] = min(4.0 / max(1.0, 1), 0.2)
        if name == "Add":
            assert row["params"]["suspend_mobject_updating"] and not row["suspends"]
            want["suspend_mobject_updating"] = True
        assert row["params"] == want, name


# the SDK's play of each placed class as its per-class row writes it (GrowArrow's object an Arrow)
ROW_PLAYS = {
    "_MethodAnimation": lambda sq: sq.animate.scale(1.5), "Indicate": lambda sq: Indicate(sq),
    "Rotate": lambda sq: P.Rotate(sq, angle=np.pi / 2, about_point=C.LEFT), "FadeIn": lambda sq: FadeIn(sq, shift=C.UP),
    "FadeOut": lambda sq: FadeOut(sq, shift=C.UP), "GrowFromCenter": lambda sq: P.GrowFromCenter(sq),
    "Create": lambda sq: Create(sq), "Uncreate": lambda sq: P.Uncreate(sq), "Write": lambda sq: Write(sq),
    "DrawBorderThenFill": lambda sq: P.DrawBorderThenFill(sq),
    "Homotopy": lambda sq: P.Homotopy(lambda x, y, z, t: (x + 0.4 * t * y, y, z), sq),
    "ApplyWave": lambda sq: P.ApplyWave(sq), "Wiggle": lambda sq: Wiggle(sq),
    "Rotating": lambda sq: Rotating(sq, angle=np.pi, about_point=C.LEFT, run_time=1),
    "ApplyPointwiseFunction": lambda sq: ApplyPointwiseFunction(lambda p: p + C.RIGHT, sq),
    "ApplyMatrix": lambda sq: P.ApplyMatrix([[1.0, 0.4], [0.0, 1.0]], sq),
    "FadeToColor": lambda sq: FadeToColor(sq, RED), "ScaleInPlace": lambda sq: P.ScaleInPlace(sq, 1.5),
    "MoveAlongPath": lambda sq: P.MoveAlongPath(sq, Line(C.LEFT, C.RIGHT + C.UP)),
    "Animation": lambda sq: Animation(sq), "Add": lambda sq: P.Add(sq),
    "ReplacementTransform": lambda sq: ReplacementTransform(sq, Circle(0.3).shift(C.RIGHT)),
    "TransformFromCopy": lambda sq: P.TransformFromCopy(Circle(0.3).shift(C.RIGHT), sq),
    "ClockwiseTransform": lambda sq: P.ClockwiseTransform(sq, Circle(0.3).shift(C.RIGHT)),
    "CounterclockwiseTransform": lambda sq: P.CounterclockwiseTransform(sq, Circle(0.3).shift(C.RIGHT)),
    "GrowFromPoint": lambda sq: P.GrowFromPoint(sq, C.LEFT), "GrowFromEdge": lambda sq: P.GrowFromEdge(sq, C.DOWN),
    "SpinInFromNothing": lambda sq: P.SpinInFromNothing(sq), "ShrinkToCenter": lambda sq: P.ShrinkToCenter(sq),
    "ApplyComplexFunction": lambda sq: P.ApplyComplexFunction(lambda z: z * 1j, sq),
    "ComplexHomotopy": lambda sq: P.ComplexHomotopy(lambda z, t: z + 0.4 * t, sq),
    "PhaseFlow": lambda sq: P.PhaseFlow(lambda p: np.array([1.0, 0.0, 0.0]), sq),
    "ShowPassingFlash": lambda sq: P.ShowPassingFlash(sq), "Unwrite": lambda sq: P.Unwrite(sq),
    "FocusOn": lambda sq: P.FocusOn(sq), "GrowArrow": lambda sq: P.GrowArrow(sq),
    "CyclicReplace": lambda sq: P.CyclicReplace(sq, Circle(0.3).shift(C.RIGHT)),
    "Swap": lambda sq: P.Swap(sq, Circle(0.3).shift(C.RIGHT))}


def test_each_placed_classs_default_keywords_are_its_rows():
    """The SDK's own classes default to the keywords their rows prove: a play of each, as the row
    writes it, is admitted (`copies.admits`) outside any group. (The SDK's Transform raises
    MANIM_IDIOM where it is made: it never plays.)"""
    sq = keyed(Square(0.5), "sq")
    arrow = P.Arrow(C.LEFT, C.RIGHT, buff=0)
    plays = {name: (lambda name, make: lambda: make(arrow if name == "GrowArrow" else sq))(name, make)
             for name, make in ROW_PLAYS.items()}
    assert set(plays) == set(copies.CE_ROWS) - {"Transform"}
    with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
        P.Transform(sq, Circle(0.3))
    wrong = {}
    for name, make in plays.items():
        play = make()
        got = (copies.manim_class(play), copies.admits(object(), play))
        if got != (name, None):
            wrong[name] = got
    assert not wrong, wrong


KEYWORD_ROWS = sorted(c["case"] for c in _cases()
                      if c.get("case", "").startswith(("s_", "s2_", "l_", "l2_", "l3_")))


def _keyword_row_scene(row):
    """The SDK's scene of a keyword row (`play_copies.py` `NON_SUSPENDING`, `LINEAR`): the class's row play,
    told not to suspend (`s_`, `s2_`, `l2_`) or at `rate_func=linear` (`l_`, `l2_`, `l3_`), over a square
    following a still dot's place, and a constant opacity besides on `s_`; `.animate` with a paint method
    on the paint shapes, FadeIn and FadeOut with no shift on `l3_`; each at the suspension and rate the
    release's play of the row had (its `played`). None where the SDK cannot make it."""
    from palladion import rate

    shape, name = row.split("_", 1)
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(P.Arrow(C.LEFT * 0.5, C.RIGHT * 0.5, buff=0) if name == "GrowArrow" else Square(0.5), "sq")
    sq.set_fill(WHITE, opacity=0.8)
    sq.always.move_to(dot)
    if shape == "s":
        sq.always.set_opacity(0.8)
    if name == "Transform":  # the SDK's raises MANIM_IDIOM where it is made: it never plays
        with pytest.raises(DiagnosticError, match="MANIM_IDIOM"):
            P.Transform(sq, Circle(0.3))
        return None
    if name == "_MethodAnimation" and row != "s__MethodAnimation":
        play = sq.animate.set_color(RED)
    elif shape == "l3":
        play = getattr(P, name)(sq)
    else:
        play = ROW_PLAYS[name](sq)
    played = release()[row]["played"][0]  # the keywords the release played the row with
    play.suspend_mobject_updating = played["suspend_mobject_updating"]
    play.rate_func = getattr(rate, played["rate_func"])
    more = [m for m in getattr(getattr(play, "group", None), "submobjects", ()) if m is not sq]
    return name, play, scene(dot, *([] if name == "FadeIn" else [sq]), *more, timeline=Sequential(play, Wait(1 / FPS)))


def _shape(tree) -> tuple:
    """A row's `played` tree (`[class, [members]]`) as `copies.shape` reads a subject."""
    return (tree[0], tuple(sorted({_shape(m) for m in tree[1]})))


def _as_played(name, row) -> dict:
    """The keywords the release played `row` of class `name` with, Add's suspension read as what
    its begin does (`copies.PROVED`), and Write's counted lag ratio as the copies' marker."""
    got = {k: v for k, v in row.items() if k in copies._BASE_KEYWORDS}
    if name == "Add":
        got["suspend_mobject_updating"] = False
    if copies.PROVED[name]["lag_ratio"] == copies._FROM_LENGTH and got["lag_ratio"] == min(4.0 / max(1.0, 1), 0.2):
        got["lag_ratio"] = copies._FROM_LENGTH
    return got


def test_each_admission_is_a_row_as_manim_played_it():
    """Every tuple the copies' admission takes, a class at a suspension and a rate over a subject
    (`PROVED`, `NON_SUSPENDING`, `LINEAR`, `SAME_CHANNEL`, `SUBJECTS`), is a row of the release
    whose `played`, read off the animation the release began, is that very tuple."""
    rows, wrong = release(), []

    def check(row, name, subject=None, **keywords):
        played = rows[row]["played"][:1]  # the carrier's play first (an owner's play has others beside it)
        want = {**copies.PROVED[name], **keywords}
        got = (played[0]["class"], _as_played(name, played[0]))
        if got != (name, want):
            wrong.append((row, got, want))
        if subject is not None:
            obj, target = subject
            drew = (_shape(played[0]["subject"]),
                    _shape(played[0]["target"]) if name in copies._MORPHS else None)
            if drew != (obj, target):
                wrong.append((row, drew, subject))

    for name in copies.CE_ROWS:
        check(name, name)
    for name, row in copies.NON_SUSPENDING.items():
        check(row, name, suspend_mobject_updating=False)
    for name, by in copies.LINEAR.items():
        for suspends, row in by.items():
            check(row, name, rate_func="linear", suspend_mobject_updating=suspends)
    for name, row in copies.SAME_CHANNEL.items():
        check(row, name)
    for name, subjects in copies.SUBJECTS.items():
        for subject, named in subjects.items():
            for row in named:
                check(row, name, subject)
    assert not wrong, wrong


def test_no_admission_is_broader_than_its_rows():
    """Asked of each placed class's play at its row's rate, at linear and at another, each told to
    suspend and not, the admission (`copies.admits`) takes only a play a proving row of the release
    (its class row, or one `NON_SUSPENDING` or `LINEAR` names, each built as the release draws it,
    `test_a_keyword_a_row_proves_builds_only_where_it_draws_manims_frames`) played at that rate and
    suspension; the subjects it takes are those `SUBJECTS` names, each a
    row's (`test_each_admission_is_a_row_as_manim_played_it`)."""
    from palladion import rate

    rows = release()
    proving = {*copies.CE_ROWS, *copies.NON_SUSPENDING.values(),
               *(r for by in copies.LINEAR.values() for r in by.values())}  # each built as the release, its own test
    proved = set()
    for row in proving:
        (p,) = rows[row]["played"]
        k = _as_played(p["class"], p)
        proved.add((p["class"], k["rate_func"], k["suspend_mobject_updating"]))
    sq, arrow, wide = keyed(Square(0.5), "sq"), P.Arrow(C.LEFT, C.RIGHT, buff=0), []
    for name, make in ROW_PLAYS.items():
        own = copies.PROVED[name]["rate_func"]
        for r in dict.fromkeys((own, "linear", "there_and_back" if own != "there_and_back" else "smooth")):
            for suspends in (True, False):
                play = make(arrow if name == "GrowArrow" else sq)
                play.rate_func, play.suspend_mobject_updating = getattr(rate, r), suspends
                if copies.admits(object(), play) is None and (name, r, suspends) not in proved:
                    wide.append((name, r, suspends))
    assert not wide, wide


def test_each_keyword_admission_names_a_row_of_the_release():
    """Every class `NON_SUSPENDING` or `LINEAR` admits names its proving row, one of the release's."""
    named = {*copies.NON_SUSPENDING.values(), *(r for rows in copies.LINEAR.values() for r in rows.values())}
    assert named <= set(KEYWORD_ROWS) and set(copies.NON_SUSPENDING) | set(copies.LINEAR) <= copies.CE_ROWS


@pytest.mark.parametrize("row", KEYWORD_ROWS)
def test_a_keyword_a_row_proves_builds_only_where_it_draws_manims_frames(pld_ir, tmp_path, row):
    """A play told not to suspend (`suspend_mobject_updating=False`, its object's updaters left
    running on it after each step) or at `rate_func=linear` is admitted only for the classes, and
    the suspension, this build draws as Manim does on a row (`NON_SUSPENDING`, `LINEAR`): built,
    every frame and the one after it Manim's, on its proving row, and refused by name or Manim's
    frames on another; refused by name for every other class."""
    made = _keyword_row_scene(row)
    if made is None:
        return
    name, play, s = made
    suspends = getattr(play, "suspend_mobject_updating", True)
    rows = copies.LINEAR.get(name, {}) if row.startswith("l") else {False: copies.NON_SUSPENDING.get(name)}
    admitted = rows.get(suspends) is not None
    if not admitted:
        assert "copies with Manim CE only for" in unmodelled(s)
        return
    try:
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    except DiagnosticError as e:
        assert rows[suspends] != row and e.code != "PLAY_COPIES_UNMODELLED", str(e)
        return
    for k, (rec,) in enumerate(release()[row]["frames"]):
        box, style, present = drawn(ev, "sq", k)
        assert present == rec[2], k
        if present:
            assert box == pytest.approx(rec[0], abs=1e-6), k
            assert list(style) == pytest.approx(rec[1], abs=1e-4), k


@pytest.mark.parametrize("name", ["_MethodAnimation", "FadeIn", "FadeOut"])
def test_a_play_told_not_to_suspend_over_a_stepped_place_follower_waits_for_v3(name):
    """The release tests' form, a place followed by an add_updater callback (`s3_<class>`): the
    emitter's own seam refuses it (the callback writes what the play writes beside it), before
    any rule of the copies'."""
    from palladion.animation.updaters import WaitsForV3

    assert f"s3_{name}" in release()
    dot = keyed(Dot(C.LEFT * 2), "dot")
    sq = keyed(Square(0.5), "sq")
    sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
    play = ROW_PLAYS[name](sq)
    play.suspend_mobject_updating = False
    with pytest.raises(WaitsForV3):
        scene(dot, *([] if name == "FadeIn" else [sq]), timeline=Sequential(play, Wait(1 / FPS))).to_wire()


def test_each_placed_class_has_its_arguments_proved():
    """Every placed class has a row where an argument other than its default writes the channel
    the follower writes (`SAME_CHANNEL`, each one of the release's rows), or its arguments write
    nothing of what it draws of the object (`NO_ARGUMENTS`): none but the object, or only
    FocusOn's Dot of its own, which an author's updater never rides (a FocusOn of a follower in any
    colour builds)."""
    parts = [set(copies.SAME_CHANNEL), set(copies.NO_ARGUMENTS)]
    assert set().union(*parts) == set(copies.CE_ROWS) and not parts[0] & parts[1]
    assert set(copies.SAME_CHANNEL.values()) == set(SAME) and set(SAME) <= set(release())
    sq, t = opacity_follower(0.8)
    scene(sq, t, timeline=Sequential(P.FocusOn(sq, color=RED, opacity=0.5, run_time=1))).to_wire()


def _constant_colour():
    sq = keyed(Square(0.5), "sq")
    sq.always.set_color(RED)
    return sq, None


def _target():
    return Circle(radius=0.3).shift(C.UP)


def _constant_colour_arrow():
    arrow = keyed(P.Arrow(C.LEFT * 0.5, C.RIGHT * 0.5, buff=0), "sq")
    arrow.always.set_color(RED)
    return arrow, None


@pytest.mark.parametrize("cls", ["ShowIncreasingSubsets", "ShowSubmobjectsOneByOne"])
def test_a_subsets_play_of_a_group_whose_member_follows_its_opacity_is_refused(cls):
    """The subsets shown are each member's opacity, which a member's constant opacity follow
    writes over each frame in the release (`w_increasing_subsets_paint`, `w_one_by_one_paint`:
    0.8 from the first frame, where the subsets alone show it at 0): no row places either class,
    and its play there is refused by name."""
    row = {"ShowIncreasingSubsets": "w_increasing_subsets_paint", "ShowSubmobjectsOneByOne": "w_one_by_one_paint"}[cls]
    assert cls not in copies.CE_ROWS and apart(release()[row]) > 0.5
    a = keyed(Square(0.5).move_to(C.LEFT), "a")
    b = keyed(Square(0.5).move_to(C.RIGHT), "b")
    b.always.set_opacity(0.8)
    g = VGroup(a, b)
    text = unmodelled(scene(g, timeline=Sequential(getattr(P, cls)(g, run_time=1))))
    assert f"this build has not compared the copies {cls} makes with Manim CE" in text


# the SDK's scene of each `SAME_CHANNEL` row: a still dot's place follower, or a constant colour follower
SAME = {
    "w_animate_shift_place": (mover, lambda sq: sq.animate(run_time=1).shift(C.UP)),
    "w_indicate_colour": (_constant_colour, lambda sq: Indicate(sq, color=BLUE, run_time=1)),
    "w_rotate_place": (mover, lambda sq: P.Rotate(sq, angle=np.pi, about_point=C.RIGHT, run_time=1)),
    "w_fadein_shift_place": (mover, lambda sq: FadeIn(sq, shift=C.UP, run_time=1)),
    "w_fadeout_shift_place": (mover, lambda sq: FadeOut(sq, shift=C.UP, run_time=1)),
    "w_grow_from_center_colour": (_constant_colour, lambda sq: P.GrowFromCenter(sq, point_color=BLUE, run_time=1)),
    "w_write_colour": (_constant_colour, lambda sq: Write(sq, stroke_color=BLUE, run_time=1)),
    "w_unwrite_colour": (_constant_colour, lambda sq: P.Unwrite(sq, stroke_color=BLUE, run_time=1)),
    "w_draw_border_colour": (_constant_colour, lambda sq: P.DrawBorderThenFill(sq, stroke_color=BLUE, run_time=1)),
    "w_homotopy_place": (mover, lambda sq: P.Homotopy(lambda x, y, z, t: (x, y + 0.5 * t, z), sq, run_time=1)),
    "w_apply_wave_place": (mover, lambda sq: P.ApplyWave(sq, amplitude=0.5, run_time=1)),
    "w_wiggle_place": (mover, lambda sq: Wiggle(sq, scale_value=2, run_time=1)),
    "y_rotating_still": (mover, lambda sq: Rotating(sq, angle=np.pi / 2, run_time=1)),
    "w_pointwise_place": (mover, lambda sq: ApplyPointwiseFunction(lambda p: p + C.UP, sq, run_time=1)),
    "x_apply_matrix_place": (mover, lambda sq: P.ApplyMatrix([[0, -1], [1, 0]], sq, run_time=1)),
    "w_fade_to_colour": (_constant_colour, lambda sq: FadeToColor(sq, BLUE, run_time=1)),
    "w_scale_in_place": (mover, lambda sq: P.ScaleInPlace(sq, 2, run_time=1)),
    "w_move_along_path_place": (mover, lambda sq: P.MoveAlongPath(sq, Line(C.DOWN, C.UP), run_time=1)),
    "w_transform_place": (mover, lambda sq: P.Transform(sq, _target(), path_arc=np.pi / 2, run_time=1)),
    "w_replacement_transform_place": (mover, lambda sq: ReplacementTransform(sq, _target(), path_arc=np.pi / 2,
                                                                            run_time=1)),
    "w_transform_from_copy_place": (mover, lambda sq: P.TransformFromCopy(sq, _target(), path_arc=np.pi / 2,
                                                                          run_time=1)),
    "w_clockwise_transform_place": (mover, lambda sq: P.ClockwiseTransform(sq, _target(), run_time=1)),
    "w_counterclockwise_transform_place": (mover, lambda sq: P.CounterclockwiseTransform(sq, _target(),
                                                                                         run_time=1)),
    "w_grow_from_point_place": (mover, lambda sq: P.GrowFromPoint(sq, C.RIGHT, run_time=1)),
    "w_grow_from_edge_place": (mover, lambda sq: P.GrowFromEdge(sq, C.UP, run_time=1)),
    "w_spin_in_place": (mover, lambda sq: P.SpinInFromNothing(sq, angle=np.pi, run_time=1)),
    "w_complex_function_place": (mover, lambda sq: P.ApplyComplexFunction(lambda z: z + 1, sq, run_time=1)),
    "w_complex_homotopy_place": (mover, lambda sq: P.ComplexHomotopy(lambda z, t: z + 0.4j * t, sq, run_time=1)),
    "w_phase_flow_place": (mover, lambda sq: P.PhaseFlow(lambda p: np.array([0.0, 1.0, 0.0]), sq, run_time=1)),
    "w_passing_flash_place": (mover, lambda sq: P.ShowPassingFlash(sq, time_width=0.5, run_time=1)),
    "w_grow_arrow_colour": (_constant_colour_arrow, lambda sq: P.GrowArrow(sq, point_color=BLUE, run_time=1)),
    "w_cyclic_replace_place": (mover, lambda sq: (lambda t: (P.CyclicReplace(sq, t, path_arc=np.pi, run_time=1), t))(
        _target())),
    "w_swap_place": (mover, lambda sq: (lambda t: (P.Swap(sq, t, path_arc=np.pi, run_time=1), t))(_target())),
}


# the rows whose play draws a morph's own node, not read point for point (as `BUILT`'s)
MORPHED = frozenset({"w_replacement_transform_place", "w_transform_from_copy_place", "w_clockwise_transform_place",
                     "w_counterclockwise_transform_place"})


@pytest.mark.parametrize("row", sorted(SAME))
def test_an_argument_beside_an_updater_on_its_channel_is_refused_or_manims_frames(pld_ir, tmp_path, row):
    """Where an argument other than the class's default writes the channel the follower's
    updater writes (`SAME_CHANNEL`), this build refuses the play by name or draws every frame of
    it and the one after it as Manim does: so any values of the class's arguments build only
    where they draw Manim's frames."""
    setup, make = SAME[row]
    sq, other = setup()
    try:  # the SDK's Transform raises MANIM_IDIOM where it is made
        play, *more = (lambda p: p if isinstance(p, tuple) else (p,))(make(sq))  # with the handles it needs on screen
        s = scene(*(h for h in (other, sq, *more) if h is not None), timeline=Sequential(play, Wait(1 / FPS)))
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    except DiagnosticError:
        return  # refused by name: no frame drawn
    if row in MORPHED:  # a morph draws a node of its own: built only where the freeze is the release's frame
        assert apart(release()[row]) <= 1e-9
        return
    for k, (rec,) in enumerate(release()[row]["frames"]):
        box, style, present = drawn(ev, "sq", k)
        assert present == rec[2], k
        if present:
            assert box == pytest.approx(rec[0], abs=1e-6), k
            assert list(style) == pytest.approx(rec[1], abs=1e-4), k


def test_an_authors_class_named_as_a_manim_class_is_none_of_them():
    """A class is placed by identity alone: an author's class named `Create` is not Create, nor
    the class it derives from; its name is only the message's. Refused by name, the nearest SDK
    class named (`x_subclass_fadeout`, an author's subclass of FadeOut that changes nothing)."""
    assert apart(release()["x_subclass_fadeout"]) > 0.5
    Create_ = type("Create", (FadeOut,), {})
    sq, t = opacity_follower(0.8)
    play = Create_(sq, run_time=1)
    got = copies.manim_class(play)
    assert isinstance(got, copies.Unplaced) and got != "Create" and got != "FadeOut"
    assert (str(got), got.nearest) == ("Create", "FadeOut") and not copies.placed(got)
    text = unmodelled(scene(sq, t, timeline=Sequential(play)))
    assert "Create is an author's subclass of FadeOut" in text


def test_an_updater_the_timeline_adds_is_named_at_its_items_line():
    """The refusal names an updater an `AddUpdater` item attaches at that item's line, from the
    one record of what is attached."""
    from palladion import AddUpdater
    from palladion.animation.updaters import _where

    sq = keyed(Square(0.5), "sq")
    add = AddUpdater(sq, lambda m: m.set_fill(opacity=0.8))
    text = unmodelled(scene(sq, timeline=Sequential(add, _MyFade(sq, run_time=1))))
    assert f"attached at {_where(add.site)}:" in text and "<unknown>" not in text


def test_a_class_with_a_row_but_no_ce_row_is_refused():
    """The model's row is not enough: SpiralIn has one (its starting copy), and no per-class CE row
    pins it, so its play of a follower is refused by name (`CE_ROWS`)."""
    assert "SpiralIn" in copies.ROWS and "SpiralIn" not in copies.CE_ROWS
    a = keyed(Square(0.5).move_to(C.LEFT), "a")
    b = keyed(Square(0.5).move_to(C.RIGHT), "b")
    b.always.set_opacity(0.8)
    g = VGroup(a, b)
    text = unmodelled(scene(g, timeline=Sequential(P.SpiralIn(g, run_time=1))))
    assert "this build has not compared the copies SpiralIn makes with Manim CE" in text


def _live_and_constant_fill(span: bool):
    sq, t = keyed(Square(0.5), "sq"), keyed(ValueTracker(0.8), "t")
    sq.always.set_fill(color=RED, opacity=t.live.get_value())
    blue = sq.animate(run_time=1).set_fill(color="#58C4DD")
    return scene(sq, t, timeline=around(sq, blue) if span else Sequential(blue, Wait(0.5)))


@pytest.mark.parametrize("span", [False, True], ids=["live", "suspended"])
def test_a_constant_output_beside_a_following_one_is_refused_where_a_resume_puts_it_back(span):
    """Each output on its own: the fill's opacity follows the tracker, and its colour is a constant
    Manim's resume puts back (`z_live_and_constant_fill_restored`: red again after the resume), where
    this build keeps the blue. Refused by name, live or suspended, and no text offers the
    suspension, which does not draw Manim's frames here."""
    want = release()["z_live_and_constant_fill_restored"]["frames"]
    assert want[-1][0][1][:3] == pytest.approx(want[0][0][1][:3], abs=1e-6)  # red after the resume
    assert want[FPS - 1][0][1][:3] != pytest.approx(want[0][0][1][:3], abs=1e-3)  # blue before it
    text = coded(_live_and_constant_fill(span), "FOLLOW_CONSTANT_RESTORED", CONSTANT_FIX)
    assert "SuspendUpdating(obj)" not in text


def _indicated(rate=None):
    sq = keyed(Square(0.5), "sq")
    sq.always.set_color(RED)
    indicate = Indicate(sq, run_time=1) if rate is None else Indicate(sq, run_time=1, rate_func=rate)
    return scene(sq, timeline=Sequential(SuspendUpdating(sq), indicate, ResumeUpdating(sq), Wait(0.5)))


def test_a_play_that_ends_on_the_constant_a_resume_puts_back_is_refused():
    """Indicate comes back to where it began (`there_and_back`), so Manim's resume puts back the red
    it ends on (`z_indicate_back_to_constant_colour`: red at the end, every frame drawn), but whether
    a play ends on the constant is CE's state, which this build does not work out: refused by name
    as any play of a constant's property between a suspension and a resume is (a loss this build
    takes where Manim's frames are right)."""
    want = release()["z_indicate_back_to_constant_colour"]["frames"]
    assert want[-1][0][1][:3] == pytest.approx(want[0][0][1][:3], abs=1e-6)  # red after the resume
    coded(_indicated(), "FOLLOW_CONSTANT_RESTORED", CONSTANT_FIX)


def test_a_cleared_follow_whose_outputs_a_later_one_writes_is_stopped():
    """Cleared and replaced by a call that writes every output it wrote, the first leaves nothing
    of its own in Manim (`z_constant_overwritten_after_clear`: the second's 0.5), but this build
    does not work out that one call's outputs cover another's: refused by name as any cleared
    follow drawn after its clear is (a loss this build takes where Manim's frames are right)."""
    sq = keyed(Square(0.5), "sq")
    sq.always.set_opacity(0.8)
    sq.clear_updaters()
    sq.always.set_opacity(0.5)
    ((rec,),) = release()["z_constant_overwritten_after_clear"]["frames"]
    assert rec[1][3] == pytest.approx(0.5, abs=1e-6)
    coded(scene(sq, timeline=Sequential(Wait(0.5))), "FOLLOW_STOPPED", registry()["FOLLOW_STOPPED"].fix)


# -- subjects, and the kinds of updater --------------------------------------------------------

# the number's rows (`copies._NUMBER`) are drawn by the number tests above, each against its row
NUMBER_ROWS = sorted(r for subjects in copies.SUBJECTS.values() for shape in (copies._NUMBER, copies._VARIABLE)
                     for r in subjects.get((shape, None), ()))  # the numbers' and Variables' own tests
SUBJECT_ROWS = sorted(r for subjects in copies.SUBJECTS.values() for rows in subjects.values() for r in rows
                      if r not in copies.CE_ROWS and r not in NUMBER_ROWS)


def _subject_row_scene(row, remedy=False):
    """The SDK's scene of a subject row (`play_copies.py` `SUBJECTS`): FadeIn or FadeOut over a Dot
    (`d_`), a Text (`t_`) or a VGroup of two squares whose first follows (`v_`), each following a
    still dot's place and a constant opacity (the place alone on `d2_`, `t2_`, `v2_`, and a Dot into
    a square, `d3_`), or a Group of a square and a ValueTracker (`g_`), the tracker following the
    dot's x and the square the tracker; a ValueTracker under `.animate` (`vt_`, `vt2_`); with
    `remedy`, its carriers suspended before the play (`SuspendUpdating`), as the release's held run
    does."""
    if row.startswith(("o_", "om_", "os_")):
        return _owner_row_scene(row, remedy)
    kind, name = row.split("_", 1)
    dot, more = keyed(Dot(C.LEFT * 2), "dot"), []
    if kind in ("vt", "vt2"):  # a ValueTracker under `.animate`, its value following a constant (`vt_`) or the
        t, sq = ValueTracker(0.8), keyed(Square(0.5), "sq")  # still dot's x (`vt2_`), a square's opacity the value
        sq.set_fill(WHITE, opacity=0.8)
        t.always.set_value(0.8 if kind == "vt" else -dot.live.get_x() / 4)
        sq.always.set_opacity(t.live.get_value())
        hold, back = ([SuspendUpdating(t)], [ResumeUpdating(t)]) if remedy else ([], [])
        return scene(dot, t, sq, timeline=Sequential(*hold, t.animate.set_value(0.0), *back, Wait(1 / FPS)))
    if kind == "g":
        sq, t = keyed(Square(0.5), "sq"), ValueTracker(0)
        sq.set_fill(WHITE, opacity=0.8)
        t.always.set_value(dot.live.get_x())
        sq.always.set_x(t.live.get_value())
        s, more = P.Group(sq, t), [t]
    else:
        if kind[0] == "d":
            s = sq = keyed(Dot(C.RIGHT), "sq")
        elif kind[0] == "q":
            s = sq = keyed(Square(0.5), "sq")
            sq.set_fill(WHITE, opacity=0.8)
        elif kind[0] == "t":
            s = sq = keyed(P.Text("ab", font_size=48), "sq")
        else:
            sq, b = keyed(Square(0.5), "sq"), keyed(Square(0.5).shift(C.RIGHT * 2), "b")
            for m in (sq, b):
                m.set_fill(WHITE, opacity=0.8)
            s = VGroup(sq, b)
        sq.always.move_to(dot)
        if not kind.endswith(("2", "3")):  # the place alone on the second and third forms
            sq.always.set_opacity(0.8)
    hold = [SuspendUpdating(c) for c in (sq, *more)] if remedy else []
    back = [ResumeUpdating(c) for c in (sq, *more)] if remedy else []
    if kind == "d3":  # the Dot into a square (`d3_`): Manim's TransformFromCopy animates the Dot from the square
        into = Square(0.5).shift(C.RIGHT * 2)
        play = P.TransformFromCopy(into, s) if name == "TransformFromCopy" else getattr(P, name)(s, into)
    else:
        play = ROW_PLAYS[name](s)
    if name == "Add":  # no length alone: the release's row plays it beside a half-second wait
        play = Sequential(play, Wait(0.5))
    others = [m for m in getattr(getattr(play, "group", None), "submobjects", ()) if m is not s]
    if name == "TransformFromCopy":  # the source it copies, a node of the scene
        others.append(play.mobject)
    return scene(dot, *([] if name == "FadeIn" else [s]), *others,
                 timeline=Sequential(*hold, play, *back, Wait(1 / FPS)))


def _owner_row_scene(row, remedy=False, clock=None):
    """The owner's carrier plays as they run (`play_copies.py` `OWNER_SUBJECTS`, V10's measured
    table): FadeIn at scale 0.4 of a Dot, or FadeIn of a Text of three letters beside a scaled
    FadeIn of a square that carries nothing, each carrier with a stepped updater writing its
    place, following a still dot or (`om_`) one moving beside the play; FadeOut of a ValueTracker
    carrying a stepped updater writing its value. `os_` (no row: S03_TwoParticleCM's sibling
    form) is `om_` with the input brought in by a FadeIn at scale 0.5 beside the play and the
    follower on its top."""
    kind, name, subject = row.split("_")
    dot = keyed(Dot(C.LEFT * 2), "dot")
    if subject == "tracker":
        t = keyed(ValueTracker(0), "t")
        t.add_updater(lambda m: m.set_value(dot.get_x()), call_updater=True)
        hold, back = ([SuspendUpdating(t)], [ResumeUpdating(t)]) if remedy else ([], [])
        return scene(dot, t, clock=clock, timeline=Sequential(*hold, FadeOut(t), *back, Wait(1 / FPS)))
    sq = keyed(Dot(C.RIGHT) if subject == "dot" else P.Text("abc", font_size=48), "sq")
    if kind == "os":
        sq.add_updater(lambda m: m.move_to(dot.get_top()), call_updater=True)
    else:
        sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
    # the play's members in the row's order (one Parallel: Manim's clock draws no nesting of them yet)
    members = [FadeIn(sq), FadeIn(Square(0.5).shift(C.DOWN * 2), scale=0.4)] if subject == "text" else \
        [FadeIn(sq, scale=0.4)]  # the Text beside a scaled FadeIn of a square that carries nothing
    members += {"om": lambda: [dot.animate.shift(C.UP)], "os": lambda: [FadeIn(dot, scale=0.5)]}.get(kind, list)()
    play = Parallel(*members) if len(members) > 1 else members[0]
    hold, back = ([SuspendUpdating(sq)], [ResumeUpdating(sq)]) if remedy else ([], [])
    return scene(*([] if kind == "os" else [dot]), clock=clock,
                 timeline=Sequential(*hold, play, *back, Wait(1 / FPS)))


def _subject_evaluated(built, tmp_path, row, remedy):
    """The row's scene built through the daemon (a Text's glyphs are bound by its typeset stage)."""
    from palladion import runner
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    with using_measure_provider(TypesetToolProvider(built[1])):  # a Text placed at its line is measured there
        s = _subject_row_scene(row, remedy)
    out = tmp_path / "out"
    assert runner.run(s, ["--build", "--out", str(out)], script=tmp_path / "subject.py") == runner.EXIT_OK, \
        (out / "report.json").read_text()
    return golden.Evaluated(built[0], None, tmp_path, package=out / "subject.pldn")


def test_the_subject_rows_are_the_releases():
    """`SUBJECTS` names every subject row of the release but the Dot rows of the classes whose
    leaves it does not generalise (`LEAF_CLASSES`) and the owner's forms it does not admit, and
    only rows of the release."""
    rows = {r for r in release() if re.match(r"^(d2?|t2?|v2?|g|om?|vt2?)_", r)}
    assert set(SUBJECT_ROWS) <= rows
    assert rows - set(SUBJECT_ROWS) == set(DOT_ROWS) - set(SUBJECT_ROWS) | set(UNCOVERED_OWNER_ROWS)


DOT_ROWS = sorted(r for r in release() if re.match(r"^d2?_", r))
# the owner's carrier plays (V10) not admitted as the release draws them: S13's scaled FadeIn of a Dot, still
# or with its input moving (its scale drawn about another point than Manim's copy, `UNPROVED_ARGUMENTS`),
# refused; and S03's Text with its input moving, which builds on the default clock at true time, a frame
# ahead of the release's own clock (`test_a_stepped_follower_of_an_input_its_play_moves_builds_at_true_time`)
REFUSED_OWNER_ROWS = ("o_FadeIn_dot", "om_FadeIn_dot")
UNCOVERED_OWNER_ROWS = (*REFUSED_OWNER_ROWS, "om_FadeIn_text")


def _passes(built, tmp_path, row) -> None:
    """The row's scene draws the release's frames as written, or the copies' own rule refuses it
    (`FOLLOW_ON_PLAY_COPY`) and its remedy, as the refusal words it, draws the release's held
    frames, or another rule refuses it by name (no frame drawn): box (a Text's centre, its glyphs
    set in another font), paint and presence, every frame and the one after it. A morph draws a
    node of its own: built only where the release draws it as its freeze (`MORPHED`)."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    want = release()[row]
    with using_measure_provider(TypesetToolProvider(built[1])):
        try:
            _subject_row_scene(row).to_wire()
        except DiagnosticError as e:
            assert e.code != "PLAY_COPIES_UNMODELLED", str(e)
            if e.code != "FOLLOW_ON_PLAY_COPY":
                return  # refused by name by another rule: no frame drawn
            frames, remedy = want["held"], True
        else:
            frames, remedy = want["frames"], False
            if row.split("_", 1)[1] in copies._MORPHS:
                assert apart(want) <= 1e-9
                return
        ev = _subject_evaluated(built, tmp_path, row, remedy)
    for k, recs in enumerate(frames):
        for key, rec in zip(want["watch"], recs, strict=True):
            if ev.node(key, k)["geometry"]["kind"] not in ("Path", "PathResource"):
                # a ValueTracker, no path (no paint in the row): its value, Manim's one point's x, while on
                assert not any(rec[1])
                if rec[2]:
                    assert ev.prop(key, "value", k)[0] == pytest.approx(rec[0][0], abs=1e-6), (k, key, remedy)
                continue
            box, style, present = drawn(ev, key, k)
            assert present == rec[2], (k, key, remedy)
            if not present:
                continue
            if "_text" in row or row.startswith(("t_", "t2_")):
                box, rec_box = [(box[0] + box[2]) / 2, (box[1] + box[3]) / 2], \
                    [(rec[0][0] + rec[0][2]) / 2, (rec[0][1] + rec[0][3]) / 2]
            else:
                rec_box = rec[0]
            assert box == pytest.approx(rec_box, abs=1e-6), (k, key, remedy)
            assert list(style)[:8] == pytest.approx(rec[1][:8], abs=1e-4), (k, key, remedy)


@pytest.mark.parametrize("row", DOT_ROWS)
def test_a_dot_row_draws_manims_frames_where_leaves_are_generalised_and_is_refused_by_name_elsewhere(
        built, tmp_path, row):
    """A leaf's admission rests, per class, on two leaves (`LEAF_CLASSES`): its class row's square
    and a Dot, whose rows (`d_<class>`, `d2_<class>`) this build draws as Manim does (or refuses on
    the copies' own rule, its remedy drawn as Manim's held frames); for a class whose Dot rows do
    not, a Dot (and every leaf but the square) is refused by name."""
    name = row.split("_", 1)[1]
    if not copies._leaf(copies._subject(name, played_of(row))):  # CyclicReplace, Swap: the group of the Dot and
        assert "this play draws a Group of" in unmodelled(_subject_row_scene(row))  # a circle, a tree no row ran
    elif name in copies.LEAF_CLASSES:
        _passes(built, tmp_path, row)
    else:
        assert "this play draws a Dot" in unmodelled(_subject_row_scene(row))


D3_ROWS = sorted(r for r in release() if r.startswith("d3_"))


def test_each_class_whose_leaves_are_generalised_has_its_dot_rows():
    """`LEAF_CLASSES` stands on rows: each class in it has both Dot rows, and a morph its Dot
    into a square too (a leaf target read as its row's circle, `copies._as_leaves`)."""
    dot, square = ("Dot", ()), ("Square", ())
    for name in copies.LEAF_CLASSES:
        for row in (f"d_{name}", f"d2_{name}"):
            (played, *_) = release()[row]["played"]
            assert (played["class"], _shape(played["subject"])) == (name, dot), row
        assert name not in copies._MORPHS or f"d3_{name}" in release(), name
    assert {r.split("_", 1)[1] for r in D3_ROWS} == copies._MORPHS & copies.LEAF_CLASSES
    for row in D3_ROWS:
        (played, *_) = release()[row]["played"]
        assert (_shape(played["subject"]), _shape(played["target"])) == (dot, square), row


@pytest.mark.parametrize("row", D3_ROWS)
def test_a_dot_morphed_into_a_square_draws_manims_frames_or_its_remedy_does(built, tmp_path, row):
    """A morph of a leaf into a leaf is admitted as its class row's square into a circle: the Dot
    into a square, each following the still dot's place, draws the release's frames, or the
    copies' rule refuses it and its remedy draws the held frames (`_passes`, which never takes the
    copies' refusal of an unmodelled play)."""
    _passes(built, tmp_path, row)


@pytest.mark.parametrize("row", ["q2_ApplyComplexFunction", "q2_ApplyPointwiseFunction", "q2_ComplexHomotopy"])
def test_a_point_function_over_a_follower_of_its_place_is_refused_with_no_form(row):
    """A point function's play over a square following a still dot's place (`POINT_FUNCTIONS`):
    the suspension remedy would draw the frame after the play with the square where the function
    left it, off the dot, where Manim's resumed follow puts it back (the release's held frames,
    `q2_<class>`; the Dot's rows show the same, so a leaf is not generalised for these classes):
    refused by name, as no form, with or without a suspension around it."""
    name = row.split("_", 1)[1]
    assert row in release()
    for remedy in (False, True):
        text = unmodelled(_subject_row_scene(row, remedy))
        assert f"draws the frame after a {name} with the object where the function left it" in text
        assert "CE row" not in text and "with or without a suspension around the play" in text


def played_of(row):
    """The SDK's play of a Dot row, outside any scene."""
    name = row.split("_", 1)[1]
    return ROW_PLAYS[name](Dot(C.RIGHT))


@pytest.mark.parametrize("row", ["o_FadeIn_dot", "om_FadeIn_dot", "o_FadeIn_text", "o_FadeOut_tracker"])
def test_each_owner_carrier_play_is_admitted_as_manim_draws_it(built, tmp_path, row):
    """Each of the owner's carrier plays as it runs (V10's measured table), admitted by its
    subject (`SUBJECTS`): built as Manim draws it, or refused on the copies' own rule with its
    remedy drawn as Manim's held frames; or refused by name (`REFUSED_OWNER_ROWS`)."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    if row in REFUSED_OWNER_ROWS:  # refused by name: the copies' own refusal
        with using_measure_provider(TypesetToolProvider(built[1])), pytest.raises(Exception) as got:
            _owner_row_scene(row).to_wire()
        assert type(got.value).__name__ == "UnmodelledRefused", got.value
        assert "only at scale=1" in str(got.value), got.value
        return
    _passes(built, tmp_path, row)


@pytest.mark.parametrize("row", ["om_FadeIn_text", "os_FadeIn_text"])
def test_a_stepped_follower_of_an_input_its_play_moves_builds_at_true_time(built, tmp_path, row):
    """A stepped place follower under its own FadeIn, its input moved in the same play by the
    input's `.animate` (`om_`) or brought in by a FadeIn at scale 0.5 (`os_`, S03_TwoParticleCM's
    sibling form, the follower on its top): on the default clock, true time, it builds with the
    follower on its input every frame. The release, on its own frame clock, runs the follow on the
    FadeIn's copies before the input's animation moves it that frame, so it draws the follower a
    frame behind (`om_FadeIn_text`: its frame k + 1 is the input's frame k; y 0, 0.00266, 0.41631, 1.0
    at frames 1, 2, 15, 30, where this build draws 0.00266, 0.00635, 0.5, 1.0): a default-clock
    difference, as C3 rules. On Manim's clock the form is refused
    (`test_an_owner_carrier_on_manims_clock_is_refused_by_name`)."""
    ev = _subject_evaluated(built, tmp_path, row, False)

    def at(key, k, top=False) -> float:
        p = ev.points(key, k)
        return float(p[:, 1].max()) if top else float((p[:, 1].min() + p[:, 1].max()) / 2)

    top = row.startswith("os_")
    for k in range(1 if top else 0, FPS + 1):  # the sibling form's first frame: `FIRST_FRAME_BEFORE_THE_PLAY`
        assert at("sq", k) == pytest.approx(at("dot", k, top), abs=1e-6), k
    ce = [(r[0][0][1] + r[0][0][3]) / 2 for r in release()[row]["frames"]]
    assert ce[0] == pytest.approx(at("dot", 0, top), abs=1e-6)  # the release's follower on the input's first frame
    for k in range(FPS - 1):  # and then a frame behind it
        assert ce[k + 1] == pytest.approx(at("dot", k, top), abs=1e-6), k


# On the default clock the sibling form's first frame draws the follower where its call at its line left it, on
# the input's top before the input's FadeIn scales it (0.08), where the input's first frame and the release's
# follower are at its scaled top (0.04, `os_FadeIn_text`); main draws the same.
FIRST_FRAME_BEFORE_THE_PLAY = pytest.mark.xfail(strict=True, reason="the first frame's step reads the input as "
                                                                    "before the play, as on main")


@FIRST_FRAME_BEFORE_THE_PLAY
def test_a_stepped_follower_on_its_plays_first_frame_reads_the_input_as_the_play_starts_it(built, tmp_path):
    """The sibling form's first frame: the follower on its input's top as the input's FadeIn
    starts it, as the release draws it (`os_FadeIn_text`, frame 0: 0.04)."""
    ev = _subject_evaluated(built, tmp_path, "os_FadeIn_text", False)
    ce = release()["os_FadeIn_text"]["frames"][0][0][0]
    p = ev.points("sq", 0)
    assert float((p[:, 1].min() + p[:, 1].max()) / 2) == pytest.approx((ce[1] + ce[3]) / 2, abs=1e-6)


@pytest.mark.parametrize("remedy", [False, True], ids=["as written", "suspended"])
@pytest.mark.parametrize("row", ["o_FadeIn_text", "om_FadeIn_text", "os_FadeIn_text", "o_FadeOut_tracker"])
def test_an_owner_carrier_on_manims_clock_is_refused_by_name(built, row, remedy):
    """On Manim's frame clock a traced stepped updater is refused by name (the emitter's
    frame-clock refusal, as on main), still input or moving, and so is its suspension remedy:
    the clock under which the release draws the follower a frame behind its input builds none
    of these forms."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    with using_measure_provider(TypesetToolProvider(built[1])), pytest.raises(UpdaterRefused) as got:
        _owner_row_scene(row, remedy, clock="manim").to_wire()
    assert "would run under Manim's frame clock (frame_clock='manim')" in str(got.value), got.value


def test_each_leaf_defines_none_of_vmobjects_copy_interpolation_become_or_family_methods():
    """A leaf (`copies.LEAF_NAMES`) is this build's own class, by identity, of one path with no
    members, and neither it nor any class between it and VMobject defines one of VMobject's copy,
    interpolation, become or family methods (`LEAF_METHODS`): here, and in the pinned release, as
    the generator read it off the release's classes (`play_copies.json` `leaves`)."""
    from palladion.mobject.vmobject import VMobject

    release_leaves = json.loads(GOLDEN.read_text())["leaves"]
    assert set(release_leaves) == set(copies.LEAF_NAMES) and not any(release_leaves.values()), release_leaves
    defined = {}
    for cls, name in copies.leaf_classes().items():
        mro = cls.__mro__[:cls.__mro__.index(VMobject)]
        assert cls.__name__ == name and issubclass(cls, VMobject)
        defined[name] = sorted({m for c in mro for m in copies.LEAF_METHODS if m in vars(c)})
    assert not any(defined.values()), defined

    class Mine(Square):
        pass

    assert not copies._leaf(Mine()) and copies._leaf(Square()) and not copies._leaf(VGroup(Square()))


@pytest.mark.parametrize("row", SUBJECT_ROWS)
def test_a_subject_row_draws_manims_frames_or_its_remedy_does(built, tmp_path, row):
    """A play over a subject its rows played is admitted (`SUBJECTS`): it draws the release's
    frames as written, or the copies' own rule refuses it (`FOLLOW_ON_PLAY_COPY`), as it does
    over a square, and its remedy draws the release's held frames (`_passes`)."""
    _passes(built, tmp_path, row)


@pytest.mark.parametrize("subject", ["Arrow", "MathTex", "an author's Dot", "VGroup of Dots"])
def test_a_subject_no_row_played_is_refused_by_name(subject):
    """FadeIn over a follower of a shape no row of its class played (`SUBJECTS`), nor a leaf
    (`LEAF_NAMES`, by identity: an author's Dot is not one), is refused by name, the shapes its
    rows played listed, before the copies' own rule is asked."""
    from palladion.tex.tests.conftest import FakeStructures
    from palladion.mobject.typeset import using_measure_provider

    class Dotted(Dot):
        pass

    with using_measure_provider(FakeStructures()):  # a MathTex's members are read through it
        dot = keyed(Dot(C.LEFT * 2), "dot")
        m = {"Arrow": lambda: P.Arrow(C.LEFT, C.RIGHT, buff=0), "MathTex": lambda: P.MathTex("x"),
             "an author's Dot": lambda: Dotted(), "VGroup of Dots": lambda: VGroup(Dot(), Dot(C.RIGHT))}[subject]()
        follower = m[0] if subject == "VGroup of Dots" else m
        follower.always.move_to(dot)
        text = unmodelled(scene(dot, timeline=Sequential(FadeIn(m), Wait(1 / FPS))))
    assert "this build has compared FadeIn's copies with Manim CE only over a leaf of one path with no members" \
        in text
    drew = {"Arrow": "a Arrow of ArrowTriangleFilledTip", "MathTex": "a MathTex of TexSelection of TexGlyph",
            "an author's Dot": "a Dotted (an author's class)", "VGroup of Dots": "a VGroup of Dot"}[subject]
    assert f"and this play draws {drew}" in text


def test_a_subject_is_its_class_and_its_members_kinds(built):
    """`copies.shape` reads a subject's class and the kinds of its members, not how many or in
    what order (`GENERALISATIONS`): a Text of two letters and of five, a VGroup of two squares and
    of three, are one shape each; a VGroup of a square and a circle is another."""
    from palladion.glyphs.structure import TypesetToolProvider
    from palladion.mobject.typeset import using_measure_provider

    with using_measure_provider(TypesetToolProvider(built[1])):
        assert copies.shape(P.Text("ab")) == copies.shape(P.Text("hello")) == copies._TEXT
    assert copies.shape(VGroup(Square(), Square())) == copies.shape(VGroup(*(Square() for _ in range(3)))) \
        == ("VGroup", (copies._SQUARE,))
    assert copies.shape(VGroup(Circle(), Square())) == ("VGroup", (copies._CIRCLE, copies._SQUARE)) \
        == copies.shape(VGroup(Square(), Circle(), Square()))


def test_a_plays_run_time_and_name_are_not_read_by_its_admission():
    """A play's run time and name are not the copies' (`GENERALISATIONS`): a placed class's play at
    any run time, named or not, is admitted as its row's."""
    sq = keyed(Square(0.5), "sq")
    for run_time in (1 / FPS, 0.5, 3.0):
        for play in (FadeIn(sq, run_time=run_time), Indicate(sq, run_time=run_time, name="flash"),
                     sq.animate(run_time=run_time).shift(C.UP)):
            assert copies.admits(object(), play) is None


KIND_ROWS = sorted(r for r in release() if r.startswith("k_"))


def _kind_row_scene(row):
    """The SDK's scene of a kind row: a square's own updater, taking dt (`k_dt_`), taking none
    (`k_plain_`, the still dot's place), or keeping a count outside the square (`k_state_`), under
    FadeIn, FadeOut or Animation at their own keywords."""
    _, kind, name = row.split("_", 2)
    dot, sq = keyed(Dot(C.LEFT * 2), "dot"), keyed(Square(0.5), "sq")
    sq.set_fill(WHITE, opacity=0.8)
    if kind == "dt":
        sq.add_updater(lambda m, dt: m.shift(C.RIGHT * 0.5 * dt))
    elif kind == "plain":
        sq.add_updater(lambda m: m.move_to(dot), call_updater=True)
    else:
        n = [0]

        def count(m):
            n[0] += 1
            m.set_opacity(max(0.0, 0.8 - 0.01 * n[0]))
        sq.add_updater(count)
    return scene(dot, *([] if name == "FadeIn" else [sq]), timeline=Sequential(ROW_PLAYS[name](sq), Wait(1 / FPS)))


@pytest.mark.parametrize("row", KIND_ROWS)
def test_each_kind_of_updater_builds_as_manim_draws_it_or_the_emitter_refuses_it(pld_ir, tmp_path, row):
    """Of the kinds of updater whose calls differ under copies (`GENERALISATIONS`' "any follow"):
    one taking no dt builds, every frame and the one after it Manim's; one taking dt, and one
    advancing a state kept outside the object on each call, are refused by the emitter
    (`BAKE_NEEDS_RUNNER`) before the copies' admission is asked."""
    assert len(KIND_ROWS) == 9
    if not row.startswith("k_plain_"):
        with pytest.raises(DiagnosticError) as got:
            golden.Evaluated(pld_ir, _kind_row_scene(row), tmp_path)
        assert got.value.code == "BAKE_NEEDS_RUNNER", str(got.value)
        return
    ev = golden.Evaluated(pld_ir, _kind_row_scene(row), tmp_path)
    for k, (rec,) in enumerate(release()[row]["frames"]):
        box, style, present = drawn(ev, "sq", k)
        assert present == rec[2], k
        if present:
            assert box == pytest.approx(rec[0], abs=1e-6), k
            assert list(style) == pytest.approx(rec[1], abs=1e-4), k


def test_each_generalisation_states_its_reason_and_the_test_that_holds_it():
    """What the admission does not read is declared in one place (`copies.GENERALISATIONS`), each
    with its reason and a test of this module."""
    assert set(copies.GENERALISATIONS) == {"run time and name", "argument values", "any follow", "leaves",
                                           "member count"}
    for reason, test in copies.GENERALISATIONS.values():
        assert reason and callable(globals().get(test)), test
