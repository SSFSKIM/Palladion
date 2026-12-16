"""The updater-calls golden traced under `Scene(frame_clock="manim")`: each case of
`tests/parity/goldens/updater_calls.json` (the pinned release's loop) built with its updaters
traced (`animation.manimsteps`), evaluated at every frame and compared with the release's state
of every watched object at every frame it wrote, as `test_bake_parity.py` compares the bake's;
or refused by name. Where a case also bakes, the traced and the baked frames are the same bits
(B6: the same calls, `dt` and first call)."""

from __future__ import annotations

import re

import numpy as np
import pytest

from palladion.animation import bake
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError

from . import golden
from .test_bake_frame_clock import REFUSED as BAKE_REFUSED
from .test_bake_parity import COLUMNS, TOL, _built, _keyed, _state
from .test_schedule_golden import BUILDS, CASES, _decode

CLAUSE4 = r"clause 4 \(it reads only constants, its own family, and nodes that no updater writes or follows\) fails"
CLAUSE5 = r"clause 5 .* fails: it is stateful .* suspends"
COWRITE = r"under Manim's frame clock \(Scene\(frame_clock=\"manim\"\)\) this build does not draw"
BESIDE = r"which of the two a frame shows is not decided here"
NESTING = r"holds the Succession at .*: this build does not yet draw this nesting under Manim's frame clock"
TWO = r"both write Square's translation in one frame, and the emitter composes two updaters of one property"
# What stops each case the traced forms do not build, by the refusal's text: a stateful updater
# whose object a play suspends inside its window (clause 5, narrowed to the window under the
# option), a follower of a node another updater writes (clause 4, both clocks), two builders of
# one object in one play or a group holding a Succession (the scene list's), an updater beside a play that
# does not suspend it, and a holder's and its member's updaters writing the member in one frame over different spans.
REFUSED: dict = {
    **{f"body op: d.{op}, {k} the keeper, then a {nxt}": CLAUSE5
       for op in ("remove_updater", "clear_updaters") for k in ("with", "without") for nxt in ("wait", "FadeIn")},
    **{f"follower: {v}": CLAUSE4 for v in ("a counter and its follower", "three handles", "the follower listed first")},
    "forked number: n += dt under FadeOut": CLAUSE5,
    "forked number: n += dt under .animate.shift": CLAUSE5,
    "dt-faded-out: the dt holder faded out and removed; a 0.52 s wait": CLAUSE5,
    "boundary counts: static after a play that leaves no time-based updater": CLAUSE5,
    "resume_counts: a single .animate on P; P and its child C each have a dt updater": CLAUSE5,
    "resume_counts: the same with three levels (P > C > G)": CLAUSE5,
    "resume_counts: a non-dt updater listed before a dt updater on one mobject": CLAUSE5,
    "resume_counts: a non-dt updater listed before a dt updater on a holder": CLAUSE5,
    "resume_counts: AnimationGroup(P.animate.shift, C.animate.shift), P the": COWRITE,
    "resume_counts: Succession(P.animate.shift(RIGHT), P.animate.shift(UP))": COWRITE,
    "resume_counts: a single .animate on P with suspend_mobject_updating=Fa": BESIDE,
    "suspend and resume a two-level holder between plays: the holder animat": CLAUSE5,
    "member of a suspended holder: AnimationGroup(Indicate(P), Succession(Indicate(C), Wait))": NESTING,
    "member of a suspended holder: ResumeUpdating(C, recursive=False) with P suspended": BESIDE,
    "member of a suspended holder: SuspendUpdating(P, recursive=False), a wait": TWO,
}
# The named difference (form 3, `animation.manimsteps`): the first call, at a play's end where
# that play writes the property, shows on the frame after; that frame shows the value before it.
LATE = {
    "attach set_x where the ending play shifts x: dt": 6,
    **{f"body op: d.add_updater, {k} the keeper, then a {nxt}": 3 for k in ("with", "without") for nxt in ("wait", "FadeIn")},
}


def _builds():
    return [(n, b) for n, b, _ in BUILDS]


def _refused(name: str):
    """The refusal's pattern of a case, by its name or the name's start (the golden's long names
    are given by the 70 characters the test ids show)."""
    return REFUSED.get(name) or next((p for k, p in REFUSED.items() if name.startswith(k)), None)


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b in _builds()])
def test_a_golden_case_traced_draws_the_releases_frames_or_is_refused_by_name(pld_ir, tmp_path, name, build):
    s, objects = _built(build)
    if _refused(name):
        with bake._withheld(), pytest.raises((UpdaterRefused, DiagnosticError, NotImplementedError)) as err:
            s.to_wire()
        assert re.search(_refused(name), str(err.value)), str(err.value)
        return
    case = CASES[name]
    state = case["state"]
    keys = _keyed(objects, list(state["objects"]))
    with bake._withheld():
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    phases, frames = state["phase"], _decode(state["frame"])
    bad = []
    for n, rows in state["objects"].items():
        want_rows = np.array(_decode(rows))
        for i, (phase, f) in enumerate(zip(phases, frames, strict=True)):
            if phase != "frame":
                continue
            if LATE.get(name) == int(f):  # the frame before's value; the frame after shows both calls
                continue
            want, got = want_rows[i], _state(ev, keys[n], int(f))
            drawn = want[14] == 1.0
            close = np.isclose(got, want, atol=TOL, equal_nan=True) if drawn else np.array([got[14] == 0.0])
            if not close.all():
                cols = [COLUMNS[j] for j in np.flatnonzero(~close)] if drawn else ["in_family"]
                bad.append(f"frame {int(f)} {n}: {cols} release {want.tolist()} built {got.tolist()}")
    assert not bad, "\n".join(bad[:12])


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b in _builds()
                                        if not _refused(n) and n not in BAKE_REFUSED])
def test_a_golden_case_traced_and_baked_gives_the_same_bits(pld_ir, tmp_path, name, build):
    """B6: where both build, the traced and the baked frames of every watched object agree bit
    for bit (each case's steps are additions and assignments, correctly rounded)."""
    s, objects = _built(build)
    keys = _keyed(objects, list(CASES[name]["state"]["objects"]))
    with bake._withheld():
        traced = golden.Evaluated(pld_ir, s, tmp_path, "traced")
    s, objects = _built(build)
    _keyed(objects, list(CASES[name]["state"]["objects"]))
    with bake.forced(s):
        got = bake.record(s)
    bake.provide(s, got)
    with bake.forced(s):
        baked_ev = golden.Evaluated(pld_ir, s, tmp_path, "baked")
    assert len(traced.frames) == len(baked_ev.frames)
    for n, ks in keys.items():
        for f in range(len(traced.frames)):
            if LATE.get(name) == f:  # the named difference: the bake draws the call on time
                continue
            a, b = _state(traced, ks, f), _state(baked_ev, ks, f)
            assert np.array_equal(a, b, equal_nan=True), (n, f, a.tolist(), b.tolist())
