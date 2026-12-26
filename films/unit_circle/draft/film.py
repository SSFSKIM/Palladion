"""The unit circle: how a number line wound on a circle makes sine and cosine functions of any number.

    ../run film.py --rehearse --scene wrap --sheet

What stands for what, in every scene: GOLD the number that goes in (an angle, then t, the number line, the
walked arc); CORAL height, sine; BLUE across, cosine; INK the radius, one long, and the point.
"""

import math

import palladion as P
from palladion import expr as X

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
BACK, INK, GREY, DIM = "#0e1218", "#eef1f5", "#8a95a3", "#3d4855"
GOLD, CORAL, BLUE = "#ffd166", "#ff7f6b", "#5cc8ee"
PI, TAU, DEG = math.pi, math.tau, math.pi / 180

CX, CY, R = -3.5, 0., 2.4                        # where the circle stands when it is the subject, and its radius
COLORS = {r"\sin": CORAL, r"\cos": BLUE, r"\theta": GOLD, "t": GOLD}


# ------------------------------------------------------------------------------ what the scenes share

def new():
    return P.Scene(fps=30, background=BACK)


def say(scene, name, words):
    return scene.narrate(name, words, **VOICE)


def tex(*parts, size=44, color=INK, **colors):
    """An equation of parts; sine is coral, cosine blue, the number that goes in gold."""
    eq = P.MathTex(*parts, font_size=size, color=color)
    for i, part in enumerate(parts):
        if part.strip() in COLORS:
            eq[i].set_color(COLORS[part.strip()])
    return eq


def number(value, low, high, places=2, size=44, color=INK, **kw):
    return P.DecimalNumber(value, num_decimal_places=places, value_range=(low, high), font_size=size, color=color,
                           edge_to_fix=P.RIGHT, **kw)


def words(text, size=32, color=GREY, **kw):
    return P.Text(text, font_size=size, color=color, **kw)


def panel(*rows, columns=("1fr",), height=None, y=0., gap=.25):
    """The part of the frame to the right of the circle, in rows of (name, height); a name may be several cells."""
    high = sum(h for _, h in rows) + gap * (len(rows) - 1)
    grid = P.Grid(width=6.0, height=high, columns=columns, rows=tuple(h for _, h in rows), row_gap=gap,
                  column_gap=.2, areas=[name for name, _ in rows])
    return grid.shift((3.65, y, 0))


class Rim:
    """A circle of radius one in its own unit, and everything on it as points that follow it when it moves."""

    def __init__(self, x=CX, y=CY, r=R):
        self.tx, self.ty, self.tr = P.ValueTracker(x), P.ValueTracker(y), P.ValueTracker(r)
        self.x, self.y, self.r = self.tx.value, self.ty.value, self.tr.value
        self.center = (self.x, self.y, 0.)

    def to(self, x=CX, y=CY, r=R, **kw):
        return [tracker.animate(**kw).set_value(v) for tracker, v in ((self.tx, x), (self.ty, y), (self.tr, r))]

    def xy(self, x, y):
        return (self.x + self.r * x, self.y + self.r * y, 0.)

    def at(self, t, out=0.):
        """The point of the number t, or a place `out` beyond it (in the frame's units)."""
        reach = self.r + out
        return (self.x + reach * X.cos(t), self.y + reach * X.sin(t), 0.)

    def thread(self, s, wound, out=0.):
        """Where s of the number line is when it is wound on as far as `wound`: on the rim up to there, and on the
        tangent from there on. No piece changes its length. Below zero both are negative."""
        m = X.where(X.lift(s) >= 0, X.minimum(s, wound), X.maximum(s, wound))
        c, n, free = X.cos(m), X.sin(m), s - m
        return (self.x + self.r * (c - free * n) + out * c, self.y + self.r * (n + free * c) + out * n, 0.)

    def circle(self, color=GREY, width=3, **kw):
        return P.Circle(radius=self.r, color=color, stroke_width=width, **kw).move_to(self.center)

    def arc(self, a, b, out=0., color=GOLD, width=7, **kw):
        return P.Arc(radius=self.r + out, start_angle=a, angle=b - a, num_components=17, arc_center=self.center,
                     color=color, stroke_width=width, **kw)

    def axes(self, reach=1.08, color=DIM):
        return P.VGroup(P.Line(self.xy(-reach, 0), self.xy(reach, 0), color=color, stroke_width=2),
                        P.Line(self.xy(0, -reach), self.xy(0, reach), color=color, stroke_width=2))

    def tick(self, s, wound=None, color=GOLD, half=.09):
        a, b = ((self.at(s, -half), self.at(s, half)) if wound is None else
                (self.thread(s, wound, -half), self.thread(s, wound, half)))
        return P.Line(a, b, color=color, stroke_width=3)

    def mark(self, s, label, wound=None, out=.42, size=32, color=GOLD):
        label = P.MathTex(label, font_size=size, color=color) if isinstance(label, str) else label
        return label.move_to(self.at(s, out) if wound is None else self.thread(s, wound, out))

    def radius(self, t, width=5):
        return P.Line(self.center, self.at(t), color=INK, stroke_width=width)

    def across(self, t, width=7):
        return P.Line(self.center, self.xy(X.cos(t), 0), color=BLUE, stroke_width=width)

    def up(self, t, width=7):
        return P.Line(self.xy(X.cos(t), 0), self.at(t), color=CORAL, stroke_width=width)

    def point(self, t, radius=.11, color=INK):
        return P.Dot(self.at(t), radius=radius, color=color, z_index=3)

    def fill(self, t):
        return P.Polygon(self.center, self.xy(X.cos(t), 0), self.at(t), stroke_width=0, color=INK,
                         fill_opacity=.13, z_index=-1)


QUARTERS = {PI / 2: r"\tfrac{\pi}{2}", PI: r"\pi", 3 * PI / 2: r"\tfrac{3\pi}{2}", TAU: r"2\pi"}


def readings(rows, height=.85, y=.0, size=48, places=2):
    """Live numbers in a column: `rows` is a dict of the name's parts to (value, low, high, colour, unit)."""
    names = [f"n{i}" for i in range(len(rows))]
    grid = panel(*((f"{n}a {n}b .", height) for n in names), columns=(2.1, 2.2, "1fr"), y=y, gap=.1)
    out = []
    for n, (parts, (value, low, high, color, extra)) in zip(names, rows.items()):
        name = grid.area(n + "a").place(tex(*parts, "=", size=size), align=P.RIGHT)
        value = grid.area(n + "b").place(number(value, low, high, size=size, color=color,
                                                **({"places": places} | extra)), align=P.LEFT)
        out.append((name, value))
    return out


# ------------------------------------------------------------------------------ 1. what does it answer?

def calculator():
    scene = new()
    x0, y0, base, far = -5.4, -1.9, 3.5, 12.
    a = P.ValueTracker(30)
    th = a.value * DEG
    c, s = X.cos(th), X.sin(th)
    long = base / X.maximum(c, base / far)                      # the slanted side, up to the wall or out of the frame
    high = X.where(c > base / far, long * s, far)
    corner, foot = (x0, y0, 0.), (x0 + base, y0, 0.)
    ground = P.Line(corner, foot, color=GREY, stroke_width=5)
    slant = P.Line(corner, (x0 + long * c, y0 + long * s, 0.), color=INK, stroke_width=5)
    wall = P.Line(foot, (x0 + base, y0 + high, 0.), color=CORAL, stroke_width=6)
    square = P.VMobject(color=GREY, stroke_width=2).set_points_as_corners(
        [(x0 + base - .25, y0, 0), (x0 + base - .25, y0 + .25, 0), (x0 + base, y0 + .25, 0)])
    bend = P.Arc(radius=.75, start_angle=0, angle=th, arc_center=corner, color=GOLD, stroke_width=4)
    angle = P.DecimalNumber(a.value, num_decimal_places=0, value_range=(30, 120), unit=r"^\circ", font_size=36,
                            color=GOLD).move_to((x0 + 1.3 * X.cos(th / 2), y0 + 1.3 * X.sin(th / 2), 0.))
    top = base * math.tan(30 * DEG)
    one = P.MathTex("1", font_size=40, color=CORAL).move_to((x0 + base + .35, y0 + top / 2, 0))
    two = P.MathTex("2", font_size=40, color=INK).move_to((x0 + base / 2 - .2, y0 + top / 2 + .4, 0))

    case = P.RoundedRectangle(corner_radius=.25, width=5.9, height=4.1, color=DIM, stroke_width=2, fill_color="#161c26",
                              fill_opacity=1).move_to((3.55, .3, 0))
    page = P.Grid(width=5.1, height=3.5, rows=("1fr", "1fr", "1fr"), columns=("1fr",),
                  areas=["r0", "r1", "r2"]).shift((3.55, .3, 0))
    asked = {}
    for i, (inside, answer) in enumerate((("30^\\circ", f"{math.sin(30 * DEG):.1f}"),
                                          ("120^\\circ", f"{math.sin(120 * DEG):.3f}"), ("100", f"{math.sin(100):.3f}"))):
        eq = P.MathTex(r"\sin", "(", inside, ")", "=", answer, font_size=52, color=INK)
        eq[0].set_color(CORAL), eq[2].set_color(GOLD), eq[5].set_color(CORAL)
        asked[i] = page.area(f"r{i}").place(eq, align=P.LEFT)

    def ask(i, at, answer_at):
        return P.Sequential(P.FadeIn(asked[i][:5], run_time=.6).at(at), P.FadeIn(asked[i][5], run_time=.5).at(answer_at))

    v = say(scene, "calc/thirty", "Ask a calculator for the sine of thirty degrees, and it says one half. Fair enough. "
            "Here is a right triangle with a corner of thirty degrees, and the side across from that corner is half as "
            "long as the longest side.")
    scene.play(v, P.FadeIn(case, run_time=.6), ask(0, v.cue("sine"), v.cue("one half")),
               P.FadeIn(ground, slant, wall, square, run_time=.9).at(v.cue("right triangle")),
               P.FadeIn(bend, angle, run_time=.6).at(v.cue("corner")),
               P.FadeIn(one, run_time=.5).at(v.cue("side")), P.FadeIn(two, run_time=.5).at(v.cue("longest")))
    scene.wait(.4)

    v = say(scene, "calc/more", "Now ask for the sine of a hundred and twenty degrees. Open the corner that far, and the "
            "two sides lean apart. They never meet. No right triangle has a corner like that. And still, the calculator "
            "answers: zero point eight six six.")
    scene.play(v, ask(1, v.cue("sine"), v.cue("zero point")),
               P.FadeOut(one, two, run_time=.5).at(v.cue("degrees")),
               P.Sequential(P.Hold(), a.animate(run_time=(2.5, 6)).set_value(120).at(v.cue("Open")).until(v.cue("They never"))))
    scene.wait(.4)

    v = say(scene, "calc/hundred", "Stranger still, leave out the degrees. Ask for the sine of the plain number one hundred, "
            "and you get minus zero point five zero six. A side can't have a negative length. And a hundred of what?")
    what = P.VGroup(P.MathTex("100", font_size=110, color=GOLD), words("of what?", 44)).arrange(P.DOWN, buff=.4)
    what.move_to((-3.6, .3, 0))
    scene.play(v, P.FadeOut(ground, slant, wall, square, bend, angle, run_time=.8), ask(2, v.cue("sine"), v.cue("minus")),
               P.Indicate(asked[2][5], color=CORAL).at(v.cue("negative")),
               P.FadeIn(what[0], run_time=.6).at(v.cue("a hundred")), P.FadeIn(what[1], run_time=.5).at(v.cue("of what")))
    scene.wait(.4)

    rim, w = Rim(0, -.35, 1.9), P.ValueTracker(0)
    line = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 9, w.value), color=GOLD, stroke_width=5)
    wound = rim.arc(0, w.value, width=5)
    ticks = P.VGroup(*(rim.tick(k, w.value) for k in range(0, 13)))
    circle = rim.circle()
    title = P.Text("The unit circle", font_size=60, color=INK).move_to((0, -3.2, 0))
    v = say(scene, "calc/circle", "So what is the calculator talking about? Not about a triangle. It is talking about a circle, "
            "and about a number line that has been wrapped around it. This is how sine and cosine outgrew the triangle.")
    scene.play(v, P.FadeOut(case, what, *asked.values(), run_time=.8).at(v.cue("Not about")),
               P.Create(circle, run_time=1.2).at(v.cue("a circle")),
               P.Sequential(P.FadeIn(line, wound, ticks, run_time=.7).at(v.cue("a number line")),
                            w.animate(run_time=(4, 9)).set_value(TAU).until(v.cue("outgrew"))),
               P.FadeIn(title, run_time=1).at(v.cue("sine")))
    scene.wait(1)
    return scene


# ------------------------------------------------------------------------------ 2. the ratio becomes a length

def triangle():
    scene = new()
    rim, size, a = Rim(CX, -1.5), P.ValueTracker(1.2), P.ValueTracker(40)
    th, h = a.value * DEG, size.value
    c, s = X.cos(th), X.sin(th)
    foot, top = rim.xy(h * c, 0), rim.xy(h * c, h * s)
    base = P.Line(rim.center, foot, color=BLUE, stroke_width=7)
    height = P.Line(foot, top, color=CORAL, stroke_width=7)
    hyp = P.Line(rim.center, top, color=INK, stroke_width=5)
    bend = P.Arc(radius=.6, start_angle=0, angle=th, arc_center=rim.center, color=GOLD, stroke_width=4)
    theta = P.MathTex(r"\theta", font_size=38, color=GOLD).move_to(
        (rim.x + .92 * X.cos(th / 2), rim.y + .92 * X.sin(th / 2), 0.))
    unit = 1.2 * R
    x0, y0, cc, ss = CX, -1.5, math.cos(40 * DEG), math.sin(40 * DEG)
    names = (words("opposite", 32, CORAL).move_to((x0 + unit * cc + .85, y0 + unit * ss / 2, 0)),
             words("adjacent", 32, BLUE).move_to((x0 + unit * cc / 2, y0 - .35, 0)),
             words("hypotenuse", 32, INK).move_to(above := (x0 + unit * cc / 2 - .27, y0 + unit * ss / 2 + .32, 0))
             .rotate(40 * DEG, about_point=above))

    page = panel(("sin", 1.3), ("sinlive", 1.2), ("cos", 1.3), ("coslive", 1.2), gap=.1)
    defs, lives, plain = [], [], []
    for name, func, side, new_side, value, color in (("sin", r"\sin", "opposite", "height", s, CORAL),
                                                     ("cos", r"\cos", "adjacent", "base", c, BLUE)):
        eq = tex(func, r"\theta", "=", rf"\frac{{\text{{{side}}}}}{{\text{{hypotenuse}}}}", size=44)
        eq.select_tex(rf"\text{{{side}}}").set_color(color)
        defs.append(page.area(name).place(eq, align=P.LEFT))
        eq = tex(func, r"\theta", "=", rf"\text{{{new_side}}}", size=44)
        eq[3].set_color(color)
        plain.append(page.area(name).place(eq, align=P.LEFT))
        spot = page.area(name + "live")
        left, mid = spot.x0 + .95, (spot.y0 + spot.y1) / 2
        lives.append(dict(
            eq=P.MathTex("=", font_size=44, color=INK).move_to((left, mid, 0)),
            over=number(h * value, 0, 2, size=40, color=color).move_to((left + 1.1, mid + .32, 0)),
            bar=P.Line((left + .5, mid, 0), (left + 1.7, mid, 0), color=INK, stroke_width=2.5),
            under=number(h, 0, 2, size=40).move_to((left + 1.1, mid - .32, 0)),
            eq2=P.MathTex("=", font_size=44, color=INK).move_to((left + 2.2, mid, 0)),
            value=number(value, 0, 1, size=48, color=color).move_to((left + 3.1, mid, 0))))

    v = say(scene, "tri/ratios", "Let's start from what we know: a right triangle with an angle theta. The sine of theta is the "
            "opposite side, divided by the hypotenuse. The cosine is the adjacent side, divided by the hypotenuse.")
    scene.play(v, P.FadeIn(base, height, hyp, run_time=.8).at(v.cue("right triangle")),
               P.FadeIn(bend, theta, run_time=.5).at(v.cue("angle")),
               P.FadeIn(defs[0], run_time=.7).at(v.cue("sine")), P.FadeIn(names[0], run_time=.5).at(v.cue("opposite")),
               P.FadeIn(names[2], run_time=.5).at(v.cue("hypotenuse")),
               P.FadeIn(defs[1], run_time=.7).at(v.cue("cosine")), P.FadeIn(names[1], run_time=.5).at(v.cue("adjacent")))
    scene.wait(.4)

    v = say(scene, "tri/size", "Make the triangle bigger, and all its sides grow together. The lengths change, but the ratios "
            "don't. They depend on the angle, and on nothing else.")
    everything = [m for live in lives for m in live.values()]
    scene.play(v, P.FadeOut(*names, run_time=.4), P.FadeIn(*everything, run_time=.6),
               P.Sequential(P.Hold(), size.animate(run_time=(2, 5)).set_value(1.85).at(v.cue("bigger")).until(v.cue("The lengths")),
                            size.animate(run_time=(2, 5)).set_value(.7).until(v.cue("They depend"))),
               P.Indicate(lives[0]["value"], color=CORAL).at(v.cue("ratios")),
               P.Indicate(lives[1]["value"], color=BLUE).at(v.cue("ratios")))
    scene.wait(.4)

    one = P.MathTex("1", font_size=44, color=INK).move_to((rim.x + rim.r * h * c / 2 - .25, rim.y + rim.r * h * s / 2 + .3, 0.))
    v = say(scene, "tri/one", "So the size is ours to choose, and one choice is better than all the others. Let the hypotenuse be "
            "one. Dividing by one changes nothing, so the fractions disappear. The height of this triangle is the sine. "
            "Its base is the cosine.")
    gone = [live[k] for live in lives for k in ("over", "bar", "under", "eq2")]
    scene.play(v, *(m.at(v.cue("Let")) for m in rim.to(run_time=1.6)), size.animate(run_time=1.6).set_value(1).at(v.cue("Let")),
               P.FadeIn(one, run_time=.5).at(v.cue("one", 2)),
               P.FadeOut(*gone, run_time=.7).at(v.cue("disappear")),
               *(live["value"].animate(run_time=.7).shift(2.2 * P.LEFT).at(v.cue("disappear")) for live in lives),
               P.ReplacementTransform(defs[0], plain[0], run_time=.8).at(v.cue("disappear")),
               P.ReplacementTransform(defs[1], plain[1], run_time=.8).at(v.cue("disappear")),
               P.Indicate(height, scale_factor=1.08, color=CORAL).at(v.cue("height")),
               P.Indicate(base, scale_factor=1.08, color=BLUE).at(v.cue("base")))
    scene.wait(.4)

    tip = P.Dot(top, radius=.11, color=INK, z_index=3)
    trail = P.TracedPath(tip, stroke_color=GREY, stroke_width=3)
    v = say(scene, "tri/quarter", "Now change the angle, and keep an eye on the top corner. It always stays at distance one from "
            "the centre, so the path it draws is part of a circle. And when the angle reaches ninety degrees, the base has "
            "shrunk to nothing. There is no triangle left. This is where the triangle's story ends. But look at that point. "
            "Nothing is holding it back.")
    scene.play(v, P.FadeIn(tip, run_time=.4), P.Add(trail),
               P.Sequential(P.Hold(), a.animate(run_time=(2, 5)).set_value(4).at(v.cue("change")).until(v.cue("It always")),
                            a.animate(run_time=(4, 12)).set_value(90).until(v.cue("ninety"))),
               P.FadeOut(theta, bend, one, run_time=.5).at(v.cue("shrunk")),
               P.FadeOut(*plain, *(live[k] for live in lives for k in ("eq", "value")), run_time=.8).at(v.cue("There is no")),
               P.Indicate(tip, scale_factor=1.8, color=INK).at(v.cue("that point")))
    scene.wait(.6)
    return scene


# ------------------------------------------------------------------------------ 3. ask the point

def point():
    scene = new()
    rim, a = Rim(), P.ValueTracker(90)
    th = a.value * DEG
    seen = rim.arc(4 * DEG, X.minimum(th, TAU + 4 * DEG), color=GREY, width=3)
    dot, radius, axes = rim.point(th), rim.radius(th), rim.axes(1.25)
    across, up, fill = rim.across(th), rim.up(th), rim.fill(th)
    stem = rim.up(PI / 2)                                       # what the triangle left standing at ninety degrees
    title = P.Text("The unit circle", font_size=48, color=INK).move_to((3.65, 2.6, 0))
    note = words("radius 1", 36, INK).move_to((3.65, 1.9, 0))
    scene.add(seen, radius, dot)

    v = say(scene, "point/round", "So let it go. The point runs all the way round, and what it draws is the unit circle: "
            "radius one, with its centre where the axes cross.")
    scene.play(v, P.Sequential(P.Hold(), a.animate(run_time=(3, 7)).set_value(360 + 40).at(v.cue("let")).until(v.cue("radius"))),
               P.FadeIn(title, run_time=.7).at(v.cue("unit circle")), P.FadeIn(note, run_time=.5).at(v.cue("radius")),
               P.FadeIn(axes, run_time=.7).at(v.cue("centre")))
    scene.wait(.4)

    deg = X.mod(a.value, 360)
    (n0, v0), (n1, v1), (n2, v2) = rows = readings({
        (r"\theta",): (deg, 0, 360, GOLD, dict(unit=r"^\circ", places=0)),
        (r"\cos", r"\theta"): (X.cos(th), -1, 1, BLUE, {}), (r"\sin", r"\theta"): (X.sin(th), -1, 1, CORAL, {})},
        y=.2, places=3)
    how = (words("across", 34, BLUE).next_to(v1, P.RIGHT, buff=.45), words("up", 34, CORAL).next_to(v2, P.RIGHT, buff=.45))
    how[1].align_to(how[0], P.LEFT)
    v = say(scene, "point/ask", "And now comes the change of mind that everything hangs on. We stop asking about a triangle, and "
            "ask about the point. How far across is it? Call that the cosine. How high up is it? Call that the sine.")
    scene.play(v, P.FadeOut(title, note, run_time=.6).at(v.cue("We stop")),
               P.Indicate(dot, scale_factor=1.7, color=INK).at(v.cue("the point")),
               P.FadeIn(across, how[0], run_time=.6).at(v.cue("across")), P.FadeIn(n1, v1, run_time=.6).at(v.cue("cosine")),
               P.FadeIn(up, how[1], run_time=.6).at(v.cue("high")), P.FadeIn(n2, v2, run_time=.6).at(v.cue("sine")))
    scene.wait(.4)

    bend = P.Arc(radius=.55, start_angle=0, angle=deg * DEG, num_components=17, arc_center=rim.center, color=GOLD, stroke_width=4)
    v = say(scene, "point/old", "In the first quarter, nothing is new. Across and up are the base and the height of the old "
            "triangle, so every value you ever learnt is still right.")
    scene.play(v, P.FadeIn(bend, n0, v0, run_time=.6), P.FadeIn(fill, run_time=.6).at(v.cue("base")),
               P.Sequential(a.animate(run_time=2.2).set_value(360 + 18), a.animate(run_time=2.6).set_value(360 + 72),
                            a.animate(run_time=2).set_value(360 + 60)))
    scene.wait(.4)

    v = say(scene, "point/obtuse", "But now we can go past ninety degrees. At a hundred and twenty, the point is half a unit to "
            "the left of the centre, so the cosine is minus one half. And its height is zero point eight six six. There is the "
            "calculator's answer.")
    scene.play(v, P.Sequential(P.Hold(), a.animate(run_time=(1.5, 4)).set_value(360 + 120).at(v.cue("past")).until(v.cue("the point"))),
               P.Indicate(v1, color=BLUE).at(v.cue("minus")), P.Indicate(v2, color=CORAL).at(v.cue("zero point")))
    scene.wait(.4)

    v = say(scene, "point/minus", "Go on to two hundred and ten degrees, and the point is below the axis: the sine is minus one "
            "half. That is all a minus sign means here. Left instead of right, or down instead of up.")
    scene.play(v, P.Sequential(P.Hold(), a.animate(run_time=(1.5, 4)).set_value(360 + 210).at(v.cue("Go")).until(v.cue("below"))),
               P.Indicate(v2, color=CORAL).at(v.cue("minus one")),
               P.Indicate(across, scale_factor=1.1, color=BLUE).at(v.cue("Left")),
               P.Indicate(up, scale_factor=1.15, color=CORAL).at(v.cue("down")))
    scene.wait(.8)
    return scene


# ------------------------------------------------------------------------------ 4. the line goes on

def wrap():
    scene = new()
    rim, w = Rim(), P.ValueTracker(0)
    circle, axes = rim.circle(), rim.axes(1.08)
    scene.add(axes, circle)
    degrees = P.VGroup(*(rim.tick(10 * k * DEG, color=GREY, half=.07) for k in range(36)))
    count = P.MathTex(r"360^\circ", font_size=72, color=GREY).move_to((3.65, .6, 0))
    whose = words("a human choice", 34).move_to((3.65, -.2, 0))
    v = say(scene, "wrap/degrees", "One thing is still borrowed. Three hundred and sixty degrees in a turn is a human choice, "
            "thousands of years old. The circle knows nothing about it. We want sine to accept plain numbers. So every number "
            "needs a place of its own on the circle.")
    scene.play(v, P.FadeIn(degrees, lag_ratio=.05, run_time=1.5).at(v.cue("Three hundred")),
               P.FadeIn(count, run_time=.6).at(v.cue("Three hundred")), P.FadeIn(whose, run_time=.5).at(v.cue("human")),
               P.FadeOut(degrees, count, whose, run_time=.8).at(v.cue("knows nothing")))
    scene.wait(.3)

    # The radius, copied, turns a quarter about (1/2, 1/2) and so stands on the line from 0 to 1.
    q = P.ValueTracker(0)
    c, s = X.cos(q.value * PI / 2), X.sin(q.value * PI / 2)
    radius = P.Line(rim.center, rim.xy(1, 0), color=INK, stroke_width=5)
    unit = P.Line(rim.xy(.5 - .5 * c + .5 * s, .5 - .5 * s - .5 * c), rim.xy(.5 + .5 * c + .5 * s, .5 + .5 * s - .5 * c),
                  color=INK, stroke_width=9)
    one = P.MathTex("1", font_size=38, color=INK).move_to(rim.xy(.5, -.16))
    free = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 12, w.value), color=GOLD, stroke_width=5)
    wound = rim.arc(0, w.value, width=5)
    ticks = {k: rim.tick(k, w.value) for k in range(0, 13)}
    marks = {k: rim.mark(k, str(k), w.value) for k in range(0, 13)}
    first = [rim.arc(0, X.minimum(w.value, 1), width=11),
             P.Line(rim.thread(X.minimum(w.value, 1), w.value), rim.thread(1, w.value), color=GOLD, stroke_width=11)]
    v = say(scene, "wrap/line", "And numbers already have a home: the number line. Take one whose unit is exactly as long as the "
            "radius, and stand it against the circle, with zero at the rightmost point.")
    scene.play(v, *rim.to(-1.4, -1.2, 1.6, run_time=1.6),
               P.Sequential(P.FadeIn(radius, one, run_time=.6).at(v.cue("unit")), P.Add(unit),
                            q.animate(run_time=(1.2, 3)).set_value(1).until(v.cue("stand"))),
               P.Create(free, run_time=1.6).at(v.cue("the number line")),
               P.FadeIn(*ticks.values(), *(marks[k] for k in marks if k), run_time=.8).at(v.cue("unit")),
               P.FadeIn(marks[0], run_time=.5).at(v.cue("zero")))
    scene.play(P.FadeIn(*first, run_time=.4), P.FadeOut(unit, run_time=.4))

    v = say(scene, "wrap/wind", "Now wrap it around. Don't stretch it, only bend it. It settles on the rim like thread on a "
            "spool, and every piece of it keeps its length.")
    scene.play(v, P.Add(wound), P.FadeOut(radius, one, marks[0], run_time=.5),
               w.animate(run_time=10, rate_func=P.ease_in_out_sine).set_value(TAU).at(v.cue("wrap")))
    scene.wait(.4)

    page = panel(("top", .9), ("mid", .9), ("low", .9), gap=.25, y=.2)
    sector = [P.Line(rim.center, rim.at(0), color=INK, stroke_width=4), P.Line(rim.center, rim.at(1), color=INK, stroke_width=4)]
    ones = [P.MathTex("1", font_size=36, color=INK).move_to(rim.xy(.5, -.09)),
            P.MathTex("1", font_size=36, color=INK).move_to(rim.xy(.5 * math.cos(1) - .08, .5 * math.sin(1) + .06)),
            P.MathTex("1", font_size=36, color=GOLD).move_to(rim.at(.5, -.28))]
    radian = page.area("mid").place(P.MathTex(r"1 \text{ radian}", r"\approx", rf"{1 / DEG:.1f}^\circ", font_size=48, color=GOLD),
                                    align=P.LEFT)
    beyond = P.VGroup(free, *(ticks[k] for k in range(7, 13)), *(marks[k] for k in range(7, 13)))
    v = say(scene, "wrap/radian", "The stretch from zero to one was as long as the radius, and it still is. It's just curved now. "
            "So the number one sits here: one radius along the rim, at about fifty seven degrees. That is all a radian is.")
    scene.play(v, *rim.to(run_time=1.6), beyond.animate(run_time=1.2).set_opacity(.3),
               P.FadeIn(*sector, ones[0], ones[1], run_time=.7).at(v.cue("the radius")),
               P.FadeIn(ones[2], run_time=.5).at(v.cue("curved")),
               P.Indicate(marks[1], scale_factor=1.6, color=GOLD).at(v.cue("number one")),
               P.FadeIn(radian, run_time=.7).at(v.cue("about")))
    scene.wait(.4)

    d = P.ValueTracker(0)
    walked = rim.arc(0, d.value, width=11)
    walker = rim.point(d.value)
    rows = {PI: ("top", r"\pi", "half a turn"), PI / 2: ("mid", r"\tfrac{\pi}{2}", "a quarter turn"),
            TAU: ("low", r"2\pi", "a full turn")}
    table = P.Grid(width=6, height=3.4, columns=(1.0, 2.0, "1fr"), rows=("1fr",) * 3, column_gap=.2,
                   areas=["a0 b0 c0", "a1 b1 c1", "a2 b2 c2"]).shift((3.65, .1, 0))
    facts, spots = {}, {}
    for i, (value, (_, name, note)) in enumerate(sorted(rows.items())):
        facts[value] = [table.area(f"a{i}").place(P.MathTex(name, font_size=48, color=GOLD), align=P.RIGHT),
                        table.area(f"b{i}").place(P.MathTex(rf"\approx {value:.2f}", font_size=48, color=GOLD), align=P.LEFT),
                        table.area(f"c{i}").place(words(note, 32), align=P.LEFT)]
        spots[value] = rim.mark(value, name, size=40)
    v = say(scene, "wrap/pi", "Two. Three. And just after three, exactly half way round, is pi. It has to be, because pi is the "
            "length of half a circle whose radius is one. A quarter turn is half of pi, about one point five seven. And a full "
            "turn is two pi, about six point two eight. These aren't strange names for angles. They are distances you could walk.")
    scene.play(v, P.FadeOut(*sector, *ones, radian, *first, run_time=.6), P.FadeIn(walked, walker, run_time=.4),
               P.Sequential(P.Hold(), d.animate(run_time=(.5, 2)).set_value(2).at(v.cue("Two")).until(v.cue("Three")),
                            d.animate(run_time=(.5, 2)).set_value(3).until(v.cue("just")),
                            d.animate(run_time=(.5, 3)).set_value(PI).until(v.cue("is pi")),
                            P.FadeIn(*facts[PI], spots[PI], run_time=.6),
                            d.animate(run_time=1.4).set_value(PI / 2).at(v.cue("A quarter")),
                            P.FadeIn(*facts[PI / 2], spots[PI / 2], run_time=.6),
                            d.animate(run_time=2).set_value(TAU).at(v.cue("a full")),
                            P.FadeIn(*facts[TAU], spots[TAU], run_time=.6),
                            d.animate(run_time=1.2).set_value(0).at(v.cue("They are")),
                            d.animate(run_time=(1.5, 4), rate_func=P.linear).set_value(1.2)))
    scene.wait(.8)
    return scene


def wound_circle(rim, labels=QUARTERS):
    """The circle once the line is on it: its rim is the number line, with a tick at every whole number."""
    ring = rim.circle(color=GOLD, width=3).set_opacity(.55)
    ticks = P.VGroup(*(rim.tick(k) for k in range(7)))
    return [rim.axes(1.08), ring, ticks, P.VGroup(*(rim.mark(s, name, size=38) for s, name in labels.items()))]


# ------------------------------------------------------------------------------ 5. a number goes in

def address():
    scene = new()
    rim, d = Rim(), P.ValueTracker(0)
    t = d.value
    walked, dot, radius, across, up = rim.arc(0, t, width=9), rim.point(t), rim.radius(t), rim.across(t), rim.up(t)
    fill = rim.fill(t)
    (n0, v0), (n1, v1), (n2, v2) = readings({
        ("t",): (t, 0, 7, GOLD, {}), (r"\cos", "t"): (X.cos(t), -1, 1, BLUE, {}), (r"\sin", "t"): (X.sin(t), -1, 1, CORAL, {})},
        y=.9)
    how = (words("across", 34, BLUE).next_to(v1, P.RIGHT, buff=.45), words("up", 34, CORAL).next_to(v2, P.RIGHT, buff=.45),
           words("walked", 34, GOLD).next_to(v0, P.RIGHT, buff=.45))
    for m in how[1:]:
        m.align_to(how[0], P.LEFT)
    scene.add(*wound_circle(rim), walked, dot)

    v = say(scene, "addr/walk", "So now every number t has an address. Start at zero, walk the distance t along the rim, and stop. "
            "Cosine of t is how far across you are. Sine of t is how far up. No angle, and no triangle. One number goes in, and "
            "one number comes out.")
    scene.play(v, P.FadeIn(n0, v0, how[2], run_time=.6).at(v.cue("number t")),
               P.Sequential(P.Hold(), d.animate(run_time=(2, 5)).set_value(.8).at(v.cue("walk")).until(v.cue("stop"))),
               P.FadeIn(radius, across, n1, v1, how[0], run_time=.7).at(v.cue("Cosine")),
               P.FadeIn(up, n2, v2, how[1], run_time=.7).at(v.cue("Sine")),
               P.Indicate(v0, color=GOLD).at(v.cue("goes in")), P.Indicate(v2, color=CORAL).at(v.cue("comes out")))
    scene.wait(.4)

    two = rim.mark(2, "2", size=38)
    v = say(scene, "addr/two", "Take t equals two. That is a little further than the quarter turn, so we are high up, and slightly "
            "to the left. The cosine of two is minus zero point four two, and the sine of two is zero point nine one.")
    scene.play(v, P.FadeIn(two, run_time=.5).at(v.cue("two")),
               P.Sequential(P.Hold(), d.animate(run_time=(1.5, 4)).set_value(2).at(v.cue("two")).until(v.cue("so we"))),
               P.Indicate(v1, color=BLUE).at(v.cue("minus")), P.Indicate(v2, color=CORAL).at(v.cue("zero point nine")))
    scene.wait(.4)

    v = say(scene, "addr/see", "Take t equals pi. We're half way round: the cosine is minus one, the sine is zero. Three halves of "
            "pi is the bottom of the circle: cosine zero, sine minus one. You don't have to memorise these values. You can see them.")
    scene.play(v, P.FadeOut(two, run_time=.4),
               P.Sequential(P.Hold(), d.animate(run_time=(1, 3)).set_value(PI).at(v.cue("t")).until(v.cue("half")),
                            d.animate(run_time=(1, 3)).set_value(3 * PI / 2).at(v.cue("Three")).until(v.cue("the bottom"))))
    scene.wait(.4)

    law = tex(r"\cos", "^2", "t", "+", r"\sin", "^2", "t", "=", "1", size=56).move_to((3.65, -1.7, 0))
    v = say(scene, "addr/law", "And wherever the point stops, across, up and the radius make a right triangle, and its hypotenuse "
            "is one. So Pythagoras gives us: cosine squared plus sine squared equals one. Not just for the corners of a "
            "triangle. For every t.")
    scene.play(v, P.FadeIn(fill, run_time=.6).at(v.cue("across")),
               P.Sequential(P.Hold(), d.animate(run_time=(5, 20), rate_func=P.linear).set_value(TAU - .7).at(v.cue("across")).until(v.cue("cosine squared")),
                            d.animate(run_time=(5, 20)).set_value(.6).until(v.cue("every t"))),
               P.FadeIn(law, run_time=.9).at(v.cue("cosine squared")))
    scene.wait(.8)
    return scene


# ------------------------------------------------------------------------------ 6. the line does not end

def again():
    scene = new()
    rim, w = Rim(), P.ValueTracker(TAU)
    free = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 12, w.value), color=GOLD, stroke_width=5)
    laid = rim.arc(0, w.value - TAU, width=6)
    ticks = {k: rim.tick(k, w.value) for k in range(7, 19)}
    marks = {k: rim.mark(k, str(k), w.value, size=34) for k in range(7, 19)}
    old = {k: rim.mark(k, str(k), size=32) for k in range(1, 7)}
    scene.add(*wound_circle(rim, {}), *old.values())
    v = say(scene, "again/seven", "But a number line doesn't stop at two pi. What about seven? Well, the rest of the line is still "
            "there. So we keep wrapping. It goes round a second time, right on top of the first.")
    scene.play(v, P.FadeIn(free, *ticks.values(), *marks.values(), run_time=.8).at(v.cue("doesn't")),
               P.Indicate(marks[7], scale_factor=1.5, color=GOLD).at(v.cue("seven")),
               P.FadeOut(*old.values(), run_time=.8).at(v.cue("wrapping")),
               P.Sequential(P.Hold(), P.Add(laid), w.animate(run_time=8, rate_func=P.ease_in_out_sine).set_value(2 * TAU).at(v.cue("So we"))))
    rest = 7 - TAU
    short = rim.arc(0, rest, width=12)
    left = P.MathTex(f"{rest:.2f}", font_size=34, color=GOLD).move_to(rim.at(rest / 2, -.55))
    seven = P.Dot(rim.at(7), radius=.11, color=INK, z_index=3)
    sum_ = P.MathTex("7", "=", r"2\pi", "+", f"{rest:.2f}", r"\ldots", font_size=54, color=GOLD).move_to((3.65, .3, 0))
    v = say(scene, "again/rest", "Seven lands here, a little way past the start, because seven is one full turn, and about zero "
            "point seven two more.")
    scene.play(v, P.FadeOut(*(marks[k] for k in marks if k > 7), free, *(ticks[k] for k in ticks if k > 12), run_time=.6),
               P.FadeIn(seven, run_time=.4).at(v.cue("here")), P.FadeIn(sum_[:3], run_time=.6).at(v.cue("one full")),
               P.FadeIn(sum_[3:], short, left, run_time=.6).at(v.cue("about")))
    scene.wait(.4)

    d = P.ValueTracker(1)
    dot, tail = rim.point(d.value), rim.arc(d.value - X.minimum(d.value - 1, 1.6), d.value, width=9)
    across, up, radius = rim.across(1), rim.up(1), rim.radius(1)
    same = [r"1", r"1 + 2\pi", r"1 + 4\pi"]
    table = P.Grid(width=6, height=4.1, columns=(2.4, "1fr", "1fr"), rows=("1fr",) * 5, column_gap=.2,
                   areas=["t0 c0 s0", "t1 c1 s1", "t2 c2 s2", "t3 c3 s3", "t4 c4 s4"]).shift((3.65, .75, 0))
    head = [table.area("t0").place(tex("t"), align=P.ORIGIN), table.area("c0").place(tex(r"\cos", "t"), align=P.ORIGIN),
            table.area("s0").place(tex(r"\sin", "t"), align=P.ORIGIN)]
    rule = P.Line((.75, 2.0, 0), (6.55, 2.0, 0), color=DIM, stroke_width=2)
    lines = [[table.area(f"t{i}").place(P.MathTex(name, font_size=44, color=GOLD), align=P.ORIGIN),
              table.area(f"c{i}").place(P.MathTex(f"{math.cos(1 + (i - 1) * TAU):.2f}", font_size=44, color=BLUE), align=P.ORIGIN),
              table.area(f"s{i}").place(P.MathTex(f"{math.sin(1 + (i - 1) * TAU):.2f}", font_size=44, color=CORAL), align=P.ORIGIN)]
             for i, name in enumerate(same, 1)]
    dots = table.area("t4").place(P.MathTex(r"\vdots", font_size=44, color=GOLD), align=P.ORIGIN)
    law = tex(r"\sin", "(", "t", "+", r"2\pi", ")", "=", r"\sin", "t", size=54).move_to((3.65, -2.2, 0))
    home = rim.mark(1, "1", size=38)
    v = say(scene, "again/one", "Now watch a single place: the one where the number one landed. One full turn later, the line comes "
            "past again, at one plus two pi. Another turn, and it is one plus four pi. Different numbers, but the same point. So "
            "they have the same cosine, and the same sine. Add two pi to any number, and the sine doesn't notice.")
    scene.play(v, P.FadeOut(sum_, short, left, seven, marks[7], laid, *(ticks[k] for k in range(7, 13)), run_time=.6),
               P.FadeIn(dot, home, tail, run_time=.5).at(v.cue("the one")), P.FadeIn(*head, rule, lines[0][0], run_time=.6).at(v.cue("the number")),
               P.Sequential(P.Hold(), d.animate(run_time=(2, 5)).set_value(1 + TAU).at(v.cue("One full")).until(v.cue("at one")),
                            P.FadeIn(lines[1][0], run_time=.5),
                            d.animate(run_time=(1.5, 4)).set_value(1 + 2 * TAU).at(v.cue("Another")).until(v.cue("one plus four")),
                            P.FadeIn(lines[2][0], dots, run_time=.5)),
               P.FadeIn(radius, across, *(line[1] for line in lines), run_time=.7).at(v.cue("cosine")),
               P.FadeIn(up, *(line[2] for line in lines), run_time=.7).at(v.cue("the same sine")),
               P.FadeIn(law, run_time=.8).at(v.cue("Add")))
    scene.wait(.8)
    return scene


def below():
    scene = new()
    rim, w = Rim(), P.ValueTracker(0)
    free = P.Line(rim.thread(-w.value, -w.value), rim.thread(-w.value - 12, -w.value), color=GOLD, stroke_width=5)
    laid = rim.arc(0, -w.value, width=6)
    ticks = {k: rim.tick(-k, -w.value) for k in range(1, 13)}
    marks = {k: rim.mark(-k, str(-k), -w.value, size=34) for k in range(1, 13)}
    zero = P.MathTex("0", font_size=34, color=GOLD).move_to(rim.at(0, .35))
    scene.add(*wound_circle(rim, {}), zero)
    v = say(scene, "below/wind", "And the half of the line below zero? It wraps as well, only the other way round, clockwise. Minus "
            "one, minus two, minus three: they all find a place.")
    scene.play(v, P.FadeIn(free, *ticks.values(), *marks.values(), run_time=.8).at(v.cue("the line")),
               P.Sequential(P.Hold(), P.Add(laid), w.animate(run_time=8.5, rate_func=P.ease_in_out_sine).set_value(TAU).at(v.cue("wraps"))))

    d = P.ValueTracker(1)
    t = d.value
    plus = [rim.radius(t), rim.up(t), rim.point(t)]
    minus = [rim.radius(-t), rim.up(-t), rim.point(-t)]
    across = rim.across(t)
    arcs = [rim.arc(0, t, width=9), rim.arc(0, -t, width=9)]
    one = P.MathTex("1", font_size=40, color=GOLD).move_to(rim.at(t, .42))
    names = [P.MathTex("t", font_size=42, color=GOLD).move_to(rim.at(t, .42)),
             P.MathTex("-t", font_size=42, color=GOLD).move_to(rim.at(-t, .45))]
    page = panel(("cos", 1.), ("sin", 1.), gap=.4, y=.3)
    same = page.area("cos").place(tex(r"\cos", "(", "-", "t", ")", "=", r"\cos", "t", size=54), align=P.LEFT)
    flip = page.area("sin").place(tex(r"\sin", "(", "-", "t", ")", "=", "-", r"\sin", "t", size=54), align=P.LEFT)
    for eq in (same, flip):
        eq[2].set_color(GOLD)
    v = say(scene, "below/mirror", "Minus one lands straight below one: just as far across, and exactly as far down as one is up. "
            "And that holds for every pair. So the cosine of minus t is the cosine of t, and the sine only changes its sign.")
    scene.play(v, P.FadeOut(free, laid, *(marks[k] for k in marks if k > 1), *(ticks[k] for k in ticks), run_time=.6),
               P.FadeIn(*minus, arcs[1], run_time=.6).at(v.cue("lands")),
               P.FadeIn(*plus, arcs[0], one, run_time=.6).at(v.cue("below one")),
               P.FadeIn(across, run_time=.5).at(v.cue("across")),
               P.Indicate(minus[1], scale_factor=1.12, color=CORAL).at(v.cue("down")),
               P.ReplacementTransform(one, names[0], run_time=.6).at(v.cue("every pair")),
               P.ReplacementTransform(marks[1], names[1], run_time=.6).at(v.cue("every pair")),
               P.Sequential(d.animate(run_time=2.4).set_value(2.3).at(v.cue("every pair") + .7), d.animate(run_time=3.2).set_value(.5),
                            d.animate(run_time=2).set_value(1.1)),
               P.FadeIn(same, run_time=.7).at(v.cue("the cosine")), P.FadeIn(flip, run_time=.7).at(v.cue("the sine")))
    scene.wait(.4)

    z = P.ValueTracker(TAU)
    ups = P.Line(rim.thread(z.value, z.value), rim.thread(z.value + 12, z.value), color=GOLD, stroke_width=5)
    downs = P.Line(rim.thread(-z.value, -z.value), rim.thread(-z.value - 12, -z.value), color=GOLD, stroke_width=5)
    knots = P.VGroup(*(rim.tick(sign * k, sign * z.value) for sign in (1, -1) for k in range(7, 24)))
    glow = rim.circle(color=GOLD, width=9)
    v = say(scene, "below/all", "That is the whole number line, all of it, on one circle. No number is left without a point. And so, "
            "no number is left without a sine.")
    scene.play(v, P.FadeOut(*plus, *minus, *arcs, *names, across, same, flip, zero, run_time=.7),
               P.Sequential(P.FadeIn(ups, downs, knots, run_time=.6),
                            z.animate(run_time=7, rate_func=P.ease_in_out_sine).set_value(TAU + 2 * TAU)),
               P.FadeIn(glow, run_time=3).at(v.cue("on one circle")))
    scene.play(P.FadeOut(ups, downs, knots, run_time=.8))
    scene.wait(.4)
    return scene


# ------------------------------------------------------------------------------ 7. the walk laid out flat

def graph():
    scene = new()
    rim, d, turn = Rim(-5.3, .6, 1.3), P.ValueTracker(0), P.ValueTracker(0)
    t, phi, unit, x0, y0 = d.value, turn.value, 1.3, -3.4, .6
    last = 7.85

    def flat(s, height=0.):
        return (x0 + unit * s, y0 + unit * height, 0.)

    def turned(x, y):                                          # a place of the circle, once it has turned by phi
        return rim.xy(x * X.cos(phi) - y * X.sin(phi), x * X.sin(phi) + y * X.cos(phi))

    axes = P.VGroup(P.Line(turned(-1.08, 0), turned(1.08, 0), color=DIM, stroke_width=2),
                    P.Line(turned(0, -1.08), turned(0, 1.08), color=DIM, stroke_width=2))
    ring = rim.circle(color=GOLD, width=3).set_opacity(.55)
    knots = P.VGroup(*(rim.tick(k + phi, half=.06) for k in range(7)))
    walked = P.Arc(radius=1.3, start_angle=phi, angle=X.minimum(t, TAU), num_components=17, arc_center=rim.center, color=GOLD,
                   stroke_width=8)
    here = rim.at(t + phi)
    dot, radius = P.Dot(here, radius=.1, color=INK, z_index=3), P.Line(rim.center, here, color=INK, stroke_width=4)
    foot = turned(X.cos(t), 0)
    up = P.Line(foot, here, color=CORAL, stroke_width=6)
    across = P.Line(rim.center, foot, color=BLUE, stroke_width=6)

    floor = P.Line(flat(-.08), flat(last + .1), color=DIM, stroke_width=2)
    lines = P.VGroup(*(P.Line(flat(0, h), flat(last + .1, h), color=DIM, stroke_width=1.5) for h in (1, -1)),
                     *(P.Line(flat(s, -1.08), flat(s, 1.08), color=DIM, stroke_width=1.5) for s in (0, *QUARTERS)))
    whole = P.VGroup(*(P.Line(flat(k, -.06), flat(k, .06), color=GOLD, stroke_width=3) for k in range(8)))
    labels = P.VGroup(*(P.MathTex(name, font_size=36, color=GOLD).move_to((flat(s)[0], y0 - 1.3 * 1.08 - .42, 0))
                        for s, name in ({0: "0"} | QUARTERS).items()))
    paid = P.Line(flat(0), flat(t), color=GOLD, stroke_width=8)

    def wave(f, color, end, start=0., **kw):
        return P.ParametricFunction(lambda s: flat(s, f(s)), t_range=(start, end), color=color, stroke_width=6, **kw)

    drawn = wave(X.sin, CORAL, t)
    level = P.DashedLine(here, flat(t, X.sin(t)), color=CORAL, stroke_width=2, dash_length=.1)
    pen = P.Dot(flat(t, X.sin(t)), radius=.09, color=CORAL, z_index=3)
    scene.add(axes, ring, knots, dot, radius)

    v = say(scene, "graph/flat", "A function of every number deserves a graph. So lay a second number line out flat, with the same "
            "unit. As the point walks along the rim, mark the distance it has walked along this line. And above that mark, put "
            "the point's height.")
    scene.play(v, P.FadeIn(floor, whole, lines, labels, run_time=.9).at(v.cue("number line")),
               P.Add(walked), P.Add(paid),
               P.Sequential(P.Hold(), d.animate(run_time=(2, 6), rate_func=P.linear).set_value(1).at(v.cue("walks")).until(v.cue("And above"))),
               P.FadeIn(up, level, pen, run_time=.6).at(v.cue("above")), P.Add(drawn).at(v.cue("above") + .3))
    scene.wait(.3)

    v = say(scene, "graph/sine", "Now let it walk. Up to one, at the quarter turn. Back down to zero, at pi. On down to minus one. "
            "And home again, at two pi. Then it goes round once more, and the curve starts to repeat, because the point does.")
    steady = dict(rate_func=P.linear)
    scene.play(v, P.Sequential(
        P.Hold(), d.animate(run_time=(1.2, 5), **steady).set_value(PI / 2).at(v.cue("walk")).until(v.cue("turn")),
        d.animate(run_time=(1.2, 5), **steady).set_value(PI).until(v.cue("pi")),
        d.animate(run_time=(1.2, 5), **steady).set_value(3 * PI / 2).until(v.cue("minus one") + .4),
        d.animate(run_time=(1.2, 5), **steady).set_value(TAU).until(v.cue("two pi")),
        d.animate(run_time=(1.5, 8), **steady).set_value(last).until(v.cue("because"))))
    scene.wait(.4)

    keep = wave(X.sin, CORAL, last)
    sine = tex(r"\sin", "t", size=48).move_to(flat(PI / 2 + 1.05, 1.0))
    v = say(scene, "graph/height", "This famous wave is nothing but the height of a walking point, spread out along the distance it "
            "has walked. The golden arc and the golden line are the same length, at every moment.")
    scene.play(v, P.Sequential(P.Add(keep), P.FadeOut(drawn, run_time=.1), d.animate(run_time=(2, 5)).set_value(.5).until(v.cue("spread")),
                               d.animate(run_time=(3, 9)).set_value(5.2).until(v.cue("at every"))),
               P.FadeIn(sine, run_time=.6).at(v.cue("wave")))
    scene.wait(.4)

    v = say(scene, "graph/turn", "And the cosine? That is the distance across, and a graph needs a height. So turn the whole circle a "
            "quarter turn to the left. What pointed across, now points up.")
    pic = P.FadeOut(up, level, pen, run_time=.5)
    scene.play(v, pic, P.Sequential(P.FadeIn(across, run_time=.6).at(v.cue("across")),
                                    P.Hold(), turn.animate(run_time=(2, 4)).set_value(PI / 2).at(v.cue("turn")).until(v.cue("What"))),
               d.animate(run_time=1.2).set_value(.6),
               keep.animate(run_time=.6).set_opacity(.3), sine.animate(run_time=.6).set_opacity(.4),
               P.Indicate(across, scale_factor=1.1, color=BLUE).at(v.cue("up")))
    scene.wait(.3)

    blue = wave(X.cos, BLUE, t)
    level2 = P.DashedLine(here, flat(t, X.cos(t)), color=BLUE, stroke_width=2, dash_length=.1)
    pen2 = P.Dot(flat(t, X.cos(t)), radius=.09, color=BLUE, z_index=3)
    slide = P.ValueTracker(0)
    slid = P.ParametricFunction(lambda s: flat(s + slide.value, X.cos(s)), t_range=(0, last - slide.value), color=BLUE, stroke_width=6)
    law = tex(r"\cos", r"\left(", "t", "-", r"\tfrac{\pi}{2}", r"\right)", "=", r"\sin", "t", size=56).move_to((1.6, -2.75, 0))
    v = say(scene, "graph/cosine", "Walk again, and the blue length draws its own wave. It is the same wave. It just starts at the top. "
            "Slide it along by a quarter turn, by half of pi, and it lies exactly on the sine.")
    scene.play(v, P.Sequential(d.animate(run_time=.5).set_value(0), P.FadeIn(level2, pen2, run_time=.2), P.Add(blue),
                               d.animate(run_time=(3, 9), rate_func=P.linear).set_value(last).until(v.cue("just")),
                               P.Add(slid), P.FadeOut(blue, level2, pen2, run_time=.3),
                               slide.animate(run_time=(1.8, 5)).set_value(PI / 2).at(v.cue("Slide")).until(v.cue("lies"))),
               keep.animate(run_time=.6).set_opacity(.8).at(v.cue("Slide")),
               P.FadeIn(law, run_time=.8).at(v.cue("lies")))
    scene.wait(1.2)
    return scene


# ------------------------------------------------------------------------------ 8. why the length must be kept

def ruler():
    scene = new()
    log, x0, y0, long = P.ValueTracker(0), -1.3, -2.1, 4.1     # the walk stays `long` on the screen, whatever t is
    t = X.exp(log.value)
    r = long / t
    centre = (x0 - r, y0, 0.)
    reach = X.minimum(PI, 7.5 / r)
    circle = P.Arc(radius=r, start_angle=-reach, angle=2 * reach, num_components=17, arc_center=centre, color=GREY, stroke_width=3)
    axis = P.Line((-7.3, y0, 0), (x0 + .5, y0, 0), color=DIM, stroke_width=2)
    walked = P.Arc(radius=r, start_angle=0, angle=t, arc_center=centre, color=GOLD, stroke_width=8)
    top = (centre[0] + r * X.cos(t), y0 + r * X.sin(t), 0.)
    height = P.Line((top[0], y0, 0.), top, color=CORAL, stroke_width=7)
    dot, start = P.Dot(top, radius=.11, color=INK, z_index=3), P.Dot((x0, y0, 0), radius=.07, color=GOLD, z_index=3)
    zero = P.MathTex("0", font_size=38, color=GOLD).move_to((x0 + .3, y0 - .3, 0))
    (n0, v0), (n1, v1) = readings({("t",): (t, 0, 1, GOLD, {}), (r"\sin", "t"): (X.sin(t), 0, 1, CORAL, {})},
                                  y=1., places=4, size=52)
    scene.add(axis, circle, start, zero)
    v = say(scene, "ruler/ask", "Was it really so important not to stretch the line? Look at a very short walk. At its start the rim "
            "runs straight up. So there, walking and climbing are almost the same thing.")
    scene.play(v, P.FadeIn(walked, dot, run_time=.7).at(v.cue("short walk")), P.FadeIn(height, run_time=.7).at(v.cue("climbing")),
               P.FadeIn(n0, v0, run_time=.6).at(v.cue("short walk")), P.FadeIn(n1, v1, run_time=.6).at(v.cue("climbing")))
    scene.wait(.3)

    v = say(scene, "ruler/closer", "After a walk of one, the height is zero point eight four. Now make the walk shorter, and move in "
            "closer, so that it looks just as long. At one half, the height is zero point four eight. And at one tenth, it is zero "
            "point zero nine nine eight. The arc and its height have almost become one line.")
    scene.play(v, P.Indicate(v1, color=CORAL).at(v.cue("zero point eight")),
               P.Sequential(P.Hold(), log.animate(run_time=(2, 5)).set_value(math.log(.5)).at(v.cue("shorter")).until(v.cue("At one half")),
                            P.Hold(), log.animate(run_time=(2, 5)).set_value(math.log(.1)).at(v.cue("four eight") + .5).until(v.cue("it is"))))
    scene.wait(.4)

    near = tex(r"\sin", "t", r"\approx", "t", size=56).move_to((3.65, -.55, 0))
    small = words("when t is small", 32).move_to((3.65, -1.15, 0))
    deg = P.VGroup(P.MathTex(rf"{.1 / DEG:.2f}^\circ", font_size=48, color=GREY), words("the same walk in degrees", 30)).arrange(P.DOWN, buff=.2)
    deg.move_to((3.65, -2.6, 0))
    v = say(scene, "ruler/degrees", "Close to zero, the sine of t is nearly t itself. And that is only true because t is a real length. "
            "Measure the same walk in degrees, and you would call it five point seven three. The number line keeps its length, so "
            "what goes in and what comes out are measured with the same ruler.")
    scene.play(v, P.FadeIn(near, small, run_time=.8).at(v.cue("the sine")), P.FadeIn(deg, run_time=.7).at(v.cue("five point")),
               P.Indicate(v0, color=GOLD).at(v.cue("goes in")), P.Indicate(v1, color=CORAL).at(v.cue("comes out")))
    scene.wait(.8)
    return scene


# ------------------------------------------------------------------------------ 9. where one hundred lands

def hundred():
    scene = new()
    rim, d = Rim(), P.ValueTracker(0)
    t, turns = d.value, math.floor(100 / TAU)
    lap = X.mod(t + 1e-5, TAU)
    walked, dot, radius, across, up = rim.arc(0, lap, width=9), rim.point(t), rim.radius(t), rim.across(t), rim.up(t)
    page = panel(("ask", 1.2), ("walk", .9), ("turns", .9), ("left", .9), gap=.2, y=.1)
    ask = P.MathTex(r"\sin", "(", "100", ")", "=", r"\,?", font_size=60, color=INK)
    done = P.MathTex(r"\sin", "(", "100", ")", "=", f"{math.sin(100):.3f}", font_size=60, color=INK)
    for eq in (ask, done):
        eq[0].set_color(CORAL), eq[2].set_color(GOLD)
        page.area("ask").place(eq, align=P.LEFT)
    done[5].set_color(CORAL)
    size = 46
    walk = page.area("walk").place(P.Readout("walked ", number(t, 0, 100, size=size, color=GOLD), color=GREY), align=P.LEFT)
    laps = page.area("turns").place(P.Readout("full turns ", number(X.floor(t / TAU + 1e-6), 0, 15, 0, size=size, color=GOLD),
                                              color=GREY), align=P.LEFT)
    rest = page.area("left").place(P.MathTex(rf"100 - 15 \cdot 2\pi", r"\approx", rf"{100 - turns * TAU:.2f}", font_size=size, color=GOLD),
                                   align=P.LEFT)
    scene.add(*wound_circle(rim), dot)
    v = say(scene, "hund/ask", "So let's answer the calculator's strangest question: the sine of one hundred. One hundred of what? Of the "
            "only unit the circle knows. One hundred times its radius, walked along the rim.")
    scene.play(v, P.FadeIn(ask, run_time=.7).at(v.cue("the sine")), P.Add(walked),
               P.FadeIn(radius, run_time=.6).at(v.cue("radius")), P.FadeIn(walk, laps, run_time=.7).at(v.cue("walked")))
    scene.wait(.3)

    v = say(scene, "hund/run", "Off we go. Every turn uses up another six point two eight, and every turn brings us back to where we "
            "started. Round, and round, and round.")
    scene.play(v, d.animate(run_time=11, rate_func=P.ease_in_out_sine).set_value(turns * TAU).at(v.cue("Off")))
    v = say(scene, "hund/rest", "Fifteen full turns take us to ninety four point two five. What is left is five point seven five: not "
            "quite one turn more. So this is where we stop. On the right, and below the axis.")
    scene.play(v, P.Indicate(laps, scale_factor=1.1, color=GOLD).at(v.cue("Fifteen")),
               P.FadeIn(rest, run_time=.7).at(v.cue("What is left")),
               P.Sequential(P.Hold(), d.animate(run_time=(2.5, 7)).set_value(100).at(v.cue("five point")).until(v.cue("stop"))))
    scene.wait(.4)

    v = say(scene, "hund/answer", "And the height of this point is minus zero point five zero six. The calculator never had a triangle in "
            "mind. It knew where one hundred lands.")
    scene.play(v, P.FadeIn(up, across, run_time=.7).at(v.cue("height")),
               P.FadeOut(ask[5], run_time=.3).at(v.cue("minus") - .3), P.FadeIn(done[5], run_time=.7).at(v.cue("minus")),
               P.Indicate(dot, scale_factor=1.8, color=INK).at(v.cue("lands")))
    scene.wait(1)
    return scene


# ------------------------------------------------------------------------------ 10. what became of the ratio

def close():
    scene = new()
    places = P.Grid(width=13.4, height=5.4, columns=("1fr",) * 3, rows=("1fr", .8), column_gap=.3,
                    areas=["p0 p1 p2", "w0 w1 w2"])
    spots = [((places.area(f"p{i}").x0 + places.area(f"p{i}").x1) / 2, .55) for i in range(3)]
    captions = [places.area(f"w{i}").place(words(text, 34, INK), align=P.ORIGIN)
                for i, text in enumerate(("two ratios", "a point", "every number"))]
    rims = [Rim(x, y, 1.45) for x, y in spots]
    a = 40 * DEG
    ratio = [rims[0].across(a), rims[0].up(a), rims[0].radius(a), rims[0].fill(a)]
    ratio = P.VGroup(*ratio).shift((-.5, -.5, 0))
    d, e = P.ValueTracker(a), P.ValueTracker(0)
    asks = [rims[1].axes(), rims[1].circle(), rims[1].across(d.value), rims[1].up(d.value), rims[1].radius(d.value), rims[1].point(d.value)]
    counts = [rims[2].axes(), rims[2].circle(color=GOLD, width=3).set_opacity(.55),
              *(rims[2].tick(k) for k in range(7)), rims[2].arc(0, X.mod(e.value, TAU), width=8), rims[2].point(e.value)]
    v = say(scene, "close/look", "Look back at how far this went. The triangle gave us two ratios, for angles between zero and ninety "
            "degrees. The circle kept those values, and asked a simpler question: where is the point? And the number line, wrapped "
            "around without stretching, gave every number a point.")
    scene.play(v, P.FadeIn(ratio, captions[0], run_time=.8).at(v.cue("The triangle")),
               P.FadeIn(*asks, captions[1], run_time=.8).at(v.cue("The circle")),
               P.Sequential(P.Hold(), d.animate(run_time=(5, 25), rate_func=P.linear).set_value(a + TAU).at(v.cue("kept")).until(v.cue("every number"))),
               P.FadeIn(*counts, captions[2], run_time=.8).at(v.cue("the number line")),
               P.Sequential(P.Hold(), e.animate(run_time=(4, 20), rate_func=P.linear).set_value(8.2).at(v.cue("number line")).until(v.cue("a point", 1))))
    scene.wait(.5)

    rim, k = Rim(4.9, .5, 1.6), P.ValueTracker(TAU)
    t, pen, left = k.value, 2.9, -7.3
    here = rim.at(t)
    ring = [rim.axes(), rim.circle(color=GOLD, width=3).set_opacity(.55), P.VGroup(*(rim.tick(j) for j in range(7)))]
    walk = [rim.radius(t), rim.across(t), rim.up(t), rim.point(t)]
    floor = P.Line((left, .5, 0), (pen, .5, 0), color=DIM, stroke_width=2)
    wave = P.ParametricFunction(lambda x: (x, .5 + 1.6 * X.sin(t + (x - pen) / 1.6), 0.), t_range=(left, pen), color=CORAL, stroke_width=6)
    level = P.DashedLine(here, (pen, here[1], 0.), color=CORAL, stroke_width=2, dash_length=.1)
    tip = P.Dot((pen, here[1], 0.), radius=.09, color=CORAL, z_index=3)
    final = tex("t", r"\;\longrightarrow\;", "(", r"\cos", "t", r",\;", r"\sin", "t", ")", size=60).move_to((0, -2.7, 0))
    scene.play(P.FadeOut(ratio, *asks, *counts, *captions, run_time=.7))
    v = say(scene, "close/waves", "And because the line goes round and round, the values return, again and again. That is why sine and "
            "cosine turn up wherever something repeats: in a swinging pendulum, in the tides, in the sound of a string.")
    w = say(scene, "close/last", "They began as ratios in a triangle. A number line, wrapped around a circle, made them functions of any "
            "number.")
    run = k.animate(run_time=26, rate_func=P.linear).set_value(TAU + 26 * 1.15)
    scene.play(P.FadeIn(*ring, *walk, floor, wave, level, tip, run_time=.8), run,
               P.Sequential(v, P.Wait(.6), w),
               P.FadeIn(final, run_time=1).at(w.cue("A number line")))
    return scene


film = P.Film(calculator, triangle, point, wrap, address, again, below, graph, ruler, hundred, close)

if __name__ == "__main__":
    P.run(film)
