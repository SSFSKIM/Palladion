"""The colour of light: `P.color_of` against sums over the eye's curves, and what a lamp and a screen make of it."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.golden import Evaluated
from palladion.rate.tests.conftest import pld_ir_exe  # noqa: F401
from palladion.theme.colors import srgb_to_linear
from palladion.theme.light_colors import _curves, light_of, on_a_screen


def xy(light) -> np.ndarray:
    """The chromaticity of linear sRGB light, by the standard's primaries and white."""
    ends = np.array([(.64, .33, .03), (.30, .60, .10), (.15, .06, .79)]).T
    white = np.array([.3127 / .3290, 1, (1 - .3127 - .3290) / .3290])
    xyz = ends * np.linalg.solve(ends, white) @ np.asarray(light, float)
    return xyz[:2] / xyz.sum()


def bright(light) -> float:
    return float(np.dot((.2126, .7152, .0722), light))


def test_a_wavelength_is_where_the_eye_has_it() -> None:
    for nm in (450, 500, 532, 555, 589.3, 650):
        light = P.color_of(wavelength=nm).light
        c = np.array([np.interp(nm, np.arange(360, 831), k) for k in _curves().T])
        assert np.allclose(xy(light), c[:2] / c.sum(), atol=2e-4), nm
        assert bright(light) == pytest.approx(c[1], abs=1e-3), nm
    assert bright(P.color_of(wavelength=555).light) == pytest.approx(1, abs=1e-3)
    assert max(P.color_of(wavelength=830)) < 1e-4


def test_a_glowing_body_is_on_plancks_line_and_as_bright_as_white() -> None:
    # x and y of the locus (CIE 015:2018 has 2856 K; the others from Kim's cubic fit of 2002), to three digits.
    for kelvin, at in ((2000, (.5267, .4133)), (2856, (.4476, .4074)), (4000, (.3805, .3768)), (6500, (.3135, .3237)), (10000, (.2807, .2884))):
        light = P.color_of(temperature=kelvin).light
        assert np.allclose(xy(light), at, atol=6e-4), kelvin
        assert bright(light) == pytest.approx(1, abs=1e-3)
    # Between the table's lines, against the sum itself.
    nm = np.arange(360, 831.0)
    for kelvin in (513, 777, 1234, 3217.5, 5555, 23456, 9e5):
        power = nm**-5 / np.expm1(1.438776877e7 / nm / kelvin)
        direct = P.color_of(spectrum=power / (power @ _curves()[:, 1]) * _curves()[:, 1].sum(), wavelengths=(360, 830)).light
        got = np.array(P.color_of(temperature=kelvin).light)
        assert np.allclose(got / got.max(), np.array(direct) / max(direct), atol=6e-4), kelvin


def test_a_spectrum_of_one_is_as_bright_as_white_and_its_light_adds() -> None:
    flat = P.color_of(spectrum=[1, 1], wavelengths=(360, 830)).light
    assert np.allclose(xy(flat), 1 / 3, atol=3e-4) and bright(flat) == pytest.approx(1, abs=1e-3)
    assert np.allclose(P.color_of(spectrum=np.ones(17) / 2, wavelengths=(360, 830)).light, np.array(flat) / 2, atol=1e-9)
    # A line one nanometre to each side is that wavelength's light, for its share.
    line = np.array(P.color_of(spectrum=[0, 1, 0], wavelengths=[531, 532, 533]).light) * _curves()[:, 1].sum()
    assert np.allclose(line, P.color_of(wavelength=532).light, atol=2e-2)
    # What lies past what the eye sees adds nothing, also where values straddle its end.
    assert np.allclose(P.color_of(spectrum=[1, 1, 1], wavelengths=[100, 595, 3000]).light, flat, atol=1e-9)


def test_a_screen_shows_the_nearest_it_has() -> None:
    for c in (P.color_of(wavelength=532), P.color_of(wavelength=460), P.color_of(temperature=1500), P.color_of(temperature=30000)):
        assert all(0 <= v <= 1 for v in c) and isinstance(c, P.ManimColor)
        light, seen = np.array(c.light), np.array(srgb_to_linear(c))
        assert min(light) < 0 or max(light) > 1
        assert np.allclose(seen, on_a_screen(light), atol=1e-9)
        # On the straight way from the light to grey of its brightness, or dimmed.
        grey = np.full(3, bright(light))
        a, b = light - grey, seen / bright(seen) * bright(light) - grey
        assert np.linalg.norm(np.cross(a, b)) < 1e-6 * np.linalg.norm(a) ** 2
    assert np.allclose(on_a_screen((.2, .5, .7)), (.2, .5, .7)) and light_of(P.RED) == srgb_to_linear(P.RED)


def test_a_value_that_changes_gives_the_same_and_a_lamp_takes_it_as_it_is(tmp_path, pld_ir_exe) -> None:
    from palladion.core import Light

    scene = P.Scene(fps=10)
    t = P.ValueTracker(0)
    kelvin, nm = 1500 + 5000 * t.value, 420 + 250 * t.value
    values = [t.value, 1 - t.value, .5]
    lamp = Light(key="lamp")
    lamp.color = P.color_of(wavelength=nm)
    scene.core.add(lamp)
    scene.add(P.Dot(key="body", color=P.color_of(temperature=kelvin)), P.Dot(key="line", color=P.color_of(wavelength=nm)),
              P.Dot(key="mix", color=P.color_of(spectrum=values, wavelengths=(400, 700))))
    scene.play(t.animate(rate_func=P.linear).set_value(1), run_time=1)
    ev = Evaluated(pld_ir_exe, scene, tmp_path)
    for f in (0, 3, 7):
        s = f / 10
        for key, c in (("body", P.color_of(temperature=1500 + 5000 * s)), ("line", P.color_of(wavelength=420 + 250 * s)),
                       ("mix", P.color_of(spectrum=[s, 1 - s, .5], wavelengths=(400, 700)))):
            assert np.allclose(ev.prop(key, "fill_color", f), tuple(c), atol=1e-6), (key, f)
        assert np.allclose(ev.prop("lamp", "light_color", f), P.color_of(wavelength=420 + 250 * s).light, atol=1e-6)


def test_what_is_no_light_is_refused() -> None:
    for error, match, says in (
        (TypeError, "one of", lambda: P.color_of()), (TypeError, "one of", lambda: P.color_of(wavelength=500, temperature=3000)),
        (TypeError, "wavelengths=", lambda: P.color_of(spectrum=[1, 2])), (ValueError, "from 360 to 830", lambda: P.color_of(wavelength=.532)),
        (ValueError, "from 500 kelvin", lambda: P.color_of(temperature=20)), (TypeError, "a value that changes", lambda: P.color_of(temperature="warm")),
        (ValueError, "values.max", lambda: P.color_of(spectrum=[1e-6, 2e-6], wavelengths=(400, 700))),
        (ValueError, "rising", lambda: P.color_of(spectrum=[1, 1, 1], wavelengths=[500, 400, 600])),
        (ValueError, "in nanometres", lambda: P.color_of(spectrum=[1, 1, 1], wavelengths=(.4, .7))),
        (ValueError, "0 and more", lambda: P.color_of(spectrum=[1, -1, 1], wavelengths=(400, 700))),
    ):
        with pytest.raises(error, match=match):
            says()
    assert math.isfinite(sum(P.color_of(temperature=1e6).light))
