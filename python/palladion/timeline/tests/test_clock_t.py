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


def _quiet(make):
    """`make()` run with every warning recorded: a legal composition builds without one."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        out = make()
    assert not got, [str(w.message) for w in got]
    return out


def _cowriters(clock, form, separate=False, only_fade=False, shorter=False, rate=None, updater=False,
               reverse=False):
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
    if reverse:
        items = items[::-1]
    if only_fade:
        scene.timeline = Sequential(fade, Wait(1))
    else:
        scene.timeline = Sequential(*items, Wait(1)) if separate else Sequential(Parallel(*items), Wait(1))
    return scene


@pytest.mark.parametrize("form", ["scale", "write"])
def test_two_writers_are_refused_on_manims_clock_and_the_remedy_builds_on_both(pld_ir, tmp_path, form):
    detail = "Keep .*FadeOut alone" if form == "scale" else "point.*collapsed"
    with pytest.raises(NotImplementedError, match=f"both write .*{detail}.*separate plays.*Sequential.*change") as e:
        _cowriters("manim", form).to_wire()
    assert e.value.code == "PLAY_COWRITE"
    for clock in ("exact", "manim"):
        # The remedy changes timing and can change the drawing, but must build.
        Evaluated(pld_ir.exe, _cowriters(clock, form, separate=True), tmp_path)


def _channels(ev):
    """Per frame: visibility, then (when visible) the box and the drawn style, for every keyed node."""
    return [[(ev.visible(k, f), *((_box(ev, k, f), ev.style(k, f).tolist()) if ev.visible(k, f) else ()))
             for k in sorted(ev.ids)] for f in range(len(ev.frames))]


@pytest.mark.parametrize("form", ["scale", "write"])
def test_two_writers_of_one_object_compose_on_the_default_clock_in_either_order(pld_ir, tmp_path, form):
    """Each writer keeps its own channel, whichever is listed first, with no warning. The scale:
    the dots spread about the group's centre over the scale's 23 frames (0.77 s on the 30 fps
    grid) while the fade takes their opacity to 0 over 39 frames and then takes them off. The
    write: the outline is drawn and then filled (a linear Write), every channel multiplied by
    the FadeIn's opacity."""
    runs = [_quiet(lambda r=r: Evaluated(pld_ir.exe, _cowriters("exact", form, reverse=r), tmp_path, name=f"r{r}"))
            for r in (False, True)]
    assert _channels(runs[0]) == _channels(runs[1])
    ev = runs[0]
    if form == "scale":
        assert len(ev.frames) == 70
        for f in range(69):
            if f >= 39:
                assert not ev.visible("g0", f) and not ev.visible("g1", f)
                continue
            k, alpha = 1 + 0.5 * P.smooth(min(f / 23, 1)), 1 - P.smooth(f / 39)
            for key, y in (("g0", 1), ("g1", -1)):
                np.testing.assert_allclose(_box(ev, key, f), [1, y * k, .16 * k, .16 * k], atol=1e-9)
                np.testing.assert_allclose(ev.style(key, f)[[3, 7]], [alpha, alpha], atol=1e-9)
    else:
        assert len(ev.frames) == 21
        for f in range(21):
            t = min(f / 10, 1)
            fill, stroke, width = max(0.0, 2 * t - 1) * P.smooth(t), P.smooth(t), 2 * min(1.0, 2 * (1 - t))
            assert ev.visible("z", f)
            np.testing.assert_allclose(ev.style("z", f)[[3, 7, 8]], [fill, stroke, width], atol=1e-9)
            if f >= 5:  # the outline is whole by the Write's half
                np.testing.assert_allclose(_box(ev, "z", f), [2, 2, .16, .16], atol=1e-9)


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



def _refused_on_manims_clock(scene):
    with pytest.raises(NotImplementedError) as err:
        scene.to_wire()
    assert err.value.code == "PLAY_COWRITE"


def _rises_and_fades(ev, moved=(), faded=(), step=P.UP, start=0, n=10, gone=None):
    """Every keyed dot's channels on their own, at every frame: one in `moved` goes by `step`,
    one in `faded` goes to opacity 0, each along `smooth` over frames [start, start + n); a
    faded dot is off screen from `gone` (the play's end, start + n by default)."""
    gone = start + n if gone is None else gone
    for key in ev.ids:
        x0, y0 = _box(ev, key, 0)[:2]
        for f in range(len(ev.frames)):
            p = P.smooth(min(max((f - start) / n, 0), 1))
            if key in faded and f >= gone:
                assert not ev.visible(key, f), (key, f)
                continue
            assert ev.visible(key, f), (key, f)
            dx, dy = (step[0] * p, step[1] * p) if key in moved else (0, 0)
            np.testing.assert_allclose(_box(ev, key, f), [x0 + dx, y0 + dy, .16, .16], atol=1e-9, err_msg=(key, f))
            assert ev.style(key, f)[3] == pytest.approx(1 - p if key in faded else 1, abs=1e-9), (key, f)


_SHARED = {"group": (("a", "b"), ("b",)), "member": (("b",), ("b", "c")), "intersecting": (("a", "b"), ("b", "c"))}


def _shared(kind, clock="exact", reverse=False):
    a, b, c = P.Dot(key="a"), P.Dot([1, 0, 0], key="b"), P.Dot([2, 0, 0], key="c")
    first = P.VGroup(a, b) if kind != "member" else b
    second = b if kind == "group" else P.VGroup(b, c)
    scene = Scene(fps=30, frame_clock=clock)
    scene.add(a, b, c)
    items = (first.animate.shift(P.UP), P.FadeOut(second))
    scene.timeline = Sequential(Parallel(*(items[::-1] if reverse else items)))
    return scene


@pytest.mark.parametrize("kind", sorted(_SHARED))
def test_a_later_rewriter_of_a_shared_member_is_refused_on_manims_clock(kind):
    _refused_on_manims_clock(_shared(kind, "manim"))


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("kind", sorted(_SHARED))
def test_a_shift_and_a_fade_sharing_a_member_compose_on_the_default_clock(pld_ir, tmp_path, kind, reverse):
    """A dot both moved and faded does both; one only moved or only faded does that alone."""
    moved, faded = _SHARED[kind]
    ev = _quiet(lambda: Evaluated(pld_ir.exe, _shared(kind, reverse=reverse), tmp_path))
    assert len(ev.frames) == 31
    _rises_and_fades(ev, moved, faded, n=30)


def _move_scene(first, later, clock="exact", reverse=False):
    d = P.Dot(key="d")
    s = Scene(fps=10, frame_clock=clock)
    s.add(d)
    make = {"fill": lambda: d.animate.set_fill(opacity=.25), "scale": lambda: d.animate.scale(1.5),
            "move": lambda: P.MoveAlongPath(d, P.Line(P.ORIGIN, 2 * P.RIGHT)), "fade": lambda: P.FadeOut(d),
            "wiggle": lambda: P.Wiggle(d, run_time=1), "flow": lambda: P.PhaseFlow(lambda p: P.UP, d)}
    items = (make[first](), make[later]())
    s.timeline = Sequential(Parallel(*(items[::-1] if reverse else items)), Wait(.5))
    return s


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("first", ["fill", "fade"])
@pytest.mark.parametrize("later", ["move", "wiggle", "flow"])
def test_motion_and_paint_of_one_object_compose_in_either_order(pld_ir, tmp_path, first, later, reverse):
    """A paint change (a fill to 0.25 or a fade out) and a motion of the same dot in one play, 10
    fps: the motion is drawn as it is alone (along the path with `smooth`; Wiggle's scale, which
    peaks at 1.1 halfway; PhaseFlow's unit speed upwards, linear) and the paint as it is alone,
    whichever is listed first, with no warning. The fade takes the dot off at the play's end."""
    ev = _quiet(lambda: Evaluated(pld_ir.exe, _move_scene(first, later, reverse=reverse), tmp_path))
    widths = [.16, .16002868, .16015325, .1610192, .17073074, .176, .17073074,
              .1610192, .16015325, .16002868] + [.16] * 5
    assert len(ev.frames) == 16
    for k in range(15):
        if first == "fade" and k >= 10:
            assert not ev.visible("d", k)
            continue
        assert ev.visible("d", k)
        p = P.smooth(min(k / 10, 1))
        want = {"move": [2 * p, 0, .16, .16], "wiggle": [0, 0, widths[k], widths[k]],
                "flow": [0, min(k / 10, 1), .16, .16]}[later]
        np.testing.assert_allclose(_box(ev, "d", k), want, atol=1e-8)
        assert ev.style("d", k)[3] == pytest.approx(1 - (.75 if first == "fill" else 1) * p)


@pytest.mark.parametrize("pair", [("move", "fill"), ("fill", "flow")])
def test_later_rewrite_or_incremental_step_is_refused_on_manims_clock(pair):
    _refused_on_manims_clock(_move_scene(*pair, "manim"))


def _wrapped(wrap, shifted, faded, reverse=False):
    """`wrap` holding a shift right of `shifted` and a fade out of `faded` (each "d" or "e")."""
    s = Scene(fps=10)
    dots = {"d": P.Dot(key="d"), "e": P.Dot([0, -2, 0], key="e")}
    s.add(*dots.values())
    a, b = dots[shifted].animate.shift(P.RIGHT), P.FadeOut(dots[faded])
    if reverse:
        a, b = b, a
    s.timeline = Sequential({"Parallel": lambda: Parallel(a, b),
                             "AnimationGroup": lambda: P.AnimationGroup(a, b),
                             "LaggedStart": lambda: P.LaggedStart(a, b, lag_ratio=.5),
                             "ChangeSpeed": lambda: Parallel(P.ChangeSpeed(a, speedinfo={.5: 2.}), b)}[wrap]())
    return s


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("wrap", ["Parallel", "AnimationGroup", "LaggedStart", "ChangeSpeed"])
def test_a_wrapper_keeps_each_writers_channel_on_one_object(pld_ir, tmp_path, wrap, reverse):
    """A shift and a fade of one dot in any wrapper, either listed first, build with no warning:
    at every frame the dot is where the shift alone puts it and as opaque (and as present) as the
    fade alone leaves it, each run with the other writer on a second dot."""
    def run(shifted, faded):
        return Evaluated(pld_ir.exe, _wrapped(wrap, shifted, faded, reverse), tmp_path, name=shifted + faded)

    both = _quiet(lambda: run("d", "d"))
    moved, fading = run("d", "e"), run("e", "d")
    assert len(both.frames) == len(moved.frames) == len(fading.frames)
    for f in range(len(both.frames)):
        assert both.visible("d", f) == fading.visible("d", f), f
        if both.visible("d", f):
            np.testing.assert_allclose(_box(both, "d", f), _box(moved, "d", f), atol=1e-9, err_msg=f)
            assert both.style("d", f)[3] == pytest.approx(fading.style("d", f)[3], abs=1e-9), f
    last = len(both.frames) - 1
    assert _box(moved, "d", last)[0] == pytest.approx(1) and not fading.visible("d", last)  # both writers ran


def test_same_family_in_turn_and_disjoint_families_in_parallel_build():
    s = Scene(fps=10)
    a, b = P.Dot(), P.Dot()
    s.add(a, b)
    s.timeline = Sequential(Parallel(a.animate.shift(P.UP), P.FadeOut(b)),
                            P.Succession(a.animate.shift(P.RIGHT), P.FadeOut(a)))
    s.to_wire()


def _owned(siblings, clock="exact", reverse=False):
    from palladion.animation.tests.golden import Owned

    a, b = P.Dot(key="a"), P.Dot(P.RIGHT, key="b")
    owner = Owned(a, b)
    s = Scene(fps=10, frame_clock=clock)
    s.add(owner)
    items = ((a if siblings else owner).animate.shift(P.UP), P.FadeOut(b))
    s.timeline = Sequential(Parallel(*(items[::-1] if reverse else items)))
    return s


def test_the_receivers_drawn_children_count_but_not_siblings_on_manims_clock():
    _refused_on_manims_clock(_owned(False, "manim"))
    _owned(True, "manim").to_wire()


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("siblings", [False, True], ids=["owner", "sibling"])
def test_a_shift_of_an_owner_or_a_sibling_beside_a_fade_of_a_child_composes(pld_ir, tmp_path, siblings, reverse):
    """Shifting the owner moves both its children, the faded one included; shifting one child
    moves that one only. The other child fades out either way."""
    ev = _quiet(lambda: Evaluated(pld_ir.exe, _owned(siblings, reverse=reverse), tmp_path))
    assert len(ev.frames) == 11
    _rises_and_fades(ev, ("a",) if siblings else ("a", "b"), ("b",))


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("placement", ["pinned", "nested"])
def test_a_placed_play_composes_its_writers_where_it_is_placed(pld_ir, tmp_path, placement, reverse):
    s = Scene(fps=10)
    d = P.Dot(key="d")
    s.add(d)
    items = (d.animate.shift(P.UP), P.FadeOut(d))
    pair = Parallel(*(items[::-1] if reverse else items))
    s.timeline = Sequential(pair.at(1) if placement == "pinned" else Parallel(Wait(2), Sequential(Wait(1), pair)))
    ev = _quiet(lambda: Evaluated(pld_ir.exe, s, tmp_path))
    assert len(ev.frames) == 21
    _rises_and_fades(ev, ("d",), ("d",), start=10)


def _group_pair(pair, window, reverse=False):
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
    items = (last, first) if reverse else (first, last)
    s.timeline = Sequential(P.AnimationGroup(*items, lag_ratio=.5 if window == "stagger" else 0), Wait(.5))
    return s


_WINDOWS = ["same", "covered", "stagger", "short", "offset"]


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("window", _WINDOWS)
@pytest.mark.parametrize("pair", ["in-out", "out-out"])
def test_two_overlapping_fades_cannot_silently_pick_a_winner(pair, window, reverse):
    from palladion.ir.diagnostics import DiagnosticError

    with pytest.raises(DiagnosticError, match="PROPERTY_CONFLICT.*opacity.*FadeOut.*Succession"):
        _group_pair(pair, window, reverse).to_wire()


_FILL_FADE = {"listed": lambda d: (d.animate.set_fill(opacity=.3), P.FadeOut(d)),
              "reversed": lambda d: (P.FadeOut(d), d.animate.set_fill(opacity=.3))}


@pytest.mark.parametrize("order", sorted(_FILL_FADE))
def test_a_fill_change_beside_a_fade_of_one_object_composes(pld_ir, tmp_path, order):
    """The fill goes to 0.3 while the fade takes the whole dot to 0: the drawn fill opacity is
    their product, the stroke's the fade's alone, and the dot is off after the group."""
    s = Scene(fps=10)
    d = P.Dot(key="d")
    s.add(d)
    s.timeline = Sequential(P.AnimationGroup(*_FILL_FADE[order](d)), Wait(.5))
    ev = _quiet(lambda: Evaluated(pld_ir.exe, s, tmp_path))
    assert len(ev.frames) == 16
    for i in range(15):
        if i >= 10:
            assert not ev.visible("d", i)
            continue
        p = P.smooth(i / 10)
        assert ev.visible("d", i)
        np.testing.assert_allclose(ev.style("d", i)[[3, 7]], [(1 - .7 * p) * (1 - p), 1 - p], atol=1e-9)


@pytest.mark.parametrize("reverse", [False, True], ids=["listed", "reversed"])
@pytest.mark.parametrize("window", ["same", "stagger"])
def test_two_replacements_of_the_same_source_keep_both_targets(pld_ir, tmp_path, window, reverse):
    ev = _quiet(lambda: Evaluated(pld_ir.exe, _group_pair("replace", window, reverse), tmp_path))
    end = len(ev.frames) - 2
    assert sorted(ev.drawn(end)) == ["a", "b"]
    np.testing.assert_allclose([_box(ev, "a", end), _box(ev, "b", end)], [[0, 1, .16, .16], [2, 0, .16, .16]],
                               atol=1e-9)
