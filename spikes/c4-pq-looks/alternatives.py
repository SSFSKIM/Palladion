"""What the owner can choose instead, each for film and soft on an output with a peak above white. At peak 1 each is today's look.
Both keep the ordinary screen's palette: a pixel is today's colour, brighter by one factor, which its strongest channel sets.

    steady  white surfaces keep about the brightness they have on the ordinary screen (light 1 at 131 nits, 123 today); only
            what is brighter than a white surface opens: today's curve plus (peak - 1) t^2 / (t^2 + 9.9 t + 5.9), t = light - 0.7.
            (That curve taken for each channel by itself bends an orange surface towards pink where one channel opens first.)
    pale    the brightness of the proposed look; but a strong coloured lamp is as pale as today, not coloured.
"""
import numpy as np

import looks
from looks import PEAK


def steady_curve(look, x, peak=PEAK):
    t = np.maximum(x - 0.7, 0)
    return looks.curve_sdr(look, x) + (peak - 1) * t * t / (t * t + 9.9 * t + 5.9)


def brighter(look, light, peak, curve):
    top = looks.inset(light).max(-1, keepdims=True)
    gain = curve(look, top, peak) / np.maximum(looks.curve_sdr(look, top), 1e-12)
    return np.clip(looks.agx(look, light, 1.0) * gain, 0, peak)


def steady(look, light, peak=PEAK):
    return brighter(look, light, peak, steady_curve)


def pale(look, light, peak=PEAK):
    return brighter(look, light, peak, looks.curve)
