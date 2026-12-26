"""Vectors in one dimension: a cart coasts at +6 m/s, its fan pushes it with -2 m/s^2, and the track draws what follows.

The world stands on a ruler, and the page below the ruler is a chart recorder: it slides down while the run lasts,
so what the cart leaves each second sinks and the way back never covers the way out. Everything that moves reads one
clock, `clock`, in seconds since the fan came on.
"""

import numpy as np

import palladion as P
from palladion import expr as X

V0, A, LAST = 6, -2, 6                            # m/s, m/s^2, and how many seconds are recorded
INK, PAPER, RED, BLUE, SUN = "#23304a", "#f7eed9", "#e2452b", "#2353c6", "#f0b13c"
M, AT0 = .8, -3.7                                 # one metre in the picture, and where 0 m is
S = .33                                           # one m/s (and one m/s^2) as an arrow's length
G, PAGE = 1.45, .9                                # heights: the rail, and the page's upper edge
PEN, ROW = .5, .64                                # where the pen writes, and what the page moves in a second
RIDE = 11.6                                       # seconds of coasting before the fan
SLOW, FAST, SWELL = .5, .94, 3                    # the clock's pace while coasting and in the run, and how long the change takes
CLOSE = 8.6                                       # the frame's width while we ride along
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

PLAIN = dict(fill_opacity=1, stroke_width=0)
ROUND = P.LineJointType.ROUND

P.set_theme(font="sans-serif", number_font="sans-serif")
scene = P.Scene(fps=60)
clock = P.ValueTracker(-RIDE)
wide = P.ValueTracker(0)                          # 0: beside the cart, 1: the whole picture
now = clock.value
again = P.ValueTracker(0)                         # 1 once the page is full and the cart runs a second time
written = X.where(again.value > 0, 99, now)
run = X.clip(written, 0, LAST)                    # how much of the page is written


def place(t):                                     # metres
    return V0 * t + X.where(t > 0, A * t * t / 2, 0)


def speed(t):
    return V0 + A * X.maximum(t, 0)


def lerp(a, b, s):
    return a + (b - a) * s


cart_x = AT0 + M * place(now)
cam_x = lerp(cart_x + 1.75, 0, wide.value)
scene.camera.frame.set(width=CLOSE)
scene.camera.frame.move_to((cam_x, lerp(G + 1.62, 0, wide.value), 0))


def arrow(x, y, length, color, thick=.075, head=(.3, .2), headed=1, opacity=1, rim=0, fill=None):
    """A flat arrow of a signed length; below a head's length it shrinks whole. `headed=0` is a bar: a minus sign."""
    h = X.maximum(head[0] * headed, 1e-3)
    tip = X.clip(length, -h, h)
    k = abs(tip) / h
    w, b, neck, end = thick * k, lerp(thick, head[1], headed) * k, x + length - tip, x + length
    corners = [(x, y + w, 0), (neck, y + w, 0), (neck, y + b, 0), (end, y + b * (1 - headed), 0),
               (end, y - b * (1 - headed), 0), (neck, y - b, 0), (neck, y - w, 0), (x, y - w, 0)]
    body = P.Polygon(*corners, fill_color=color if fill is None else fill, fill_opacity=opacity, stroke_color=color, stroke_width=4,
                     stroke_opacity=opacity, joint_type=ROUND)
    if not rim:
        return body
    edge = P.Polygon(*corners, fill_color=PAPER, fill_opacity=opacity, stroke_color=PAPER, stroke_width=rim,
                     stroke_opacity=opacity, joint_type=ROUND)
    return P.VGroup(edge, body)


def signed(value):
    return f"+{value}" if value > 0 else f"−{-value}" if value < 0 else "0"


def words(text, size, color=INK, **more):
    return P.Text(text, font="sans-serif", weight=P.BOLD, font_size=size, color=color, **more)  # lint: ok TEXT_PAST_FRAME[acceleration] the name rides in and out with the cart


# ---------------------------------------------------------------------------------------------- the world

rng = np.random.default_rng(11)


def layer(depth, *things):
    """Stands still in the world at 0 and goes with the camera at 1."""
    return P.VGroup(*things).shift((cam_x * depth, 0, 0))


def ridge(x0, x1, base, waves, color):
    xs = np.linspace(x0, x1, int((x1 - x0) * 9))
    ys = base + sum(a * np.sin(f * xs + p) for a, f, p in waves)
    return P.Polygon(*((x, y, 0) for x, y in zip(xs, ys)), (x1, G - .3, 0), (x0, G - .3, 0), fill_color=color, **PLAIN)


def round_tree(x, height, colors):
    r = height * .33
    trunk = P.Rectangle(width=.05 * height + .02, height=height * .6, fill_color="#4a6a5c", **PLAIN).move_to((x, G + .28 * height, 0))
    crown = P.Union(P.Circle(r).move_to((x, G + .7 * height, 0)), P.Circle(r * .72).move_to((x - r * .75, G + .56 * height, 0)),
                    P.Circle(r * .68).move_to((x + r * .8, G + .58 * height, 0)), fill_color=P.LinearGradient(*colors), **PLAIN)
    return P.VGroup(trunk, crown)


def poplar(x, height, colors):
    return P.Ellipse(width=height * .26, height=height, fill_color=P.LinearGradient(*colors), **PLAIN).move_to(
        (x, G + height * .48, 0))


def cloud(x, y, s):
    parts = [P.RoundedRectangle(corner_radius=.13 * s, width=1.9 * s, height=.26 * s).move_to((x, y, 0)),
             P.Circle(.3 * s).move_to((x - .25 * s, y + .18 * s, 0)), P.Circle(.22 * s).move_to((x + .3 * s, y + .12 * s, 0))]
    return P.Union(*parts, inner_radius=.06 * s, fill_color="#fffaf0", fill_opacity=.85, stroke_width=0)


sky = P.Rectangle(width=110, height=8, **PLAIN).move_to((-36, G + 3.6, 0))
sky.set_fill(P.LinearGradient({0: "#7fb9c4", .45: "#a9d0cb", .78: "#f3e3bd", 1: "#f9d9a4"}))
halo = P.Circle(2.4, fill_color=P.RadialGradient(("#fff3cf", .9), ("#fff3cf", 0)), **PLAIN)
disc = P.Circle(.55, fill_color="#fff8e4", **PLAIN)
sun = layer(.97, P.VGroup(halo, disc).move_to((3.3, G + 1.35, 0)))
SKIES = (-4.6, 2.33, .5), (1.2, 2.3, .6), (-1.4, 3.0, 1.1), (-6.4, 3.3, .9)
clouds = layer(.93, *(cloud(x, G + y, s).shift((-.03 * X.time(), 0, 0)) for x, y, s in SKIES))
far = layer(.86, ridge(-22, 9, G + .95, ((.28, .55, .4), (.14, 1.3, 2.), (.05, 3.1, 1.)), "#a5c3c2"))
mid = layer(.62, ridge(-34, 10, G + .55, ((.2, .7, 1.2), (.1, 1.7, .3)), "#86b0a0"))
near_hill = layer(.38, ridge(-50, 11, G + .28, ((.12, .8, 2.2), (.06, 1.9, 1.1)), "#639a86"))
GREENS = ("#4f8a74", "#2f6459"), ("#5a9478", "#366c5c"), ("#457c70", "#295850")
woods = []
x = -56.
while x < 9:
    kind, height = rng.integers(3), rng.uniform(.62, 1.05)
    colors = GREENS[rng.integers(3)]
    woods.append(poplar(x, height * 1.12, colors) if kind == 0 else round_tree(x, height, colors))
    x += rng.uniform(.7, 1.1) if rng.random() < .55 else rng.uniform(1.8, 3.2)
trees = layer(.24, *woods)

x0, x1 = -76, 14
bed = P.Rectangle(width=x1 - x0, height=G - PAGE, fill_color=INK, **PLAIN).move_to(((x0 + x1) / 2, (G + PAGE) / 2, 0))
rail = P.Rectangle(width=x1 - x0, height=.05, fill_color="#d8c79c", **PLAIN).move_to(((x0 + x1) / 2, G - .025, 0))
marks = P.VGroup()
for m in range(-int(V0 * RIDE) - 4, 14):          # from the first metre we see to the last
    at = AT0 + M * m
    even = m % 2 == 0
    marks.add(P.Rectangle(width=.03, height=.12 if even else .07, fill_color=PAPER, fill_opacity=.9 if even else .5,
                          stroke_width=0).move_to((at, G - .06 - (.06 if even else .035), 0)))
    if even:
        marks.add(words(f"{m} m".replace("-", "−") if m == 0 else f"{m}".replace("-", "−"), 17,
                        SUN if m == 0 else PAPER).move_to((at, PAGE + .17, 0)))
page = P.Rectangle(width=x1 - x0, height=9, fill_color=PAPER, **PLAIN).move_to(((x0 + x1) / 2, PAGE - 4.5, 0))
slot = P.Rectangle(width=x1 - x0, height=.3, fill_color=P.LinearGradient((INK, .32), (INK, 0)), **PLAIN).move_to(
    ((x0 + x1) / 2, PAGE - .15, 0))

# ---------------------------------------------------------------------------------------------- the cart

R = .17
spin = -(cart_x - AT0) / R


def wheel(x):
    rim = P.Circle(R, fill_color=INK, **PLAIN)
    tyre = P.Circle(R * .68, fill_color="#e9dcc0", **PLAIN)
    spokes = [P.Line((-R * .66, 0, 0), (R * .66, 0, 0), color=INK, stroke_width=3).rotate(k * P.PI / 3) for k in range(3)]
    return P.VGroup(rim, tyre, *spokes, P.Circle(R * .22, fill_color=INK, **PLAIN)).rotate(spin).shift((x, R, 0))


on = X.clip((now + .55) / .55, 0, 1)              # the fan comes up to speed just before 0
turned = X.where(now < 0, on * on * .55 / 2, .55 / 2 + now) * 2.6 * P.TAU
blade_h = X.maximum(.62 * abs(X.cos(turned)), .06)

deck = P.VGroup(P.RoundedRectangle(corner_radius=.06, width=1.24, height=.15, fill_color="#c9862a", **PLAIN).move_to((0, .3, 0)),
                P.RoundedRectangle(corner_radius=.05, width=1.36, height=.11, fill_color=SUN, **PLAIN).move_to((0, .42, 0)))
FAN = .84
post = P.Polygon((.33, .47, 0), (.53, .47, 0), (.46, FAN, 0), (.4, FAN, 0), fill_color=INK, **PLAIN)
motor = P.RoundedRectangle(corner_radius=.07, width=.27, height=.18, fill_color=INK, **PLAIN).move_to((.42, FAN, 0))
cage = P.Ellipse(width=.17, height=.72, stroke_color=INK, stroke_width=2.5, fill_color="#fffaf0",
                 fill_opacity=.25 + .3 * on).move_to((.62, FAN, 0))
blade = P.Ellipse(width=.07, height=blade_h, fill_color=INK, **PLAIN).move_to((.62, FAN, 0))
hub = P.Ellipse(width=.13, height=.13, fill_color=SUN, **PLAIN).move_to((.62, FAN, 0))

air = P.VGroup()
for k, (dy, late, size) in enumerate(((.27, 0, .34), (.14, .55, .46), (0, .2, .4), (-.13, .75, .5), (-.26, .4, .32))):
    phase = X.mod(turned / P.TAU * .62 + late, 1)
    start = .78 + 1.0 * phase
    air.add(P.Line((start, FAN + dy * (1 + .35 * phase), 0), (start + size * (.5 + .5 * phase), FAN + dy * (1.12 + .35 * phase), 0),
                   color="#fffaf0", stroke_width=4.5, cap_style=P.CapStyleType.ROUND,
                   stroke_opacity=.95 * on * X.sin(P.PI * phase)))

DUCK, WING, BEAK, SCARF = "#fffaf0", "#e6d9bf", "#eb9a2d", "#7b3b68"
duck_body = P.Union(P.Ellipse(width=.6, height=.36).move_to((-.2, .64, 0)), P.Circle(.15).move_to((-.03, .97, 0)),
                    P.RoundedRectangle(corner_radius=.06, width=.17, height=.3).move_to((-.05, .82, 0)),
                    P.Polygon((-.4, .6, 0), (-.6, .83, 0), (-.36, .78, 0)),
                    inner_radius=.06, fill_color=DUCK, **PLAIN)
wing = P.Ellipse(width=.3, height=.17, fill_color=WING, **PLAIN).rotate(.2).move_to((-.26, .66, 0))
beak = P.Polygon((.08, 1.0, 0), (.25, .955, 0), (.08, .91, 0), fill_color=BEAK, fill_opacity=1, stroke_color=BEAK,
                 stroke_width=3, joint_type=ROUND)
eye = P.Circle(.024, fill_color=INK, **PLAIN).move_to((.02, 1.0, 0))
wind = -speed(now) / V0                           # what the duck feels: against its own velocity
blow = X.clip(wind, -1, 1)
hang = X.sqrt(X.maximum(1 - blow * blow, 0))


def scarf_at(s):
    flutter = .05 * s * abs(blow) * X.sin(P.TAU * (1.25 * s - 2.2 * now))
    return (-.1 + .5 * s * blow, .835 - .3 * s * hang + flutter - .05 * s * abs(blow), 0)


scarf = P.ParametricFunction(scarf_at, t_range=(0, 1), stroke_color=SCARF, stroke_width=9, cap_style=P.CapStyleType.ROUND)
collar = P.RoundedRectangle(corner_radius=.04, width=.22, height=.085, fill_color=SCARF, **PLAIN).rotate(-.08).move_to((-.045, .835, 0))
shade = P.Ellipse(width=1.5, height=.07, fill_color="#0f1830", fill_opacity=.35, stroke_width=0).move_to((0, .0, 0))

duck = P.VGroup(duck_body, wing, eye, beak, scarf, collar).shift((-.07, 0, 0))
cart = P.VGroup(air, duck, deck, post, motor, cage, blade, hub, wheel(-.4), wheel(.4))
cart.shift((cart_x, G, 0))

# ---------------------------------------------------------------------------------------------- arrows on the cart

HIGH, LOW = G + 1.96, G + 1.47                    # the velocity's height, the acceleration's
FULL, BAR, OFF = V0 * S, .56, 1                   # an arrow, the sign it folds into, and how far that stands off
grow, fold, heat, pull, hop = (P.ValueTracker(0) for _ in range(5))
f = fold.value
v_len = speed(now) * S
tint = P.interpolate_color(INK, RED, heat.value)
thin = lerp(.075, .06, f)
right = arrow(cart_x + OFF * f, HIGH, lerp(v_len * grow.value, BAR, f), tint, thick=thin, headed=1 - f, rim=16)
left = arrow(cart_x - OFF * f, HIGH, -lerp(FULL * grow.value, BAR, f), INK, thick=thin, headed=1 - f, rim=16)
mid_x, up = cart_x + OFF + BAR / 2, BAR / 2 * X.clip(2 * f - 1, 0, 1)
bars = [P.RoundedRectangle(corner_radius=edge, width=.12 + 2 * edge, height=2 * up + 2 * edge, fill_color=color, stroke_width=0,
                           fill_opacity=X.where(up > 0, 1, 0)).move_to((mid_x, HIGH, 0)) for edge, color in ((.08, PAPER), (.02, tint))]
root = P.Dot((cart_x, HIGH, 0), radius=.1, color=INK, stroke_color=PAPER, stroke_width=5, fill_opacity=1 - f, stroke_opacity=1 - f)
way = {}
for name, sign in (("right", 1), ("left", -1)):
    way[name] = words(name, 24).move_to((sign * (OFF + BAR / 2), 0, 0))
    way[name].shift((cart_x, HIGH - .72 - way[name][-1].get_bottom()[1], 0))      # both end on a t: one baseline

# while the fan is off the acceleration is only announced: an outline, which fills as the fan comes on
hollow = P.interpolate_color(PAPER, BLUE, on)
live_a = arrow(cart_x, LOW, A * S * pull.value, BLUE, rim=16, fill=hollow)
root_a = P.Dot((cart_x, LOW, 0), radius=.1, color=INK, stroke_color=PAPER, stroke_width=5)
# the same arrow held against the velocity's tip: what each second will take from it
added = arrow(cart_x + v_len * hop.value, LOW + (HIGH + .35 - LOW) * hop.value, A * S, BLUE, thick=.05, head=(.22, .15), rim=14,
              opacity=X.clip(6 * hop.value, 0, 1))


def tag(name, value, unit, color, letters=PAPER, fill=None):
    number = P.DecimalNumber(value, num_decimal_places=1, include_sign=True, value_range=(-9, 9), font_size=23,
                             font="sans-serif", weight=P.BOLD, color=letters)
    text = P.Flex(words(name, 18, letters), number, words(unit, 18, letters), direction="row", gap=.1, align="baseline")
    pill = P.RoundedRectangle(corner_radius=.18, width=text.width + .32, height=.36, fill_color=fill or color, fill_opacity=1,
                              stroke_color=color, stroke_width=3)
    return P.Group(pill, text.move_to(pill))


tag_v = tag("velocity", speed(now), "m/s", RED)
tag_v.move_to((tag_v.width / 2 + .22, HIGH, 0)).shift((cart_x + X.maximum(v_len, 0), 0, 0))
tag_a = tag("acceleration", P.ValueTracker(A).value, "m/s²", BLUE, P.interpolate_color(BLUE, PAPER, X.clip((now + .3) / .1, 0, 1)), hollow)
tag_a.move_to((tag_a.width / 2 + .22, LOW, 0)).shift((cart_x, 0, 0))

# ---------------------------------------------------------------------------------------------- the page

both, beat = P.ValueTracker(0), P.ValueTracker(0)
show = {(what, half): P.ValueTracker(1) for what in "va" for half in ("out", "back")}


def row_y(k):
    return PEN - ROW * (run - k)


def said(k):                                      # 0 before second k, 1 a quarter of a second after it
    s = X.clip((written - k) / .28, 0, 1)
    return 1 - (1 - s) * (1 - s)


paper = P.VGroup(*(P.Line((AT0 + M * m, PAGE, 0), (AT0 + M * m, -5, 0), color=INK, stroke_width=1.5, stroke_opacity=.1)
                   for m in range(-2, 11, 2)),
                 *(P.Line((-6.3, y, 0), (4.3, y, 0), color=INK, stroke_width=1.5,
                          stroke_opacity=X.where(y < PAGE, X.where(y > -3.9, .1, 0), 0)) for y in map(row_y, range(-8, 8))))


def faded(opacity, *things):                      # one picture, so that an arrow's edge does not show through its middle
    return P.Layer(*things).set_opacity(opacity)


rows, stamps = P.VGroup(), P.VGroup()
for k in range(LAST + 1):
    v, at, y = V0 + A * k, AT0 + M * (V0 * k + A * k * k / 2), row_y(k)
    half = "out" if v > 0 else "back"
    seen = {what: X.maximum(show[what, "out"].value, show[what, "back"].value) if v == 0 else show[what, half].value
            for what in "va"}
    rows.add(P.Line((-6.3, y, 0), (4.3, y, 0), color=INK, stroke_width=1.5, stroke_opacity=.16 * said(k)),
             words(f"{k} s", 18).set_opacity(.7 * said(k)).move_to((-6.72, 0, 0)).shift((0, y, 0)))
    side = 1 if v >= 0 else -1
    label = words(signed(v), 25, RED).move_to((at + v * S + side * (.32 if v else .28), .01, 0))
    label.set_opacity(seen["v"] * said(k)).shift((0, y, 0))
    plate = P.Rectangle(width=label.width + .1, height=.3, fill_color=PAPER, fill_opacity=said(k), stroke_width=0).move_to(
        (label.get_center()[0], 0, 0)).shift((0, y, 0))
    rows.add(plate)
    wave = X.clip(beat.value * 2.6 - .25 * k, 0, 1)
    out = X.clip(both.value * 2.2 - .2 * k, 0, 1)
    stamps.add(faded(seen["a"] * X.where(out > 0, 1, 0),
                     arrow(at, y - .21, A * S * out * (1 + .35 * X.sin(P.PI * wave)), BLUE, thick=.035, head=(.17, .1))),
               *([faded(seen["v"] * said(k), arrow(at, y, v * S * said(k), RED, thick=.055, head=(.24, .15)))] if v else []), label,
               P.Dot((at, y, 0), radius=.08, color=INK).set_opacity(said(k)))


def trace(t):
    return AT0 + M * (V0 * t + A * t * t / 2), PEN - ROW * (run - t), 0


trail = P.ParametricFunction(lambda s: trace(s * run), t_range=(0, 1), stroke_color=INK, stroke_width=3.5)
# a marker pen follows the cart along the trail when it runs again
marker = P.ParametricFunction(lambda s: trace(s * again.value * X.clip(now, 0, LAST)), t_range=(0, 1), stroke_color=SUN, stroke_width=20,
                              stroke_opacity=X.where(again.value * now > 0, .55, 0))
here = P.Dot(trace(run * X.clip(now / LAST, 0, 1)), radius=.13, color=SUN, stroke_color=INK, stroke_width=4)
here.set_opacity(again.value * X.where(now > 0, 1, 0) * X.clip((LAST + .5 - now) / .5, 0, 1))
pen = P.VGroup(P.Line((0, PAGE, 0), (0, PEN, 0), color=INK, stroke_width=4), P.Dot((0, PEN, 0), radius=.08, color=INK))
pen.shift((AT0 + M * place(run), 0, 0))

notes = {}
for half, first, big, small, signs in (("out", 0, "slows down", "opposite signs", (1, -1)), ("back", 4, "speeds up", "same sign", (-1, -1))):
    low, high = (PEN - ROW * (LAST - k) for k in (first, first + 2))
    middle = (low + high) / 2
    left_edge, line = 4.8, []
    for (text, y) in ((words(big, 25), middle - .13), (P.Text(small, font="sans-serif", font_size=20, color=INK), middle - .5)):
        line.append(text.shift((left_edge - text.get_left()[0], y - text[0].get_bottom()[1], 0)))
    pair = [arrow(left_edge + .04 + .8 * n + (.62 if s < 0 else 0), middle + .36, s * .62, c, thick=.05, head=(.2, .13))
            for n, (s, c) in enumerate(zip(signs, (RED, BLUE)))]
    bar = P.Line((4.55, low - .3, 0), (4.55, high + .16, 0), color=INK, stroke_width=4, cap_style=P.CapStyleType.ROUND)
    notes[half] = P.Layer(bar, *pair, *line)

# the last word: "- means slowing down", and then the minus sign, once more, opens into the arrow it was
unfold = P.ValueTracker(0)
u = unfold.value
SKY, TEXT, GAP, DASH, LONG = G + 1.64, 42, .3, .56, 1.6
means = P.Text("means", font="sans-serif", font_size=TEXT, color=INK)
slower, leftward = words("slowing down", TEXT), words("left", TEXT)
x_dash = -(DASH + means.width + LONG + leftward.width + 3 * GAP) / 2 - .5
x_means = x_dash + DASH + GAP
x_said = x_means + means.width + GAP
for text, x in ((means, x_means), (slower, x_said), (leftward, x_said + LONG + GAP)):    # on one line, whatever hangs below it
    text.shift((x - text.get_left()[0], SKY - .19 - text[0].get_bottom()[1], 0))
minus = arrow(x_dash, SKY, DASH, BLUE, thick=.07, headed=0, rim=18)
opening = arrow(lerp(x_dash + DASH, x_said + LONG, u), SKY + 2.2 * u * (1 - u), -lerp(DASH, LONG, u), BLUE, thick=lerp(.07, .085, u), head=(.38, .25),
                headed=X.clip(2 * u - .8, 0, 1), rim=18, opacity=X.where(u > 0, 1, 0))
strike = P.Line((slower.get_left()[0] - .12, SKY, 0), (slower.get_right()[0] + .12, SKY, 0), color=RED, stroke_width=10,
                cap_style=P.CapStyleType.ROUND)

# ---------------------------------------------------------------------------------------------- what is said

scene.add(sky, sun, clouds, far, mid, near_hill, trees, page, paper, rows, marker, trail, stamps, here, slot,
          bed, rail, marks, shade.shift((cart_x, G, 0)), cart)

run_voice = scene.narrate(
    "run", "On a straight track, a vector has only two ways to point. So its whole direction fits in one sign: plus for right, "
    "minus for left. This cart rolls right. Velocity: plus six meters per second. Its fan will push left. Acceleration: minus two. "
    "So each second adds minus two. Switch it on. Plus six. Plus four. Plus two. Zero. Minus two. Minus four. Minus six.", **VOICE)
start, stop = run_voice.cue("Plus six", 2) + .2, run_voice.cue("Minus six") + .25


def quicken(s):                                   # from the slow pace to the fast one
    return (SLOW * s + (FAST - SLOW) * s * s / 2) / ((SLOW + FAST) / 2)


pull_out = dict(run_time=3.4, rate_func=P.smooth)
cue = run_voice.cue
scene.play(
    run_voice,
    P.Sequential(clock.animate(run_time=(4, 40), rate_func=P.linear).set_value(-SWELL * (SLOW + FAST) / 2).until(start - SWELL),
                 clock.animate(run_time=SWELL, rate_func=quicken).set_value(0),
                 clock.animate(run_time=(4, 14), rate_func=P.linear).set_value(LAST).until(stop),
                 clock.animate(run_time=1.4, rate_func=P.linear).set_value(LAST + 1.4)),
    P.Sequential(P.Add(bars[0], right, left, bars[1], root).at(cue("two ways") - .1),
                 grow.animate(run_time=.7, rate_func=P.ease_out_back).set_value(1),
                 fold.animate(run_time=.8).set_value(1).at(cue("one sign") - .2),
                 P.FadeIn(way["right"], shift=.1 * P.DOWN, run_time=.4).at(cue("plus for right")),
                 P.FadeIn(way["left"], shift=.1 * P.DOWN, run_time=.4).at(cue("minus for left")),
                 P.FadeOut(left, way["left"], run_time=.4).at(cue("This cart")),
                 P.Parallel(P.FadeOut(way["right"], run_time=.3), fold.animate(run_time=.7).set_value(0),
                            heat.animate(run_time=.7).set_value(1)).at(cue("rolls right")),
                 P.FadeIn(tag_v, run_time=.4).at(cue("Velocity")),
                 P.Add(live_a, root_a).at(cue("push left")),
                 pull.animate(run_time=.7, rate_func=P.ease_out_back).set_value(1),
                 P.FadeIn(tag_a, run_time=.4).at(cue("Acceleration")),
                 P.Add(added).at(cue("each second")), hop.animate(run_time=.8).set_value(1),
                 P.FadeOut(added, run_time=.3).at(start - .5),
                 P.Add(pen).at(start), P.FadeOut(pen, run_time=.4).at(stop + .4)),
    P.Sequential(P.Parallel(wide.animate(**pull_out).set_value(1),
                            scene.camera.frame.animate(**pull_out).set(width=P.config.frame_width)).at(cue("Switch it on") - .9)))


def half_only(what, half, away=.14, **more):
    other = "back" if half == "out" else "out"
    return [show[w, half].animate(**more).set_value(1) for w in what] + [show[w, other].animate(**more).set_value(away) for w in what]


read = scene.narrate("read", "Now watch it again, and read the trail from the bottom. On the way out, the two arrows oppose each other, "
                     "and the cart slows down. On the way back, they point the same way, and the cart speeds up.", **VOICE)
again.set_value(1)
clock.set_value(-2.1)                             # far enough out that the names come in with the cart
scene.play(
    read,
    P.Sequential(clock.animate(run_time=(1, 9), rate_func=P.linear).set_value(0).until(read.cue("On the way out")),
                 clock.animate(run_time=(2, 9), rate_func=P.linear).set_value(LAST / 2).until(read.cue("On the way back") + .2),
                 clock.animate(run_time=5, rate_func=P.linear).set_value(LAST + 1.4)),
    P.Sequential(P.Parallel(*half_only("va", "out", run_time=.5)).at(read.cue("On the way out")),
                 both.animate(run_time=1.2).set_value(1).at(read.cue("two arrows")),
                 P.FadeIn(notes["out"], run_time=.5).at(read.cue("slows down") - .2),
                 P.Parallel(*half_only("va", "back", run_time=.5), notes["out"].animate(run_time=.5).set_opacity(.3)).at(read.cue("On the way back")),
                 P.FadeIn(notes["back"], run_time=.5).at(read.cue("speeds up") - .2)))

moral = scene.narrate("moral", "The acceleration never changed. So minus doesn't mean slowing down. It means left.", **VOICE)
scene.play(
    moral,
    P.Sequential(P.Parallel(show["a", "out"].animate(run_time=.5).set_value(1), show["v", "back"].animate(run_time=.5).set_value(.14),
                            notes["back"].animate(run_time=.5).set_opacity(.3)).at(moral.cue("acceleration")),
                 beat.animate(run_time=1.4, rate_func=P.linear).set_value(1),
                 P.FadeIn(minus, run_time=.4).at(moral.cue("minus")),
                 P.FadeIn(means, run_time=.35).at(moral.cue("mean")),
                 P.FadeIn(slower, run_time=.35).at(moral.cue("slowing") + .1),
                 P.Create(strike, run_time=.4),
                 P.Parallel(P.FadeOut(slower, strike, run_time=.3), P.Add(opening),
                            unfold.animate(run_time=.9, rate_func=P.smooth).set_value(1)).at(moral.cue("It means") - .15),
                 P.Parallel(*(t.animate(run_time=.6).set_value(1) for t in show.values()),
                            *(n.animate(run_time=.6).set_opacity(1) for n in notes.values()))),
    P.Sequential(P.FadeIn(leftward, run_time=.4).at(moral.cue("left") - .1)))
scene.wait(1.5)

if __name__ == "__main__":
    P.run(scene)
