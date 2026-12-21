"""Area edges belong to the graph already drawn, not the author's current function."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.plot import LogBase

from .test_regions import _fills, _signed_area


def axes():
    return P.Axes(x_range=(0., 2.), y_range=(0., 5.), x_length=2., y_length=5., tips=False)


@pytest.mark.parametrize("moving", [False, True])
@pytest.mark.parametrize("samples, height", [(None, 2.25), (3, 2.5)])
def test_edited_bindings_cannot_change_area_ends(moving, samples, height):
    ax = axes()
    k = 1.
    g = ax.plot(lambda x: k*x*x, x_range=(0., 2., .05), samples=samples)
    k = 4.
    right = P.ValueTracker(1.5).value if moving else 1.5
    area = ax.get_area(g, x_range=(.5, right))
    points = area._base_vertices() if moving else area.get_vertices()
    assert np.ptp(points[:, 1]) == pytest.approx(height)
    if samples is not None:
        assert abs(_signed_area(points)) == pytest.approx(1.25)


def test_moving_cut_keeps_every_kink_and_does_not_resample_the_author(pld_ir_build):
    ax = axes()
    graph = ax.plot(lambda x: float(x)**2, x_range=(0., 2., .8), samples=3)
    x = P.ValueTracker(.25)
    area = ax.get_area(graph, x_range=(0., x.value))
    scene = P.Scene(fps=30)
    scene.add(x, area)
    scene.play(x.animate(run_time=1., rate_func=P.linear).set_value(2.))
    scene.wait(.1)
    built = pld_ir_build(scene)
    assert built.returncode == 0, built.stderr
    for frame in (0, 5, 15, 19, 30):
        end = .25 + 1.75*frame/30
        want = .5*end**2 + max(end - 1., 0.)**2
        [(pts, _, _)] = _fills(pld_ir_build.snapshot_json(frame))
        assert abs(_signed_area(pts)) == pytest.approx(want, abs=2e-6)


def test_area_between_two_captured_edges():
    ax = axes()
    k = 1.
    g = ax.plot(lambda x: k*x*x + 1, x_range=(0., 2.), samples=3)
    h = ax.plot(lambda x: k*x, x_range=(0., 2.), samples=3)
    k = 8.
    for end in (1.5, P.ValueTracker(1.5).value):
        a = ax.get_area(g, x_range=(.5, end), bounded_graph=h)
        pts = a.get_vertices() if isinstance(end, float) else a._base_vertices()
        assert abs(_signed_area(pts)) == pytest.approx(1.25)


def test_a_gap_is_not_a_chord():
    ax = axes()
    graph = ax.plot(lambda x: 1., x_range=(0., 2.), samples=3, discontinuities=[1.], dt=.1)
    assert abs(_signed_area(ax.get_area(graph, x_range=(0., .75)).get_vertices())) == pytest.approx(.75)
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(graph, x_range=(.5, 1.5))


def test_sampled_area_uses_the_plotted_domain_on_a_log_axis():
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 4.), x_length=2., y_length=4.,
                x_axis_config={"scaling": LogBase()}, tips=False)
    graph = ax.plot(lambda x: 1. + math.log10(x), samples=3)
    assert abs(_signed_area(ax.get_area(graph).get_vertices())) == pytest.approx(4.)


@pytest.mark.parametrize("moving", [False, True])
def test_sampled_fill_cuts_only_the_covered_span_in_either_direction(moving):
    ax = axes()
    graph = ax.plot(lambda x: x*x, x_range=(2., 0., -.25), samples=3)
    for left, right in [(0., 2.), (2., 0.), (-.25, 2.5)]:
        a = P.ValueTracker(left).value if moving else left
        area = ax.get_area(graph, x_range=(a, right))
        pts = area._base_vertices() if moving else area.get_vertices()
        assert abs(_signed_area(pts)) == pytest.approx(3.)
        assert np.ptp(pts[:, 0]) == pytest.approx(2.)
