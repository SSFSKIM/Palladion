"""A fixed sample of the release-parity grid, one case per wrapper and form, so a break shows on a plain unit run:
each refuses as pinned (`release_grid`), with the Python stepped bake withheld (the conftest), and with it on
each scene the bake takes builds the release's frames or is refused by name (`bake_on`, needing pld-ir). No case of the grid builds: every one's updater takes dt under a suspender
of its carrier (clause 5 of the admission), or writes another object through its argument (clause 1). The whole grid, with its
pinned counts, is `tests/parity/test_release_parity_grid.py` in the c3-sdk job. The grid lands ahead of head 1;
until then this skips, saying so (or reads a copy from `PALLADION_RELEASE_PARITY`)."""

from __future__ import annotations

import collections

import pytest

from . import release_grid as G

RP = G.grid()
needs_grid = pytest.mark.skipif(RP is None, reason="the release-parity grid (tests/parity/release_parity.py and its "
                                                   "goldens) is not here yet: it lands ahead of head 1, or set "
                                                   "PALLADION_RELEASE_PARITY")

REFUSED = {
    "H bare d=1 | step": "clause 5",
    "H Succession first d=1 | step": "clause 5",
    "H Succession last d=2 | argument": "clause 1",
    "H in a group d=2 | step": "clause 5",
    "L bare d=1 + M bare d=2 | step": "clause 5",
    "L Succession last d=1 + M bare d=1 | argument": "clause 1",
    "H bare d=1 ; L bare d=1 | step": "clause 5",
    "1 LaggedStart, H staggered d=1 | step": "clause 5",
    "1 LaggedStartMap of Indicate over VGroup(x, z) d=2 | argument": "clause 1",
    "3 a holder over x's group d=1 | step": "clause 5",
    "5 a hold too short to take a frame | step": "clause 5",
    "6 H, its Wait frozen_frame=True d=1 | step": "ValueError at _check_frame_clock",
    "7 L in a group in a Succession in a group d=2 | argument": "clause 1",
    "9 retimed Succession over H d=1 | step": "clause 5",
    "9w retimed AnimationGroup over H with y's move inside d=1 | step": "clause 5",
    "4 an introducer member with no group= d=1 | step": "clause 5",
    "Indicate top-level 1.5 s + M bare d=1 | argument": "clause 1",
    "FadeOut top-level 1.5 s ; FadeOut top-level 1.5 s | step": "clause 5",
    "FadeOut top-level 1.5 s | stroke": "clause 5",
    "2 .animate on x d=1 | stroke": "clause 5",
    "FadeIn top-level 1.5 s | step": "clause 5",
    "Indicate top-level 1.5 s | stroke": "clause 5",
}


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
    assert kind in ("admission", "refused") and why == REFUSED[name], (kind, why)


# With the bake on, each scene's outcome, pinned: the release's frames by the alignment below
# ("match"), or the one refusal by name expected of it, from the phase that raises it. Every
# other outcome fails, an admission refusal among them (the bake takes every case the
# admission refuses), and the bake's own `BAKE_NEEDS_RUNNER` (its samples dropped).
# Exact has no copy passes and keeps its hold refusal.
BAKED = {name: ("refused", "UpdaterRefused at _refuse_held") for name in REFUSED}
BAKED.update({
    "6 H, its Wait frozen_frame=True d=1 | step": ("refused", "ValueError at _check_frame_clock"),  # before the bake
    "FadeOut top-level 1.5 s ; FadeOut top-level 1.5 s | step": ("refused", "UpdaterRefused at _refuse_return"),
})
# A play no release record ran whole (a container no record holds: a LaggedStart, a Succession, a group with no
# `group=` or over a VGroup, a hold shorter than any recorded) refuses the whole scene first (C3's whole-scene rule);
# trunk refuses each of these at `_refuse_held`.
BAKED.update({name: ("refused", "BAKE_UPDATER_BESIDE_UNRECORDED_PLAY at _refuse_unrecorded") for name in (
    "L Succession last d=1 + M bare d=1 | argument", "1 LaggedStartMap of Indicate over VGroup(x, z) d=2 | argument",
    "3 a holder over x's group d=1 | step", "5 a hold too short to take a frame | step",
    "7 L in a group in a Succession in a group d=2 | argument",
    "9w retimed AnimationGroup over H with y's move inside d=1 | step",
    "4 an introducer member with no group= d=1 | step")})


@needs_grid
@pytest.mark.parametrize("name", list(REFUSED))
def test_a_sampled_case_the_bake_takes_draws_the_releases_frames_or_is_refused_as_pinned(name, pld_ir, bake_on):
    """The same scenes with the bake on: each builds from its two compiles and draws the pinned
    release's frames, or is refused by name as pinned (`BAKED`)."""
    kind, why = G.run(RP, _case(name), pld_ir=pld_ir, baked=True)
    want, reason = BAKED[name]
    assert kind == want and (reason is None or why == reason), (kind, why)


@needs_grid
@pytest.mark.parametrize("name", ["FadeIn top-level 1.5 s | step", "FadeOut top-level 1.5 s | stroke",
                                   "2 .animate on x d=1 | stroke"])
def test_copy_positions_step_but_their_paint_stops_on_the_manim_clock(name, pld_ir, bake_on):
    kind, why = G.run(RP, _case(name), pld_ir=pld_ir, baked=True, frame_clock="manim")
    if name.endswith("| step"):
        assert kind == "match", why
    else:
        assert (kind, why) == ("refused", "UpdaterRefused at _targets")


def test_the_alignment_holds_y_at_every_frame_it_compares():
    """y's centre x is set against the release at every compared frame of a case that builds, so a build that moves
    y on the wrong clock (form 9w: y's move inside a retimed wrapper) differs even where the written value agrees."""
    row = collections.namedtuple("row", "calls value y_x zero_step")
    call = collections.namedtuple("call", "source dt")
    value = [0.1 * k for k in range(4)]
    y_x = [-2.0 + 0.5 * k for k in range(4)]
    rel = [row((call("U", 0.1),), value[k], y_x[k], False) for k in range(3)]
    assert G.compare(rel, value, y_x, [True] * 4) == (None, 0.0)
    moved = [*y_x[:2], y_x[2] + 0.25, y_x[3]]
    bad, _ = G.compare(rel, value, moved, [True] * 4)
    assert bad is not None and bad.startswith("frame 2: y.x"), bad


def test_same_index_catches_a_step_carried_across_a_zero_boundary():
    row = collections.namedtuple("row", "value y_x")
    rel = [row(x, 0.) for x in [0., .1, .1, .2]]
    assert G._same_index(rel, [0., .1, .1, .2, .2], [0.] * 5) == ("match", 0.)
    kind, why = G._same_index(rel, [0., .1, .2, .3, .3], [0.] * 5)
    assert kind == "differs" and why.startswith("frame 2:")
