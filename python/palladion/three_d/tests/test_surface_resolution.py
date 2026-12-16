"""A surface's resolution counts Manim's faces (`Surface._get_u_values_and_v_values` of the
pinned release samples `np.linspace(*u_range, u_res + 1)`), and a count the engine cannot
draw is refused where it is written, by name."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

from palladion import ParametricSurface
from palladion.core import Camera, Surface, SurfaceKeywordWarning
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
