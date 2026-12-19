"""The Python stepped bake under `Scene(frame_clock="manim")` (C3's order after stage 1's
refusals): the 47 cases of the updater-calls golden (`tests/parity/goldens/updater_calls.json`,
built as `test_schedule_golden.py` builds them), each made a bake scene, either bake end to
end, making the release's calls, or are refused by name by a stage of the bake not built yet;
none draws. A `Do` under that clock is refused by name, and a scene whose updaters trace
stays the tracer's to refuse there."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion.animation import bake, updaters
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError

from .test_schedule_golden import BUILDS, golden_calls

# A play that suspends an updater's object calls it on the play's copies under this clock, which
# the loop meets before the hold (the hold's refusal is the default clock's).
COPY = (r"is called at frame \d+ on the copy of <(Dot|Square)> that .* animates \(Manim runs the updaters of an "
        r"object a play animates on that play's copies of it\), and this build does not run a step on an animation's "
        r"copy\. Take the updater off the object for that play: RemoveUpdater before it and AddUpdater after it \(this "
        r"also changes what Manim draws: the object stops following during that play\)\.$")
HOLD = r"suspends it within its window: a bake does not step around a hold yet\.$"
READ = (r"BAKE_ANIMATED_READ: the updater \w+ at \S+\.py:\d+ writes translation of Dot from .*, which reads .*, a "
        r"box or position of an object an animation moves\. Read a ValueTracker "
        r"that the same animation moves, with get_value\(\), not the object's box or position\.")
# a step relative to its object's own position after a play moved it: served there, and then written by the step
# itself (M1b's refusal of a served reach that a bake writes into)
CYCLE = (r"BAKE_ANIMATED_READ: the updater step reads translation of Dot at frame \d+, a value an animation changes, "
         r"which an updater's step writes at \S+\.py:\d+ too: the scene does not show the value read once the step "
         r"writes")
GROUP = r"this build does not draw an object two members of one group write"
# a write, at an instant where two or more plays change things, of an object one of them changes (M1b's refusal of a
# call that stands among those changes, `_Loop._refuse_merged_write`), met before the refusal the case had
MERGED = (r"BAKE_LIVE_OBJECT_WRITE: the updater \w+ writes translation of (Dot|Square) at frame \d+, where Manim makes "
          r"\d changes in turn, .* changing (Dot|Square) among them, and this call stands among them in an order this "
          r"build does not follow\. No form of this write builds yet\.")
BUILDERS = r"are two \.animate builders of Square in the play"
NESTING = r"holds the Succession at .*: this build does not yet draw this nesting under Manim's frame clock"
# The bake's refusals of a member's updaters while a holder above it stays suspended, which rest on
# reading Manim's `Mobject.update` as returning at a suspended object before its members: the
# release updates the members (`mobject.py:932-941`; the golden's row 12).
UNDER = r"runs while <Square> above it is suspended \(the SuspendUpdating at test_schedule_golden\.py:\d+\)"
ALONE = (r"SuspendUpdating\(<Square>\) at test_schedule_golden\.py:\d+ suspends <Square>'s own updating alone, and "
         r"<Square> under it has an updater \(the updater C\) that runs after it")

# What stops each case the bake does not build yet, by the stage that lifts it.
REFUSED = {
    "dt-faded-out: the dt holder faded out and removed; a 0.52 s wait": COPY,
    "boundary counts: static after a play that leaves no time-based updater": COPY,
    **{f"body op: d.{op}, {k} the keeper, then a {n}": COPY
       for op in ("remove_updater", "clear_updaters") for k in ("without", "with") for n in ("wait", "FadeIn")},
    **{f"body op: d.add_updater, {k} the keeper, then a {n}": CYCLE if n == "wait" else MERGED
       for k in ("without", "with") for n in ("wait", "FadeIn")},
    "attach set_x where the ending play shifts x: dt": READ.replace(r"\w+", "set_x"),
    "attach set_x where the ending play shifts x: no dt": READ.replace(r"\w+", "set_x"),
    "suspend and resume a two-level holder between plays: the holder animated while suspended": MERGED,
    "resume_counts: a single .animate on P; P and its child C each have a dt updater (two levels)": COPY,
    "resume_counts: the same with three levels (P > C > G)": COPY,
    "resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C": GROUP,
    "resume_counts: Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s": BUILDERS,
    "resume_counts: a single .animate on P with suspend_mobject_updating=False (two levels)": COPY,
    "resume_counts: a non-dt updater listed before a dt updater on one mobject P (no child)": COPY,
    "resume_counts: a non-dt updater listed before a dt updater on a holder P, whose child C has a dt updater; "
    "a single .animate on P": COPY,
    "forked number: n += dt under FadeOut": HOLD,
    "forked number: n += dt under .animate.shift": HOLD,
    "member of a suspended holder: AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: "
    "C resumed by its Indicate's finish while P's Indicate runs": NESTING,
    "member of a suspended holder: ResumeUpdating(C, recursive=False) with P suspended, then a play of P with "
    "suspend_mobject_updating=False and a wait": UNDER,
    "member of a suspended holder: SuspendUpdating(P, recursive=False), a wait, ResumeUpdating(P, recursive=False), "
    "a wait: C never suspended": ALONE,
}


def test_the_table_names_29_golden_cases():
    names = [n for n, _, _ in BUILDS]
    assert len(names) == 47 and set(REFUSED) <= set(names) and len(REFUSED) == 29


@pytest.fixture
def made(monkeypatch):
    """`(frame, updater, dt)` of every call the bake's loop makes, in order."""
    got: list = []
    real = bake.Builder.call

    def call(self, handle, steps, frame, *rest):
        got.extend((frame, fn.__name__, dt) for fn, dt in steps)
        return real(self, handle, steps, frame, *rest)

    monkeypatch.setattr(bake.Builder, "call", call)
    return got


def _expected(name: str) -> list:
    """The golden's calls the loop makes: every one but those made at the script's line,
    which `add_updater(..., call_updater=True)` and `resume_updating()` make before the
    timeline where their reads allow (`updaters._call_now`), as every case here does."""
    return [(f, h, None if np.isnan(d) else d) for f, _, p, h, _, d in golden_calls(name)
            if p not in ("add_updater", "resume_updating") or f > 0]


# Phase 1 (main's ruling): every case plays beside its baked updater, so each is refused at the bake's begin
# (`BAKE_UPDATER_BESIDE_ANIMATION`) but these three, which the compile refuses before the bake begins, as `REFUSED`
# names. Main (446633fed) builds 18 of the 44 (test_bake_parity.py's, each drawing the release's frames); that is
# main's grant of 2026-12-17.
BEFORE_THE_BAKE = {
    "resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the parent of C",
    "resume_counts: Succession(P.animate.shift(RIGHT), P.animate.shift(UP)), each 0.1 s",
    "member of a suspended holder: AnimationGroup(Indicate(P), Succession(Indicate(C), Wait)), 0.3, 0.1 and 0.1 s: "
    "C resumed by its Indicate's finish while P's Indicate runs",
}


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b, _ in BUILDS])
def test_each_golden_case_in_phase_1_is_refused_beside_its_animation_or_before_the_bake(pld_ir, name, build):
    s = build()
    with bake.forced(s), pytest.raises((UpdaterRefused, DiagnosticError, NotImplementedError)) as err:
        bake.record(s)
    want = REFUSED[name] if name in BEFORE_THE_BAKE else r"BAKE_UPDATER_BESIDE_ANIMATION: .*; and the scene plays "
    assert re.search(want, str(err.value)), str(err.value)


@pytest.mark.usefixtures("route_back")
@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b, _ in BUILDS])
def test_each_golden_case_bakes_with_the_releases_calls_or_is_refused_by_name(pld_ir, made, name, build):
    s = build()
    with bake.forced(s):
        if name in REFUSED:
            with pytest.raises((UpdaterRefused, DiagnosticError, NotImplementedError)) as err:
                bake.record(s)
            assert re.search(REFUSED[name], str(err.value)), str(err.value)
            with pytest.raises((DiagnosticError, NotImplementedError, UpdaterRefused)) as again:  # nothing was
                s.to_wire()  # published: no samples (or the compile's refusal, or the bake's own again)
            assert "BAKE_NEEDS_RUNNER" in str(again.value) or re.search(REFUSED[name], str(again.value))
            return
        samples = bake.record(s)
    got = [(f, n, d) for f, n, d in made]
    want = _expected(name)
    assert [g[:2] for g in got] == [w[:2] for w in want]
    for g, w in zip(got, want, strict=True):
        assert (g[2] is None) == (w[2] is None) and (g[2] is None or np.float64(g[2]).view("<u8")
                                                     == np.float64(w[2]).view("<u8")), (g, w)
    bake.provide(s, samples)
    with bake.forced(s):
        s.to_wire()


def test_a_do_under_the_frame_clock_is_refused_by_name(pld_ir):
    from palladion.animation.do import Do

    from .test_schedule_golden import FPS, counting
    from palladion import Dot
    from palladion.timeline import Scene, Sequential, Wait

    d = Dot()
    d.add_updater(counting("step"))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.2), Do(lambda: None), Wait(0.2))
    with pytest.raises(UpdaterRefused, match=r"^Do\(.*\) at test_bake_frame_clock\.py:\d+ runs in a scene on Manim's "
                                             r"frame clock \(Scene\(frame_clock=\"manim\"\)\), where this build does "
                                             r"not yet place a Do among a frame's updater calls\. Build the scene on "
                                             r"the default clock\.$"):
        bake.record(s)


def test_a_scene_whose_updaters_trace_under_the_frame_clock_is_still_the_tracers_to_refuse(pld_ir):
    """The bake's own refusal of the clock is lifted; the plan's (head 1's, until its clips
    land) stands for a scene that does not bake."""
    build = next(b for n, b, _ in BUILDS if n.startswith("control:"))
    s = build()
    with pytest.raises(UpdaterRefused, match=r"frame_clock"):
        s.to_wire()


def test_a_do_that_edits_a_mobject_under_the_frame_clock_is_refused_by_the_clocks_refusal(pld_ir):
    """The same Do as the default clock's edit (test_bake's), under Manim's frame clock: the
    clock's refusal of a Do comes first, before its function runs."""
    from palladion import Dot
    from palladion.animation.do import Do
    from palladion.theme import constants as C
    from palladion.timeline import Scene, Sequential, Wait

    from .test_schedule_golden import FPS, counting

    d, e = Dot(), Dot()
    d.add_updater(counting("step"))
    ran = []
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), Do(lambda: ran.append(e.move_to(C.RIGHT))), Wait(0.2))
    with pytest.raises(UpdaterRefused, match=r"^Do\(.*\) at test_bake_frame_clock\.py:\d+ runs in a scene on Manim's "
                                             r"frame clock"):
        bake.record(s)
    assert ran == []
