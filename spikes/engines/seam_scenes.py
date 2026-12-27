"""Pictures in which the edge of a cell would show if any would: soft light that moves slowly over a soft ground.

  python3 spikes/engines/seam_scenes.py glide|window|glow --build --out DIR"""
import sys

import palladion as P

W, H = 128 / 9, 8


def ground():
    return P.Rectangle(width=W, height=H, stroke_width=0, fill_opacity=1).set_fill(P.LinearGradient("#101a33", "#5a3a55", direction=P.DR), opacity=1)


def light(radius, colour, opacity):
    return P.Circle(radius=radius, stroke_width=0, fill_opacity=1).set_fill(P.RadialGradient({0: (colour, opacity), 1: (colour, 0)}), opacity=1)


def glide():  # a small disc with a soft light around it, across the whole ground
    disc = P.Group(light(1.6, "#ffd9a0", .35), P.Circle(radius=.35, stroke_width=0, fill_color="#ffe9c8", fill_opacity=1)).move_to((-4, -.6, 0))
    return [P.Add(ground(), disc), disc.animate(run_time=8, rate_func=P.linear).shift(1.1 * P.RIGHT + .5 * P.UP)]


def window():  # a slow pan behind a window: large soft shapes, .3 px a frame
    lights = P.Group(*(light(1.1, c, .5).move_to((x, y, 0)) for x, y, c in
                       ((1.2, 1.2, "#7fd0ff"), (2.6, -.4, "#ffb27f"), (3.9, 1.0, "#c79bff"), (4.9, -.9, "#8affc1"))))
    return [P.Add(ground(), lights), lights.animate(run_time=8, rate_func=P.linear).shift(1.0 * P.LEFT)]


def glow():  # a light that brightens where it is
    lamp = light(2.4, "#ffcf87", .8).move_to((-3, 1, 0)).set_opacity(.05)
    return [P.Add(ground(), lamp), lamp.animate(run_time=4).set_opacity(1), lamp.animate(run_time=4).set_opacity(.2)]


s = P.Scene(fps=60)
s.timeline = P.Sequential(*{"glide": glide, "window": window, "glow": glow}[sys.argv.pop(1)]())
if __name__ == "__main__":
    P.run(s)
