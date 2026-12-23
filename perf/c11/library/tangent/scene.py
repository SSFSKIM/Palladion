"""S09_Tangent: the released 30 Hz cut, on a native score.

Starts are movie frames (zero based), not rounded speech estimates.
The same window drives the dot, line and two-place readout. At the
limit, morph the last measurement into the answer, as in the film.
"""
from fractions import Fraction

import numpy as np

import palladion as P

FPS = 30
MOTION_C, AVG_C, LIMIT_C, WARN_C = "#4EA3F2", "#FF9F1C", "#3DDC84", "#FF5A5F"
LAST_WINDOW = .02


def seconds(frames):
    return Fraction(frames, FPS)


def fall(t):
    return 5 * t * t


def speed(h):
    # [s(2+h) - s(2)] / h, extended continuously to the tangent.
    return 20 + 5 * h


def secant(ax, h, color=AVG_C, width=4):
    # In this sweep (.02 <= h <= 1) only the right edge can clip the
    # line. Keep the original two percent margin, in data coordinates.
    right = np.minimum(2 + h + .55, .98 * ax.x_range[1])
    slope = speed(h)
    return P.Line(ax.c2p(1.4, 20 - .6 * slope), ax.c2p(right, 20 + (right - 2) * slope),
                  color=color, stroke_width=width)


def build():
    scene = P.Scene(fps=FPS)
    score = P.Sequential()
    scene.timeline = score

    def play(frame, label, *animations):
        score.add(P.AnimationGroup(*animations, key=label).at(seconds(frame)))

    # Carried over from the previous shot.
    ax = P.Axes(x_range=[0, 3.5, 1], y_range=[0, 58, 10], x_length=5.4, y_length=4.3,
                axis_config={"include_numbers": True, "font_size": 20,
                             "decimal_number_config": {"num_decimal_places": 0}},
                tips=True).move_to([-1.6, -.35, 0])
    labels = ax.get_axis_labels(x_label=P.MathTex(r"t\ (\mathrm{s})", font_size=24),
                                y_label=P.MathTex(r"s\ (\mathrm{m})", font_size=24))
    curve = ax.plot(fall, x_range=[0, 3.3], color=MOTION_C, stroke_width=5)
    instant = ax.c2p(2, fall(2))
    mark = P.Dot(instant, color=LIMIT_C, radius=.11)
    label = P.MathTex(r"t = 2\,\mathrm{s}", font_size=24, color=LIMIT_C).next_to(instant, P.UL, buff=.22)
    scene.add(ax, labels, curve, mark, label)

    window = P.ValueTracker(1., key="window")
    h = window.value
    line = secant(ax, h)
    fixed = P.Dot(instant, color=AVG_C, radius=.07)
    sliding = P.Dot(ax.c2p(2 + h, fall(2 + h)), color=AVG_C, radius=.09)
    play(90, "secant", P.FadeIn(fixed, scale=.5, run_time=1.8), P.Create(line, run_time=1.8),
         P.FadeIn(sliding, scale=.5, run_time=1.8))

    def reading(window, color):
        return P.DecimalNumber(speed(window), num_decimal_places=2, font_size=44, color=color)

    head = P.Tex("secant steepness", font_size=26, color=AVG_C).move_to([4.30, 2.45, 0])
    number = reading(h, AVG_C)
    unit = P.MathTex(r"\mathrm{m/s}", font_size=30, color=AVG_C)
    panel = P.VGroup(number, unit).arrange(P.RIGHT, buff=.22).move_to([4.30, 1.75, 0])
    left = number.get_left()
    play(371, "panel", P.FadeIn(head, run_time=.9), P.FadeIn(panel, run_time=.9))

    # Leave a thin copy of each measurement over the moving secant.
    measurements = ((399, "one", 1.), (459, "half", .5), (519, "tenth", .1))
    ghosts = P.VGroup(*(secant(ax, hh, P.GREY_B, 2) for _, _, hh in measurements))
    for ghost, (frame, name, target) in zip(ghosts, measurements, strict=True):
        if target != 1.:
            play(frame - 39, name, window.animate(run_time=1.3).set_value(target))
        score.add(P.Add(ghost).at(seconds(frame)))
        play(frame, "pulse-" + name, P.Indicate(number, color=AVG_C, scale_factor=1.15, run_time=.7))

    play(788, "reset", window.animate(run_time=1).set_value(1.))
    # The speech-timed swing takes 146 + 20/43 frames. The movie gives
    # it 147 samples, but stretching the curve to 147 changes the digits.
    sweep = P.squish_rate_func(P.smooth, 0, (146 + 20/43) / 147)
    play(818, "sweep", window.animate(run_time=seconds(147), rate_func=sweep).set_value(LAST_WINDOW))

    tangent = P.Line(ax.c2p(1.25, 20 - .75 * speed(0)), ax.c2p(2.75, 20 + .75 * speed(0)),
                     color=LIMIT_C, stroke_width=6)
    play(979, "tangent", P.FadeOut(line, run_time=1.6), P.Create(tangent, run_time=1.6))

    # Following digits are slots, not morphable paths. Hand off at the
    # same left edge to the frozen 20.10, then turn the 1 into a 0.
    measured = reading(LAST_WINDOW, AVG_C).move_to(left, aligned_edge=P.LEFT)
    limit = reading(0, LIMIT_C).move_to(left, aligned_edge=P.LEFT)
    score.add(P.FadeOut(number, run_time=0).at(seconds(1027)))
    play(1027, "settle", P.ReplacementTransform(measured, limit, run_time=1),
         unit.animate(run_time=1).set_color(LIMIT_C), head.animate(run_time=1).set_color(LIMIT_C))

    answer = P.VGroup(
        P.Tex("the rock's speed", font_size=30, color=LIMIT_C),
        P.Tex("at exactly $t=2$ s", font_size=30, color=LIMIT_C),
    ).arrange(P.DOWN, buff=.22).move_to([4.30, .55, 0])
    play(1278, "answer", P.FadeIn(answer, shift=P.UP * .25, run_time=1.2))
    play(1505, "emphasize", P.Indicate(answer, color=LIMIT_C, scale_factor=1.1, run_time=1.2))
    play(1587, "clear", P.FadeOut(ghosts, sliding, fixed, run_time=1.2))
    play(1659, "instant", P.Indicate(mark, color=LIMIT_C, scale_factor=2.2, run_time=1.2))

    arrow = P.VGroup(
        P.Line([3.75, -1.05, 0], [4.65, -1.05, 0], color=P.GREY_A, stroke_width=4),
        P.Triangle(color=P.GREY_A, fill_opacity=1).scale(.11).rotate(-P.PI / 2).move_to([4.76, -1.05, 0]),
        P.DashedLine([4.20, -1.60, 0], [4.20, -.50, 0], color=WARN_C, stroke_width=2, dash_length=.09),
        P.Tex("no motion inside an instant", font_size=24, color=P.GREY_A).move_to([4.30, -2.05, 0]),
    )
    play(1714, "zeno", P.FadeIn(arrow, run_time=1.2))
    play(1877, "direction", P.Indicate(tangent, color=LIMIT_C, scale_factor=1.05, run_time=1.6))
    play(2049, "erase", P.FadeOut(arrow, run_time=.9))
    soon = P.VGroup(
        P.Tex("Unit 2 gives this number", font_size=26, color=P.GREY_A),
        P.Tex("a name", font_size=26, color=P.GREY_A),
    ).arrange(P.DOWN, buff=.2).move_to([4.30, -1.35, 0])
    play(2185, "unit-two", P.Write(soon, run_time=1.8))
    score.add(P.Hold(key="close").until(seconds(2400)))
    return scene


if __name__ == "__main__":
    P.run(build())
