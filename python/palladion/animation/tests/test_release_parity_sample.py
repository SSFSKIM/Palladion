"""A fixed sample of the release-parity grid, one case per wrapper and form, so a break shows on a plain unit run:
each refuses as pinned, or builds and draws what the pinned release draws (`release_grid`). The whole grid, with its
pinned counts, is `tests/parity/test_release_parity_grid.py` in the c3-sdk job. The grid lands ahead of head 1;
until then this skips, saying so (or reads a copy from `PALLADION_RELEASE_PARITY`)."""

from __future__ import annotations

import pytest

from . import release_grid as G

RP = G.grid()
needs_grid = pytest.mark.skipif(RP is None, reason="the release-parity grid (tests/parity/release_parity.py and its "
                                                   "goldens) is not here yet: it lands ahead of head 1, or set "
                                                   "PALLADION_RELEASE_PARITY")

REFUSED = {
    "H bare d=1 | step": "floor",
    "H Succession first d=1 | step": "floor",
    "H Succession last d=2 | argument": "floor",
    "H in a group d=2 | step": "floor",
    "L bare d=1 + M bare d=2 | step": "UpdaterRefused at _check_writers",
    "L Succession last d=1 + M bare d=1 | argument": "floor",
    "H bare d=1 ; L bare d=1 | step": "floor",
    "1 LaggedStart, H staggered d=1 | step": "floor",
    "1 LaggedStartMap of Indicate over VGroup(x, z) d=2 | argument": "floor",
    "3 a holder over x's group d=1 | step": "floor",
    "5 a hold too short to take a frame | step": "floor",
    "6 H, its Wait frozen_frame=True d=1 | step": "ValueError at _check_frame_clock",
    "7 L in a group in a Succession in a group d=2 | argument": "floor",
    "9 retimed Succession over H d=1 | step": "floor",
}
BUILT = ["2 .animate on x d=1 | stroke", "4 an introducer member with no group= d=1 | step"]


def _case(name):
    for stem in RP.STEMS:
        for c in RP.cases(stem):
            if c["name"] == name:
                return c
    raise KeyError(name)


@needs_grid
@pytest.mark.parametrize("name", list(REFUSED))
def test_a_sampled_case_refuses_as_pinned(name):
    kind, why = G.run(RP, _case(name), pld_ir="")
    assert (kind if kind == "floor" else why) == REFUSED[name], (kind, why)


@needs_grid
@pytest.mark.parametrize("name", BUILT)
def test_a_sampled_case_builds_and_matches_the_release(name, pld_ir):
    kind, why = G.run(RP, _case(name), pld_ir)
    assert kind == "match", (kind, why)
