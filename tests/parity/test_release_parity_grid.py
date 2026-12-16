"""Head 1 against the whole release-parity grid (C3 V10's six goldens, `release_parity.py` beside this file): each
case refuses by name or builds and draws what the pinned release draws, frame for frame, by the alignment in
`palladion/animation/tests/release_grid.py`, which sets the written value and y's centre x against the release at
every compared frame. Per golden, four counts are pinned: cases that build and match, cases the admission refuses
(by clause, `palladion.animation.updaters.CLAUSES`), cases refused for another named reason (by reason), and cases
that build and differ, which must be none: a case that builds and differs is a silent wrong frame.

Values match within 1e-9 (`release_grid.TOL`). The largest gap seen is 8.9e-16, and it comes from the two sides'
summation order: Manim sums a step into its points and reads the centre back from their bounding box, the build
sums it into a translation beside a fixed offset.

Merge order: the grid lands as its own pull request ahead of head 1; until then `release_parity.py` is not beside
this file and the test skips, saying so (or reads a copy from `PALLADION_RELEASE_PARITY`). It runs in the c3-sdk job
(all of `tests/parity`); a fixed sample runs in unit (`test_release_parity_sample.py`).

With every case refused, the grid proves that no case of it builds and draws wrongly, and nothing about what an
admitted updater draws: those forms are held to their own release runs (`test_updater_admission.py`).

Update a pin only with a reviewed change to what head 1 builds or refuses.
"""
from __future__ import annotations

import collections

import pytest

from palladion.animation.tests import release_grid as G

RP = G.grid()

# Per golden: (build and match, {refused by the admission, by clause: count}, {another named refusal: count}); cases
# that build and differ are asserted to be none. The admission runs before any other refusal of an updater: every
# `step` and `stroke` case's updater takes dt under a suspender of x's family (clause 5; forms_argument's 38 are its
# form-2 `stroke` cases), and every `argument` case writes w through x's argument, outside x's family (clause 1).
# forms_argument's 12 cases shipped as the engine's
# PROPERTY_CONFLICT (issue #2, https://github.com/ssfskim/palladion/issues/2#issuecomment-7667974000) are among
# them. The frozen-frame waits the default clock refuses (`_check_frame_clock`) come before any updater is read.
# Counted on palladion-cpu with V10's grid at 7d655236c; the test needs pld-ir.
PINS = {
    "release_parity_floor_step": (0, {"clause 5": 712}, {}),
    "release_parity_floor_argument": (0, {"clause 1": 712}, {}),
    "release_parity_forms_step": (0, {"clause 5": 547}, {"ValueError at _check_frame_clock": 76}),
    "release_parity_forms_argument": (0, {"clause 1": 547, "clause 5": 38}, {"ValueError at _check_frame_clock": 76}),
    "release_parity_back_to_back": (0, {"clause 1": 48, "clause 5": 48}, {}),
    # "FadeOut top-level 1.5 s ; FadeOut top-level 1.5 s" in its stroke, step and argument forms: the schedule's
    # return check, in the bake's plan, refuses it by name before the plain compile reaches BAKE_NEEDS_RUNNER (as
    # the unit sample pins its step form, test_release_parity_sample.py); head 1 alone counted these three as the admission's.
    "release_parity_exemption": (0, {"clause 1": 23, "clause 5": 34}, {"UpdaterRefused at _refuse_return": 3}),
}

@pytest.mark.skipif(RP is None, reason="the release-parity grid (tests/parity/release_parity.py and its goldens) is "
                                       "not here yet: it lands ahead of head 1, or set PALLADION_RELEASE_PARITY")
@pytest.mark.parametrize("stem", list(PINS))
def test_every_case_refuses_by_name_or_matches_the_release(stem, pld_ir, capsys):
    out = [(c["name"], G.run(RP, c, pld_ir)) for c in RP.cases(stem)]
    kinds = collections.Counter(o[0] for _, o in out)
    admission = collections.Counter(o[1] for _, o in out if o[0] == "admission")
    other = collections.Counter(o[1] for _, o in out if o[0] == "refused")
    gaps = [o[1] for _, o in out if o[0] == "match"]
    with capsys.disabled():
        print(f"\n{stem}: {len(out)} cases; build and match {kinds['match']}, "
              f"refused by the admission {dict(admission)}, refused for another named reason "
              f"{sum(other.values())} {dict(other)}, build and differ {kinds['differs']}; "
              f"largest gap within TOL {max(gaps) if gaps else None}")
    errors = [f"{name}: {o[1]}" for name, o in out if o[0] == "error"]
    assert not errors, "not a refusal by name:\n" + "\n".join(errors)
    differs = [f"{name}: {o[1]}" for name, o in out if o[0] == "differs"]
    assert not differs, "builds and differs from the release (a silent wrong frame):\n" + "\n".join(differs)
    assert (kinds["match"], dict(admission), dict(other)) == PINS[stem], (
        "the counts moved; update PINS only with a reviewed change to what head 1 builds or refuses")
