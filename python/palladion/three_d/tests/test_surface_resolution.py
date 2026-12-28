"""A surface's resolution counts Manim's faces (`Surface._get_u_values_and_v_values` of the
pinned release samples `np.linspace(*u_range, u_res + 1)`), and a count the engine cannot
draw is refused where it is written, by name."""

from __future__ import annotations

import math
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import ParametricSurface, ValueTracker
from palladion import expr as X
from palladion.core import Camera, Surface, SurfaceKeywordWarning
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject
from palladion.timeline import Scene


def _built(*mobjects) -> bytes:
    camera = Camera()
    camera.translation = (0.0, 0.0, 5.0)
    scene = Scene()
    scene.add(*mobjects, Mobject(camera))
    return scene.to_wire()


def _plane(u, v):
    return (u, v, 0.0)


@pytest.mark.parametrize("resolution, samples", [((1, 4), (2, 5)), (8, (9, 9)), ((18, 26), (19, 27)),
                                                  (np.int64(3), (4, 4))])
def test_resolution_counts_faces_as_manims_does(resolution, samples):
    assert ParametricSurface(_plane, resolution=resolution).node.samples == samples


def test_the_default_is_manims_32_faces():
    assert ParametricSurface(_plane).node.samples == (33, 33)


def test_no_face_along_a_direction_is_refused_naming_one():
    with pytest.raises(DiagnosticError) as info:
        ParametricSurface(_plane, resolution=(0, 4))
    e = info.value
    assert e.code == "SURFACE_RESOLUTION_INVALID" and e.file == __file__
    assert "write resolution=(1, 4)" in str(e) and "Manim's Surface draws nothing" in str(e)
    assert _built(ParametricSurface(_plane, resolution=(1, 4)))  # the remedy, as worded


@pytest.mark.parametrize("resolution", [2.5, (2, 2.0), (True, 3), "8", (1, 2, 3)])
def test_a_count_that_is_not_a_whole_number_is_refused(resolution):
    with pytest.raises(DiagnosticError) as info:
        ParametricSurface(_plane, resolution=resolution)
    assert info.value.code == "SURFACE_RESOLUTION_INVALID" and "whole number of faces" in str(info.value)


def test_the_core_node_counts_samples_under_its_own_keyword():
    assert Surface(_plane, samples=(2, 5)).samples == (2, 5)
    assert Surface(_plane).samples == (32, 32)
    with pytest.raises(DiagnosticError) as info:
        Surface(_plane, samples=(1, 5))
    assert info.value.code == "SURFACE_RESOLUTION_INVALID" and "write samples=(2, 5)" in str(info.value)
    assert _built(Mobject(Surface(_plane, samples=(2, 5))))  # the remedy, as worded


def test_the_core_nodes_old_keyword_warns_by_name_and_still_counts_samples():
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        node = Surface(_plane, resolution=(16, 16))
    assert node.samples == (16, 16)
    (w,) = [w for w in seen if issubclass(w.category, SurfaceKeywordWarning)]
    assert w.filename == __file__ and "SURFACE_RESOLUTION_KEYWORD" in str(w.message)
    with pytest.raises(TypeError):
        Surface(_plane, resolution=(4, 4), samples=(4, 4))


@pytest.mark.parametrize("make, fix", [
    (lambda: ParametricSurface(_plane, resolution=0), "write resolution=(1, 1)"),
    (lambda: ParametricSurface(_plane, resolution=(0, 0)), "write resolution=(1, 1)"),
    (lambda: Surface(_plane, samples=1), "write samples=(2, 2)"),
])
def test_every_short_count_is_raised_in_the_remedy(make, fix):
    with pytest.raises(DiagnosticError) as info:
        make()
    assert fix in str(info.value)
    keyword, pair = fix.removeprefix("write ").split("=")
    counts = tuple(int(n) for n in pair.strip("()").split(","))
    built = (ParametricSurface(_plane, resolution=counts) if keyword == "resolution"
             else Mobject(Surface(_plane, samples=counts)))
    assert _built(built)  # the remedy, as worded


def test_the_core_nodes_old_attribute_is_samples():
    node = Surface(_plane)
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter("always")
        node.resolution = (64, 96)
    assert node.samples == (64, 96) and node.resolution == (64, 96)
    (w,) = [w for w in seen if issubclass(w.category, SurfaceKeywordWarning)]
    assert w.filename == __file__ and "surface.resolution = (64, 96)" in str(w.message)
    with pytest.raises(DiagnosticError) as info:
        node.resolution = (1, 4)
    assert info.value.code == "SURFACE_RESOLUTION_INVALID" and "write samples=(2, 4)" in str(info.value)


def _patches(surface):
    """What the package says of the scene's one surface: samples and coarsest patches."""
    nodes = fb.ScenePackage.GetRootAs(container.read(_built(surface)).ir).Composition()
    for i in range(nodes.NodesLength()):
        if nodes.Nodes(i).KindType() == fb.NodeKind.Surface:
            of = fb.Surface()
            of.Init(nodes.Nodes(i).Kind().Bytes, nodes.Nodes(i).Kind().Pos)
            made = fb.ParametricSurface()
            made.Init(of.Source().Bytes, of.Source().Pos)
            return (made.USamples(), made.VSamples()), (made.UPatches(), made.VPatches()), made.WideCells()
    raise AssertionError("no surface")


def test_auto_leaves_the_triangles_to_the_picture():
    assert _patches(ParametricSurface(_plane, resolution=(4, 6))) == ((5, 7), (0, 0), False)
    grid, patches, wide = _patches(ParametricSurface(_plane, resolution="auto"))
    assert not wide
    assert patches == (1, 1) and min(grid) > 100  # and an even grid for who can't
    assert _patches(ParametricSurface(lambda u, v: (u, 9 * v, 0), resolution="auto"))[1] == (1, 8)
    assert _patches(ParametricSurface(lambda u, v: (1000 * u, v, 0), resolution="auto"))[1] == (64, 1)


def test_fast_is_auto_with_wider_cells():
    auto, fast = (_patches(ParametricSurface(_plane, resolution=word)) for word in ("auto", "fast"))
    assert fast == (*auto[:2], True)


def test_the_coarsest_patches_are_about_square_whatever_the_formula_reads():
    wide = ValueTracker(3)
    tau = 2 * math.pi
    ring = lambda u, v: ((2 + .7 * X.cos(tau * v)) * X.cos(tau * u), (2 + .7 * X.cos(tau * v)) * X.sin(tau * u), .7 * X.sin(tau * v))  # noqa: E731
    assert _patches(ParametricSurface(ring, resolution="auto"))[1] == (4, 1)
    assert _patches(ParametricSurface(lambda u, v: (wide.live.get_value() * u, v, X.time()), resolution="auto"))[1] == (4, 1)
    assert _patches(ParametricSurface(lambda u, v: (0 * u, 0 * v, 0), resolution="auto"))[1] == (1, 1)  # of no size


def test_the_core_node_says_auto_too():
    node = Surface(_plane, samples="auto")
    assert node.by_picture
    with pytest.warns(SurfaceKeywordWarning):
        node.resolution = (5, 5)
    assert not node.by_picture and node.samples == (5, 5)
    with pytest.warns(SurfaceKeywordWarning):
        node.resolution = "auto"
    assert node.by_picture == "auto"
    assert Surface(_plane, samples="fast").by_picture == "fast"
    with pytest.raises(DiagnosticError, match='or "auto" or "fast", not \'fine\''):
        ParametricSurface(_plane, resolution="fine")


def test_a_folded_surface_has_a_line_of_its_grid_on_every_entry():
    from palladion import expr as X

    def samples(place, *, entries=8, corners=True, resolution=10, **kw):
        table = X.SampledTable(0, entries - 1, [float(k % 2) for k in range(entries)], corners=corners)
        return P.ParametricSurface(lambda u, v: (u, v, X.sampled(table, place(u, v))), resolution=resolution, **kw).node.samples

    along_v = {"v_range": (0, 7)}
    assert samples(lambda u, v: v, **along_v) == (11, 15)  # 7 stretches: 14 faces, not 10
    assert samples(lambda u, v: 7 - v / 1.0, **along_v) == (11, 15)
    assert samples(lambda u, v: 2 * u + 1, u_range=(0, 3)) == (13, 11)  # 6 of them
    assert samples(lambda u, v: v, v_range=(.5, 6.5)) == (11, 13)  # half a stretch at either end
    assert samples(lambda u, v: v, resolution=(5, 21), **along_v) == (6, 22)  # it has them already
    assert samples(lambda u, v: v, resolution="auto", **along_v) == (129, 134)  # and the grid that "auto" keeps for such a one
    assert samples(lambda u, v: v, entries=1101, resolution=2000, v_range=(0, 1100)) == (2001, 2001)  # 2,200 would be more than one can have
    # As it was said: a smooth table, more entries than twice the faces, a place that moves, that both move, or that no even grid meets.
    tracker = P.ValueTracker(0)
    for place, kw in ((lambda u, v: v, dict(corners=False)), (lambda u, v: v, dict(entries=40)), (lambda u, v: v + tracker.live.get_value(), {}),
                      (lambda u, v: u + v, {}), (lambda u, v: v, dict(v_range=(0.123, 6.87)))):
        assert samples(place, **{**along_v, **kw}) == (11, 11)
