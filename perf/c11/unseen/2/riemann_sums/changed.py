"""A left Riemann sum, and where its error goes.

What the rectangles miss under a rising curve slides sideways into one column: one strip wide, as tall as the
climb. Halving the strips sends half of it back as rectangles, and leaves a column half as wide. Every move of a
piece is level, so each keeps its height, and the pieces are the true ones: the picture is the proof.
"""

import numpy as np

import palladion as P

PAPER, INK = "#f9f2e4", "#1f2b46"
SEA, DEEP = "#3a8fa8", "#22508a"                    # the rectangles, from the left of the plot to its right
RUST, AMBER, BLUSH = "#d63f2e", "#f0913a", "#f3d3bd"   # what is missed, from low to high, and its place in the plot
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

END, FIRST = 4, 4                                   # the interval [0, 4], in 4 strips at first
RIGHT = 7.                                          # where the column's right side stands
ORIGIN, XU, YU = (-4., -2.75), 2., 1.1              # the plot's corner, and its units in the frame's
RULE = -3.42                                        # the height of the ruler that measures one strip


def f(x):
    return 1 + x*x*(6 - x)/8                        # climbs from 1 to 5, level at both ends; its area is 12


def slope(x):
    return (12*x - 3*x*x)/8


def at(x, y):
    return (ORIGIN[0] + XU*x, ORIGIN[1] + YU*y, 0.)


def strips(n):
    h = END/n
    return [(k*h, (k + 1)*h) for k in range(n)]


def left_sum(n):
    return sum(f(a)*(b - a) for a, b in strips(n))


def seam(n):
    """How wide the paper shows between two pieces."""
    return {4: 3.4, 8: 2.8, 16: 2.1, 32: 1.4, 64: .8}[n]


def blue(a, b):
    return P.interpolate_color(SEA, DEEP, (a + b)/2/END)


def red(a, b):
    return P.interpolate_color(RUST, AMBER, (f((a + b)/2) - f(0))/(f(END) - f(0)))


def under(a, b, floor, color, **style):
    """What lies under the curve from a to b, above `floor`: a cubic is one exact Bézier piece."""
    t = (b - a)/3
    shape = P.VMobject(fill_color=color, fill_opacity=1, **{"stroke_width": 0, **style})
    shape.start_new_path(at(a, floor))
    shape.add_line_to(at(a, f(a)))
    shape.add_cubic_bezier_curve_to(at(a + t, f(a) + slope(a)*t), at(b - t, f(b) - slope(b)*t), at(b, f(b)))
    shape.add_line_to(at(b, floor))
    shape.close_path()
    return shape


def block(a, b, low, high, color, n):
    return P.Polygon(at(a, low), at(b, low), at(b, high), at(a, high), fill_color=color, fill_opacity=1,
                     stroke_color=PAPER, stroke_width=seam(n))


def sliver(a, b, n):
    return under(a, b, f(a), red(a, b), stroke_color=PAPER, stroke_width=seam(n))


def fly(piece, right, run_time, start, lift=.9, **also):
    """A piece goes level to its place, a little off the page on the way."""
    way = piece.animate(run_time=run_time, rate_func=P.ease_in_out_cubic).shift((right, 0, 0)).at(start)
    if not lift:
        return [way]
    piece.set_shadow(P.Shadow(color="#3a2a1c", opacity=.45, blur=.13, offset=(.05, -.13), strength=0))
    return [way, piece.animate(run_time=run_time, rate_func=P.there_and_back_with_pause).set_shadow(strength=lift).at(start)]


def bars(n):
    return P.VGroup(*(block(a, b, 0, f(a), blue(a, b), n) for a, b in strips(n)))


def to_column(b):
    """How far right a piece that ends at b goes to stand against the column's right side."""
    return RIGHT - at(b, 0)[0]


def tex(*words, size=44, color=INK):
    return P.MathTex(*words, font_size=size, color=color)


@P.cached
def pulp(size):
    """A sheet of paper, as grey values: cloudy where the pulp gathered, with short fibres both ways and a fine tooth."""
    rng = np.random.default_rng(4)

    def field(cell_x, cell_y):
        small = rng.uniform(0, 1, (size//cell_y + 3, size//cell_x + 3))
        y, x = np.arange(size)/cell_y, np.arange(size)/cell_x
        i, j = y.astype(int), x.astype(int)
        u, v = (t*t*(3 - 2*t) for t in ((y - i)[:, None], (x - j)[None, :]))
        return ((1 - u)*((1 - v)*small[i][:, j] + v*small[i][:, j + 1]) + u*((1 - v)*small[i + 1][:, j] + v*small[i + 1][:, j + 1]))

    cloud = .6*field(200, 200) + .4*field(50, 50)
    grain = .4*field(26, 3) + .3*field(3, 18) + .3*field(2, 2)
    return np.uint8(np.clip(255*(1 - .02*cloud - .09*np.abs(grain - .5)), 0, 255))


P.set_theme(font="Palladion Text")
scene = P.Scene(fps=60, background=PAPER)
frame = scene.camera.frame
frame.set(width=14.4).move_to((0, -.12, 0))

ax = P.Axes(x_range=(0, END, 1), y_range=(0, 5, 1), x_length=END*XU, y_length=5*YU, tips=False)
ax.shift(tuple(a - b for a, b in zip(at(0, 0), ax.c2p(0, 0))))      # never shown: it only carries the curve
base = P.VGroup(P.Line(at(-.12, 0), at(END + .12, 0), color=INK, stroke_width=5, cap_style="round"),
                *(P.Line(at(k, 0), at(k, -.09), color=INK, stroke_width=4) for k in range(END + 1))).set_z_index(4)
numerals = P.VGroup(*(tex(str(k), size=34).next_to(at(k, 0), P.DOWN, buff=.18) for k in range(END + 1)))

sheet = P.Rectangle(width=22, height=13, fill_color=P.ImagePaint(pulp(1024), width=6, spread="reflect"), fill_opacity=1,
                    stroke_width=0, blend="multiply", z_index=20).move_to((2, 0, 0))
corners = P.Rectangle(width=22, height=13, fill_opacity=1, stroke_width=0, blend="multiply", z_index=21,
                      fill_color=P.RadialGradient({0: "#ffffff", .45: "#ffffff", 1: "#f1e7d5"})).move_to((1.2, 0, 0))
scene.add(sheet, corners)

# ---------------------------------------------------------------- the question
seen = P.ValueTracker(0)
curve = ax.plot(f, x_range=(0, seen.value), color=INK, stroke_width=7, z_index=5)
ground = ax.get_area(curve, x_range=(0, seen.value), color=BLUSH, opacity=1).set_stroke(width=0).set_z_index(-2)
pen = P.Dot(ax.i2gp(seen.value, curve), radius=.11, color=INK, z_index=6)
rule = tex(r"f(x) = 1 + \tfrac{1}{8}\,x^2(6 - x)", size=40).move_to((-4., 2.7, 0), aligned_edge=P.LEFT)
ask = tex("?", size=230, color=PAPER).move_to(at(2.8, 1.8))

v = scene.narrate("ask", "How much area lies under this curve? There is no ready area formula for a shape like that.", **VOICE)
scene.add(base, numerals)
scene.play(v, P.Sequential(
    P.Add(ground, curve, pen).at(v.cue("area", 1)),
    seen.animate(run_time=(1.2, 3), rate_func=P.smooth).set_value(END).until(v.cue("curve") + .6),
    P.FadeOut(pen, scale=.2, run_time=.3),
    P.FadeIn(ask, scale=.6, run_time=.6).at(v.cue("no ready"))),
    P.FadeIn(rule, run_time=.6).at(v.cue("curve") + .5))

# ---------------------------------------------------------------- four rectangles
n = FIRST
widths = [P.ValueTracker(0) for _ in range(n)]
sweeping = [P.Polygon(at(a, 0), at(a + w.value*(b - a), 0), at(a + w.value*(b - a), f(a)), at(a, f(a)),
                      fill_color=blue(a, b), fill_opacity=1, stroke_color=PAPER, stroke_width=seam(n))
            for (a, b), w in zip(strips(n), widths)]
probes = [P.Line(at(a, 0), at(a, f(a)), color=INK, stroke_width=5, z_index=6) for a, _ in strips(n)]
rise = P.ValueTracker(0)                            # how far each dot has climbed over its strip
ahead = [(a, a + rise.value*(b - a)) for a, b in strips(n)]
dots = [P.Dot(at(x, f(x)), radius=.1, color=INK, z_index=7) for _, x in ahead]
cuts = P.VGroup(*(P.Line(at(a, 0), at(a, f(a)), color=PAPER, stroke_width=seam(n)) for a, _ in strips(n)[1:]))
heights = [tex(f"f({a:g}) =", f"{f(a):g}", size=28, color=PAPER).move_to(at((a + b)/2, f(a) - .42)) for a, b in strips(n)]

wide = P.ValueTracker(END/n)                        # one strip, in x
gone = P.ValueTracker(0)                            # the ruler: 0 under the first strip, 1 under the column
r = P.interpolate(at(END/n, 0)[0], RIGHT, gone.value)
l = r - XU*wide.value  # noqa: E741
ruler = P.VGroup(P.Line((l, RULE, 0), (r, RULE, 0), color=INK, stroke_width=3),
                 *(P.Line((e, RULE - .09, 0), (e, RULE + .09, 0), color=INK, stroke_width=3) for e in (l, r)))
SHARE = {4: "1", 8: r"\tfrac{1}{2}", 16: r"\tfrac{1}{4}", 32: r"\tfrac{1}{8}", 64: r"\tfrac{1}{16}"}


def width_name(n, right):
    return tex(r"\Delta x =", SHARE[n], size=36).move_to((right - XU*END/n/2, RULE - .36, 0))


step = width_name(n, at(END/n, 0)[0])

count, total = P.ValueTracker(n), P.ValueTracker(left_sum(n))
title = P.Readout("Left Riemann sum, ", tex("n =", size=34), " ",
                  P.DecimalNumber(count.value, num_decimal_places=0, value_range=(4, 64), font_size=34), font_size=30, color=INK)
title.move_to((-4., 3.44, 0), aligned_edge=P.LEFT)
terms = tex("(", *" + ".join(f"{f(a):g}" for a, _ in strips(n)).split(" "), r")\cdot 1 =", f"{left_sum(n):g}", size=44)
terms.move_to((-4., 2.86, 0), aligned_edge=P.LEFT)

v = scene.narrate("four", "But rectangles are easy. Cut the base into four equal strips, and let the curve set each height, "
                  "at the strip's left edge. Add up the areas: this left Riemann sum is ten.", **VOICE)
scene.play(v,
           P.FadeOut(ask, scale=.6, run_time=.5).at(v.cue("rectangles")),
           P.LaggedStart(*(P.Create(c, run_time=.5) for c in cuts), lag_ratio=.3).at(v.cue("cut the base")),
           P.FadeIn(ruler, step, run_time=.5).at(v.cue("strips")),
           *(P.Create(p, run_time=.45).at(v.cue("the curve") + .3*k) for k, p in enumerate(probes)),
           *(P.FadeIn(d, scale=.3, run_time=.25).at(v.cue("the curve") + .3*k + .35) for k, d in enumerate(dots)),
           *(P.Sequential(P.Add(box).at(v.cue("left edge") + .18*k), w.animate(run_time=.7).set_value(1))
             for k, (box, w) in enumerate(zip(sweeping, widths))),
           *(P.FadeOut(p, run_time=.5).at(v.cue("left edge") + .18*k + .3) for k, p in enumerate(probes)),
           *(P.FadeIn(h, run_time=.4).at(v.cue("left edge") + .18*k + .4) for k, h in enumerate(heights)),
           *(P.TransformFromCopy(h[1], terms[2*k + 1], run_time=.8).at(v.cue("add up") + .28*k) for k, h in enumerate(heights)),
           *(P.FadeIn(terms[k], run_time=.4).at(v.cue("add up") + .28*(k//2) + .4) for k in (0, 2, 4, 6, 8)),
           rule.animate(run_time=1., rate_func=P.smooth).move_to((-4., 1.2, 0), aligned_edge=P.LEFT).at(v.cue("add up") - .5),
           P.FadeIn(title, run_time=.6).at(v.cue("this left")),
           P.FadeIn(terms[9], scale=1.6, run_time=.5).at(v.cue("is ten")))

# ---------------------------------------------------------------- what they miss, in one column
pieces = {(a, b): sliver(a, b, n) for a, b in strips(n)}
growing = [under(a, x, f(a), red(a, b), expression_points=True) for (a, b), (_, x) in zip(strips(n), ahead)]
low, high = at(0, f(0))[1], at(0, f(END))[1]
box = P.Polygon((RIGHT - XU*wide.value, low, 0), (RIGHT, low, 0), (RIGHT, high, 0), (RIGHT - XU*wide.value, high, 0),
                fill_color=BLUSH, fill_opacity=.55, stroke_width=0, z_index=-1)
edge = P.Polygon((RIGHT - XU*wide.value, low, 0), (RIGHT, low, 0), (RIGHT, high, 0), (RIGHT - XU*wide.value, high, 0),
                 stroke_color=INK, stroke_width=3, z_index=3)
levels = P.VGroup(P.DashedLine(at(0, f(0)), (RIGHT + .5, low, 0), color=INK, stroke_width=2, dash_length=.07),
                  P.DashedLine(at(END, f(END)), (RIGHT + .5, high, 0), color=INK, stroke_width=2, dash_length=.07)).set_z_index(3)
climb = P.VGroup(P.Line((RIGHT + .5, low, 0), (RIGHT + .5, high, 0), color=INK, stroke_width=3),
                 *(P.Line((RIGHT + .41, y, 0), (RIGHT + .59, y, 0), color=INK, stroke_width=3) for y in (low, high)))
climb_name = tex("f(4) - f(0)", size=36).next_to(climb, P.RIGHT, buff=.15)

v = scene.narrate("miss", "But ten is too small. The curve keeps climbing, so every rectangle misses a sliver. Slide the slivers "
                  "across, and they stack into a single column: one strip wide, and as tall as the whole climb.", **VOICE)
scene.play(v,
           P.Indicate(terms[9], scale_factor=1.2, color=RUST, run_time=1.1).at(v.cue("too small")),
           P.Sequential(P.Add(*growing).at(v.cue("keeps climbing")),
                        rise.animate(run_time=(1.2, 3), rate_func=P.smooth).set_value(1).until(v.cue("misses")),
                        P.FadeIn(*pieces.values(), run_time=.3), P.FadeOut(*growing, run_time=.05)),
           *(P.FadeOut(d, scale=.3, run_time=.4).at(v.cue("a sliver")) for d in dots),
           frame.animate(run_time=2, rate_func=P.smooth).set(width=15.4).move_to((2.75, -.1, 0)).at(v.cue("slide") - .2),
           *(step for k, ((a, b), s) in enumerate(pieces.items()) for step in fly(s, to_column(b), 1.5, v.cue("slide") + .3 + .4*k)),
           *(P.FadeOut(h, run_time=.5).at(v.cue("slide")) for h in heights),
           P.FadeIn(box, edge, run_time=.6).at(v.cue("single column")),
           gone.animate(run_time=1.1, rate_func=P.smooth).set_value(1).at(v.cue("one strip")),
           step.animate(run_time=1.1, rate_func=P.smooth).move_to(width_name(n, RIGHT)).at(v.cue("one strip")),
           P.Create(levels, lag_ratio=0, run_time=.9).at(v.cue("as tall")),
           P.Create(climb, lag_ratio=0, run_time=.6).at(v.cue("tall") + .5),
           P.FadeIn(climb_name, run_time=.5).at(v.cue("whole climb")))


# ---------------------------------------------------------------- halve the strips, and half of it goes home
names_of = {4: step, **{k: width_name(k, RIGHT) for k in (8, 16, 32, 64)}}
standing = sweeping


def halve(old, cut, show, leave, close, pace, lift=0.):
    """Twice the strips. Each piece in the column is cut into three: a rectangle, which goes back to stand on its
    strip, and two slivers, of which the lower moves into the rectangle's place."""
    global pieces, standing
    new, plays = 2*old, []
    home, rest, small = [], [], {}
    for a, b in strips(old):
        m, there = (a + b)/2, to_column(b)
        small[a, m], small[m, b] = (sliver(p, q, new).shift((there, 0, 0)) for p, q in ((a, m), (m, b)))
        rest.append(small[a, m])
        home.append((block(m, b, f(a), f(m), red(a, b), new).shift((there, 0, 0)).set_z_index(4), there, blue(m, b)))
    corners_ = [t for t, _, _ in home]
    knife = [P.Line(at((a + b)/2, f(a)), at((a + b)/2, 0), color=PAPER, stroke_width=seam(new)) for a, b in strips(old)]
    after, late, flight = bars(new), .5*pace/old, 1.1*pace
    landed = leave + 1.15*flight + late*(old - 1)
    plays += [P.FadeIn(*small.values(), *corners_, run_time=.2*pace).at(cut),
              P.FadeOut(*pieces.values(), run_time=.1*pace).at(cut + .22*pace),
              *(P.Create(k, run_time=.35*pace).at(cut) for k in knife),
              count.animate(run_time=.3*pace).set_value(new).at(cut)]
    for k, (t, there, color) in enumerate(home):
        plays += fly(t, -there, flight, leave + late*k, lift)
        plays.append(t.animate(run_time=.45*flight).set_fill(color).at(leave + late*k + .7*flight))
        if lift:
            plays.append(t.animate(run_time=.9, rate_func=P.there_and_back).scale(1.12).at(show))
    plays += [*(t.animate(run_time=.8*pace, rate_func=P.smooth).shift((XU*END/new, 0, 0)).at(close + late*k)
                for k, t in enumerate(rest)),
              wide.animate(run_time=.8*pace, rate_func=P.smooth).set_value(END/new).at(close + late*old),
              P.ReplacementTransform(names_of[old][0], names_of[new][0], run_time=.8*pace).at(close + late*old),
              P.FadeOut(names_of[old][1], run_time=.3*pace).at(close + late*old),
              P.FadeIn(names_of[new][1], run_time=.4*pace).at(close + late*old + .25*pace),
              total.animate(run_time=flight, rate_func=P.smooth).set_value(left_sum(new)).at(leave + .4*flight),
              P.FadeIn(after, run_time=.25*pace).at(landed),
              P.FadeOut(*standing, *knife, *corners_, run_time=.1*pace).at(landed + .27*pace)]
    pieces, standing = small, [after]
    return plays


def quick(old, start, pace):
    return halve(old, start, start, start + .35*pace, start + .75*pace, pace)


sigma = P.Readout(tex(r"\sum_{i=0}^{n-1}", r"f(x_i)\,\Delta x", "=", size=44), " ",
                  P.DecimalNumber(total.value, num_decimal_places=3, value_range=(10, 12), font_size=44), color=INK)
sigma.move_to((-4., 2.42, 0), aligned_edge=P.LEFT)

v = scene.narrate("halve", "Now cut every strip in half. Half of what we missed goes home, as new rectangles. "
                  "And the rest fits a column half as wide.", **VOICE)
scene.play(v, *halve(4, v.cue("in half"), v.cue("half of what"), v.cue("goes home"), v.cue("the rest"), 1.5, lift=.8),
           P.FadeOut(terms, run_time=.4).at(v.cue("every strip")), P.FadeIn(sigma, run_time=.5).at(v.cue("every strip") + .3))

v = scene.narrate("again", "Halve the strips again, and half of that goes home. And again. And again. "
                  "The column closes up, and the sum runs up to twelve.", **VOICE)
plays = [*quick(8, v.cue("again", 1), 1.), *quick(16, v.cue("again", 2), .55), *quick(32, v.cue("again", 3), .6)]
whole = under(0, END, 0, P.LinearGradient(SEA, DEEP, direction=P.RIGHT), stroke_width=0)
endless = tex(r"n \to \infty", size=34).move_to(title[1].get_left(), aligned_edge=P.LEFT)
nothing = tex(r"\Delta x \to 0", size=36).move_to((RIGHT, RULE - .36, 0))
closing = v.cue("closes up")
scene.play(v, *plays,
           P.FadeIn(whole, run_time=1.5).at(closing), P.FadeOut(ground, run_time=.2).at(closing + 1.5),
           total.animate(run_time=(1, 3), rate_func=P.ease_out_cubic).set_value(12).at(closing).until(v.cue("twelve")),
           wide.animate(run_time=1.3, rate_func=P.smooth).set_value(0).at(closing),
           *(P.FadeOut(s, run_time=.9).at(closing) for s in pieces.values()),
           P.FadeOut(title[1], title[2], run_time=.4).at(closing), P.FadeIn(endless, run_time=.4).at(closing + .3),
           P.FadeOut(names_of[64], run_time=.4).at(closing), P.FadeIn(nothing, run_time=.4).at(closing + .3))

# ---------------------------------------------------------------- the integral
law = tex(r"\lim_{n\to\infty}", r"\sum_{i=0}^{n-1}", r"f(x_i)\,\Delta x", r"\;=\;", r"\int_0^4", r"f(x)\,dx", size=44)
law.move_to((-4., 2.86, 0), aligned_edge=P.LEFT)
answer = tex("12", size=170, color=PAPER).move_to(ask)
last = P.Text("The definite integral", font_size=30, color=INK).move_to((-4., 3.86, 0), aligned_edge=P.LEFT)

v = scene.narrate("limit", "That limit is the exact area, and we write it as an integral.", **VOICE)
scene.play(v,
           P.FadeOut(box, edge, levels, climb, climb_name, ruler, nothing, run_time=.8).at(v.cue("that limit")),
           frame.animate(run_time=2.4, rate_func=P.smooth).set(width=14.4).move_to((0, .4, 0)).at(v.cue("that limit")),
           P.FadeOut(title[0], endless, run_time=.5).at(v.cue("that limit")),
           P.ReplacementTransform(sigma[0][0], law[1], run_time=1).at(v.cue("limit")),
           P.ReplacementTransform(sigma[0][1], law[2], run_time=1).at(v.cue("limit")),
           P.FadeOut(sigma[0][2], sigma[1], run_time=.4).at(v.cue("limit")),
           P.FadeIn(law[0], run_time=.6).at(v.cue("limit") + .5),
           P.FadeIn(answer, scale=.7, run_time=.7).at(v.cue("exact area")),
           P.FadeIn(law[3], run_time=.4).at(v.cue("we write")),
           P.Write(P.VGroup(law[4], law[5]), run_time=1.3).at(v.cue("write it")),
           P.FadeIn(last, run_time=.6).at(v.cue("an integral")))
scene.wait(1.6)
P.run(scene)
