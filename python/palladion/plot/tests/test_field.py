"""A changing field is sampled in space, not recorded in time."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated


def test_arrow_tips_turn_and_cross_zero_on_a_single_live_control(executable, tmp_path):
    t = P.ValueTracker(-1.)
    field = P.VectorField(lambda p: (-p[1]*t.value, p[0]*t.value),
                          x_range=(-1, 1), y_range=(0, 1), length_func=lambda n: n,
                          colors=("#000000", "#ffffff"), magnitude_range=(0, 2), key="spin")
    scene = P.Scene(fps=10)
    scene.add(t, field)
    scene.play(t.animate(rate_func=P.linear, run_time=1).set_value(1))
    ev = Evaluated(executable, scene, tmp_path)
    assert len(field) == 6
    for i in range(11):
        for (x, y), arrow in field.arrows.items():
            key = arrow.node.key
            speed = (i-5)/5
            direction = np.array([-y, x]) * speed
            size = np.linalg.norm(direction)
            if not size:
                assert not ev.visible(key, i)
                continue
            assert ev.visible(key, i)
            points = ev.points(key, i)[:, :2] - (x, y)
            projection = points @ (direction / size)
            assert projection.min() == pytest.approx(0, abs=1e-6)
            np.testing.assert_allclose(points[projection.argmax()], direction, atol=1e-6)
            assert ev.prop(key, "fill_color", i)[:3] == pytest.approx([size/2]*3, abs=1e-6)


def test_decimal_grid_has_no_extra_row_and_keeps_samples_after_expansion():
    def field(x0):
        return P.ArrowVectorField(lambda p: (3., 4.), x_range=(x0, .3, .1),
                                  y_range=(1, 1), key="wind", color=P.BLUE)
    a, b = field(0), field(-.1)
    assert len(a) == 4 and len(b) == 5
    assert [m.node.key for m in a] == [m.node.key for m in b][1:]
    arrow = a.get_vector((2, 3))
    tip = arrow.get_end()
    assert np.linalg.norm(tip - [2, 3, 0]) == pytest.approx(.45 * .1 * math.tanh(5))
    np.testing.assert_allclose((tip - [2, 3, 0])[:2], np.array([.6, .8]) * .045 * math.tanh(5))


@pytest.mark.parametrize("bad", [(0, 1, 0), (0, 1, -1), (1, 0), (0, math.inf)])
def test_reject_invalid_grid_before_sampling(bad):
    with pytest.raises(ValueError, match="x_range"):
        P.VectorField(lambda p: pytest.fail("sampled"), x_range=bad)


def test_scaling_the_field_by_a_slider_keeps_the_plane_and_follows_it(executable, tmp_path):
    t = P.ValueTracker(0.)
    scaled = P.VectorField.scale_func(lambda p: (3, -4), t.value)
    field = P.VectorField(scaled, x_range=(0, 0), y_range=(0, 0), length_func=lambda n: n, key="f")
    scene = P.Scene(fps=10)
    probe = P.Dot(field[0].get_end(), key="tip")
    scene.add(field, probe, t)
    scene.play(t.animate(rate_func=P.linear, run_time=1).set_value(1))
    ev = Evaluated(executable, scene, tmp_path)
    for i in range(11):
        np.testing.assert_allclose(ev.points("tip", i).mean(0)[:2], [3*i/10, -4*i/10], atol=1e-6)


@pytest.mark.parametrize("gain", [1e-200, 1e200])
def test_constant_length_retains_direction_for_extreme_units(gain):
    field = P.VectorField(lambda p: (3*gain, 4*gain), x_range=(0, 0), y_range=(0, 0),
                          length_func=lambda n: .5)
    np.testing.assert_allclose(field[0].get_end(), [.3, .4, 0.], atol=1e-8)


def test_a_grid_cannot_merge_distinct_sites_by_rounding():
    with pytest.raises(ValueError, match="x_range"):
        P.VectorField(lambda p: (1, 0), x_range=(1e16, 1e16+4, 1), y_range=(0, 0))


@pytest.mark.parametrize("dynamic", [False, True])
def test_placed_mark_reports_tail_and_tip_not_the_path_seam(dynamic):
    gain = P.ValueTracker(1.)
    field = P.VectorField(lambda p: (gain.value if dynamic else 1., 0.), x_range=(2, 2), y_range=(3, 3),
                          length_func=lambda n: n)
    field.shift((1., -1., 0.))
    arrow = field.arrows[2, 3]
    np.testing.assert_allclose(arrow.get_start(), (3., 2., 0.))
    if not dynamic:
        np.testing.assert_allclose(arrow.get_end(), (4., 2., 0.))
