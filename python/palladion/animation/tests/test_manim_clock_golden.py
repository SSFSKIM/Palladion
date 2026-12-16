"""The updater-calls golden under `Scene(frame_clock="manim")` with its updaters traced: each case
of `tests/parity/goldens/updater_calls.json` (the pinned release's loop) is refused by name
(C3's ruling, 2026-12-17: no traced updater call is served on Manim's clock yet). Where the
producer finds Manim's calls of a run, the refusal is the run's (`manimsteps.refuse`), marked
`clock_only` so the play form falls back to the default clock; an admission's refusal (clause 4
or 5) comes first where it applies, on both clocks, and so does the compile's own refusal of a play
it does not draw on Manim's clock."""

from __future__ import annotations

import re

import pytest

from palladion.animation import bake
from palladion.animation.updaters import UpdaterRefused

from .test_bake_parity import _built
from .test_schedule_golden import BUILDS

ADMISSION = r"is not admitted: clause [45] "


@pytest.mark.parametrize("name,build", [pytest.param(n, b, id=n[:70]) for n, b, _ in BUILDS])
def test_a_golden_case_traced_under_the_option_is_refused_by_name(name, build):
    """Refused by the admission (clause 4 or 5, on both clocks), by the compile's own refusal of a
    play this build does not draw on Manim's clock (a lowering's `NotImplementedError`), or, the
    rest, by the run's refusal or the producer's, `clock_only` with the default clock named."""
    s, _ = _built(build)
    with bake._withheld(), pytest.raises((UpdaterRefused, NotImplementedError)) as err:
        s.to_wire()
    text = str(err.value)
    if re.search(ADMISSION, text) or isinstance(err.value, NotImplementedError):
        return
    assert getattr(err.value, "clock_only", False) is True, text
    assert "Build the scene on the exact clock: Scene(frame_clock=\"exact\")" in text, text
