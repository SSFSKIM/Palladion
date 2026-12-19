"""O12's hT, hS and hB on both clocks, measured in the package, without the list adapter.

Reference: CE 0.20.1, P2's release_geo.py with ADMIT_NO_WATCH=1 on O12's
hand/cases.jsonl. The last evaluated row is the package endpoint, not a frame
the release renders. A play shorter than a frame still gets a frame in CE.
"""

import warnings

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
def test_two_writers_on_both_clocks_and_the_remedy(pld_ir, tmp_path, form):
    detail = "Keep .*FadeOut alone" if form == "scale" else "point.*collapsed"
    with pytest.raises(NotImplementedError, match=f"both write .*{detail}.*separate plays.*Sequential.*change") as e:
        _cowriters("manim", form).to_wire()
    assert e.value.code == "PLAY_COWRITE"
    with pytest.warns(UserWarning, match=f"PLAY_COWRITE_COMPOSED.*{detail}") as caught:
        Evaluated(pld_ir.exe, _cowriters("exact", form), tmp_path)
    assert [w.message.code for w in caught] == ["PLAY_COWRITE_COMPOSED"]
    for clock in ("exact", "manim"):
        # The remedy changes timing and can change the drawing, but must build.
        Evaluated(pld_ir.exe, _cowriters(clock, form, separate=True), tmp_path)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_fade_alone_is_the_release_picture_for_the_scale_then_fade_pair(pld_ir, tmp_path, clock):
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
    ev = Evaluated(pld_ir.exe, _cowriters(clock, "scale", only_fade=True), tmp_path)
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


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("kind", ["group", "member", "intersecting"])
def test_a_later_rewriter_of_a_shared_member_is_not_disjoint(clock, kind):
    a, b, c = P.Dot(), P.Dot([1, 0, 0]), P.Dot([2, 0, 0])
    first = P.VGroup(a, b) if kind != "member" else b
    second = b if kind == "group" else P.VGroup(b, c)
    scene = Scene(fps=30, frame_clock=clock)
    scene.add(a, b, c)
    scene.timeline = Sequential(Parallel(first.animate.shift(P.UP), P.FadeOut(second)))
    _check_clock(scene)


def test_ce_writer_table_covers_every_exported_animation():
    from palladion.timeline.cowrites import WRITES
    from palladion.timeline.tests.test_frame_clock import _RECEIVERS

    assert WRITES.keys() == _RECEIVERS.keys()


def _move_scene(first, later, clock="exact"):
    d = P.Dot(key="d")
    s = Scene(fps=10, frame_clock=clock)
    s.add(d)
    make = {"fill": lambda: d.animate.set_fill(opacity=.25), "scale": lambda: d.animate.scale(1.5),
            "move": lambda: P.MoveAlongPath(d, P.Line(P.ORIGIN, 2 * P.RIGHT)), "fade": lambda: P.FadeOut(d),
            "wiggle": lambda: P.Wiggle(d, run_time=1), "flow": lambda: P.PhaseFlow(lambda p: P.UP, d)}
    s.timeline = Sequential(Parallel(make[first](), make[later]()), Wait(.5))
    return s


@pytest.mark.parametrize("first", ["fill", "fade"])
@pytest.mark.parametrize("later", ["move", "wiggle"])
def test_later_motion_keeps_the_first_writers_paint(pld_ir, tmp_path, first, later):
    # CE 0.20.1, 10 fps. MoveAlongPath moves the current object, not a
    # starting copy. At frame 5 both runs have x=1; reversing the pair
    # (MoveAlongPath then .animate.set_fill) leaves x=0 on all 15 frames.
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        ev = Evaluated(pld_ir.exe, _move_scene(first, later), tmp_path)
    assert not any(getattr(w.message, "code", "") == "PLAY_COWRITE_COMPOSED" for w in seen)
    xs = [0, .022893159077, .082571319572, .228073060179, .531613156098, 1,
          1.468386843902, 1.771926939821, 1.917428680428, 1.977106840923] + [2] * 5
    widths = [.16, .16002868, .16015325, .1610192, .17073074, .176, .17073074,
              .1610192, .16015325, .16002868] + [.16] * 5
    assert len(ev.frames) == len(xs) + 1
    for k, x in enumerate(xs):
        if first == "fade" and k >= 10:
            assert not ev.visible("d", k)
            continue
        assert ev.visible("d", k)
        want = [x, 0, .16, .16] if later == "move" else [0, 0, widths[k], widths[k]]
        np.testing.assert_allclose(_box(ev, "d", k), want, atol=1e-8)
        assert ev.style("d", k)[3] == pytest.approx(1 - (.375 if first == "fill" else .5) * x)


@pytest.mark.parametrize("clock", ["exact", "manim"])
@pytest.mark.parametrize("pair", [("move", "fill"), ("fill", "flow")])
def test_later_rewrite_or_incremental_step_is_named(clock, pair):
    _check_clock(_move_scene(*pair, clock))


def _check_clock(scene):
    if scene.frame_clock == "manim":
        with pytest.raises(NotImplementedError) as err:
            scene.to_wire()
        assert err.value.code == "PLAY_COWRITE"
    else:
        with pytest.warns(UserWarning, match="PLAY_COWRITE_COMPOSED") as caught:
            scene.to_wire()
        # the receiver's members make its play's subject one that holds members: PLAY_PAINT_ORDER is its own test's
        assert [w.message.code for w in caught if w.message.code != "PLAY_PAINT_ORDER"] == ["PLAY_COWRITE_COMPOSED"]


@pytest.mark.parametrize("wrap", ["Parallel", "AnimationGroup", "LaggedStart", "ChangeSpeed"])
def test_a_wrapper_does_not_hide_a_simultaneous_writer(wrap):
    s = Scene(fps=10)
    d = P.Dot()
    s.add(d)
    a, b = d.animate.shift(P.RIGHT), P.FadeOut(d)
    item = {"Parallel": lambda: Parallel(a, b),
            "AnimationGroup": lambda: P.AnimationGroup(a, b),
            "LaggedStart": lambda: P.LaggedStart(a, b, lag_ratio=.5),
            "ChangeSpeed": lambda: Parallel(P.ChangeSpeed(a, speedinfo={.5: 2.}), b)}[wrap]()
    s.timeline = Sequential(item)
    _check_clock(s)


def test_same_family_in_turn_and_disjoint_families_in_parallel_build():
    s = Scene(fps=10)
    a, b = P.Dot(), P.Dot()
    s.add(a, b)
    s.timeline = Sequential(Parallel(a.animate.shift(P.UP), P.FadeOut(b)),
                            P.Succession(a.animate.shift(P.RIGHT), P.FadeOut(a)))
    s.to_wire()


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_the_receivers_drawn_children_count_but_not_siblings(clock):
    from palladion.animation.tests.golden import Owned

    def scene(siblings):
        a, b = P.Dot(), P.Dot(P.RIGHT)
        owner = Owned(a, b)
        s = Scene(fps=10, frame_clock=clock)
        s.add(owner)
        s.timeline = Sequential(Parallel((a if siblings else owner).animate.shift(P.UP), P.FadeOut(b)))
        return s

    _check_clock(scene(False))
    scene(True).to_wire()


@pytest.mark.parametrize("placement", ["pinned", "nested"])
def test_placing_a_play_does_not_hide_its_internal_writers(placement):
    s = Scene(fps=10)
    d = P.Dot()
    s.add(d)
    pair = Parallel(d.animate.shift(P.UP), P.FadeOut(d))
    s.timeline = Sequential(pair.at(1) if placement == "pinned" else Parallel(Wait(2), Sequential(Wait(1), pair)))
    _check_clock(s)


def _group_pair(pair, window):
    s = Scene(fps=10)
    d = P.Dot(key="d")
    s.add(d)
    if pair == "replace":
        first = P.ReplacementTransform(d, P.Dot(P.UP, key="a"))
        last = P.ReplacementTransform(d, P.Dot(2 * P.RIGHT, key="b"))
    else:
        first = (P.FadeIn if pair == "in-out" else P.FadeOut)(d, run_time=.5 if window == "covered" else 1)
        if window == "offset":
            first.set_rate_func(lambda t: .25 + .75 * t)
        last = P.FadeOut(d, run_time=.5 if window == "short" else 1)
    s.timeline = Sequential(P.AnimationGroup(first, last, lag_ratio=.5 if window == "stagger" else 0), Wait(.5))
    return s


@pytest.mark.parametrize("window", ["same", "covered", "stagger", "short", "offset"])
@pytest.mark.parametrize("pair", ["in-out", "out-out"])
def test_later_fade_must_cover_an_unchanged_start(pld_ir, tmp_path, pair, window):
    # CE 0.20.1: begin() of the first fade sets the opacity copied by
    # the next. These are the release's drawn frames, before cleanup.
    fade = [1, .98855342, .95871434, .88596347, .73419342, .5, .26580658,
            .11403653, .04128566, .01144658]
    prefix = fade[:5] if window == "stagger" else []
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        ev = Evaluated(pld_ir.exe, _group_pair(pair, window), tmp_path)
    n = len(prefix) + len(fade)
    assert len(ev.frames) == n + 6
    assert [ev.visible("d", i) for i in range(n + 5)] == [True] * n + [False] * 5
    alpha = [ev.style("d", i)[3] for i in range(n)]
    warnings_here = [w for w in got if getattr(w.message, "code", None) == "PLAY_COWRITE_COMPOSED"]
    if pair == "out-out" and window in ("same", "covered"):
        np.testing.assert_allclose(alpha, fade, atol=1e-8)
        assert not warnings_here
    elif window == "stagger" and pair == "out-out":
        # This sampling happens to agree; the later window does not
        # cover the earlier window, so there is no structural proof.
        np.testing.assert_allclose(alpha, prefix + fade, atol=1e-8)
        assert len(warnings_here) == 1
    else:
        assert len(warnings_here) == 1
        if pair == "in-out" and window not in ("short", "offset"):
            # CE stays transparent once FadeOut starts. Exact, drawing
            # FadeOut from the group's start value, is opaque there.
            assert alpha[len(prefix)] == pytest.approx(1)
            if not prefix:
                assert "alpha 0" in str(warnings_here[0].message) and "1 to 0" in str(warnings_here[0].message)
        if window == "short":
            assert alpha[6] > .25  # CE still has the second FadeOut's 0


_COVER_FADES = {
    "out_out_same": lambda d: (P.FadeOut(d), P.FadeOut(d)),
    "out_out_covered": lambda d: (P.FadeOut(d, run_time=.5), P.FadeOut(d)),
    "fill_out_same": lambda d: (d.animate.set_fill(opacity=.3), P.FadeOut(d)),
}


@pytest.mark.parametrize("case", sorted(_COVER_FADES))
def test_siblings_covered_by_a_later_fade_are_unwarned_only_where_they_draw_manims_frames(
        pld_ir, tmp_path, case):
    # `cover_fades_manim.json`: the pinned Manim's drawn frames of these plays (its generator,
    # `cover_fades_manim.py`, beside this file). Two writers that are siblings in one group,
    # here inside a Sequential, are the flat form's, not the nested co-write's (AD18's named
    # difference): it leaves them unwarned where the later fade covers an unchanged start
    # (`cowrites._covered`), and that stands on these rows: unwarned, the exact build draws
    # Manim's opacities, zeros included, to 1/255, and its visibility frame for frame.
    import json
    from pathlib import Path

    record = json.loads((Path(__file__).with_name("cover_fades_manim.json")).read_text())[case]
    s = Scene(fps=10)
    d = P.Dot(key="d")
    s.add(d)
    s.timeline = Sequential(P.AnimationGroup(*_COVER_FADES[case](d)), Wait(.5))
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        ev = Evaluated(pld_ir.exe, s, tmp_path)
    warned = [w for w in got if getattr(w.message, "code", None) == "PLAY_COWRITE_COMPOSED"]
    assert len(ev.frames) >= len(record)
    drawn = [(ev.style("d", i)[3], ev.style("d", i)[7], ev.visible("d", i)) for i in range(len(record))]
    agree = all(vis == r[2] and (not vis or (abs(f - r[0]) <= 1 / 255 and abs(k - r[1]) <= 1 / 255))
                for (f, k, vis), r in zip(drawn, record))
    if not warned:
        assert agree, (drawn, record)
    assert case == "fill_out_same" or not warned


@pytest.mark.parametrize("window", ["same", "stagger"])
def test_two_replacements_of_the_same_source_name_the_release_error(pld_ir, tmp_path, window):
    # On CE 0.20.1 the second replace raises "Could not find Dot in
    # scene" on cleanup. The exact build keeps both targets.
    with pytest.warns(UserWarning, match="PLAY_COWRITE_COMPOSED.*raises.*cleanup.*two morph.*both targets"):
        ev = Evaluated(pld_ir.exe, _group_pair("replace", window), tmp_path)
    assert sorted(ev.drawn(len(ev.frames) - 2)) == ["a", "b"]
