"""Held Python steps against the unaligned CE 0.20.1 release grid.

The frame clock has the release suspension, resume calls and wait entry
already. The default clock does not. Compare at the release's frame, never
at a nearby frame that happens to hold the same value.
"""

import numpy as np
import pytest

import palladion as p
from palladion.animation import bake
from palladion.animation.updaters import UpdaterRefused
from palladion.timeline import Scene, Sequential, Wait

from . import golden, release_grid

RP = release_grid.grid()
ROWS = [(stem, n) for stem in RP.STEMS for n in
        ([0, 1, 10, 11, 12, 13, 14] if stem.endswith("back_to_back") else [0, 1])]
REMEDY = 'Scene(frame_clock="manim")'


def _evaluate(make, pld_ir, tmp_path):
    samples = bake.record(make())
    # These callbacks consume dt and their own working values. No
    # boundary value is inferred or served from an animated clip.
    assert samples.tracks and not samples.served
    scene = make()
    bake.provide(scene, samples)
    return golden.Evaluated(pld_ir, scene, tmp_path)


@pytest.mark.parametrize("stem,i", ROWS)
@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_release_hold(stem, i, clock, pld_ir, tmp_path):
    case = RP.cases(stem)[i]

    def make():
        scene, _ = release_grid.build_scene(RP, case)
        scene.frame_clock = clock
        return scene

    nested, copy = "_forms_" in stem, stem.endswith("exemption")
    if clock == "exact":
        with pytest.raises(UpdaterRefused, match="suspends it within its window") as exc:
            bake.record(make())
        assert (REMEDY in str(exc.value)) == (not nested and not copy)
    elif nested:
        with pytest.raises(NotImplementedError, match="does not yet draw this nesting"):
            bake.record(make())
    elif copy:
        with pytest.raises(UpdaterRefused, match="on the copy of"):
            bake.record(make())
    else:
        ev = _evaluate(make, pld_ir, tmp_path)
        rows = RP.rows(case)
        assert len(ev.frames) == len(rows) + 1
        key = "w" if case["write"] == "argument" else "x"
        for k, row in enumerate(rows):
            for obj, want in ((key, row.value), ("y", row.y_x)):
                x = ev.points(obj, k)[:, 0]
                assert abs((min(x) + max(x)) / 2 - want) * 135 < 1e-6


def test_a_hold_routes_the_step_to_the_bake_not_the_traced_clock(pld_ir):
    """The first floor_step row, and the same updater without its hold.

    The held case executes CE's ordered calls, with no traced emission.
    The unheld control is traceable and meets the clock's named refusal.
    """
    case = RP.cases("release_parity_floor_step")[0]
    assert case["name"] == "H bare d=1 | step"
    held, _ = release_grid.build_scene(RP, case)
    held.frame_clock = "manim"
    samples = bake.record(held)
    track, = samples.tracks
    assert track.prop == "translation" and not samples.served
    assert [v[0] for v in track.values[:-1]] == pytest.approx([r.value for r in RP.rows(case)])

    unheld, _ = release_grid.build_scene(RP, case)
    unheld.frame_clock = "manim"
    unheld.timeline = Sequential(Wait(1), Wait(1))
    with pytest.raises(UpdaterRefused, match="frame_clock"):
        bake.record(unheld)


def _counter_scene(**kw):
    d = p.Dot(key="d")
    d.n = 0

    def step(m, dt):
        m.n += 1
        m.shift(p.RIGHT * (m.n / 100 + dt))

    d.add_updater(step)
    s = Scene(fps=10, **kw)
    s.add(d)
    s.timeline = Sequential(Wait(.3), p.AnimationGroup(Wait(.5), group=d), Wait(.5))
    return s


def test_the_clock_remedy_counts_even_the_zero_calls(pld_ir, tmp_path):
    # CE 0.20.1, updater_calls.py's renderer stub, step as above.
    # The jump at frame 8 includes the resume and wait-entry zero calls.
    with pytest.raises(UpdaterRefused) as exc:
        bake.record(_counter_scene())
    assert REMEDY in str(exc.value) and "timing" in str(exc.value)
    ev = _evaluate(lambda: _counter_scene(frame_clock="manim"), pld_ir, tmp_path)
    expected = [.03, .16, .30, .35, .35, .35, .35, .35, .65, .85, 1.06, 1.28, 1.51]
    assert len(ev.frames) == len(expected) + 1
    np.testing.assert_allclose([ev.prop("d", "translation", k)[0] for k in range(len(expected))], expected, atol=1e-10)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_a_later_copy_cannot_hide_behind_a_plain_hold(clock, pld_ir):
    s = _counter_scene(frame_clock=clock)
    d = s.timeline.items[1].group
    s.timeline = Sequential(p.AnimationGroup(Wait(.5), group=d), p.Indicate(d))
    with pytest.raises(UpdaterRefused) as exc:
        bake.record(s)
    assert REMEDY not in str(exc.value)
    if clock == "manim":
        # Resume of the hold lands on Indicate's first frame, before
        # its first copy call. The later suspender still refuses.
        assert "Indicate" in str(exc.value) and "suspends it" in str(exc.value)
