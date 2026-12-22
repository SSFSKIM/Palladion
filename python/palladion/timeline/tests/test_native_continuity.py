"""One native score: a short motion settles; its live follower and a recurrence continue."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated


def _centre(ev, name, frame):
    xy = ev.points(name, frame)[:, :2]
    return (xy.min(axis=0) + xy.max(axis=0)) / 2


def _score(form, duration, reverse):
    scene = P.Scene(fps=30)
    x = P.ValueTracker(0, key="x")
    y = P.ValueTracker(0, key="y")
    elapsed = P.ValueTracker(0, key="elapsed")
    elapsed.add_updater(lambda m, dt: m.increment_value(dt))
    tip = P.Dot((x.value, y.value, 0.), key="tip")
    hand = P.Dot((elapsed.value, P.expr.time(), 0.), key="hand")
    scene.add(x, y, elapsed, hand)
    members = [
        x.animate(key="run", run_time=duration, rate_func=P.linear).set_value(4),
        y.animate(key="rise", run_time=1.3, rate_func=P.linear).set_value(3),
        P.FadeIn(tip, key="appear", run_time=.8, rate_func=P.linear),
    ]
    if reverse:
        members.reverse()
    if form == "play":
        scene.wait(.52)
        scene.play(*members)
        scene.wait(.37)
        scene.play(x.animate(run_time=.5, rate_func=P.linear).set_value(1))
        scene.wait(.2)
    else:
        scene.timeline = P.Sequential(P.Wait(.52), P.Parallel(*members), P.Wait(.37),
                                      x.animate(run_time=.5, rate_func=P.linear).set_value(1), P.Wait(.2))
    return scene


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("reverse", [False, True])
@pytest.mark.parametrize("duration, length", [(.52, 16), (23 / 30, 23)])
def test_short_member_settles_without_stopping_live_motion(pld_ir, tmp_path, form, reverse, duration, length):
    ev = Evaluated(pld_ir.exe, _score(form, duration, reverse), tmp_path)
    assert ev.spans["run"] == (16, 16 + length)
    assert ev.spans["rise"] == (16, 55)
    assert ev.spans["appear"] == (16, 40)
    assert len(ev.frames) == 87 + 1  # solved end included
    frames = np.arange(88)
    x = 4 * np.clip((frames - 16) / length, 0., 1.) - 3 * np.clip((frames - 66) / 15, 0., 1.)
    y = 3 * np.clip((frames - 16) / 39, 0., 1.)
    assert not any(ev.visible("tip", f) for f in range(16))
    assert all(ev.visible("tip", f) for f in range(17, 87))
    np.testing.assert_allclose([_centre(ev, "tip", f) for f in frames[16:]], np.c_[x, y][16:], atol=1e-9)
    np.testing.assert_allclose([_centre(ev, "hand", f) for f in frames], np.c_[frames, frames] / 30, atol=1e-9)
    np.testing.assert_allclose([ev.prop("tip", "opacity", f)[0] for f in range(16, 56)],
                               np.clip(np.arange(40) / 24, 0., 1.), atol=1e-9)


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("split", [False, True])
def test_recurrence_starts_and_stops_on_wait_cuts(pld_ir, tmp_path, form, split):
    s = P.Scene(fps=30)
    sample = P.ValueTracker(0, key="sample")
    hand = P.Dot((sample.value, P.expr.time(), 0.), key="hand")
    s.add(sample, hand)
    attach = P.AddUpdater(sample, lambda m, dt: m.increment_value(3 * dt))
    turn = P.AddUpdater(sample, lambda m, dt: m.increment_value(-6 * dt))
    stop = P.ClearUpdaters(sample)
    release = P.ClearUpdaters(sample)
    middle = [P.Wait(.2), P.Wait(10 / 30)] if split else [P.Wait(.52)]
    if form == "play":
        s.wait(.52)
        s.play(attach)
        for wait in middle:
            s.play(wait)
        s.play(stop)
        s.play(turn)
        s.wait(.52)
        s.play(release)
        s.wait(.52)
    else:
        s.timeline = P.Sequential(P.Wait(.52), attach, *middle, stop, turn, P.Wait(.52), release, P.Wait(.52))
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert len(ev.frames) == 65
    frames = np.arange(65)
    active = np.clip(frames - 16, 0, 16) - 2 * np.clip(frames - 32, 0, 16)
    np.testing.assert_allclose([_centre(ev, "hand", f) for f in frames],
                               np.c_[active / 10, frames / 30], atol=1e-9)


@pytest.mark.parametrize("form", ["play", "tree"])
@pytest.mark.parametrize("pin", [15, 16])
def test_short_release_and_snapshot_share_the_solved_boundary(pld_ir, tmp_path, form, pin):
    s = P.Scene(fps=30)
    x = P.ValueTracker(0, key="x")
    held = P.Dot((x.value, 1., 0.), key="held")
    saved = P.ValueTracker(-1, key="saved")
    marker = P.Dot((saved.value, -1., 0.), key="marker")
    s.add(x, held, saved, marker)
    fade = P.FadeIn(held, run_time=.52, key="release", suspend_mobject_updating=True)
    drive = x.animate(run_time=1, rate_func=P.linear).set_value(3)
    # Read the displayed dot, not its driver: while held the two differ.
    snap = saved.animate(run_time=0).set_value(held.live.get_center()[0]).at(fade.end)
    # Fix only the end of a downstream three-frame beat. Both solutions
    # are legal for .52 s at 30 fps, so the cut is not known at authoring.
    follow = P.Wait(.1).at(fade.end).until((pin + 3) / 30)
    if form == "play":
        s.play(fade, drive, snap, follow)
    else:
        s.timeline = P.Parallel(follow, snap, drive, fade)
    ev = Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.spans["release"] == (0, pin)
    for f in range(31):
        assert _centre(ev, "held", f)[0] == pytest.approx(0 if f < pin else f / 10)
        assert _centre(ev, "marker", f)[0] == pytest.approx(-1 if f < pin else pin / 10)
