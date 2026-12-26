import math

import numpy as np
import pytest

from palladion.core import sky_suns as S


def sky(height=512, level=1.0):
    return np.full((height, 2 * height, 3), level, np.float32)


def ways(height):
    turn = (np.arange(2 * height) + 0.5) * math.pi / height - math.pi
    polar = ((np.arange(height) + 0.5) * math.pi / height)[:, None]
    return np.stack((np.sin(polar) * np.sin(turn), np.sin(polar) * np.cos(turn), np.broadcast_to(np.cos(polar), (height, 2 * height))), -1)


def disc(picture, to, radius, color):
    """An even disc `radius` degrees from its middle to its rim, in a direction; returns that, of length 1."""
    to = np.array(to, float) / np.linalg.norm(to)
    picture[ways(len(picture)) @ to >= math.cos(math.radians(radius))] = color
    return to


def total(picture):
    edges = np.cos(np.arange(len(picture) + 1) * math.pi / len(picture))
    return np.einsum("ijk,i->k", picture.astype(np.float64), (edges[:-1] - edges[1:]) * math.pi / len(picture))


def test_an_even_sky_lights_a_floor_by_pi_and_has_no_sun():
    assert S.facing(sky()) == pytest.approx([math.pi] * 3, rel=1e-4)
    assert S.facing(sky(), (0.6, 0.0, -0.8)) == pytest.approx([math.pi] * 3, rel=1e-3)
    assert S.find(sky()) == []


# Overhead, across the picture's two ends (behind, along -Y), and beside the column in the middle.
@pytest.mark.parametrize("to", [(0, 0, 1), (0.001, -1, 0.3), (1, 2, 0.5), (0.02, 0.0, -1)])
def test_a_sun_is_found_where_it_is_with_all_its_light(to):
    picture = sky(1024)
    to = disc(picture, to, 1.0, (4000, 3000, 2000))
    kept = picture.copy()
    [sun] = S.find(picture)
    assert np.array_equal(picture, kept)
    assert math.degrees(math.acos(min(1, np.dot(sun.direction, to)))) < 0.05
    assert math.degrees(sun.angular_size) == pytest.approx(2, rel=0.1)
    assert sun.level == pytest.approx(1)
    assert sun.light == pytest.approx(total(picture) - total(sky(1024)), rel=0.01)
    # What is left and what the lamp gives are the picture, and no pixel of what is left is over the level.
    S.fill(kept, sun)
    assert total(kept) + np.array(sun.light) == pytest.approx(total(picture), rel=1e-5)
    assert (kept @ S.LUMINANCE).max() == pytest.approx(1, rel=1e-5)


def test_a_window_stays_in_the_picture_and_so_does_a_star():
    window, star = sky(level=0.1), sky()
    disc(window, (1, 1, 0.2), 20, (30, 30, 30))
    disc(star, (1, 1, 0.2), 0.3, (100, 100, 100))
    assert S.find(window) == [] and S.find(star) == []


def test_two_lamps_side_by_side_are_two_and_the_strongest_comes_first():
    picture = sky(1024, 0.1)
    weak = disc(picture, (0.10, 1, 0.3), 0.8, (900, 900, 900))
    strong = disc(picture, (0.0, 1, 0.3), 0.8, (2000, 1000, 500))
    suns = S.find(picture)
    assert len(suns) == 2 and len(S.find(picture, most=1)) == 1
    for sun, to in zip(suns, (strong, weak), strict=True):
        assert np.dot(sun.direction, to) > math.cos(math.radians(0.1))


def test_a_sun_beyond_what_halves_hold_is_measured_whole():
    picture = sky(1024)
    disc(picture, (1, 0, 1), 0.5, (3e5, 3e5, 3e5))
    [sun] = S.find(picture)
    assert sun.light[0] > 3e5 * 2 * math.pi * (1 - math.cos(math.radians(0.5))) * 0.9
