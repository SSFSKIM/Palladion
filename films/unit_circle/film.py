"""The unit circle: how a number line wound on a circle makes sine and cosine functions of any number.

    ../run film.py --rehearse --scene wrap --sheet

What stands for what, in every scene: GOLD the number that goes in (an angle, then t, the number line, the
walked arc); CORAL height, sine; BLUE across, cosine; INK the radius, one long, and the point.

The golden arc is always the distance walked from zero (`Rim.walked`): the lap the point is on is thick, and a
finished lap stays on the rim as a thinner full ring.
"""

import math

import palladion as P
from palladion import expr as X

VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")
BACK, INK, GREY, DIM = "#0e1218", "#eef1f5", "#8a95a3", "#3d4855"
GOLD, CORAL, BLUE = "#ffd166", "#ff7f6b", "#5cc8ee"
PI, TAU, DEG = math.pi, math.tau, math.pi / 180

CX, CY, R = -3.5, .1, 2.4                        # where the circle stands when it is the subject, and its radius
COLORS = {r"\sin": CORAL, r"\cos": BLUE, r"\theta": GOLD, "t": GOLD}


# ------------------------------------------------------------------------------ what the scenes share

def new():
    return P.Scene(fps=60, background=BACK)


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


def words(text, size=44, color=GREY, **kw):
    """Words in the face of the equations, so that the film has one."""
    return P.MathTex(rf"\text{{{text}}}", font_size=size, color=color, **kw)


def rod(a, b, color, width, **kw):
    """A line with round ends, drawn as a filled outline: a stroke's own ends are square, and leave a step where two
    lines meet at an angle. `width` is in the units of a stroke."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    size = X.sqrt(dx * dx + dy * dy + 1e-10)
    ux, uy, h = dx / size * width / 200, dy / size * width / 200, .5523

    def around(p, along, across):                              # p, moved in half widths
        return (p[0] + along * ux - across * uy, p[1] + along * uy + across * ux, 0.)

    def straight(p, q):
        return [p, P.interpolate(P.np.array(p), P.np.array(q), 1 / 3), P.interpolate(P.np.array(p), P.np.array(q), 2 / 3), q]

    out = P.VMobject(expression_points=True, color=color, fill_opacity=1, stroke_width=0, **kw)
    out.add_cubic_bezier_curves(
        straight(around(a, 0, 1), around(b, 0, 1))
        + [around(b, 0, 1), around(b, h, 1), around(b, 1, h), around(b, 1, 0)]
        + [around(b, 1, 0), around(b, 1, -h), around(b, h, -1), around(b, 0, -1)]
        + straight(around(b, 0, -1), around(a, 0, -1))
        + [around(a, 0, -1), around(a, -h, -1), around(a, -1, -h), around(a, -1, 0)]
        + [around(a, -1, 0), around(a, -1, h), around(a, -h, 1), around(a, 0, 1)])
    return out


def display(width, height, at):
    """The calculator's window, wherever it is seen."""
    return P.RoundedRectangle(corner_radius=.15, width=width, height=height, color=DIM, stroke_width=2,
                              fill_color="#090c11", fill_opacity=1).move_to((*at, 0))


def panel(*rows, columns=("1fr",), height=None, y=0., gap=.25):
    """The part of the frame to the right of the circle, in rows of (name, height); a name may be several cells."""
    high = sum(h for _, h in rows) + gap * (len(rows) - 1)
    grid = P.Grid(width=6.0, height=high, columns=columns, rows=tuple(h for _, h in rows), row_gap=gap,
                  column_gap=.2, areas=[name for name, _ in rows])
    return grid.shift((3.65, y, 0))


def curtain(scene, up=False):
    """Fades the whole picture out before a cut to another one, or in after it."""
    sheet = P.Rectangle(width=14.6, height=8.4, stroke_width=0, color=BACK, fill_opacity=1, z_index=9)
    if up:
        scene.add(sheet)
        return P.FadeOut(sheet, run_time=.6)
    scene.play(P.FadeIn(sheet, run_time=.6))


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

    def mark(self, s, label, wound=None, out=.46, size=40, color=GOLD):
        label = P.MathTex(label, font_size=size, color=color) if isinstance(label, str) else label
        return label.move_to(self.at(s, out) if wound is None else self.thread(s, wound, out))

    def walked(self, t, width=11, phi=0):
        """The distance t from zero, on the rim: the finished laps as one thin ring, the lap it is on thick."""
        laps = X.maximum(X.floor((t - 1e-4) / TAU), 0)
        return [self.arc(phi, phi + TAU * X.minimum(laps, 1), width=.55 * width),
                self.arc(phi, phi + t - TAU * laps, width=width)]

    # The coloured lengths lie over the white radius and are wider, so that where they coincide it is covered whole.
    def radius(self, t, width=5):
        return rod(self.center, self.at(t), INK, width)

    def across(self, t, width=7):
        return rod(self.center, self.xy(X.cos(t), 0), BLUE, width, z_index=1)

    def up(self, t, width=7):
        return rod(self.xy(X.cos(t), 0), self.at(t), CORAL, width, z_index=1)

    def point(self, t, radius=.11, color=INK):
        return P.Dot(self.at(t), radius=radius, color=color, z_index=3)

    def fill(self, t):
        return P.Polygon(self.center, self.xy(X.cos(t), 0), self.at(t), stroke_width=0, color=INK,
                         fill_opacity=.13, z_index=-1)


QUARTERS = {PI / 2: r"\frac{\pi}{2}", PI: r"\pi", 3 * PI / 2: r"\frac{3\pi}{2}", TAU: r"2\pi"}


def pi_name(tex_):
    """The name of a quarter turn, a fraction about as tall on the page as the others are."""
    return P.MathTex(tex_, font_size=34 if "frac" in tex_ else 42, color=GOLD)


def quarter(rim, s):
    """The name of a quarter turn at its place on the rim; a full turn is where zero is."""
    if s == TAU:
        return rim.mark(s, pi_name(r"0,\;2\pi"), out=.78)
    return rim.mark(s, pi_name(QUARTERS[s]), out=.58 if "frac" in QUARTERS[s] else .48)


def wound_circle(rim, labels=QUARTERS):
    """The circle once the line is on it: its rim is the number line, with a tick at every whole number."""
    ring = rim.circle(color=GOLD, width=3).set_opacity(.55)
    ticks = P.VGroup(*(rim.tick(k) for k in range(7)))
    return [rim.axes(1.08), ring, ticks, P.VGroup(*(quarter(rim, s) for s in labels))]


BIG = (-5.9, -2.0, 4.4)                                    # the circle while a triangle is all there is of it
START = 20                                                 # the smallest angle the triangle is taken to, in degrees


def readings(rows, height=.9, y=.0, size=52, places=2):
    """Live numbers in a column: `rows` is a dict of the name's parts to (value, low, high, colour, unit)."""
    names = [f"n{i}" for i in range(len(rows))]
    grid = panel(*((f"{n}a {n}b .", height) for n in names), columns=(2.1, 2.25, "1fr"), y=y, gap=.1)
    out = []
    for n, (parts, (value, low, high, color, extra)) in zip(names, rows.items()):
        name = grid.area(n + "a").place(tex(*parts, "=", size=size), align=P.RIGHT)
        value = grid.area(n + "b").place(number(value, low, high, size=size, color=color,
                                                **({"places": places} | extra)), align=P.LEFT).shift(.1 * P.RIGHT)   # clear of a minus sign
        out.append((name, value))
    return out


def beside(value, text, color):
    """A word on the line of a number; `next_to` centres the ink, so words without tall letters, or with a tail, go down."""
    drop = {"across": .07, "up": .12}.get(text, -.01)
    return words(text, 50, color).next_to(value, P.RIGHT, buff=.45).shift(drop * P.DOWN)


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
    ground = rod(corner, foot, GREY, 5)
    slant = rod(corner, (x0 + long * c, y0 + long * s, 0.), INK, 5)
    wall = rod(foot, (x0 + base, y0 + high, 0.), CORAL, 6)
    square = P.VMobject(color=GREY, stroke_width=2).set_points_as_corners(
        [(x0 + base - .25, y0, 0), (x0 + base - .25, y0 + .25, 0), (x0 + base, y0 + .25, 0)])
    bend = P.Arc(radius=.75, start_angle=0, angle=th, arc_center=corner, color=GOLD, stroke_width=4)
    angle = P.DecimalNumber(a.value, num_decimal_places=0, value_range=(30, 120), unit=r"^\circ", font_size=40,
                            color=GOLD).move_to((x0 + 1.35 * X.cos(th / 2), y0 + 1.35 * X.sin(th / 2), 0.))
    top = base * math.tan(30 * DEG)
    one = P.MathTex("1", font_size=48, color=CORAL).move_to((x0 + base + .35, y0 + top / 2, 0))
    two = P.MathTex("2", font_size=48, color=INK).move_to((x0 + base / 2 - .2, y0 + top / 2 + .4, 0))

    body = P.RoundedRectangle(corner_radius=.3, width=6.0, height=6.7, color=DIM, stroke_width=2, fill_color="#161c26",
                              fill_opacity=1).move_to((3.55, .05, 0))
    window = display(5.4, 3.5, (3.55, 1.35))
    keys = [P.VGroup(P.RoundedRectangle(corner_radius=.12, width=.94, height=.86, stroke_width=0, fill_color="#273142",
                                        fill_opacity=1).move_to((3.55 + 1.115 * (i - 2), -1.2 - 1.1 * j, 0)),
                     P.MathTex(name, font_size=34, color=GREY).move_to((3.55 + 1.115 * (i - 2), -1.2 - 1.1 * j, 0)))
            for j, row in enumerate(((r"\sin", r"\cos", r"\tan", "(", ")"), ("7", "8", "9", r"\div", "=")))
            for i, name in enumerate(row)]
    case = P.VGroup(body, window, *keys)
    page = P.Grid(width=4.9, height=3.1, rows=("1fr", "1fr", "1fr"), columns=("1fr",),
                  areas=["r0", "r1", "r2"]).shift((3.6, 1.35, 0))
    asked = {}
    for i, (inside, answer) in enumerate((("30^\\circ", f"{math.sin(30 * DEG):.1f}"),
                                          ("120^\\circ", f"{math.sin(120 * DEG):.3f}"), ("100", f"{math.sin(100):.3f}"))):
        eq = P.MathTex(r"\sin", "(", inside, ")", "=", answer, font_size=54, color=INK)
        eq[0].set_color(CORAL), eq[2].set_color(GOLD), eq[5].set_color(CORAL)
        asked[i] = page.area(f"r{i}").place(eq, align=P.LEFT)

    def ask(i, at, answer_at):
        return P.Sequential(P.FadeIn(asked[i][:5], run_time=.6).at(at), P.FadeIn(asked[i][5], run_time=.5).at(answer_at))

    v = say(scene, "calc/thirty", "Ask a calculator for the sine of thirty degrees, and it says one half. Fair enough. "
            "Here is a right triangle with a corner of thirty degrees, and the side across from that corner is half as "
            "long as the longest side.")
    scene.add(case)
    scene.play(v, P.Add(asked[0][0]), P.LaggedStart(*(P.FadeIn(asked[0][i], run_time=.3) for i in range(1, 5)), lag_ratio=.9),
               P.FadeIn(asked[0][5], run_time=.5).at(v.cue("one half")),
               P.FadeIn(ground, slant, wall, square, run_time=.9).at(v.cue("Fair")),
               P.FadeIn(bend, angle, run_time=.6).at(v.cue("corner", 1)),
               P.FadeIn(one, run_time=.5).at(v.cue("side", 1)), P.FadeIn(two, run_time=.5).at(v.cue("longest")))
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
    what = P.VGroup(P.MathTex("100", font_size=110, color=GOLD), words("of what?", 56)).arrange(P.DOWN, buff=.4)
    what.move_to((-3.6, .3, 0))
    scene.play(v, P.FadeOut(ground, slant, wall, square, bend, angle, run_time=.8).at(v.cue("Ask")), ask(2, v.cue("sine"), v.cue("minus")),
               P.Indicate(asked[2][5], scale_factor=1.1, color=CORAL).at(v.cue("negative")),
               P.FadeIn(what[0], run_time=.6).at(v.cue("one hundred")), P.FadeIn(what[1], run_time=.5).at(v.cue("of what")))
    scene.wait(.4)

    rim, w = Rim(0, -.35, 1.9), P.ValueTracker(0)
    line = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 9, w.value), color=GOLD, stroke_width=5)
    wound = rim.arc(0, w.value, width=5)
    ticks = P.VGroup(*(rim.tick(k, w.value) for k in range(0, 13)))
    circle = rim.circle()
    title = words("The unit circle", 76, INK).move_to((0, -3.2, 0))
    v = say(scene, "calc/circle", "So what is the calculator talking about? Not about a triangle. It is talking about a circle, "
            "and about a number line that has been wrapped around it. This is how sine and cosine outgrew the triangle.")
    scene.play(v, P.FadeOut(case, what, *asked.values(), run_time=.6).at(v.cue("Not about") - .4),
               P.Create(circle, run_time=(1.5, 5)).at(v.cue("Not about")).until(v.cue("a circle") + .4),
               P.Sequential(P.FadeIn(line, wound, ticks, run_time=.7).at(v.cue("a number line")),
                            w.animate(run_time=(3.5, 9)).set_value(TAU).until(v.cue("outgrew"))),
               P.FadeIn(title, run_time=1).at(v.cue("sine")))
    scene.wait(1)
    curtain(scene)
    return scene


# ------------------------------------------------------------------------------ 2. the ratio becomes a length

def triangle():
    scene = new()
    rim, size, a = Rim(*BIG), P.ValueTracker(1.1), P.ValueTracker(40)
    th, h = a.value * DEG, size.value
    c, s = X.cos(th), X.sin(th)
    foot, top = rim.xy(h * c, 0), rim.xy(h * c, h * s)
    base = rod(rim.center, foot, BLUE, 8, z_index=1)
    height = rod(foot, top, CORAL, 8, z_index=1)
    hyp = rod(rim.center, top, INK, 6)
    bend = P.Arc(radius=X.minimum(.95, .8 * rim.r * h * c), start_angle=0, angle=th, arc_center=rim.center, color=GOLD, stroke_width=4)
    away = X.maximum(1.35, .38 / X.sin(th / 2))                  # as far out as a narrow corner needs for its name
    theta = P.MathTex(r"\theta", font_size=52, color=GOLD).move_to(
        (rim.x + away * X.cos(th / 2), rim.y + away * X.sin(th / 2), 0.))
    unit, cc, ss = 1.1 * BIG[2], math.cos(40 * DEG), math.sin(40 * DEG)
    x0, y0, _ = BIG
    middle = (x0 + unit * cc / 2 - .38 * ss, y0 + unit * ss / 2 + .38 * cc, 0)
    names = (words("opposite", 50, CORAL).next_to((x0 + unit * cc, y0 + unit * ss / 2, 0), P.RIGHT, buff=.2),
             words("adjacent", 50, BLUE).move_to((x0 + unit * cc / 2, y0 - .43, 0)),
             words("hypotenuse", 50, INK).move_to(middle).rotate(40 * DEG, about_point=middle))

    page = panel(("sin", 1.4), ("sinlive", 1.2), ("cos", 1.4), ("coslive", 1.2), gap=.1)
    then = panel(("angle", .9), ("sin", .9), ("cos", .9), gap=.1, y=.3)
    defs, lives, plain = [], [], []
    for name, func, side, new_side, value, color in (("sin", r"\sin", "opposite", "height", s, CORAL),
                                                     ("cos", r"\cos", "adjacent", "base", c, BLUE)):
        eq = tex(func, r"\theta", "=", rf"\frac{{\text{{{side}}}}}{{\text{{hypotenuse}}}}", size=48)
        eq.select_tex(rf"\text{{{side}}}").set_color(color)
        defs.append(page.area(name).place(eq, align=P.LEFT))
        eq = tex(func, r"\theta", "=", rf"\text{{{new_side}}}", size=48)
        eq[3].set_color(color)
        plain.append(then.area(name).place(eq, align=P.LEFT))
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
    scene.play(v, P.FadeIn(base, height, hyp, run_time=.8),
               P.FadeIn(bend, theta, run_time=.5).at(v.cue("angle")),
               P.FadeIn(defs[0], run_time=.7).at(v.cue("sine")), P.FadeIn(names[0], run_time=.5).at(v.cue("opposite")),
               P.FadeIn(names[2], run_time=.5).at(v.cue("hypotenuse", 1)),
               P.FadeIn(defs[1], run_time=.7).at(v.cue("cosine")), P.FadeIn(names[1], run_time=.5).at(v.cue("adjacent")))
    scene.wait(.4)

    v = say(scene, "tri/size", "Make the triangle bigger, and all its sides grow together. The lengths change, but the ratios "
            "don't. They depend on the angle, and on nothing else.")
    everything = [m for live in lives for m in live.values()]
    scene.play(v, P.FadeOut(*names, run_time=.4), P.FadeIn(*everything, run_time=.6),
               P.Sequential(P.Hold(), size.animate(run_time=(2, 5)).set_value(1.3).at(v.cue("bigger")).until(v.cue("The lengths")),
                            size.animate(run_time=(2, 5)).set_value(.6).until(v.cue("They depend"))),
               P.Indicate(lives[0]["value"], scale_factor=1.1, color=CORAL).at(v.cue("ratios")),
               P.Indicate(lives[1]["value"], scale_factor=1.1, color=BLUE).at(v.cue("ratios")))
    scene.wait(.4)

    one = P.MathTex("1", font_size=54, color=INK).move_to(
        (rim.x + rim.r * h * c / 2 - .36 * s, rim.y + rim.r * h * s / 2 + .36 * c, 0.))
    v = say(scene, "tri/one", "So the size is ours to choose, and one choice is better than all the others. Let the hypotenuse be "
            "one. Dividing by one changes nothing, so the fractions disappear. The height of this triangle is the sine. "
            "Its base is the cosine.")
    gone = [live[k] for live in lives for k in ("eq", "over", "bar", "under", "eq2")] + [eq[3] for eq in defs]
    again_eq = [P.MathTex("=", font_size=44, color=INK).move_to((4.35, eq[2].get_center()[1], 0)) for eq in plain]
    fall = [new[0].get_center() - old[0].get_center() for new, old in zip(plain, defs)]
    scene.play(v, P.Sequential(size.animate(run_time=(1.5, 6)).set_value(1.25).until(v.cue("Let")),
                               size.animate(run_time=1.6).set_value(1)),
               P.FadeIn(one, run_time=.5).at(v.cue("one", 2)),
               P.FadeOut(*gone, run_time=.35).at(v.cue("disappear")),
               *(live["value"].animate(run_time=.7).move_to((5.25, eq[2].get_center()[1] + .02, 0)).at(v.cue("disappear") + .35)
                 for live, eq in zip(lives, plain)),
               *(eq[:3].animate(run_time=.7).shift(by).at(v.cue("disappear") + .35) for eq, by in zip(defs, fall)),
               P.FadeIn(*again_eq, *(eq[3] for eq in plain), run_time=.5).at(v.cue("disappear") + 1.05),
               P.Indicate(height, scale_factor=1.08, color=CORAL).at(v.cue("height")),
               P.Indicate(base, scale_factor=1.08, color=BLUE).at(v.cue("base")))
    scene.wait(.4)

    tip = P.Dot(top, radius=.12, color=INK, z_index=3)
    turned = then.area("angle").place(P.Readout(tex(r"\theta", "=", size=48), " ", number(a.value, 0, 90, 0, size=48, color=GOLD,
                                                                                   unit=r"^\circ")), align=P.LEFT)
    trail = P.TracedPath(tip, stroke_color=GREY, stroke_width=3)
    v = say(scene, "tri/quarter", "Now change the angle, and keep an eye on the top corner. It always stays at distance one from "
            "the centre, so the path it draws is part of a circle. And when the angle reaches ninety degrees, the base has "
            "shrunk to nothing, and there is no triangle left. The ratios end here. But look at that point. Nothing is "
            "holding it back.")
    scene.play(v, P.FadeIn(tip, run_time=.4), P.Add(trail), P.FadeIn(turned, run_time=.5).at(v.cue("angle", 1)),
               P.Sequential(P.Hold(), a.animate(run_time=(2, 5)).set_value(START).at(v.cue("change")).until(v.cue("It always")),
                            a.animate(run_time=(4, 12)).set_value(90).until(v.cue("ninety"))),
               P.FadeOut(theta, run_time=.5).at(v.cue("draws")), P.FadeOut(bend, one, run_time=.5).at(v.cue("shrunk")),
               P.FadeOut(turned, *(eq[:3] for eq in defs), *(eq[3] for eq in plain), *again_eq, *(live["value"] for live in lives), height, base, run_time=.8).at(v.cue("The ratios")),
               P.Indicate(tip, scale_factor=1.8, color=INK).at(v.cue("that point")))
    scene.wait(.6)
    return scene


# ------------------------------------------------------------------------------ 3. ask the point

def point():
    scene = new()
    rim, a = Rim(*BIG), P.ValueTracker(90)
    th = a.value * DEG
    seen = rim.arc(START * DEG, X.minimum(th, TAU + START * DEG), color=GREY, width=3)
    dot, radius, axes = rim.point(th), rim.radius(th), rim.axes()
    across, up, fill = rim.across(th), rim.up(th), rim.fill(th)
    title = words("The unit circle", 64, INK).move_to((3.65, .6, 0))
    note = words("radius 1", 50, INK).move_to((3.65, -.2, 0))
    scene.add(seen, radius, dot)

    v = say(scene, "point/round", "So let it go. The point runs all the way round, and what it draws is the unit circle: "
            "radius one, with its centre where the axes cross.")
    scene.play(v, *rim.to(run_time=1.8), P.Sequential(P.Hold(), a.animate(run_time=(3, 7)).set_value(360 + 40).at(v.cue("The point")).until(v.cue("radius"))),
               P.FadeIn(title, run_time=.7).at(v.cue("unit circle")), P.FadeIn(note, run_time=.5).at(v.cue("radius")),
               P.FadeIn(axes, run_time=.7).at(v.cue("centre")))
    scene.wait(.4)

    deg = X.mod(a.value, 360)
    (n0, v0), (n1, v1), (n2, v2) = readings({
        (r"\theta",): (deg, 0, 360, GOLD, dict(unit=r"^\circ", places=0)),
        (r"\cos", r"\theta"): (X.cos(th), -1, 1, BLUE, {}), (r"\sin", r"\theta"): (X.sin(th), -1, 1, CORAL, {})},
        y=.2, places=3)
    how = (beside(v1, "across", BLUE), beside(v2, "up", CORAL))
    how[1].align_to(how[0], P.LEFT)
    old = [rim.fill(th), rod(rim.center, rim.xy(X.cos(th), 0), GREY, 5), rod(rim.xy(X.cos(th), 0), rim.at(th), GREY, 5)]
    v = say(scene, "point/ask", "And now comes the change of mind that everything hangs on. We stop asking about a triangle, and "
            "ask about the point. How far across is it? Call that the cosine. How high up is it? Call that the sine.")
    scene.play(v, P.FadeOut(title, note, run_time=.6).at(v.cue("We stop")),
               P.FadeIn(*old, run_time=.7).at(v.cue("change of mind")), P.FadeOut(*old, run_time=.6).at(v.cue("and ask")),
               P.Indicate(dot, scale_factor=1.7, color=INK).at(v.cue("the point")),
               P.FadeIn(across, how[0], run_time=.6).at(v.cue("across")), P.FadeIn(n1, v1, run_time=.6).at(v.cue("cosine")),
               P.FadeIn(up, how[1], run_time=.6).at(v.cue("high")), P.FadeIn(n2, v2, run_time=.6).at(v.cue("sine")))
    scene.wait(.4)

    bend = P.Arc(radius=.55, start_angle=0, angle=deg * DEG, num_components=17, arc_center=rim.center, color=GOLD, stroke_width=4)
    v = say(scene, "point/old", "In the first quarter, nothing is new. Across and up are the base and the height of the old "
            "triangle, so every value you ever learnt is still right.")
    scene.play(v, P.FadeIn(bend, n0, v0, run_time=.6), P.FadeIn(fill, run_time=.6).at(v.cue("base")),
               P.Sequential(a.animate(run_time=(1.2, 5)).set_value(360 + 18).until(v.cue("Across")),
                            a.animate(run_time=(1.5, 6)).set_value(360 + 72).until(v.cue("so every")),
                            a.animate(run_time=(1, 4)).set_value(360 + 60).until(v.cue("right"))))
    scene.wait(.4)

    half = P.MathTex(r"\tfrac{1}{2}", font_size=48, color=BLUE).move_to((CX - R / 4, CY - .45, 0))
    told = P.MathTex(r"\sin", "(", r"120^\circ", ")", "=", f"{math.sin(120 * DEG):.3f}", font_size=50, color=INK).move_to((3.65, -2.3, 0))
    told[0].set_color(CORAL), told[2].set_color(GOLD), told[5].set_color(CORAL)
    seen_before = [display(4.6, 1.1, (3.65, -2.3)), told]
    v = say(scene, "point/obtuse", "But now we can go past ninety degrees. At a hundred and twenty, the point is half a unit to "
            "the left of the centre, so the cosine is minus one half. And its height is zero point eight six six. There is the "
            "calculator's answer.")
    scene.play(v, P.Sequential(P.Hold(), a.animate(run_time=(1.5, 4)).set_value(360 + 120).at(v.cue("past")).until(v.cue("the point"))),
               P.FadeIn(half, run_time=.5).at(v.cue("half a unit")), P.FadeOut(half, run_time=.4).at(v.cue("And its")),
               P.FadeIn(*seen_before, run_time=.6).at(v.cue("There is")),
               P.Indicate(v1, scale_factor=1.1, color=BLUE).at(v.cue("minus")), P.Indicate(v2, scale_factor=1.1, color=CORAL).at(v.cue("zero point")))
    scene.wait(.4)

    turned = (beside(v1, "left", BLUE).align_to(how[0], P.LEFT), beside(v2, "down", CORAL).align_to(how[0], P.LEFT))
    v = say(scene, "point/minus", "Go on to two hundred and ten degrees, and the point is below the axis: the sine is minus one "
            "half. That is all a minus sign means here. Left instead of right, or down instead of up.")
    scene.play(v, P.FadeOut(*seen_before, run_time=.5),
               *(P.Sequential(P.FadeOut(was, run_time=.25).at(v.cue(word)), P.FadeIn(now, run_time=.4))
                 for was, now, word in zip(how, turned, ("Left", "down"))),
               P.Sequential(P.Hold(), a.animate(run_time=(1.5, 4)).set_value(360 + 210).at(v.cue("Go")).until(v.cue("below"))),
               P.Indicate(v2, scale_factor=1.1, color=CORAL).at(v.cue("minus one")),
               P.Indicate(across, scale_factor=1.1, color=BLUE).at(v.cue("Left")),
               P.Indicate(up, scale_factor=1.15, color=CORAL).at(v.cue("down")))
    scene.wait(.8)
    scene.play(P.FadeOut(across, up, fill, radius, dot, bend, n0, v0, n1, v1, n2, v2, *turned, run_time=.6))
    return scene


# ------------------------------------------------------------------------------ 4. the line goes on

def wrap():
    scene = new()
    rim, w = Rim(), P.ValueTracker(0)
    circle, axes = rim.circle(), rim.axes(1.08)
    scene.add(axes, circle)
    degrees = P.VGroup(*(rim.tick(10 * k * DEG, color=GREY, half=.07) for k in range(36)))
    count = P.MathTex(r"360^\circ", font_size=72, color=GREY).move_to((3.65, .6, 0))
    whose = words("a human choice", 46).move_to((3.65, -.2, 0))
    plain = P.VGroup(*(P.MathTex(n, font_size=60, color=GOLD) for n in ("1", "2.5", "7", "100", "-3")))
    plain.arrange(P.RIGHT, buff=.6).move_to((3.65, .6, 0))
    where = words("where on the circle?", 46).move_to((3.65, -.25, 0))
    v = say(scene, "wrap/degrees", "One thing is still borrowed. Three hundred and sixty degrees in a turn is a human choice, "
            "thousands of years old. The circle knows nothing about it. We want sine to accept plain numbers. So every number "
            "needs a place on the circle.")
    scene.play(v, P.FadeIn(degrees, lag_ratio=.05, run_time=1.5).at(v.cue("Three hundred")),
               P.FadeIn(count, run_time=.6).at(v.cue("Three hundred")), P.FadeIn(whose, run_time=.5).at(v.cue("human")),
               P.FadeOut(degrees, count, whose, run_time=.8).at(v.cue("knows nothing")),
               P.FadeIn(plain, lag_ratio=.3, run_time=1.6).at(v.cue("plain numbers")),
               P.FadeIn(where, run_time=.6).at(v.cue("a place")))
    scene.play(P.FadeOut(plain, where, run_time=.4))

    # The radius, copied, turns a quarter about (1/2, 1/2) and so stands on the line from 0 to 1.
    q = P.ValueTracker(0)
    c, s = X.cos(q.value * PI / 2), X.sin(q.value * PI / 2)
    radius = rod(rim.center, rim.xy(1, 0), INK, 5)
    unit = P.Line(rim.xy(.5 - .5 * c + .5 * s, .5 - .5 * s - .5 * c), rim.xy(.5 + .5 * c + .5 * s, .5 + .5 * s - .5 * c),
                  color=INK, stroke_width=9)
    one = P.MathTex("1", font_size=38, color=INK).move_to(rim.xy(.5, -.16))
    free = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 12, w.value), color=GOLD, stroke_width=5)
    wound = rim.arc(0, w.value, width=5)
    ticks = {k: rim.tick(k, w.value) for k in range(0, 13)}
    marks = {k: rim.mark(k, str(k), w.value) for k in range(0, 12)}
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
               w.animate(run_time=9, rate_func=P.ease_in_out_sine).set_value(TAU).at(v.cue("wrap")))
    scene.wait(.4)

    page = panel(("top", .9), ("mid", .9), ("low", .9), gap=.25, y=.2)
    sector = [rim.radius(0), rim.radius(1)]
    ones = [P.MathTex("1", font_size=42, color=INK).move_to(rim.xy(.5, -.09)),
            P.MathTex("1", font_size=42, color=INK).move_to(rim.xy(.5 * math.cos(1) - .08, .5 * math.sin(1) + .06)),
            P.MathTex("1", font_size=42, color=GOLD).move_to(rim.at(.5, -.28))]
    radian = page.area("mid").place(P.MathTex(r"1 \text{ radian}", r"\approx", rf"{1 / DEG:.1f}^\circ", font_size=54, color=GOLD),
                                    align=P.LEFT)
    beyond = P.VGroup(free, *(ticks[k] for k in range(7, 13)), *(marks[k] for k in range(7, 12)))
    v = say(scene, "wrap/radian", "The stretch from zero to one was as long as the radius, and it still is. It's just curved now. "
            "So the number one sits here: one radius along the rim, at about fifty seven degrees. That is all a radian is.")
    scene.play(v, *rim.to(run_time=1.6), beyond.animate(run_time=1.2).set_opacity(.3),
               P.FadeIn(*sector, ones[0], ones[1], run_time=.7).at(v.cue("the radius")),
               P.FadeIn(ones[2], run_time=.5).at(v.cue("curved")),
               P.Indicate(marks[1], scale_factor=1.6, color=GOLD).at(v.cue("number one")),
               P.FadeIn(radian, run_time=.7).at(v.cue("about")))
    scene.wait(.4)

    d = P.ValueTracker(0)
    walked = rim.walked(d.value)
    walker = rim.point(d.value)
    rows = {PI: ("top", r"\pi", "half turn"), PI / 2: ("mid", r"\tfrac{\pi}{2}", "quarter turn"),
            TAU: ("low", r"2\pi", "full turn")}
    table = P.Grid(width=6.2, height=3.4, columns=(.7, 1.95, "1fr"), rows=("1fr",) * 3, column_gap=.2,
                   areas=["a0 b0 c0", "a1 b1 c1", "a2 b2 c2"]).shift((3.65, .1, 0))
    facts, spots = {}, {}
    for i, (value, (_, name, note)) in enumerate(sorted(rows.items())):
        facts[value] = [table.area(f"a{i}").place(P.MathTex(name, font_size=54, color=GOLD), align=P.RIGHT),
                        table.area(f"b{i}").place(P.MathTex(rf"\approx {value:.2f}", font_size=54, color=GOLD), align=P.LEFT),
                        table.area(f"c{i}").place(words(note, 46), align=P.LEFT)]
        spots[value] = quarter(rim, value)
    v = say(scene, "wrap/pi", "Two. Three. And just after three, exactly half way round, is pi. It has to be, because pi is the "
            "length of half a circle whose radius is one. A quarter turn is half of pi, about one point five seven. And a full "
            "turn is two pi, about six point two eight. These aren't strange names for angles. They are distances you could walk.")
    scene.play(v, P.FadeOut(*sector, *ones, radian, *first, run_time=.6), P.FadeIn(*walked, walker, run_time=.4),
               P.Sequential(P.Hold(), d.animate(run_time=(.5, 2)).set_value(2).at(v.cue("Two", 1)).until(v.cue("Three", 1)),
                            d.animate(run_time=(.5, 2)).set_value(3).until(v.cue("just")),
                            d.animate(run_time=(.5, 3)).set_value(PI).until(v.cue("is pi")),
                            P.Parallel(P.FadeIn(*facts[PI], spots[PI], run_time=.6), marks[3].animate(run_time=.6).shift(.3 * P.UP)),
                            d.animate(run_time=1.4).set_value(PI / 2).at(v.cue("A quarter")),
                            P.FadeIn(*facts[PI / 2], spots[PI / 2], run_time=.6),
                            d.animate(run_time=2).set_value(TAU).at(v.cue("a full")),
                            P.FadeIn(*facts[TAU], spots[TAU], run_time=.6),
                            P.FadeOut(*walked, walker, run_time=.4).at(v.cue("These")), d.animate(run_time=0).set_value(0),
                            P.FadeIn(*walked, walker, run_time=.3),
                            d.animate(run_time=(2.5, 7)).set_value(TAU).until(v.end + .6)))
    scene.wait(.6)
    scene.play(P.FadeOut(beyond, *walked, walker, circle, *(m for value in facts for m in facts[value]),
                         *(marks[k] for k in range(1, 7)), run_time=.6), wound.animate(run_time=.6).set_opacity(.55).set_stroke(width=3))
    return scene


# ------------------------------------------------------------------------------ 5. a number goes in

def address():
    scene = new()
    rim, d = Rim(), P.ValueTracker(0)
    t = d.value
    walked, dot, radius, across, up = rim.walked(t), rim.point(t), rim.radius(t), rim.across(t), rim.up(t)
    fill = rim.fill(t)
    (n0, v0), (n1, v1), (n2, v2) = readings({
        ("t",): (t, 0, 7, GOLD, {}), (r"\cos", "t"): (X.cos(t), -1, 1, BLUE, {}), (r"\sin", "t"): (X.sin(t), -1, 1, CORAL, {})},
        y=.9)
    how = (beside(v1, "across", BLUE), beside(v2, "up", CORAL),
           beside(v0, "walked", GOLD))
    for m in how[1:]:
        m.align_to(how[0], P.LEFT)
    ring = wound_circle(rim)
    scene.add(*ring[:3], *walked)

    v = say(scene, "addr/walk", "So now every number t has an address. Start at zero, walk the distance t along the rim, and stop. "
            "Cosine of t is how far across you are. Sine of t is how far up. We never had to measure an angle. One number goes "
            "in, and one number comes out.")
    scene.play(v, P.FadeIn(ring[3], dot, run_time=.6), P.FadeIn(n0, v0, how[2], run_time=.6).at(v.cue("number t")),
               P.Sequential(P.Hold(), d.animate(run_time=(1.7, 5)).set_value(.8).at(v.cue("walk")).until(v.cue("stop")),
                            d.animate(run_time=(1.5, 5)).set_value(1.25).at(v.cue("One number goes")).until(v.end)),
               P.FadeIn(radius, across, n1, v1, how[0], run_time=.7).at(v.cue("Cosine")),
               P.FadeIn(up, n2, v2, how[1], run_time=.7).at(v.cue("Sine")),
               P.Indicate(v0, scale_factor=1.1, color=GOLD).at(v.cue("goes in")), P.Indicate(v2, scale_factor=1.1, color=CORAL).at(v.cue("comes out")))
    scene.wait(.4)

    two = rim.mark(2, "2")
    v = say(scene, "addr/two", "Take t equals two. That is a little further than the quarter turn, so we are high up, and slightly "
            "to the left. The cosine of two is minus zero point four two, and the sine of two is zero point nine one.")
    scene.play(v, P.FadeIn(two, run_time=.5).at(v.cue("two", 1)),
               P.Sequential(P.Hold(), d.animate(run_time=(1.5, 4)).set_value(2).at(v.cue("two", 1)).until(v.cue("so we"))),
               P.Indicate(v1, scale_factor=1.1, color=BLUE).at(v.cue("minus")), P.Indicate(v2, scale_factor=1.1, color=CORAL).at(v.cue("zero point nine")),
               P.Indicate(up, scale_factor=1.08, color=CORAL).at(v.cue("high up")), P.Indicate(across, scale_factor=1.15, color=BLUE).at(v.cue("slightly")))
    scene.wait(.4)

    v = say(scene, "addr/see", "Take t equals pi. We're half way round: the cosine is minus one, the sine is zero. Three halves of "
            "pi is the bottom of the circle: cosine zero, sine minus one. You don't have to memorise these values. You can see them.")
    scene.play(v, P.FadeOut(two, run_time=.4),
               *(P.Indicate(n, scale_factor=1.1, color=hue).at(v.cue(words_)) for n, hue, words_ in (
                   (v1, BLUE, "the cosine is"), (v2, CORAL, "the sine is"), (v1, BLUE, "cosine zero"), (v2, CORAL, "sine minus"))),
               P.Sequential(P.Hold(), d.animate(run_time=(1, 3)).set_value(PI).at(v.cue("t")).until(v.cue("half")),
                            d.animate(run_time=(1, 3)).set_value(3 * PI / 2).at(v.cue("Three")).until(v.cue("the bottom")),
                            d.animate(run_time=2.2).set_value(5.2).at(v.cue("You can"))))
    scene.wait(.4)

    law = tex(r"\cos", "^2", "t", "+", r"\sin", "^2", "t", "=", "1", size=56).move_to((3.65, -1.7, 0))
    v = say(scene, "addr/law", "And almost wherever the point stops, across, up and the radius make a right triangle, and its "
            "hypotenuse is one. So Pythagoras gives us: cosine squared plus sine squared equals one. On the axes the triangle "
            "goes flat, and it still holds. For every t.")
    scene.play(v, P.FadeIn(fill, run_time=.6).at(v.cue("across")),
               P.Sequential(P.Hold(), d.animate(run_time=(4, 20), rate_func=P.linear).set_value(5.75).at(v.cue("across")).until(v.cue("On the")),
                            d.animate(run_time=(1, 4)).set_value(TAU).until(v.cue("flat") + .2),
                            d.animate(run_time=3.6).set_value(.8).at(v.cue("holds"))),
               P.FadeIn(law, run_time=.9).at(v.cue("cosine squared")))
    scene.wait(.8)
    scene.play(P.FadeOut(ring[3], *walked, dot, radius, across, up, fill, n0, v0, n1, v1, n2, v2, *how, law, run_time=.6))
    return scene


# ------------------------------------------------------------------------------ 6. the line does not end

def again():
    scene = new()
    rim, w = Rim(), P.ValueTracker(TAU)
    free = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 12, w.value), color=GOLD, stroke_width=5)
    laid = rim.arc(0, w.value - TAU, width=6)
    ticks = {k: rim.tick(k, w.value) for k in range(7, 19)}
    marks = {k: rim.mark(k, str(k), w.value) for k in range(7, 9)}
    old = {k: rim.mark(k, str(k)) for k in range(1, 7)}
    scene.add(*wound_circle(rim, {}))
    rest = 7 - TAU
    laps = rim.walked(7)
    left = P.MathTex(f"{rest:.2f}", font_size=44, color=GOLD).move_to(rim.at(rest / 2, -.65))
    seven = P.Dot(rim.at(7), radius=.11, color=INK, z_index=3)
    sum_ = P.MathTex("7", r"\approx", r"2\pi", "+", f"{rest:.2f}", font_size=64, color=GOLD).move_to((3.65, .3, 0))
    v = say(scene, "again/seven", "But a number line doesn't stop at two pi. What about seven? Well, the rest of the line is still "
            "there. So we keep wrapping, right on top of the first turn. And seven lands here, a little way past the start. It is "
            "one full turn, and about zero point seven two more.")
    scene.play(v, P.FadeIn(*old.values(), run_time=.6), P.FadeIn(free, *ticks.values(), marks[7], run_time=.8).at(v.cue("doesn't")),
               P.FadeIn(marks[8], run_time=.4).at(v.cue("seven lands")),
               P.Indicate(marks[7], scale_factor=1.5, color=GOLD).at(v.cue("seven", 1)),
               P.FadeOut(*old.values(), run_time=.8).at(v.cue("wrapping")),
               P.Sequential(P.Hold(), P.Add(laid), w.animate(run_time=(2, 8), rate_func=P.ease_in_out_sine).set_value(7.1).at(v.cue("So we")).until(v.cue("here"))),
               P.FadeIn(seven, run_time=.4).at(v.cue("here")),
               P.FadeOut(*(marks[k] for k in marks if k > 7), free, *ticks.values(), laid, run_time=.7).at(v.cue("past the")),
               P.FadeIn(laps[0], run_time=.7).at(v.cue("past the")),
               P.FadeIn(sum_[:4], run_time=.6).at(v.cue("one full")),
               P.FadeIn(sum_[4:], laps[1], left, run_time=.6).at(v.cue("and about")))
    scene.wait(.4)

    d = P.ValueTracker(1)
    dot, walked = rim.point(d.value), rim.walked(d.value)
    across, up, radius = rim.across(1), rim.up(1), rim.radius(1)
    same = [r"1", r"1 + 2\pi", r"1 + 4\pi"]
    table = P.Grid(width=6, height=4.1, columns=(2.4, "1fr", "1fr"), rows=("1fr",) * 5, column_gap=.2,
                   areas=["t0 c0 s0", "t1 c1 s1", "t2 c2 s2", "t3 c3 s3", "t4 c4 s4"]).shift((3.65, .75, 0))
    head = [table.area("t0").place(tex("t", size=50), align=P.ORIGIN), table.area("c0").place(tex(r"\cos", "t", size=50), align=P.ORIGIN),
            table.area("s0").place(tex(r"\sin", "t", size=50), align=P.ORIGIN)]
    rule = P.Line((.75, 2.0, 0), (6.55, 2.0, 0), color=DIM, stroke_width=2)
    lines = [[table.area(f"t{i}").place(P.MathTex(name, font_size=50, color=GOLD), align=P.ORIGIN),
              table.area(f"c{i}").place(P.MathTex(f"{math.cos(1 + (i - 1) * TAU):.2f}", font_size=50, color=BLUE), align=P.ORIGIN),
              table.area(f"s{i}").place(P.MathTex(f"{math.sin(1 + (i - 1) * TAU):.2f}", font_size=50, color=CORAL), align=P.ORIGIN)]
             for i, name in enumerate(same, 1)]
    dots = table.area("t4").place(P.MathTex(r"\vdots", font_size=44, color=GOLD), align=P.ORIGIN)
    law = tex(r"\sin", "(", "t", "+", r"2\pi", ")", "=", r"\sin", "t", size=58).move_to((3.65, -2.2, 0))
    law[4].set_color(GOLD)
    home = rim.mark(1, "1")
    v = say(scene, "again/one", "Now watch a single place: the one where the number one landed. One full turn later, the line comes "
            "past again, at one plus two pi. Another turn, and it is one plus four pi. Different numbers, but the same point. So "
            "they have the same cosine, and the same sine. Add two pi to any number, and the sine doesn't notice.")
    scene.play(v, P.FadeOut(sum_, *laps, left, seven, marks[7], run_time=.6),
               P.FadeIn(dot, home, *walked, run_time=.5).at(v.cue("watch a")),
               P.Indicate(dot, scale_factor=1.7, color=INK).at(v.cue("the one")), P.FadeIn(*head, rule, lines[0][0], run_time=.6).at(v.cue("the number")),
               P.Sequential(P.Hold(), d.animate(run_time=(2, 5)).set_value(1 + TAU).at(v.cue("One full")).until(v.cue("at one")),
                            P.FadeIn(lines[1][0], run_time=.5),
                            d.animate(run_time=(1.2, 4)).set_value(1 + 2 * TAU).at(v.cue("Another")).until(v.cue("one plus four")),
                            P.FadeIn(lines[2][0], dots, run_time=.5)),
               P.FadeIn(radius, across, *(line[1] for line in lines), run_time=.7).at(v.cue("cosine")),
               P.FadeIn(up, *(line[2] for line in lines), run_time=.7).at(v.cue("the same sine")),
               P.FadeIn(law, run_time=.8).at(v.cue("Add")))
    scene.wait(.8)
    scene.play(P.FadeOut(dot, *walked, home, across, up, radius, *head, rule, *(m for line in lines for m in line), dots, law, run_time=.6))
    return scene


def below():
    scene = new()
    rim, w = Rim(), P.ValueTracker(0)
    free = P.Line(rim.thread(-w.value, -w.value), rim.thread(-w.value - 12, -w.value), color=GOLD, stroke_width=5)
    laid = rim.arc(0, -w.value, width=6)
    ticks = {k: rim.tick(-k, -w.value) for k in range(1, 13)}
    marks = {k: rim.mark(-k, str(-k), -w.value) for k in range(1, 5)}
    zero = P.MathTex("0", font_size=40, color=GOLD).move_to(rim.at(0, .4))
    ring = wound_circle(rim, {})
    scene.add(*ring)
    v = say(scene, "below/wind", "And the half of the line below zero? It wraps as well, only the other way round, clockwise. Minus "
            "one, minus two, minus three: they all find a place.")
    scene.play(v, P.FadeIn(zero, run_time=.6), P.FadeOut(ring[2], run_time=.6), P.FadeIn(free, *ticks.values(), *marks.values(), run_time=.8).at(v.cue("the line")),
               P.Sequential(P.Hold(), P.Add(laid), w.animate(run_time=(1.5, 6)).set_value(.45).at(v.cue("wraps")).until(v.cue("Minus one")),
                            *(w.animate(run_time=(.4, 3)).set_value(k).until(v.cue(f"minus {name}") + .5)      # as it is named
                              for k, name in ((1, "one"), (2, "two"), (3, "three"))),
                            w.animate(run_time=(1.5, 4)).set_value(3.6).until(v.end + .3)))

    d = P.ValueTracker(1)
    t = d.value
    plus = [rim.radius(t), rim.up(t), rim.point(t)]
    minus = [rim.radius(-t), rim.up(-t), rim.point(-t)]
    across = rim.across(t)
    arcs = [rim.arc(0, t, width=11), rim.arc(0, -t, width=11)]
    one = P.MathTex("1", font_size=40, color=GOLD).move_to(rim.at(t, .46))
    names = [P.MathTex("t", font_size=46, color=GOLD).move_to(rim.at(t, .42)),
             P.MathTex("-t", font_size=46, color=GOLD).move_to(rim.at(-t, .45))]
    page = panel(("cos", 1.), ("sin", 1.), gap=.4, y=.3)
    same = page.area("cos").place(tex(r"\cos", "(", "-", "t", ")", "=", r"\cos", "t", size=58), align=P.LEFT)
    flip = page.area("sin").place(tex(r"\sin", "(", "-", "t", ")", "=", "-", r"\sin", "t", size=58), align=P.LEFT)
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
               P.Sequential(d.animate(run_time=2.4).set_value(2.3).at(v.cue("every pair") + .7), d.animate(run_time=2.2).set_value(.5),
                            d.animate(run_time=1.4).set_value(1.1)),
               P.FadeIn(same, run_time=.7).at(v.cue("the cosine", 1)), P.FadeIn(flip, run_time=.7).at(v.cue("the sine")))
    scene.wait(.4)

    z = P.ValueTracker(TAU)
    ups = P.Line(rim.thread(z.value, z.value), rim.thread(z.value + 12, z.value), color=GOLD, stroke_width=5)
    downs = P.Line(rim.thread(-z.value, -z.value), rim.thread(-z.value - 12, -z.value), color=GOLD, stroke_width=5)
    knots = P.VGroup(*(rim.tick(sign * k, sign * z.value) for sign in (1, -1) for k in range(7, 24)))
    glow = rim.circle(color=GOLD, width=9)
    layers = [rim.arc(0, sign * X.minimum(z.value - TAU, TAU), width=6) for sign in (1, -1)]
    v = say(scene, "below/all", "That is the whole number line, all of it, on one circle. No number is left without a point. And so, "
            "no number is left without a sine.")
    scene.play(v, P.FadeOut(*plus, *minus, *arcs, *names, across, same, flip, zero, run_time=.7),
               P.Sequential(P.FadeIn(ups, downs, knots, run_time=.6), P.Add(*layers),
                            z.animate(run_time=7, rate_func=P.ease_in_out_sine).set_value(TAU + 2 * TAU)),
               P.FadeIn(glow, run_time=3).at(v.cue("on one circle")))
    scene.wait(.3)
    scene.play(P.FadeOut(ups, downs, knots, *layers, glow, run_time=.7), P.FadeIn(ring[2], run_time=.7))
    return scene


# ------------------------------------------------------------------------------ 7. the walk laid out flat

def graph():
    scene = new()
    unit, gx, x0, high, low, last = 1.35, -5.25, -3.35, 2.2, -1.75, 7.45
    rim, second = Rim(), Rim(gx, high, unit)                   # the circle, and later its copy that turns
    d, turn = P.ValueTracker(0), P.ValueTracker(0)
    t, phi = d.value, turn.value

    def flat(s, height=0., y=None):                            # a place of the graph that stands beside a circle
        return (x0 + unit * s, (rim.y if y is None else y) + unit * height, 0.)

    def paper(y=None):                                         # under all that is drawn on it, whichever comes first
        under = dict(color=DIM, z_index=-1)
        return [P.Line(flat(-.08, 0, y), flat(last + .1, 0, y), stroke_width=2, **under),
                *(P.Line(flat(0, h, y), flat(last + .1, h, y), stroke_width=1.5, **under) for h in (1, -1)),
                *(P.Line(flat(s, -1.08, y), flat(s, 1.08, y), stroke_width=1.5, **under) for s in (0, *QUARTERS)),
                *(P.Line(flat(k, -.06, y), flat(k, .06, y), color=GOLD, stroke_width=3, z_index=-1) for k in range(8))]

    def wave(f, color, end, y=None, width=6):
        return P.ParametricFunction(lambda s: flat(s, f(s), y), t_range=(0., end), color=color, stroke_width=width)

    def saying(name, value, low_, high_, color, x, y, size=52):
        return P.Flex(tex(*name, "=", size=size), number(value, low_, high_, size=size, color=color), direction="row",
                      gap=.2).move_to((x, y, 0))

    axes, ring, knots, _ = wound_circle(rim, {})
    walked, dot, radius, up = rim.walked(t, 9), rim.point(t, .1), rim.radius(t, 4), rim.up(t, 6)
    across = rim.across(t, 6)
    page = paper()
    labels = P.VGroup(*(pi_name(name).move_to((flat(s)[0], rim.y - unit * 1.08 - .5, 0.))
                        for s, name in ({0: "0"} | QUARTERS).items()))
    paid = P.Line(flat(0), flat(t), color=GOLD, stroke_width=9)
    drawn = wave(X.sin, CORAL, t)
    level = P.DashedLine(rim.at(t), flat(t, X.sin(t)), color=CORAL, stroke_width=2, dash_length=.1)
    pen = P.Dot(flat(t, X.sin(t)), radius=.09, color=CORAL, z_index=3)
    says = [saying(("t",), t, 0, 8, GOLD, -.6, -2.6, 60), saying((r"\sin", "t"), X.sin(t), -1, 1, CORAL, 3.6, -2.6, 60)]
    scene.add(axes, ring, knots)

    v = say(scene, "graph/flat", "A function of every number deserves a graph. So lay a second number line out flat, with the same "
            "unit. As the point walks along the rim, mark the distance it has walked along this line. And above that mark, put "
            "the point's height.")
    scene.play(v, *rim.to(gx, .75, unit, run_time=2), P.FadeIn(dot, radius, run_time=.6).at(v.cue("deserves")),
               P.FadeIn(*page, labels, run_time=.9).at(v.cue("So lay")),
               P.Add(*walked), P.Add(paid), P.FadeIn(says[0], run_time=.6).at(v.cue("the distance")),
               P.FadeIn(says[1], run_time=.6).at(v.cue("height")),
               P.Sequential(P.Hold(), d.animate(run_time=(2, 6), rate_func=P.linear).set_value(1).at(v.cue("walks")).until(v.cue("And above"))),
               P.FadeIn(up, level, pen, run_time=.6).at(v.cue("above")), P.Add(drawn).at(v.cue("above") + .3))
    scene.wait(.3)

    v = say(scene, "graph/sine", "Now let it walk. Up to one, at the quarter turn. Back down to zero, at pi. On down to minus one. "
            "And home again, at two pi. Then it goes round once more, and the curve starts to repeat, because the point does.")
    steady = dict(rate_func=P.linear)
    scene.play(v, P.Sequential(
        P.Hold(), d.animate(run_time=(1.2, 5), **steady).set_value(PI / 2).at(v.cue("walk")).until(v.cue("turn")),
        d.animate(run_time=(1.2, 5), **steady).set_value(PI).until(v.cue("pi", 1)),
        d.animate(run_time=(1.2, 5), **steady).set_value(3 * PI / 2).until(v.cue("minus one") + .4),
        d.animate(run_time=(1.2, 5), **steady).set_value(TAU).until(v.cue("two pi")),
        d.animate(run_time=(1.5, 8), **steady).set_value(last).until(v.cue("because"))))
    scene.wait(.4)

    keep = wave(X.sin, CORAL, last)
    sine = tex(r"\sin", "t", size=46).move_to(flat(3 * PI / 2, .45))
    v = say(scene, "graph/height", "This famous wave is nothing but the height of a walking point, spread out along the distance it "
            "has walked. The golden arc and the golden line are the same length, at every moment.")
    scene.play(v, P.Sequential(P.Add(keep), P.FadeOut(drawn, run_time=.1), d.animate(run_time=(2, 5)).set_value(.5).until(v.cue("spread")),
                               d.animate(run_time=(3, 9), rate_func=P.ease_in_out_sine).set_value(5.2).until(v.end)),
               P.FadeIn(sine, run_time=.6).at(v.cue("wave")))
    scene.wait(.4)

    # The copy: it leaves the circle, goes down and turns; its own sheet of paper is waiting there.
    here = second.at(t + phi)
    foot = (second.x + unit * X.cos(t) * X.cos(phi), second.y + unit * X.cos(t) * X.sin(phi), 0.)
    ends = [(second.x + 1.08 * unit * i * X.cos(phi + q), second.y + 1.08 * unit * i * X.sin(phi + q), 0.)
            for q in (0, PI / 2) for i in (-1, 1)]
    copy = [P.Line(ends[0], ends[1], color=DIM, stroke_width=2), P.Line(ends[2], ends[3], color=DIM, stroke_width=2),
            second.circle(color=GOLD, width=3).set_opacity(.55), P.VGroup(*(second.tick(k + phi) for k in range(7))),
            *second.walked(t, 9, phi), rod(second.center, here, INK, 4), rod(second.center, foot, BLUE, 6, z_index=1),
            P.Dot(here, radius=.1, color=INK, z_index=3)]
    page2 = paper(low)
    v = say(scene, "graph/turn", "And the cosine? That is the distance across, and a graph needs a height. So take the circle once more, "
            "and turn it a quarter turn to the left. What pointed across, now points up.")
    scene.play(v, P.FadeOut(up, level, pen, *says, run_time=.5), rim.ty.animate(run_time=1.6).set_value(high),
               d.animate(run_time=1.6).set_value(.6),
               P.FadeIn(across, run_time=.6).at(v.cue("across", 1)),
               P.Add(*copy).at(v.cue("So take")), P.FadeOut(across, run_time=.4).at(v.cue("So take")),
               P.Sequential(P.Hold(), second.ty.animate(run_time=(1, 3)).set_value(low).at(v.cue("So take")).until(v.cue("and turn")),
                            turn.animate(run_time=(1.5, 4)).set_value(PI / 2).until(v.cue("What"))),
               P.FadeIn(*page2, run_time=.8).at(v.cue("What pointed")),
               P.Indicate(copy[7], scale_factor=1.1, color=BLUE).at(v.cue("up")))
    scene.wait(.3)

    blue = wave(X.cos, BLUE, t, low)
    level2 = P.DashedLine(here, flat(t, X.cos(t), low), color=BLUE, stroke_width=2, dash_length=.1)
    pen2 = P.Dot(flat(t, X.cos(t), low), radius=.09, color=BLUE, z_index=3)
    paid2 = P.Line(flat(0, 0, low), flat(t, 0, low), color=GOLD, stroke_width=9)
    says2 = [saying(("t",), t, 0, 8, GOLD, -2.6, -3.6, 46), saying((r"\sin", "t"), X.sin(t), -1, 1, CORAL, 1.1, -3.6, 46),
             saying((r"\cos", "t"), X.cos(t), -1, 1, BLUE, 4.9, -3.6, 46)]
    slide, back, lift = P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(low)
    slid = P.ParametricFunction(lambda s: flat(s + slide.value, X.cos(s), lift.value), t_range=(back.value, last - slide.value),
                                color=BLUE, stroke_width=6)
    before = [P.Line(flat(-PI / 2 - .1, h, low), flat(0, h, low), color=DIM, stroke_width=2 - .5 * abs(h)) for h in (0, 1, -1)]
    cosine = tex(r"\cos", "t", size=46).move_to(flat(TAU, -.45, low))
    law = tex(r"\cos", r"\left(", "t", "-", r"\tfrac{\pi}{2}", r"\right)", "=", r"\sin", "t", size=72).move_to((1.7, -1.9, 0))
    law[4].set_color(GOLD)
    top = P.Dot(flat(0, 1, low), radius=.12, color=BLUE, z_index=3)
    v = say(scene, "graph/cosine", "Walk again, and the blue length draws its own wave. It is the same wave. It just starts at the top. "
            "Let it run on to the left, below zero. Now slide it along by a quarter turn, by half of pi, and lift it up. It lies "
            "exactly on the sine.")
    scene.play(v, P.Sequential(d.animate(run_time=.5).set_value(0), P.FadeIn(level2, pen2, *says2, run_time=.3), P.Add(blue, paid2),
                               d.animate(run_time=(3, 9), rate_func=P.linear).set_value(last).until(v.cue("It just")),
                               P.Add(slid), P.FadeOut(blue, level2, pen2, run_time=.3),
                               back.animate(run_time=(1.2, 4)).set_value(-PI / 2).at(v.cue("to the left")).until(v.cue("Now")),
                               slide.animate(run_time=(1.5, 6)).set_value(PI / 2).until(v.cue("and lift")),
                               lift.animate(run_time=(1.2, 4)).set_value(high).until(v.cue("exactly"))),
               P.FadeIn(cosine, run_time=.5).at(v.cue("the same wave")),
               P.FadeIn(top, run_time=.4).at(v.cue("starts at")), P.FadeOut(top, run_time=.4).at(v.cue("Let it")), P.FadeOut(cosine, run_time=.4).at(v.cue("Now slide")),
               P.FadeOut(*copy, *says2, run_time=.6).at(v.cue("Let it")), P.FadeIn(*before, run_time=.6).at(v.cue("run on")),
               keep.animate(run_time=.6).set_opacity(.45).set_stroke(width=16).at(v.cue("and lift")),
               P.FadeOut(*page2, *before, paid2, run_time=.8).at(v.cue("and lift")),
               P.FadeIn(law, run_time=.8).at(v.cue("exactly")))
    scene.wait(1.4)
    scene.play(P.FadeOut(*page, labels, paid, *walked, dot, radius, keep, sine, slid, law, run_time=.6),
               *rim.to(*NEAR, run_time=1.6))
    return scene


# The circle as the next scene finds it: so large that a walk of one is 4.1 long.
NEAR = (-1.3 - 4.1, -2.1, 4.1)


# ------------------------------------------------------------------------------ 8. why the length must be kept

def ruler():
    scene = new()
    log, part, long = P.ValueTracker(0), P.ValueTracker(0), NEAR[2]
    x0, y0 = P.ValueTracker(NEAR[0] + long), P.ValueTracker(NEAR[1])
    whole = X.exp(log.value)                                   # a walk that stays `long` on the screen, however short it is
    t = part.value * whole
    rim = Rim()                                                # held at its rightmost point, and as large as the walk asks
    rim.r = long / whole
    rim.x, rim.y = x0.value - rim.r, y0.value
    rim.center = (rim.x, rim.y, 0.)
    reach = X.minimum(PI, 16 / rim.r)
    ring = rim.arc(-reach, reach, width=3).set_opacity(.55)
    ticks = P.VGroup(*(rim.tick(k) for k in range(7)))
    walked, dot, height = rim.arc(0, t, width=9), rim.point(t), rim.up(t)
    zero = P.MathTex("0", font_size=46, color=GOLD).move_to((x0.value + .32, y0.value - .34, 0.))
    (n0, v0), (n1, v1) = readings({("t",): (t, 0, 1, GOLD, {}), (r"\sin", "t"): (X.sin(t), 0, 1, CORAL, {})},
                                  y=1.7, places=4, size=62)
    scene.add(rim.axes(), ring, ticks)
    v = say(scene, "ruler/ask", "Was it really so important not to stretch the line? Walk a distance of one. The height is zero point "
            "eight four. Now make the walk shorter, and move in closer, so that it looks just as long. At one half, the height is "
            "zero point four eight. And at one tenth, it is zero point zero nine nine eight. The arc and its height have almost "
            "become one line.")
    scene.play(v, P.FadeIn(zero, dot, run_time=.6), P.Add(walked), P.FadeIn(n0, v0, run_time=.6).at(v.cue("Walk", 1)),
               P.FadeIn(height, n1, v1, run_time=.6).at(v.cue("The height", 1)),
               P.Sequential(P.Hold(), part.animate(run_time=(1, 3)).set_value(1).at(v.cue("Walk", 1)).until(v.cue("The height", 1)),
                            log.animate(run_time=(2, 5)).set_value(math.log(.5)).at(v.cue("shorter")).until(v.cue("At one half")),
                            log.animate(run_time=(1.3, 5)).set_value(math.log(.1)).at(v.cue("four eight") + .4).until(v.cue("it is"))),
               P.Indicate(v1, scale_factor=1.1, color=CORAL).at(v.cue("zero point eight")))
    scene.wait(.4)

    near = tex(r"\sin", "t", r"\approx", "t", size=70).move_to((3.65, -.35, 0))
    small = P.MathTex(r"\text{when }", "t", r"\text{ is close to }", "0", font_size=46, color=GREY).move_to((3.65, -1.15, 0))
    v = say(scene, "ruler/near", "At its start the rim runs straight up, so there, walking and climbing are almost the same thing. "
            "Close to zero, the sine of t is nearly t itself.")
    scene.play(v, log.animate(run_time=(2, 7)).set_value(math.log(.05)).until(v.cue("almost")),
               P.FadeIn(near, run_time=.7).at(v.cue("the sine")), P.FadeIn(small, run_time=.6).at(v.cue("nearly")))
    scene.wait(.4)

    marks = [P.VGroup(P.Line(rim.at(k * DEG, .06), rim.at(k * DEG, .28), color=GREY, stroke_width=3),
                      P.MathTex(rf"{k}^\circ", font_size=38, color=GREY).move_to(rim.at(k * DEG, .68))) for k in range(1, 9)]
    reads = P.MathTex(rf"{.1 / DEG:.2f}^\circ", r"\;\longrightarrow\;", f"{math.sin(.1):.4f}", font_size=62, color=INK)
    reads[0].set_color(GOLD), reads[2].set_color(CORAL)
    reads.move_to((3.65, -.45, 0))
    same = words("the same walk, in degrees", 46).move_to((3.65, -1.25, 0))
    v = say(scene, "ruler/degrees", "But that is only true because the line kept its length. Wrap on a line marked in degrees instead, "
            "three hundred and sixty to a turn, and this same walk reads five point seven three. The height hasn't changed. But "
            "now the two numbers have nothing to do with each other.")
    scene.play(v, log.animate(run_time=(1.5, 5)).set_value(math.log(.1)).until(v.cue("Wrap on")),
               P.FadeOut(near, small, zero, run_time=.6).at(v.cue("Wrap on")),
               P.LaggedStart(*(P.FadeIn(m, run_time=.5) for m in marks), lag_ratio=.35).at(v.cue("degrees")),
               P.FadeIn(reads[0], same, run_time=.7).at(v.cue("five point")), P.FadeIn(reads[1:], run_time=.7).at(v.cue("The height")),
               P.Indicate(v1, scale_factor=1.1, color=CORAL).at(v.cue("The height")))
    scene.wait(.5)
    scene.play(P.FadeOut(*marks, reads, same, n0, v0, n1, v1, walked, dot, height, run_time=.6))
    scene.play(log.animate(run_time=1.8).set_value(math.log(long / R)), x0.animate(run_time=1.8).set_value(CX + R),
               y0.animate(run_time=1.8).set_value(CY))
    return scene


# ------------------------------------------------------------------------------ 9. where one hundred lands

def hundred():
    scene = new()
    rim, d = Rim(), P.ValueTracker(0)
    t, turns = d.value, math.floor(100 / TAU)
    walked, dot, radius, across, up = rim.walked(t), rim.point(t), rim.radius(t), rim.across(t), rim.up(t)
    page = panel(("ask", 1.3), ("walk", .9), ("turns", .9), ("left", .9), gap=.25, y=.1)
    case = display(6.2, 1.4, (3.75, page.area("ask").y0 + .65))
    ask = P.MathTex(r"\sin", "(", "100", ")", "=", r"\,?", font_size=58, color=INK)
    done = P.MathTex(r"\sin", "(", "100", ")", "=", f"{math.sin(100):.3f}", font_size=58, color=INK)
    for eq in (ask, done):
        eq[0].set_color(CORAL), eq[2].set_color(GOLD)
        page.area("ask").place(eq, align=P.LEFT).shift(.2 * P.RIGHT)
    done[5].set_color(CORAL)
    size = 50
    walk = page.area("walk").place(P.Readout(words("walked", size), " ", number(t, 0, 100, size=size, color=GOLD), color=GREY), align=P.LEFT)
    laps = page.area("turns").place(P.Readout(words("full turns", size), " ", number(X.floor(t / TAU + 1e-6), 0, 15, 0, size=size, color=GOLD),
                                              color=GREY), align=P.LEFT)
    rest = page.area("left").place(P.MathTex(rf"100 - 15 \cdot 2\pi", r"\approx", rf"{100 - turns * TAU:.2f}", font_size=size, color=GOLD),
                                   align=P.LEFT)
    ring = wound_circle(rim)
    scene.add(*ring[:3])
    unit = P.MathTex("1", font_size=46, color=INK).move_to(rim.xy(.5, .12))
    v = say(scene, "hund/ask", "So let's answer the calculator's strangest question: the sine of one hundred. One hundred of what? Of the "
            "only unit the circle knows. One hundred times its radius, walked along the rim.")
    scene.play(v, P.FadeIn(case, ring[3], dot, run_time=.6), P.FadeIn(ask, run_time=.7).at(v.cue("strangest")), P.Add(*walked),
               P.FadeIn(radius, unit, run_time=.6).at(v.cue("only unit")), P.FadeOut(unit, run_time=.4).at(v.cue("along")),
               P.Indicate(unit, scale_factor=1.4, color=INK).at(v.cue("its radius")), P.FadeIn(walk, laps, run_time=.7).at(v.cue("walked")))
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
    scene.play(P.FadeOut(case, ask[:5], done[5], walk, laps, rest, ring[3], *walked, dot, radius, across, up, run_time=.7))
    return scene


# ------------------------------------------------------------------------------ 10. what became of the ratio

def close():
    scene = new()
    rim, k, q, w = Rim(), P.ValueTracker(40 * DEG), P.ValueTracker(40), P.ValueTracker(0)
    t, a = k.value, q.value * DEG
    axes, ring, ticks, _ = wound_circle(rim, {})
    walk = [rim.radius(t), rim.across(t), rim.up(t), rim.point(t)]
    scene.add(axes, ring, ticks)

    corner = Rim(-6.0, -.9, 3.9)
    ratio = [corner.fill(a), corner.radius(a, 6), corner.across(a, 8), corner.up(a, 8)]
    fractions = []
    for side, color, x in (("opposite", CORAL, -5.5), ("adjacent", BLUE, -2.4)):
        eq = P.MathTex(rf"\frac{{\text{{{side}}}}}{{\text{{hypotenuse}}}}", font_size=48, color=INK).move_to((x, -2.6, 0))
        eq.select_tex(rf"\text{{{side}}}").set_color(color)
        fractions.append(eq)
    ask = words("where is the point?", 52).move_to((3.6, -2.6, 0))
    bare = rim.circle()
    free = P.Line(rim.thread(w.value, w.value), rim.thread(w.value + 12, w.value), color=GOLD, stroke_width=5)
    wound = rim.arc(0, w.value, width=5)
    knots = [rim.tick(j, w.value) for j in range(13)]
    marks = [rim.mark(j, str(j), w.value) for j in range(1, 11)]
    v = say(scene, "close/look", "Look back at how far this went. The triangle gave us two ratios, for angles between zero and ninety "
            "degrees. The circle kept those values, and asked a simpler question: where is the point? And the number line, wrapped "
            "around without stretching, gave every number a point.")
    scene.play(v, *rim.to(3.6, .75, 2.1, run_time=1.6),
               P.FadeIn(*ratio, run_time=.7).at(v.cue("how far")), P.FadeIn(*fractions, run_time=.7).at(v.cue("two ratios")),
               P.Sequential(P.Hold(), q.animate(run_time=(.8, 3)).set_value(12).at(v.cue("for angles")).until(v.cue("zero")),
                            q.animate(run_time=(1, 4)).set_value(80).until(v.cue("degrees") + .3), q.animate(run_time=1.2).set_value(40)),
               P.FadeIn(*walk, run_time=.7).at(v.cue("The circle")), P.FadeIn(ask, run_time=.6).at(v.cue("where")),
               P.Sequential(P.Hold(), k.animate(run_time=(3, 14), rate_func=P.linear).set_value(TAU + 40 * DEG).at(v.cue("kept")).until(v.cue("And the"))),
               P.FadeOut(*ratio, *fractions, ask, *walk, ring, ticks, run_time=.6).at(v.cue("And the")),
               P.FadeIn(bare, run_time=.6).at(v.cue("And the")),
               *(m.at(v.cue("And the")) for m in rim.to(-.4, -.5, 1.8, run_time=1.2)),
               P.FadeIn(free, *knots, *marks, run_time=.7).at(v.cue("number line")),
               P.Sequential(P.Hold(), P.Add(wound), w.animate(run_time=(3.5, 9)).set_value(TAU).at(v.cue("wrapped")).until(v.end + 1.2)))
    scene.wait(.4)

    pen, left, y, unit = 2.95, -7.3, rim.y, 1.55
    here = rim.at(t)
    floor = P.Line((left, y, 0), (pen, y, 0), color=DIM, stroke_width=2)
    past = [pen - unit * (X.mod(t, 1) + j) for j in range(7)]    # the whole numbers walked, running off with the wave
    whole = P.VGroup(*(P.Line((x, y - .09, 0.), (x, y + .09, 0.), color=GOLD, stroke_width=3) for x in past))
    wave = P.ParametricFunction(lambda x: (x, y + unit * X.sin(t + (x - pen) / unit), 0.), t_range=(left, pen), color=CORAL, stroke_width=6)
    level = P.DashedLine(here, (pen, here[1], 0.), color=CORAL, stroke_width=2, dash_length=.1)
    tip = P.Dot((pen, here[1], 0.), radius=.09, color=CORAL, z_index=3)
    scene.play(P.FadeOut(free, *knots, *marks, wound, bare, run_time=.6), P.FadeIn(ring, ticks, run_time=.6),
               *rim.to(4.95, .2, unit, run_time=1.4))

    # What repeats: each goes up and down, or to and fro, with the sine of the very t that the wave runs on.
    s = X.sin(t)
    px, py, lean = -4.6, -.75, .5 * s
    bob = (px + 1.75 * X.sin(lean), py - 1.75 * X.cos(lean), 0.)
    pendulum = [P.Line((px - .5, py, 0), (px + .5, py, 0), color=GREY, stroke_width=5),
                P.DashedLine((px, py, 0), (px, py - 2.1, 0), color=DIM, stroke_width=2, dash_length=.1),
                rod((px, py, 0.), bob, GREY, 4), P.Dot(bob, radius=.21, color=CORAL)]
    sea, bottom = -1.95 + .5 * s, -3.0
    tide = [P.Polygon((-1.6, bottom, 0.), (1.6, bottom, 0.), (1.6, sea, 0.), (-1.6, sea, 0.), stroke_width=0, color=DIM, fill_opacity=.6),
            rod((-1.6, sea, 0.), (1.6, sea, 0.), CORAL, 6),
            P.Polygon((-.95, sea + .24, 0.), (.15, sea + .24, 0.), (-.1, sea - .08, 0.), (-.7, sea - .08, 0.), stroke_width=0, color=INK, fill_opacity=1),
            rod((-.42, sea + .2, 0.), (-.42, sea + .95, 0.), INK, 4),
            P.Line((1.15, bottom, 0), (1.15, -.95, 0), color=GREY, stroke_width=4),
            *(P.Line((1.02, bottom + .3 * j, 0), (1.28, bottom + .3 * j, 0), color=GREY, stroke_width=3) for j in range(1, 7))]
    string = [P.ParametricFunction(lambda x: (x, -1.95 + .7 * s * X.sin(PI * (x - 3.1) / 3.), 0.), t_range=(3.1, 6.1), color=CORAL, stroke_width=5),
              P.Dot((3.1, -1.95, 0), radius=.1, color=GREY), P.Dot((6.1, -1.95, 0), radius=.1, color=GREY),
              P.DashedLine((3.1, -1.95, 0), (6.1, -1.95, 0), color=DIM, stroke_width=2, dash_length=.1)]
    names = [words(text, 42).move_to((x, -3.5, 0)) for text, x in (("a pendulum", px), ("the tides", 0), ("a string", 4.6))]
    final = tex("t", r"\;\longrightarrow\;", "(", r"\cos", "t", r",\;", r"\sin", "t", ")", size=84).move_to((0, -2.0, 0))
    v = say(scene, "close/waves", "And because the line goes round and round, the values return, again and again. That is why sine and "
            "cosine turn up wherever something repeats: in a swinging pendulum, in the tides, in the sound of a string.")
    last = say(scene, "close/last", "We met them as ratios in a triangle. A number line, wrapped around a circle, made them functions of "
               "any number.")
    scene.play(P.FadeIn(*walk, floor, whole, wave, level, tip, run_time=.8),
               k.animate(run_time=(16, 45), rate_func=P.linear).set_value(TAU + 40 * DEG + 28).until(last.end + 1.2),
               P.Sequential(v, P.Wait(.6), last),
               rim.ty.animate(run_time=1.5).set_value(1.75).at(v.cue("wherever")),
               P.FadeIn(*pendulum, names[0], run_time=.7).at(v.cue("in a swinging")),
               P.FadeIn(*tide, names[1], run_time=.7).at(v.cue("in the tides")),
               P.FadeIn(*string, names[2], run_time=.7).at(v.cue("in the sound")),
               P.FadeOut(*pendulum, *tide, *string, *names, run_time=.7).at(last.cue("in a triangle")),
               P.FadeIn(final, run_time=1).at(last.cue("A number") + .4))
    curtain(scene)
    return scene


film = P.Film(calculator, triangle, point, wrap, address, again, below, graph, ruler, hundred, close)

if __name__ == "__main__":
    P.run(film)
