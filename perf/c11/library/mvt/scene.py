"""S02_ToTheGraph: a toll-road trip, its secant and the two parallel tangents.

Same 1080p30 movie and contact-radius edit as ../scene.py (see ../source.json).
The score uses the release's zero-based action boundaries. Within those
windows keep the original fractional travel, especially through the last
tenth of a mile per hour before each flash.
"""
from fractions import Fraction

import numpy as np

import palladion as P

FPS = 30
FUNC_C, AVG_C, INST_C, STRUCT_C = P.BLUE_B, P.YELLOW, P.GREEN, P.GREY_B
CONTACTS = (.25, .75)


def trip_s(t):
    return 60 * t - 8 * np.sin(P.TAU * t)


def trip_v(t):
    return 60 - 8 * P.TAU * np.cos(P.TAU * t)


def trip_axes():
    ax = P.Axes(
        x_range=[0, 1.15, .5], y_range=[-10, 70, 10],
        x_length=7.2, y_length=5,
        axis_config=dict(color=STRUCT_C, stroke_width=2.5),
        x_axis_config=dict(include_numbers=True, font_size=22, numbers_to_exclude=[0],
                           decimal_number_config=dict(num_decimal_places=2)),
        y_axis_config=dict(include_numbers=True, font_size=22, numbers_to_exclude=[-10, 70]),
    )
    return ax.move_to([-2.75, -.35, 0])


def tangent(ax, t):
    # Shorten both arms equally to keep the segment inside the padded
    # plot. This trip's speed is strictly positive, even in traffic.
    y, speed = trip_s(t), trip_v(t)
    x0, x1 = ax.x_range[:2]
    y0, y1 = ax.y_range[:2]
    dx, dy = .015 * (x1-x0), .015 * (y1-y0)
    h = np.minimum(np.minimum(.15, t-x0-dx), x1-dx-t)
    h = np.minimum(np.minimum(h, (y1-dy-y)/speed), (y-y0-dy)/speed)
    return P.Line(ax.c2p(t-h, y-h*speed), ax.c2p(t+h, y+h*speed),
                  color=INST_C, stroke_width=6)


def caption(top, bottom, y):
    # The film sets the baselines 1.35 em apart. Align on a letter
    # without descenders or overshoot in each line.
    def baseline(row, text):
        i = next(i for i, c in enumerate(text.replace(" ", "")) if c in "hiklmnrxz")
        return row[i].get_bottom()[1]

    a, b = [P.Text(text, font_size=24, color=STRUCT_C) for text in (top, bottom)]
    b.align_to(a, P.LEFT)
    b.shift(P.UP * (baseline(a, top) - 1.35 * (24/72) - baseline(b, bottom)))
    return P.VGroup(a, b).move_to([4.05, y, 0])


def build():
    scene = P.Scene(fps=FPS)
    ax = trip_axes()
    hours = P.Tex("$t$ (hours)", font_size=26, color=STRUCT_C)
    miles = P.Tex("$s$ (miles)", font_size=26, color=STRUCT_C)
    hours.next_to(ax.c2p(1.15, 0), P.DOWN, buff=.42).shift(.35 * P.RIGHT)
    miles.next_to(ax.c2p(0, 70), P.UP, buff=.22).shift(.55 * P.RIGHT)
    curve = ax.plot(trip_s, x_range=[0, 1], color=FUNC_C, stroke_width=5)
    a, b = ax.c2p(0, 0), ax.c2p(1, 60)
    secant = P.Line(a, b, color=AVG_C, stroke_width=6)
    run = P.DashedLine(a, ax.c2p(1, 0), color=AVG_C, stroke_width=3)
    rise = P.DashedLine(ax.c2p(1, 0), b, color=AVG_C, stroke_width=3)

    dimensions = P.MathTex(r"\text{rise}=60\ \text{mi},\ \ \text{run}=1\ \text{hr}",
                           font_size=28, color=AVG_C).move_to([4.05, 2.35, 0])
    quotient = P.MathTex(r"\frac{f(b)-f(a)}{b-a}=\frac{60}{1}=60",
                         font_size=34, color=AVG_C).move_to([4.05, 1.35, 0])
    explanation = caption("the difference quotient,", "without the limit", .35)

    hour = P.ValueTracker(.13, key="hour")
    t = hour.value
    line = tangent(ax, t)
    pen = P.Dot(ax.c2p(t, trip_s(t)), radius=.075, color=INST_C)
    # Reserve the widest reading before binding it: the left edge of
    # the number and the mph label stay put as the hundreds digit comes and goes.
    number = P.DecimalNumber(110.3, num_decimal_places=1, font_size=30, color=INST_C)
    row = P.VGroup(P.MathTex(r"f'(t)=", font_size=30, color=INST_C), number,
                   P.Text("mph", font_size=26, color=STRUCT_C))
    row.arrange(P.RIGHT, buff=.34).move_to([4.05, -.85, 0])
    number.set_value(trip_v(t))
    number.value_tracker.node.key = "mph"
    speedometer = caption("slope of the tangent =", "what the speedometer reads", -1.9)

    score = P.Sequential()
    scene.timeline = score

    def play(start, end, key, *animations, travel=None):
        # Travel is the narration-timed action length from ../scene.py in
        # frames, not the gap to the next anchor. Apply its rate before
        # any glyph or dash staggering.
        span = end - start
        rate = P.linear if travel is None else P.squish_rate_func(P.linear, 0, travel/span)
        group = P.AnimationGroup(*animations, key=key, run_time=Fraction(span, FPS), rate_func=rate)
        score.add(group.at(Fraction(start, FPS)))

    def contact(frame, key, x):
        point = ax.c2p(x, trip_s(x))
        mark = P.Dot(point, radius=0.085, color=INST_C)
        play(frame, frame+27, key, P.Flash(point, color=AVG_C, line_length=.3),
             P.FadeIn(mark, scale=.4))

    play(0, 102, "axes", P.Create(ax), P.Write(P.VGroup(hours, miles), run_time=1))
    play(209, 400, "curve", P.Create(curve), travel=190.30291262135933)
    play(400, 530, "secant",
         P.LaggedStart(P.FadeIn(P.Dot(a, color=FUNC_C), scale=.4),
                       P.FadeIn(P.Dot(b, color=FUNC_C), scale=.4), P.Create(secant),
                       lag_ratio=.35), travel=129.4038834951464)
    play(530, 650, "rise-run", P.Create(run), P.Create(rise), P.Write(dimensions, run_time=1),
         travel=119.49708737863929)
    play(650, 660, "quotient", P.Write(quotient), travel=9.504854368924747)
    play(660, 930, "pulse", P.Indicate(quotient, color=AVG_C, scale_factor=1.1),
         travel=269.71456310678826)
    play(930, 1090, "caption", P.Write(explanation), travel=159.83883495143493)
    play(1119, 1134, "pen", P.FadeIn(pen, scale=.4))
    score.add(P.Add(line))
    play(1134, 1260, "slope", P.FadeIn(row), travel=125.97087378639294)
    play(1260, 1361, "speedometer", P.Write(speedometer), travel=100.04854368931284)

    def slide(start, end, key, target, travel):
        play(start, end, key, hour.animate(rate_func=P.linear).set_value(target), travel=travel)

    slide(1531, 1561, "traffic", .19, 29.20388349515349)
    slide(1561, 1654, "first", CONTACTS[0], 92.77650485437853)
    contact(1654, "flash-one", CONTACTS[0])
    slide(1681, 1861, "open-road", .60, 179.4368932039)
    slide(1861, 1960, "second", CONTACTS[1], 98.17475728157994)
    contact(1960, "flash-two", CONTACTS[1])
    # The film shows the arrival at 2037 before the fade starts at 2038.
    slide(1987, 2038, "finish", .95, 50.00000000003382)

    # Leave the graph, secant and both contact marks for the next shot.
    play(2038, 2071, "clear", P.FadeOut(P.VGroup(
        line, pen, row, dimensions, quotient, explanation, speedometer, run, rise)))
    score.add(P.Hold(key="handoff").until(Fraction(2115, FPS)))
    return scene


if __name__ == "__main__":
    P.run(build())
