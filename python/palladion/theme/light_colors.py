"""The colour of light (`color_of`): of one wavelength, of a glowing body's temperature, of a spectrum, by the CIE's curves of
the eye of 1931 for a field of 2 degrees, at each nanometre from 360 to 830 (`cie1931.txt`), between which they run straight."""

from __future__ import annotations

import functools
import math
from collections.abc import Sequence
from pathlib import Path

import numpy as np

from .colors import LiveColor, ManimColor

FIRST, LAST = 360, 830  # nanometres
COLDEST = 500.0  # kelvin
_RGB = np.array([[3.2404542, -1.5371385, -0.4985314], [-0.9692660, 1.8760108, 0.0415560], [0.0556434, -0.2040259, 1.0572252]])  # of X, Y, Z
_BRIGHT = (0.2126, 0.7152, 0.0722)
_SECOND = 1.438776877e7  # Planck's second constant, nm K


class SeenLight(ManimColor):
    """A colour with the `light` it is of: red, green and blue in linear light, white at 1, which may pass that and lie below 0
    where a screen has no such colour. By itself it is the nearest thing a screen shows of it."""

    light: tuple | None = None


class SeenLiveLight(LiveColor):
    """A `SeenLight` that follows a value."""

    light: tuple | None = None


@functools.cache
def _curves() -> np.ndarray:
    return np.loadtxt(Path(__file__).with_name("cie1931.txt"))


def _table(low: float, high: float, values):
    from palladion import expr as X

    return X.SampledTable(low, high, values)


@functools.cache
def _lines():
    """The light of each wavelength, all of equal power."""
    return _table(FIRST, LAST, _curves() @ _RGB.T)


@functools.cache
def _bodies():
    """The light of a glowing body at each reciprocal temperature, from 0 to 2000 a million kelvin, all as bright as white."""
    u, nm = np.arange(2001.0)[:, None], np.arange(FIRST, LAST + 1.0)
    x = _SECOND * 1e-6 * u / nm
    power = nm**-4 * np.where(x > 1e-9, x / np.expm1(np.maximum(x, 1e-9)), 1.0)
    xyz = power @ _curves()
    return _table(0, 2000, xyz / xyz[:, 1:2] @ _RGB.T)


def _read(table, at) -> tuple:
    from palladion import expr as X

    out = tuple(X.sampled(table, at, k) for k in range(3))
    return out if any(e.has_time or e.has_param for e in out) else tuple(map(float, out))


def _shares(nm: np.ndarray) -> np.ndarray:
    """What each of the values at `nm` adds to X, Y and Z: the curves' integrals over the part of a straight way it has."""
    at = np.union1d(np.arange(FIRST, LAST + 1.0), nm[(nm > FIRST) & (nm < LAST)])
    at = at[(at >= nm[0]) & (at <= nm[-1])]
    mid, wide = (at[:-1] + at[1:]) / 2, np.diff(at)
    k = np.clip(np.searchsorted(nm, mid) - 1, 0, len(nm) - 2)
    s = (mid - nm[k]) / (nm[k + 1] - nm[k])
    curve = np.stack([np.interp(mid, np.arange(FIRST, LAST + 1.0), c) for c in _curves().T], 1) * wide[:, None]
    out = np.zeros((len(nm), 3))
    np.add.at(out, k, (1 - s)[:, None] * curve)
    np.add.at(out, k + 1, s[:, None] * curve)
    return out / _curves()[:, 1].sum()


def on_a_screen(light) -> tuple:
    """Linear light as a screen shows it: a colour outside its own is mixed with as much grey of the same brightness as it takes
    for none of red, green and blue to lie below 0, and one that is brighter than it can be is dimmed as a whole."""
    from palladion import expr as X

    live = any(isinstance(v, X.Expr) for v in light)
    least, most, where = (lambda *v: functools.reduce(X.minimum, v), lambda *v: functools.reduce(X.maximum, v), X.where) if live else \
        (min, max, lambda c, a, b: a if c else b)
    bright = sum(w * v for w, v in zip(_BRIGHT, light))
    low = least(*light, 0.0)
    keep = where(low < 0, bright / most(bright - low, 1e-12), 1.0)
    held = [most(bright + (v - bright) * keep, 0.0) for v in light]
    top = most(*held, 1.0)
    return tuple(v / top for v in held)


def _colour(light) -> SeenLight | SeenLiveLight:
    from .colors import linear_to_srgb

    seen = linear_to_srgb(on_a_screen(light))
    out = SeenLiveLight(seen) if isinstance(seen, LiveColor) else SeenLight._of(seen, 1.0)
    out.light = tuple(light)
    return out


def light_of(color) -> tuple:
    """Any colour as linear light: that of `color_of` as it is, every other the light a screen gives for it."""
    from .colors import color as made
    from .colors import srgb_to_linear

    light = getattr(color, "light", None)
    return srgb_to_linear(made(color)) if light is None else light


def color_of(*, wavelength=None, temperature=None, spectrum=None, wavelengths=None):
    """The colour of light, by the eye's own curves, wherever a colour goes: a lamp's above all::

        beam = P.Line(a, b, color=P.color_of(wavelength=532))                                 # nanometres
        fire = P.Lamp(candle, color=P.color_of(temperature=1900))                            # kelvin
        dye = P.Dot(color=P.color_of(spectrum=passed, wavelengths=(380, 780)))

    `wavelength`: one, from 360 to 830; past what the eye sees it is black. All have the same power, so green is bright and the
    two ends are dark: 555 nm is as bright as white. `temperature`: a glowing body's, from 500 kelvin on, always as bright as
    white: how bright a lamp is, its own word says (`strength=` of a `P.Lamp`). `spectrum`: how strong the light is at each of `wavelengths`, evenly from the
    first to the last or a list of them, as many as values; 1 at all of them is as bright as white, .5 half as bright.
    Every number may be a value that changes: `P.color_of(temperature=t.value)`.

    It is light: brighter than white where it is, and of colours no screen has. A lamp takes it as it is. Whoever shows a colour as a
    screen does, takes the nearest one: as much grey of its own brightness is mixed in as brings it onto the screen, and what is
    brighter than white is dimmed to that."""
    from palladion import expr as X

    given = {k: v for k, v in (("wavelength", wavelength), ("temperature", temperature), ("spectrum", spectrum)) if v is not None}
    if len(given) != 1 or (wavelengths is not None) != (spectrum is not None):
        raise TypeError("color_of(...) takes one of wavelength=532 (nanometres), temperature=3200 (kelvin), or spectrum=values with "
                        f"wavelengths=(380, 780), not {', '.join([*given, *(['wavelengths'] if wavelengths is not None else [])]) or 'nothing'}")
    if spectrum is not None:
        return _colour(_of_spectrum(spectrum, wavelengths))
    (name, v), = given.items()
    if not isinstance(v, X.Expr):
        if isinstance(v, bool) or not isinstance(v, (int, float, np.integer, np.floating)):
            raise TypeError(f"color_of({name}={v!r}): a number, or a value that changes, `x.value`")
        low, high, of = (FIRST, LAST, "nanometres, of what the eye sees") if name == "wavelength" else (COLDEST, math.inf, "kelvin: below it nothing glows that the eye sees")
        if not low <= v <= high:
            raise ValueError(f"color_of({name}={v:g}): from {low:g}{'' if high == math.inf else f' to {high:g}'} {of}")
    return _colour(_read(_lines(), v) if wavelength is not None else _read(_bodies(), 1e6 / v))


def _of_spectrum(values, wavelengths) -> tuple:
    from palladion import expr as X

    if not isinstance(values, (Sequence, np.ndarray)) or len(values) < 2:
        raise TypeError("color_of(spectrum=...): how strong the light is at each wavelength, two values at least")
    try:
        nm = np.asarray([float(v) for v in wavelengths])
    except TypeError:
        raise TypeError(f"color_of(wavelengths={wavelengths!r}): the first and the last in nanometres, (380, 780), or one for each value") from None
    if len(nm) == 2 != len(values):
        nm = np.linspace(nm[0], nm[1], len(values))
    if len(nm) != len(values) or not (np.diff(nm) > 0).all():
        raise ValueError(f"color_of(spectrum=...): {len(values)} values have the first and the last wavelength, (380, 780), or one each, "
                         f"rising; these are {len(nm)}")
    if nm[-1] <= FIRST or nm[0] >= LAST or nm[-1] < 100:
        raise ValueError(f"color_of(wavelengths=...): in nanometres, of which the eye sees {FIRST} to {LAST}; these lie from {nm[0]:g} to {nm[-1]:g}")
    shares = _shares(nm)
    if not any(isinstance(v, X.Expr) for v in values):
        s = np.asarray(values, float)
        if not np.isfinite(s).all() or (s < 0).any():
            raise ValueError("color_of(spectrum=...): the values are how strong the light is, numbers of 0 and more")
        bright = float(s @ shares[:, 1])
        if s.any() and not 1e-3 < bright < 1e3:
            raise ValueError(f"color_of(spectrum=...): these values come to {bright:.2g} times the brightness of white, 1 being as strong "
                             "as white's: give them as shares of the strongest, `values / values.max()`")
        return tuple(map(float, _RGB @ (s @ shares)))
    by = shares @ _RGB.T
    return tuple(functools.reduce(lambda a, b: a + b, (X.lift(v) * float(w) for v, w in zip(values, by[:, k]) if w)) for k in range(3))


__all__ = ["color_of"]
