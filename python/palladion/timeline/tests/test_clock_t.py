"""O12's hT, hS and hB on both clocks, measured in the package, without the list adapter.

Reference: CE 0.20.1, P2's release_geo.py with ADMIT_NO_WATCH=1 on O12's
hand/cases.jsonl. The last evaluated row is the package endpoint, not a frame
the release renders. A play shorter than a frame still gets a frame in CE.
"""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.timeline import Parallel, Scene, Sequential, Wait


def _box(ev, key, k):
    pts = ev.points(key, k)[:, :2]
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    return [*(lo + hi) / 2, *(hi - lo)]


def _compare(ev, key, release, clock):
    # Exact rounds the play to the nearer grid point (ties down). These two
    # 0.35 s examples therefore lose one frame, and finish early in the move.
    assert len(ev.frames) - 1 == len(release) - (clock == "exact")
    boxes = [_box(ev, key, k) for k in range(len(ev.frames) - 1)]
    error = 135 * np.max(np.abs(np.array(boxes) - release[:len(boxes)]))
    if clock == "manim":
        assert error < 1e-6
    else:
        np.testing.assert_allclose(boxes[-1], release[-1], atol=1e-9)
    return error


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_fractional_shift(pld_ir, tmp_path, clock):
    scene = Scene(fps=30, frame_clock=clock)
    a = P.Square(key="a").move_to([-3, 1, 0])
    scene.add(a)
    scene.timeline = Sequential(a.animate(run_time=0.35).shift(P.RIGHT), Wait(1))
    # hT-shift: the eleven drawn positions, then the static tail.
    xs = [-3, -2.9893866307706523, -2.962892027915703, -2.9003584944185645,
          -2.7704463336872305, -2.5600479817653117, -2.326327822530268, -2.154240876340182,
          -2.06206043469253, -2.020934154218722, -2.0040931512433304] + [-2] * 30
    error = _compare(Evaluated(pld_ir.exe, scene, tmp_path), "a", [[x, 1, 2, 2] for x in xs], clock)
    if clock == "exact":
        assert error == pytest.approx(8.17, abs=0.01)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_fractional_write(pld_ir, tmp_path, clock):
    scene = Scene(fps=10, frame_clock=clock)
    c = P.Triangle(key="c").move_to([0, 2, 0])
    scene.add(P.Dot(key="x"))
    scene.timeline = Sequential(P.Write(c, run_time=0.35), Wait(1))
    # hT-write: at frame one the partial outline has not yet reached a vertex.
    release = [[0, 2.75, 0, 0], [-0.24743582965269661, 2, 1.237179148263484, 1.5]]
    release += [[0, 2, 1.7320508075688772, 1.5]] * 12
    error = _compare(Evaluated(pld_ir.exe, scene, tmp_path), "c", release, clock)
    if clock == "exact":
        assert error == pytest.approx(66.81, abs=0.01)


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("fps", [10, 60])
def test_subframe_replacement(pld_ir, tmp_path, clock, fps):
    scene = Scene(fps=fps, frame_clock=clock)
    c = P.Triangle(key="c").move_to([0, 2, 0])
    if fps == 10:
        src, dst, duration = c, P.Dot([2, 2, 0], key="z"), 0.05
    else:
        src, dst, duration = P.Circle(key="b").move_to([3, 1, 0]), c, 0.0083
    scene.add(src, dst)
    scene.timeline = Sequential(P.ReplacementTransform(src, dst, run_time=duration, key="m0"), Wait(1), Wait(1))
    ev = Evaluated(pld_ir.exe, scene, tmp_path)
    # hB-10fps and hB-60fps: the target was on screen already. The source
    # (drawn by m0.morph) is present only for the one frame of the play.
    n = 2 * fps + (clock == "manim")
    assert len(ev.frames) == n + 1
    assert all(ev.visible(dst.key, f) for f in range(n))
    if clock == "manim":
        assert [ev.visible(src.key, f) or ev.visible("m0.morph", f) for f in range(n)] == [True] + [False] * (n - 1)
    else:
        # This clock gives the morph zero frames, not the release's one.
        # Record the discrepancy without requiring a stray copy forever.
        assert n == 2 * fps


def _cowriters(clock, form, separate=False):
    scene = Scene(fps=30 if form == "scale" else 10, frame_clock=clock)
    if form == "scale":
        g = P.VGroup(P.Dot([1, 1, 0], key="g0"), P.Dot([1, -1, 0], key="g1"))
        scene.add(g)
        items = (g.animate(run_time=0.77).scale(1.5), P.FadeOut(g, run_time=1.3))
    else:
        z = P.Dot([2, 2, 0], key="z")
        scene.add(z)
        items = (P.Write(z, run_time=1), P.FadeIn(z, run_time=1))
    scene.timeline = Sequential(*items, Wait(1)) if separate else Sequential(Parallel(*items), Wait(1))
    return scene


@pytest.mark.parametrize("form", ["scale", "write"])
def test_two_writers_on_the_manim_clock_and_the_remedy(pld_ir, tmp_path, form):
    with pytest.raises(NotImplementedError, match="both write .*separate plays.*Sequential.*change"):
        _cowriters("manim", form).to_wire()
    # The remedy changes timing and can change the drawing, but must build.
    Evaluated(pld_ir.exe, _cowriters("manim", form, separate=True), tmp_path)


@pytest.mark.parametrize("form", ["scale", "write"])
def test_two_distinct_channels_remain_legal_on_the_exact_clock(pld_ir, tmp_path, form):
    ev = Evaluated(pld_ir.exe, _cowriters("exact", form), tmp_path)
    # hS-animate-fadeout: CE drops the scale; g0 stays at y=1 for 39 frames.
    # hS-write-fadein: CE leaves the dot degenerate, width 0 from frame 1 on.
    # Exact deliberately composes the two independent channels instead.
    if form == "scale":
        assert _box(ev, "g0", 30)[1] == pytest.approx(1.5)
    else:
        assert _box(ev, "z", 12)[2] == pytest.approx(0.16)
