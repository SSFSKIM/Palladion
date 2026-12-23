"""S09_Angled: the same 3,025-frame 1080p30 edit as ../source.json.

The first flight, its trailing arc and the slow replay share a trajectory,
not a clock. The replay holds the last pose across each narration cut.
"""
from fractions import Fraction

import numpy as np

import palladion as P
from palladion import ORANGE, YELLOW  # the staged ball-colour edit
from palladion.expr import where

FPS = 30
C_SUBJECT = YELLOW
LAND = 1.2
FLIGHT = 288


def seconds(frames):
    return Fraction(frames, FPS)


def flight_axes():
    ax = P.Axes(
        x_range=[0, 10, 1], y_range=[0, 2.2, .5], x_length=12, y_length=2.64, tips=False,
        axis_config=dict(stroke_width=2, color=P.GREY_C),
        x_axis_config=dict(include_numbers=True, numbers_to_include=[2, 4, 6, 8], font_size=24),
        y_axis_config=dict(include_numbers=True, numbers_to_include=[1, 2], font_size=24,
                           decimal_number_config=dict(num_decimal_places=0)))
    return ax.shift(np.array([-6.6, -2.6, 0]) - ax.c2p(0, 0))


def position(t):
    # Closed form of the film's 1 ms semi-implicit Euler steps. Between
    # steps the parabola and linear interpolation differ by <= .00021 px.
    return 8*t, t * (6 - 5*(t + .001))


def trail(ax):
    # One cubic with time as its parameter. The trace followed the ball
    # one picture late, so its last point is the last *moving* pose.
    end = LAND * (FLIGHT - 1) / FLIGHT
    x, y = position(end)
    return P.CubicBezier(
        ax.c2p(0, 0), ax.c2p(x/3, 5.995*end/3),
        ax.c2p(2*x/3, y - (5.995 - 10*end)*end/3), ax.c2p(x, y),
        color=P.GREY_B, stroke_width=2, key="trail")


def arrow(start, end, color):
    return P.Arrow(start, end, buff=0, color=color, stroke_width=5,
                   max_tip_length_to_length_ratio=.18, max_stroke_width_to_length_ratio=8)


def components(ax, t):
    x, y = position(t)
    start = ax.c2p(x, y)
    vx = arrow(start, ax.c2p(x + 1.6, y), P.BLUE)
    vy = 6 - 10*t
    # No vertical component at the apex. Keep a finite direction for
    # the hidden tip as its shaft changes sign.
    short = abs(vy) < .05
    vertical = arrow(start, ax.c2p(x, y + .2*where(short, .25, vy)), P.RED)
    vertical.set_opacity(where(short, 0., 1.))
    return P.VGroup(vx, vertical)


def range_arrow(ax, progress):
    # The movie grows the double arrow from the centre, starting with
    # two coincident left tips. The right tip turns through a point.
    left, y, _ = ax.c2p(0, 0) + .95*P.DOWN
    right = ax.c2p(9.6, 0)[0]
    size = .02 * (right-left)
    origin = (left+right-size)/2

    def blend(a, b):
        return a + (b-a)*progress

    def head(x, d):
        return P.Polygon([x, y, 0], [x+d, y+d/2, 0], [x+d, y-d/2, 0],
                         fill_color=P.BLUE, fill_opacity=1, stroke_width=0)

    a, b = blend(origin, left), blend(origin, right)
    shaft = P.Line([a+size, y, 0], [blend(origin, right-size), y, 0],
                   color=P.BLUE, stroke_width=3*progress)
    return P.VGroup(shaft, head(a, size), head(b, size*(1-2*progress)))


def build():
    scene = P.Scene(fps=FPS)
    score = P.Sequential()
    scene.timeline = score

    def play(start, *actions):
        score.add(P.Parallel(*actions).at(seconds(start)))

    def equation(text, color, column, row):
        line = P.MathTex(text, font_size=32, color=color)
        if line.width > 6.4:
            line.scale_to_fit_width(6.4)
        return line.move_to([column, 3.4 - .68*row, 0])

    left, right = -3.5, 3.6
    ax = flight_axes()
    origin = ax.c2p(0, 0)
    ground = P.Line(origin, ax.c2p(10, 0), color=P.GREY_B, stroke_width=4)
    xl = P.MathTex(r"x\,(\mathrm{m})", color=P.GREY_C, font_size=24).move_to(ax.c2p(7, 0) + .5*P.DOWN)
    yl = P.MathTex(r"y\,(\mathrm{m})", color=P.GREY_C, font_size=24).next_to(ax.c2p(0, 2.2), P.RIGHT, buff=.15)
    ball = P.Dot(origin, radius=.12, color=C_SUBJECT)
    play(0, P.Create(ax, run_time=1.5), P.Create(ground, run_time=1.5),
         P.FadeIn(xl, run_time=1.5), P.FadeIn(yl, run_time=1.5))
    play(45, P.FadeIn(ball, run_time=.4))

    launch = arrow(origin, ax.c2p(1.6, 1.2), C_SUBJECT)
    speed = P.MathTex(r"10\ \mathrm{m/s}", color=C_SUBJECT, font_size=26)
    speed.next_to(launch.get_end(), P.UP + .3*P.RIGHT, buff=.1)
    arc = P.Arc(radius=.7, start_angle=0, angle=np.arctan2(6, 8), arc_center=origin,
                color=P.GREY_B, stroke_width=2)
    angle = P.MathTex(r"37^\circ", color=P.GREY_B, font_size=26)
    angle.move_to(origin + 1.05*np.array([np.cos(.32), np.sin(.32), 0]))
    play(146, P.GrowArrow(launch), P.FadeIn(speed))
    play(176, P.Create(arc, run_time=.8), P.FadeIn(angle, run_time=.8))
    trig = equation(r"\cos 37^\circ = 0.8,\quad \sin 37^\circ = 0.6", P.GREY_B, left, 0)
    play(293, P.Write(trig, run_time=1.5))
    play(500, P.Indicate(xl, color=P.WHITE), P.Indicate(yl, color=P.WHITE))
    vx = arrow(origin, ax.c2p(1.6, 0), P.BLUE)
    vy = arrow(origin, ax.c2p(0, 1.2), P.RED)
    play(598, P.ReplacementTransform(launch.copy(), vx), P.ReplacementTransform(launch.copy(), vy))
    h = equation(r"v_x = (10\ \mathrm{m/s})(0.8) = 8\ \mathrm{m/s}", P.BLUE, left, 1)
    v = equation(r"v_{0y} = (10\ \mathrm{m/s})(0.6) = 6\ \mathrm{m/s}", P.RED, left, 2)
    play(628, P.Write(h, run_time=1.5))
    play(716, P.Write(v, run_time=1.5))
    play(834, P.FadeOut(launch, speed, vx, vy, ball, run_time=.3))

    # At 1/8 speed the 1.2 s flight takes 288 frames, with the trace behind the dot.
    flight = P.ValueTracker()
    moving = P.Dot(ax.c2p(*position(flight.value)), radius=.12, color=C_SUBJECT, key="flight-ball")
    vectors = components(ax, flight.value)
    reveal = P.squish_rate_func(P.linear, 1/FLIGHT, 1)
    play(843, P.Create(trail(ax), rate_func=reveal, run_time=seconds(FLIGHT)), P.Add(moving, vectors),
         flight.animate(rate_func=P.linear, run_time=seconds(FLIGHT)).set_value(LAND))
    gravity = P.MathTex(r"g = 10\ \mathrm{m/s^2}", r"\ \downarrow", font_size=32, color=P.GREEN)
    play(1217, P.Write(gravity.move_to([right, 3.4, 0]), run_time=1))
    play(1286, P.FadeOut(moving, vectors, run_time=.3))

    # In the movie the vectors are back at launch during the fade-in,
    # but the yellow ball holds its landing pose through frame 1303.
    replay, alpha = P.ValueTracker(key="replay"), P.ValueTracker()
    t = where(alpha.value < 1, LAND, replay.value)
    second = P.Dot(ax.c2p(*position(t)), radius=.12, color=C_SUBJECT,
                   fill_opacity=alpha.value, key="replay-ball")
    pair = components(ax, replay.value)
    play(1295, P.Add(second, pair), alpha.animate(run_time=.3).set_value(1.))

    def roll(start, last, *actions):
        # At 1/40 speed each moving frame advances by 1/1200 s.
        # The arrival picture repeats at the head of the next action.
        span = last - start
        move = replay.animate(rate_func=P.linear, run_time=seconds(span))
        play(start, move.increment_value(span/(40*FPS)), *actions)

    roll(1304, 1423)
    note = P.Tex(r"at the top: $v_x = 8$ m/s still, only $v_y = 0$", font_size=26, color=P.BLUE)
    note.scale_to_fit_width(3.9).move_to([2.9, -.15, 0])
    roll(1424, 1447, P.FadeIn(note, run_time=.8))
    roll(1448, 1639)
    roll(1640, 1651, P.FadeOut(note, run_time=.4))
    top = equation(r"\text{top: } v_y = 0 = 6 - 10\,t \;\Rightarrow\; t = 0.6\ \mathrm{s}", P.RED, left, 3)
    roll(1652, 1681, P.Write(top[0][:12], run_time=1))
    roll(1682, 1726, P.Write(top[0][12:], run_time=1.5))
    roll(1727, 1767)
    height = equation(r"\Delta y = 6(0.6) - 5(0.36) = 3.6 - 1.8 = 1.8\ \mathrm{m}", P.RED, left, 4)
    roll(1768, 1827, P.Write(height[0][:15], run_time=2))
    roll(1828, 1914)
    roll(1915, 1959, P.Write(height[0][15:], run_time=1.5))
    roll(1960, 1963)
    peak = P.DashedLine(ax.c2p(4.8, 0), ax.c2p(4.8, 1.8), color=P.RED, stroke_width=2, dash_length=.1)
    label = P.MathTex(r"1.8\ \mathrm{m}", color=P.RED, font_size=26).next_to(peak, P.RIGHT, buff=.15)
    roll(1964, 1987, P.Create(peak, run_time=.8), P.FadeIn(label, run_time=.8))
    land = equation(r"\text{land: } 6t - 5t^2 = 0 \;\Rightarrow\; t = 1.2\ \mathrm{s}", P.RED, right, 1)
    roll(1988, 2062, P.Write(land, run_time=2.5))
    roll(2063, 2258)
    roll(2259, 2288, P.Indicate(land, color=P.RED, scale_factor=1.04))
    roll(2289, 2366)
    distance = equation(r"\Delta x = (8\ \mathrm{m/s})(1.2\ \mathrm{s}) = 9.6\ \mathrm{m}", P.BLUE, right, 2)
    roll(2367, 2426, P.Write(distance, run_time=2))
    growth = P.ValueTracker()
    length = P.MathTex(r"9.6\ \mathrm{m}", color=P.BLUE, font_size=26)
    length.next_to(range_arrow(ax, 1.), P.DOWN, buff=.1)
    roll(2427, 2456, P.Add(range_arrow(ax, growth.value)), growth.animate.set_value(1.), P.FadeIn(length))
    roll(2457, 2513)
    final = equation(r"v_y = 6 - 10(1.2) = -6\ \mathrm{m/s},\quad v_x = 8\ \mathrm{m/s}", P.RED, right, 3)
    roll(2514, 2588, P.Write(final, run_time=2.5))
    roll(2589, 2700)

    # The small landing triangle precedes the ball's arrival by 19 frames.
    x, y = position(LAND)
    a, b, c = ax.c2p(x, y), ax.c2p(x+.8, y), ax.c2p(x+.8, y-.6)
    play(2701, P.FadeOut(pair, run_time=0), P.Add(arrow(a, b, P.BLUE), arrow(b, c, P.RED)))
    play(2720, replay.animate(run_time=0).set_value(LAND),
         P.GrowArrow(arrow(a, c, C_SUBJECT), run_time=.8))
    result = equation(r"v = \sqrt{8^2 + 6^2}\ \mathrm{m/s} = 10\ \mathrm{m/s},\ 37^\circ \text{ below}",
                      C_SUBJECT, right, 4)
    play(2744, P.Write(result, run_time=2.5))
    score.add(P.Hold(key="close").until(seconds(3025)))
    return scene


if __name__ == "__main__":
    P.run(build())
