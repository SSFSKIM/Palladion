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


def _cowriters(clock, form, separate=False, only_fade=False, shorter=False, rate=None, updater=False):
    scene = Scene(fps=30 if form == "scale" else 10, frame_clock=clock)
    if form == "scale":
        g = P.VGroup(P.Dot([1, 1, 0], key="g0"), P.Dot([1, -1, 0], key="g1"))
        scene.add(g)
        if updater:
            g[0].add_updater(lambda m, dt: m.shift(P.UP * dt))
        scale = g.animate(run_time=0.77, rate_func=rate or P.smooth).scale(1.5)
        fade = P.FadeOut(g, run_time=0.5 if shorter else 1.3)
        items = (scale, fade)
    else:
        z = P.Dot([2, 2, 0], key="z")
        scene.add(z)
        items = (P.Write(z, run_time=1, rate_func=rate or P.linear), P.FadeIn(z, run_time=1))
    if only_fade:
        scene.timeline = Sequential(fade, Wait(1))
    else:
        scene.timeline = Sequential(*items, Wait(1)) if separate else Sequential(Parallel(*items), Wait(1))
    return scene


@pytest.mark.parametrize("form", ["scale", "write"])
def test_two_writers_on_the_manim_clock_and_the_remedy(pld_ir, tmp_path, form):
    detail = "Keep .*FadeOut alone" if form == "scale" else "point.*collapsed"
    with pytest.raises(NotImplementedError, match=f"both write .*{detail}.*separate plays.*Sequential.*change"):
        _cowriters("manim", form).to_wire()
    # The remedy changes timing and can change the drawing, but must build.
    Evaluated(pld_ir.exe, _cowriters("manim", form, separate=True), tmp_path)


def test_fade_alone_is_the_release_picture_for_the_scale_then_fade_pair(pld_ir, tmp_path):
    # CE renderer's hS-animate-fadeout, two dots at (1, ±1). The later-only
    # control and the pair agree on all 15 columns of every frame.
    opacity = [1, .998034369838, .995505559443, .992256412769, .988088667489, .982753990331,
               .975944233039, .967281698718, .956310901812, .942494306512, .925215834161,
               .903797380911, .877534725126, .845759123660, .807928218435, .763743118040,
               .713277158336, .657088004541, .596274495211, .532441708067, .467558291933,
               .403725504789, .342911995459, .286722841664, .236256881960, .192071781565,
               .154240876340, .122465274874, .096202619089, .074784165839, .057505693488,
               .043689098188, .032718301282, .024055766961, .017246009669, .011911332511,
               .007743587231, .004494440557, .001965630162]
    ev = Evaluated(pld_ir.exe, _cowriters("manim", "scale", only_fade=True), tmp_path)
    assert len(ev.frames) == 70
    for key, y in (("g0", 1), ("g1", -1)):
        for f, alpha in enumerate(opacity):
            assert ev.visible(key, f)
            np.testing.assert_allclose(_box(ev, key, f), [1, y, .16, .16], atol=1e-9)
            np.testing.assert_allclose(ev.style(key, f), [1, 1, 1, alpha, 1, 1, 1, alpha, 0], atol=1e-9)
        assert not any(ev.visible(key, f) for f in range(39, 69))


@pytest.mark.parametrize("form,kwargs", [("scale", {"shorter": True}), ("scale", {"rate": P.linear}),
                                         ("scale", {"updater": True}), ("write", {"rate": P.smooth})])
def test_the_pair_specific_explanation_is_not_general(form, kwargs):
    with pytest.raises(NotImplementedError, match="both write") as caught:
        _cowriters("manim", form, **kwargs).to_wire()
    assert "FadeOut alone" not in str(caught.value) and "collapsed" not in str(caught.value)


def test_a_shorter_fade_only_offers_separate_plays(pld_ir, tmp_path):
    with pytest.raises(NotImplementedError, match="separate plays.*Sequential.*changes the frames"):
        _cowriters("manim", "scale", shorter=True).to_wire()
    Evaluated(pld_ir.exe, _cowriters("manim", "scale", shorter=True, separate=True), tmp_path)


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
