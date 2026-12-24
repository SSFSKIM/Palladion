"""What M4's warps share (`_warp.py`; V5, M4): a map that reads z gets the point's depth
(against Manim, `golden.py`), and each drawn member's handle settings."""

from __future__ import annotations

import base64

import numpy as np
import pytest

from palladion import (ApplyMatrix, ApplyPointwiseFunction, ComplexHomotopy, Group, Homotopy, PhaseFlow, Square,
                       VGroup)
from palladion.timeline import Scene, Sequential
from palladion.timeline import compile as kernel

from . import golden
from ._warp_functions import H, W, namespace
from .test_warp_refusals import built

CASES = golden.load("v5_warp_depth")


def _drawn(case: dict) -> dict:
    """`case` with Manim's points as drawn: on screen the depth is not drawn (Manim's
    camera drops it, and the engine's points have none), so z is compared as 0. The
    depth the maps read is in the x and y they give."""
    def flat(v):
        a = golden.decode(v).copy()
        a[..., 2] = 0.0
        return {"f64le": base64.b64encode(a.astype("<f8").tobytes()).decode(), "shape": list(a.shape)}

    points = [flat(p) if isinstance(p, dict) else [flat(q) for q in p] for p in case["points"]]
    return {**case, "points": points}


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(_drawn(case), pld_ir, tmp_path, extra=namespace())


def _smoothing(animation, monkeypatch) -> list:
    """The `smooth_handles` of each warp the compile writes for `animation`."""
    seen, real = [], kernel.Compiler.warp

    def spy(self, node, fn, *, during, **kw):
        seen.append(kw.get("smooth_handles", False))
        return real(self, node, fn, during=during, **kw)

    monkeypatch.setattr(kernel.Compiler, "warp", spy)
    s = Scene(fps=30)
    s.add(animation.mobject)
    s.timeline = Sequential(animation)
    s.to_wire()
    return seen


def _smoothed_square():
    s = Square()
    s.make_smooth_after_applying_functions = True
    return s


def test_a_member_that_smooths_after_functions_is_smoothed_after_the_map(monkeypatch) -> None:
    assert _smoothing(Homotopy(H.bend, Square(), run_time=1), monkeypatch) == [False]
    assert _smoothing(Homotopy(H.bend, _smoothed_square(), run_time=1), monkeypatch) == [True]
    assert _smoothing(ComplexHomotopy(W.spin, _smoothed_square(), run_time=1), monkeypatch) == [True]
    assert _smoothing(PhaseFlow(W.current, _smoothed_square()), monkeypatch) == [True]


def test_a_pointwise_transform_of_a_member_that_smooths_is_refused_naming_the_morph(monkeypatch) -> None:
    with pytest.raises(NotImplementedError, match=r"make_smooth_after_applying_functions.*ReplacementTransform"):
        _smoothing(ApplyPointwiseFunction(W.bend, _smoothed_square(), run_time=1), monkeypatch)


@pytest.mark.parametrize("make", [lambda s: Homotopy(H.bend, s, run_time=1), lambda s: PhaseFlow(W.current, s),
                                  lambda s: ApplyPointwiseFunction(W.bend, s, run_time=1)],
                         ids=["Homotopy", "PhaseFlow", "ApplyPointwiseFunction"])
def test_a_handle_factor_other_than_manims_is_refused(make, monkeypatch) -> None:
    s = Square()
    s.pre_function_handle_to_anchor_scale_factor = 0.001
    with pytest.raises(NotImplementedError, match=r"0\.001 of their distance.*0\.01"):
        _smoothing(make(s), monkeypatch)


def _family(parent: dict, child: dict, n: int = 1):
    """A VGroup of `n` squares, the group's settings `parent`, each square's `child`."""
    squares = [square_with(**child).shift((2.0 * i, 0.0, 0.0)) for i in range(n)]
    g = VGroup(*squares)
    for k, v in parent.items():
        setattr(g, k, v)
    return g


def square_with(**attrs):
    s = Square()
    for k, v in attrs.items():
        setattr(s, k, v)
    return s


SMOOTH, PLAIN = {"make_smooth_after_applying_functions": True}, {"make_smooth_after_applying_functions": False}


def test_a_flow_and_a_transform_read_the_subjects_settings_a_homotopy_each_members(monkeypatch) -> None:
    """Manim's `PhaseFlow` and pointwise transforms call `apply_function` on the subject,
    whose settings reach its whole family; `Homotopy` calls it on each member."""
    assert _smoothing(Homotopy(H.bend, _family(PLAIN, SMOOTH), run_time=1), monkeypatch) == [True]
    assert _smoothing(PhaseFlow(W.current, _family(PLAIN, SMOOTH)), monkeypatch) == [False]
    _smoothing(ApplyPointwiseFunction(W.bend, _family(PLAIN, SMOOTH), run_time=1), monkeypatch)  # builds
    assert _smoothing(Homotopy(H.bend, _family(SMOOTH, PLAIN, 2), run_time=1), monkeypatch) == [False, False]
    assert _smoothing(PhaseFlow(W.current, _family(SMOOTH, PLAIN, 2)), monkeypatch) == [True, True]
    with pytest.raises(NotImplementedError, match="make_smooth_after_applying_functions.*ReplacementTransform"):
        _smoothing(ApplyPointwiseFunction(W.bend, _family(SMOOTH, PLAIN), run_time=1), monkeypatch)


def test_the_handle_factor_is_the_receivers(monkeypatch) -> None:
    coarse, fine = {"pre_function_handle_to_anchor_scale_factor": 0.001}, {}
    with pytest.raises(NotImplementedError, match=r"0\.001 of their distance"):
        _smoothing(PhaseFlow(W.current, _family(coarse, fine)), monkeypatch)
    _smoothing(Homotopy(H.bend, _family(coarse, fine), run_time=1), monkeypatch)
    with pytest.raises(NotImplementedError, match=r"0\.001 of their distance"):
        _smoothing(Homotopy(H.bend, _family(fine, coarse), run_time=1), monkeypatch)
    _smoothing(PhaseFlow(W.current, _family(fine, coarse)), monkeypatch)


def test_a_subject_that_is_not_a_vmobject_is_refused_unless_the_map_is_affine(monkeypatch) -> None:
    with pytest.raises(NotImplementedError, match="not a VMobject.*VGroup"):
        _smoothing(PhaseFlow(W.current, Group(Square())), monkeypatch)
    with pytest.raises(NotImplementedError, match="not a VMobject.*VGroup"):
        _smoothing(ApplyPointwiseFunction(W.bend, Group(Square()), run_time=1), monkeypatch)
    assert _smoothing(ApplyMatrix([[1.0, 0.5], [0.0, 1.0]], Group(Square()), run_time=1), monkeypatch) == [False]
    assert _smoothing(PhaseFlow(W.current, VGroup(Square())), monkeypatch) == [False]


def _on_card(make, card: bool, pld_ir=None, tmp=None) -> None:
    """`make(subject)` played on a square at a depth: on an in-world card, or as screen
    content shifted to that depth."""
    from palladion.mobject import InWorld

    s = Square()
    if card:
        top = InWorld(s)
        top.shift((0.0, 0.0, 2.0))
    else:
        top = s.shift((0.0, 0.0, 2.0))
    scene = Scene(fps=30)
    scene.add(top)
    scene.timeline = Sequential(make(s))
    wire = scene.to_wire()
    if pld_ir is not None:
        built(wire, pld_ir, tmp)


@pytest.mark.parametrize("make", [lambda s: Homotopy(W.sink, s, run_time=1),
                                  lambda s: ApplyPointwiseFunction(W.tilt, s, run_time=1),
                                  lambda s: PhaseFlow(W.seep, s)],
                         ids=["Homotopy", "ApplyPointwiseFunction", "PhaseFlow"])
def test_a_map_that_reads_z_on_an_in_world_card_is_refused_and_builds_as_screen_content(make) -> None:
    with pytest.raises(NotImplementedError, match="reads z.*in-world card"):
        _on_card(make, card=True)
    _on_card(make, card=False)


def test_a_map_that_does_not_read_z_warps_a_shape_on_a_card() -> None:
    _on_card(lambda s: Homotopy(H.bend, s, run_time=1), card=True)


def _at_depth(make, z: float, *, moved_before: float = 0.0, pld_ir=None, tmp=None) -> None:
    """`make(square)` played on a square at depth `z`, moved by `moved_before` in z on
    the timeline first when given."""
    from palladion.timeline import Wait

    s = Square().shift((0.0, 0.0, z))
    scene = Scene(fps=30)
    scene.add(s)
    before = [s.animate(run_time=1 / 3).shift((0.0, 0.0, moved_before))] if moved_before else []
    scene.timeline = Sequential(*before, make(s), Wait(1 / 30))
    wire = scene.to_wire()
    if pld_ir is not None:
        built(wire, pld_ir, tmp)


def _sinking(p):
    """A z velocity that vanishes only on z = 0: (z, 0, -z)."""
    return np.array([p[2], 0.0, -p[2]])


PLANE_ONLY = [lambda s: PhaseFlow(_sinking, s),
              lambda s: ApplyMatrix([[1, 0, 0], [0, 1, 0], [0, 0, 2]], s, run_time=1),
              lambda s: Homotopy(lambda x, y, z, t: (x + t * z, y, 0.0), s, run_time=1)]
PLANE_IDS = ["PhaseFlow (z, 0, -z)", "ApplyMatrix scaling z", "Homotopy with z' = 0"]


@pytest.mark.parametrize("make", PLANE_ONLY, ids=PLANE_IDS)
def test_a_map_that_keeps_z_only_on_the_plane_is_refused_off_it_and_builds_on_it(make) -> None:
    with pytest.raises(NotImplementedError, match="keeps z only on the plane z = 0.*not known to lie there"):
        _at_depth(make, 2.0)
    with pytest.raises(NotImplementedError, match="keeps z only on the plane z = 0"):
        _at_depth(make, 0.0, moved_before=1.0)  # moved off the plane on the timeline first
    _at_depth(make, 0.0)


@pytest.mark.parametrize("make", [lambda s: Homotopy(W.sink, s, run_time=1),
                                  lambda s: ApplyPointwiseFunction(W.tilt, s, run_time=1),
                                  lambda s: PhaseFlow(W.seep, s)],
                         ids=["Homotopy", "ApplyPointwiseFunction", "PhaseFlow"])
def test_the_controls_build_packages_the_engine_accepts(make, pld_ir, tmp_path) -> None:
    """The legitimate forms beside this file's refusals, through `pld-ir build`: a map that
    reads z on screen content at a depth; one that does not on a card; the maps that keep z
    only on z = 0, on it."""
    _on_card(make, card=False, pld_ir=pld_ir, tmp=tmp_path)
    _on_card(lambda s: Homotopy(H.bend, s, run_time=1), card=True, pld_ir=pld_ir, tmp=tmp_path)
    for plane in PLANE_ONLY:
        _at_depth(plane, 0.0, pld_ir=pld_ir, tmp=tmp_path)


READS_Z = [lambda s: Homotopy(W.sink, s, run_time=1), lambda s: ApplyPointwiseFunction(W.tilt, s, run_time=1),
           lambda s: PhaseFlow(W.seep, s)]
READS_IDS = ["Homotopy", "ApplyPointwiseFunction", "PhaseFlow"]


def _turned_first(make, axis, pld_ir=None, tmp=None, played=False):
    """`make(square)` on a square whose points lie at depth 2, or that a play moved there, turned by 0.4 about `axis`
    on the timeline first."""
    from palladion import Rotate
    from palladion.timeline import Wait

    s, away = Square(key="s"), (0.0, 0.0, 2.0)
    scene = Scene(fps=30)
    scene.add(s)
    sinks = [s.animate(run_time=1 / 30).shift(away)] if played else [Wait(1 / 30)]
    if not played:
        s.shift(away)
    scene.timeline = Sequential(*sinks, Rotate(s, 0.4, axis=axis, run_time=1 / 3), make(s), Wait(1 / 30))
    return scene.to_wire() if pld_ir is None else golden.Evaluated(pld_ir, scene, tmp, f"played{played}")


@pytest.mark.parametrize("make", READS_Z, ids=READS_IDS)
def test_a_map_that_reads_z_reads_it_of_points_at_a_depth_that_were_turned_out_of_the_plane(make, pld_ir, tmp_path) -> None:
    """The points' own depth is the node's before the turn, as the depth that a play gives is."""
    a, b = (_turned_first(make, (1.0, 0.0, 0.0), pld_ir, tmp_path, played) for played in (False, True))
    for frame in (1, 5, 11, 20, len(a.frames) - 1):
        np.testing.assert_allclose(a.points("s", frame), b.points("s", frame), atol=1e-6)
    if make is not READS_Z[2]:
        f = (lambda p: W.sink(*p, 1.0)) if make is READS_Z[0] else W.tilt
        before, after = a.points("s", 11), a.points("s", len(a.frames) - 1)
        np.testing.assert_allclose(after[:, :2], [f(p)[:2] for p in before], atol=1e-6)
    _turned_first(make, (0.0, 0.0, 1.0))


@pytest.mark.parametrize("make", READS_Z, ids=READS_IDS)
def test_a_map_that_reads_z_on_points_at_several_depths_is_refused(make) -> None:
    """A square turned out of the plane before the timeline has its points at several
    depths, which a map of x and y cannot read; one whose points share a depth builds."""
    tilted = Square().rotate(0.5, axis=(1.0, 0.0, 0.0))
    scene = Scene(fps=30)
    scene.add(tilted)
    scene.timeline = Sequential(make(tilted))
    with pytest.raises(NotImplementedError, match="reads z.*several depths"):
        scene.to_wire()
    _at_depth(make, 2.0)


@pytest.mark.parametrize("make", READS_Z, ids=READS_IDS)
def test_the_depth_controls_build_packages_the_engine_accepts(make, pld_ir, tmp_path) -> None:
    _turned_first(make, (0.0, 0.0, 1.0), pld_ir, tmp_path)
    _at_depth(make, 2.0, pld_ir=pld_ir, tmp=tmp_path)
