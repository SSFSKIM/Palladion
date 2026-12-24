"""The engine's three looks on an output whose peak lies above white: reference code, float64.

    show(look, light, peak)   look: 'film', 'vivid' or 'soft'; light: pre-exposed scene light, linear over sRGB's
                              primaries, any shape that ends in 3; peak: the display's peak in units of graphics white
                              (1000 / 203 on PQ, 1 on sRGB). Returns light in the working space, 0 to `peak`.

`peak=1` is the sRGB look of today (cpp/render/frame/colour/agx.ocio, shaders/frame/pbr_neutral.slang), exactly.

film and soft. The chain stays today's: Rec.2020, AgX's inset, one curve a channel, the look's saturation, the outset, power
2.2, back. Only the curve is longer. Up to middle grey (PIVOT) it is today's. Above it, it is the Naka-Rushton form

    y = peak z / (z + k),  z = x ** n

whose n and k are not chosen: they follow from meeting today's curve at PIVOT with its value and its slope. Its slope on
logarithmic axes only falls, and it nears `peak` without reaching it, so no light has an end where a colour could break.
(Meeting the curve's bend too was tried: it changed no measure of checks.py.) For peak 1 the same form lies within 5% of
today's curve, and that remainder is multiplied in with a weight of 1 / peak^2: all of it at peak 1, 0.2% at 4.9.

vivid. Khronos PBR Neutral as written, with its 1 (the display's white) replaced by `peak` in the one place it stands for the
display: the compression above START ends at `peak`. The colour a highlight fades to is still a grey of the same maximum.
"""
import numpy as np

WHITE_NITS, PEAK_NITS = 203.0, 1000.0
PEAK = PEAK_NITS / WHITE_NITS
LUMA = np.array([0.2126, 0.7152, 0.0722])

# The numbers of agx.ocio.
TO_2020 = np.array([[0.627403895934699, 0.3292830383778838, 0.043313065687417183],
                    [0.069097289358232, 0.9195403950754588, 0.011362315566309173],
                    [0.016391438875150224, 0.08801330787722578, 0.8955952532476239]])
INSET = np.array([[0.856627153315983, 0.0951212405381588, 0.0482516061458583],
                  [0.137318972929847, 0.761241990602591, 0.101439036467562],
                  [0.11189821299995, 0.0767994186031903, 0.811302368396859]])
OUTSET = np.linalg.inv(np.array([[0.899796955911611, 0.0871996192028351, 0.013003424885555],
                                 [0.11142098895748, 0.875575586156966, 0.0130034248855548],
                                 [0.11142098895748, 0.0871996192028349, 0.801379391839686]]))
FROM_2020 = np.linalg.inv(TO_2020)
SATURATION = np.array([[1.141732, -0.128736, -0.012996], [-0.038268, 1.051264, -0.012996], [-0.038268, -0.128736, 1.167004]])
FIT = (-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857)
AGX = {'soft': dict(power=1.0, low=-12.47393, high=4.026069), 'film': dict(power=1.2, low=-12.969008, high=3.530991)}
GAMMA = 2.2
PIVOT = 0.18


def curve_sdr(look, x):
    """Today's curve of one channel, from light after the inset to light before the outset's code (code ** 2.2)."""
    a = AGX[look]
    t = np.clip((np.log2(np.maximum(x, 1e-10)) - a['low']) / (a['high'] - a['low']), 0, 1)
    y = np.zeros_like(t)
    for c in FIT:
        y = y * t + c
    return np.maximum(y, 0) ** (a['power'] * GAMMA)


def join(look, peak, pivot=PIVOT):
    """n and k of the long curve: value and slope of today's at the pivot, on logarithmic axes."""
    d = 1e-4
    below, at, above = (np.log(float(curve_sdr(look, np.array(pivot * np.exp(s))))) for s in (-d, 0, d))
    part = np.exp(at) / peak  # of the peak
    n = (above - below) / (2 * d) / (1 - part)
    return n, pivot**n * (1 / part - 1)


def long_curve(look, x, peak, pivot=PIVOT):
    n, k = join(look, peak, pivot)
    z = x**n
    return peak * z / (z + k)


def curve(look, x, peak=PEAK, pivot=PIVOT):
    today = curve_sdr(look, x)
    x = np.maximum(x, pivot)
    rest = (curve_sdr(look, x) / long_curve(look, x, 1.0, pivot)) ** (1 / peak**2)
    return np.where(x > pivot, long_curve(look, x, peak, pivot) * rest, today)


def inset(light):
    return np.maximum(np.maximum(light @ TO_2020.T, 0) @ INSET.T, 1e-10)


def agx(look, light, peak=PEAK, curve=curve):
    x = inset(light)
    c = curve(look, x, peak) ** (1 / GAMMA)
    if look == 'film':
        c = c @ SATURATION.T
    return np.clip(np.maximum(c @ OUTSET.T, 0) ** GAMMA @ FROM_2020.T, 0, peak)


START, FADE = 0.8 - 0.04, 0.15


def neutral(light, peak=PEAK, start=START, fade=FADE):
    c = np.maximum(light, 0)
    low = c.min(-1, keepdims=True)
    c = c - np.where(low < 0.08, low - 6.25 * low * low, 0.04)
    top = c.max(-1, keepdims=True)
    d = peak - start
    shown = np.where(top >= start, peak - d * d / (np.maximum(top, start) + d - start), top)
    white = 1 - 1 / (fade * (top - shown) + 1)
    scaled = c * np.divide(shown, top, out=np.ones_like(top), where=top > 0)
    return np.clip(scaled + (shown - scaled) * white, 0, peak)


def show(look, light, peak=PEAK):
    light = np.asarray(light, np.float64)
    return neutral(light, peak) if look == 'vivid' else agx(look, light, peak)


# ---- the outputs
def srgb(x):
    a = np.abs(x)
    return np.sign(x) * np.where(a <= 0.0031308, 12.92 * a, 1.055 * np.maximum(a, 1e-12) ** (1 / 2.4) - 0.055)


def linear(e):
    a = np.abs(e)
    return np.sign(e) * np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)


def pq(nits):
    """SMPTE ST 2084's code, 0 to 1."""
    y = np.maximum(nits / 10000, 0) ** 0.1593017578125
    return ((0.8359375 + 18.8515625 * y) / (1 + 18.6875 * y)) ** 78.84375
