"""Head 1 against the whole release-parity grid (C3 V10's six goldens, `release_parity.py` beside this file): each
case refuses by name or builds and draws what the pinned release draws, frame for frame, by the alignment in
`palladion/animation/tests/release_grid.py`, which sets the written value and y's centre x against the release at
every compared frame. Per golden, four counts are pinned: cases that build and match, cases the floor refuses
(`_refuse_held_state`), cases refused for another named reason (by reason), and cases that build and differ, which
must be none: a case that builds and differs is a silent wrong frame.

Values match within 1e-9 (`release_grid.TOL`). The largest gap seen is 8.9e-16, and it comes from the two sides'
summation order: Manim sums a step into its points and reads the centre back from their bounding box, the build
sums it into a translation beside a fixed offset.

Merge order: the grid lands as its own pull request ahead of head 1; until then `release_parity.py` is not beside
this file and the test skips, saying so (or reads a copy from `PALLADION_RELEASE_PARITY`). It runs in the c3-sdk job
(all of `tests/parity`); a fixed sample runs in unit (`test_release_parity_sample.py`).

Update a pin only with a reviewed change to what head 1 builds or refuses.
"""
from __future__ import annotations

import collections

import pytest

from palladion.animation.tests import release_grid as G

RP = G.grid()

# Per golden: (build and match, refused by the floor, {another named refusal: count}); cases that build and differ
# are asserted to be none, apart from the pins. Refusals counted with V10's grid at 7d655236c on the MacBook (no
# pld-ir needed to refuse). PENDING THE HOST RUN: the cases that build (forms_argument 18, exemption 34) are pinned
# as matching except forms_argument's 12 PROPERTY_CONFLICT; their match is confirmed only by a run with pld-ir.
PINS = {
    "release_parity_floor_step": (0, 696, {"UpdaterRefused at _check_writers": 16}),
    "release_parity_floor_argument": (0, 712, {}),
    "release_parity_forms_step": (0, 515, {"ValueError at _check_frame_clock": 76,
                                           "UpdaterRefused at _check_writers": 18,
                                           "UpdaterRefused at _refuse_stopped": 14}),
    "release_parity_forms_argument": (6, 553, {"ValueError at _check_frame_clock": 76,
                                               "UpdaterRefused at _refuse_stopped": 14,
                                               # Shipped as a named refusal, and AD18's work to build: issue #2,
                                               # https://github.com/ssfskim/palladion/issues/2#issuecomment-7667974000
                                               "the engine's PROPERTY_CONFLICT": 12}),
    "release_parity_back_to_back": (0, 96, {}),
    "release_parity_exemption": (34, 23, {"UpdaterRefused at _refuse_return": 3}),
}


@pytest.mark.skipif(RP is None, reason="the release-parity grid (tests/parity/release_parity.py and its goldens) is "
                                       "not here yet: it lands ahead of head 1, or set PALLADION_RELEASE_PARITY")
@pytest.mark.parametrize("stem", list(PINS))
def test_every_case_refuses_by_name_or_matches_the_release(stem, pld_ir, capsys):
    out = [(c["name"], G.run(RP, c, pld_ir)) for c in RP.cases(stem)]
    kinds = collections.Counter(o[0] for _, o in out)
    other = collections.Counter(o[1] for _, o in out if o[0] == "refused")
    gaps = [o[1] for _, o in out if o[0] == "match"]
    with capsys.disabled():
        print(f"\n{stem}: {len(out)} cases; build and match {kinds['match']}, refused by the floor {kinds['floor']}, "
              f"refused for another named reason {sum(other.values())} {dict(other)}, build and differ "
              f"{kinds['differs']}; largest gap within TOL {max(gaps) if gaps else None}")
    errors = [f"{name}: {o[1]}" for name, o in out if o[0] == "error"]
    assert not errors, "not a refusal by name:\n" + "\n".join(errors)
    differs = [f"{name}: {o[1]}" for name, o in out if o[0] == "differs"]
    assert not differs, "builds and differs from the release (a silent wrong frame):\n" + "\n".join(differs)
    assert (kinds["match"], kinds["floor"], dict(other)) == PINS[stem], (
        "the counts moved; update PINS only with a reviewed change to what head 1 builds or refuses")
