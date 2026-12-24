"""What the owner can choose instead, each for film and soft on an output with a peak above white. At peak 1 each is today's look.

    steady  white surfaces keep the brightness they have on the ordinary screen (light 1 at about 125 nits); only what is
            brighter than a white surface opens. Today's curve plus (peak - 1) t^2 / (t^2 + 9.9 t + 5.9), t = light - 0.7.
    pale    the palette of the ordinary screen: each pixel is today's colour, brighter by what the long curve gives its
            strongest channel. A strong coloured lamp is as pale as today, not coloured.
"""
import numpy as np

import looks
from looks import PEAK


def steady_curve(look, x, peak=PEAK):
    t = np.maximum(x - 0.7, 0)
    return looks.curve_sdr(look, x) + (peak - 1) * t * t / (t * t + 9.9 * t + 5.9)


def steady(look, light, peak=PEAK):
    return looks.agx(look, light, peak, steady_curve)


def pale(look, light, peak=PEAK):
    top = looks.inset(light).max(-1, keepdims=True)
    gain = looks.curve(look, top, peak) / np.maximum(looks.curve_sdr(look, top), 1e-12)
    return np.clip(looks.agx(look, light, 1.0) * gain, 0, peak)
