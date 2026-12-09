"""What M4's warps share (`_warp.py`; V5, M4): a map that reads z gets the point's depth
(against Manim, `golden.py`), and each drawn member's handle settings."""

from __future__ import annotations

import pytest

from palladion import (ApplyMatrix, ApplyPointwiseFunction, ComplexHomotopy, Group, Homotopy, PhaseFlow, Square,
                       VGroup)
from palladion.timeline import Scene, Sequential
from palladion.timeline import compile as kernel

from . import golden
from ._warp_functions import H, W, namespace

CASES = golden.load("v5_warp_depth")


@pytest.mark.parametrize("case", CASES, ids=[c["name"] for c in CASES])
def test_the_evaluated_package_equals_manim_at_every_frame(case, pld_ir, tmp_path) -> None:
    golden.compare(case, pld_ir, tmp_path, extra=namespace())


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


def _on_card(make, card: bool) -> None:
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
    scene.to_wire()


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
