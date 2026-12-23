"""Angle, angular speed, angular acceleration: one wheel, and strips as long as what it turns.

A strip of gold lies on the rim for as far as the wheel has turned. Straightened, it stands on a chart
as a bar of the same length, so nothing is rescaled between the wheel and the chart: one radius of
strip is one radian on both.

    turn    the radius itself, laid along the rim, is the unit; a full turn takes 6.28 of them
    steady  the strip of each second, straightened: equal bars, and a level line (speed)
    push    the same with the wheel pushed: each bar is the last one and the same piece more (acceleration)
    run     the wheel speeds up, holds and slows down, beside the three curves of it and their values

Every part has a clock of its own, in seconds from its start, and `scene.play` runs them in turn: to
lengthen a part, or to change a speed, change its number below. `steady` and `push` are laid out for up
to one turn each, and for a card 2 rad high: SPEED to 1.2, PUSH to 0.4.
"""

import math

import palladion as P
from palladion import expr as X

# ---------------------------------------------------------------- what the wheel does
SECONDS = 5                 # counted in `steady` and in `push`
SPEED = 1.0                 # rad/s, in `steady`
PUSH = 0.4                  # rad/s each second, in `push`
RUN, TURNS = 3.0, 3         # `run`: seconds for each of its three phases, and full turns in all
RUN_PUSH = TURNS * P.TAU / (2 * RUN**2)

# ---------------------------------------------------------------- paper, ink and one colour for each quantity
PAPER, DOTS, CARD, RULE = "#F3E9D6", "#DFD0B3", "#FCF8EE", "#E4DAC4"
INK, FACE, BLADE, GROOVE, MUTED = "#1B2A41", "#22344F", "#2A3F5F", "#121D2F", "#7C8597"
GOLD, PALE_GOLD, DEEP_GOLD, WORN_GOLD = "#F5A524", "#FFC765", "#D98200", "#3A4A63"
TEAL, RED = "#0E9384", "#E5482D"

# ---------------------------------------------------------------- the wheel and the chart, in units of the frame
R = 2.6                     # radius of the middle of the groove: one radian of strip, anywhere
WIDE = 0.40                 # width of a strip
GROOVE_IN, GROOVE_OUT, RIM, HUB = R - .25, R + .25, 3.1, .36
LEFT, RIGHT, BOTTOM, TOP = 3.8, 10.9, -3.72, 3.72               # the card
X0, PITCH, Y0 = 5.05, 1.06, -2.72                               # its chart: 0 s, one second, 0 rad
SHADOW = (.09, -.11)


# ---------------------------------------------------------------- small tools
def part(t, start, length, rate=P.ease_in_out_cubic):
    """How far along something is that starts at `start` and takes `length`: 0 before it, 1 after."""
    return rate(X.minimum(X.maximum((t - start) / length, 0), 1))


def clip(v, low, high):
    return X.minimum(X.maximum(v, low), high)


def mix(a, b, k):
    return a + (b - a) * k


def on_rim(r, a):
    return (r * X.cos(a), r * X.sin(a), 0.)


def strip(at, heading, bend, start, end, color, width=WIDE, **style):
    """A strip whose middle leaves `at` towards `heading` and turns by `bend` for each unit of its length,
    drawn from `start` to `end` of that length."""
    def middle(u):
        s = start + (end - start) * u
        half = bend * s / 2 + 1e-6
        chord = s * X.sin(half) / half
        return (at[0] + chord * X.cos(heading + half), at[1] + chord * X.sin(heading + half), 0.)
    return P.ParametricFunction(middle, t_range=(0, 1), color=color, stroke_width=100 * width, **style)


def lifted(at, heading, bend, start, end, color, lift, z, visible=1, over_bead=True, **style):
    """A strip and its shadow, which falls further away the higher the strip is over the page. Lying, it is under the arm and the
    bead; as soon as it lifts it is over the arm, and well up, away from where the bead was, over the bead too."""
    under = (at[0] + SHADOW[0] * lift * 1.6, at[1] + SHADOW[1] * lift * 1.6)
    pair = [strip(under, heading, bend, start, end, INK, stroke_opacity=.20 * clip(lift * 4, 0, 1), **style),
            strip(at, heading, bend, start, end, color, **style)]
    for i, drawn in enumerate(pair):
        drawn.node.z_index = X.where(lift > .5, 50 if over_bead else 35, X.where(lift > .02, 35, z)) + i
        drawn.node.visible = visible
    return pair


def round_ends(name, a, b, color, radius, opacity, z=26):
    return [P.Dot(p, radius=radius, color=color, z_index=z, key=f"{name}.end{i}").set_opacity(opacity) for i, p in enumerate((a, b))]


scene = P.Scene(fps=60, background=PAPER)
c1, c2, c3, c4 = (P.ValueTracker(0, key=f"clock{i}") for i in range(1, 5))
t1, t2, t3, t4 = c1.value, c2.value, c3.value, c4.value

# ---------------------------------------------------------------- the score: when things happen, by each part's clock
TURN = dict(first=(.8, 1.7), radius=(3.0, .7), bend=(4.0, 1.6), rest=(6.5, 3.6), clear=(11.7, 1.2), ready=13.5)
back, launch = SPEED / 2, 1.0                                   # it draws back, then runs up to its speed in 1 s
FLIGHT = .95                                                    # a strip's way from the rim to the chart
stop2 = 2 * (P.TAU * math.ceil(SPEED * SECONDS / P.TAU) - SPEED * SECONDS) / SPEED     # seconds to rest at 0 again
STEADY = dict(line=(SECONDS + FLIGHT + .1, 1.0), clear=(SECONDS + 3.9, .7), length=SECONDS + 4.7)
START3 = .5
swept3 = PUSH * SECONDS**2 / 2
stop3 = 2 * (P.TAU * math.ceil(swept3 / P.TAU) - swept3) / (PUSH * SECONDS)

# ---------------------------------------------------------------- the angle of the wheel, through all parts
theta1 = part(t1, *TURN["first"]) + (P.TAU - 1) * part(t1, *TURN["rest"], rate=P.ease_in_out_sine)
up = clip(t1 - (TURN["ready"] - launch), 0, launch)
windback = back * part(t1, TURN["clear"][0], .75, rate=P.ease_in_out_sine)
windup = SPEED * up**2 / (2 * launch) - windback
brake2 = clip(t2 - SECONDS, 0, stop2)
theta2 = SPEED * (clip(t2, 0, SECONDS) + brake2 - brake2**2 / (2 * stop2))
s3 = clip(t3 - START3, 0, SECONDS)
brake3 = clip(t3 - START3 - SECONDS, 0, stop3)
theta3 = PUSH * s3**2 / 2 + PUSH * SECONDS * (brake3 - brake3**2 / (2 * stop3))
START4 = 2.0
s4 = clip(t4 - START4, 0, 3 * RUN)
gain, loss = clip(s4, 0, RUN), clip(s4 - 2 * RUN, 0, RUN)
omega4 = RUN_PUSH * (gain - loss)
theta4 = RUN_PUSH * (gain**2 / 2 + RUN * clip(s4 - RUN, 0, 2 * RUN) - loss**2 / 2)
theta = theta1 + windup + theta2 + theta3 + theta4

# ---------------------------------------------------------------- the page and the wheel
dots = P.Polygram(*[[(x - .018, y, 0), (x, y - .018, 0), (x + .018, y, 0), (x, y + .018, 0)]
                    for x in [i * .5 for i in range(-14, 28)] for y in [j * .5 for j in range(-9, 10)]],
                  color=DOTS, fill_opacity=1, stroke_width=0, z_index=-20, key="dots")
ground = [P.Circle(RIM, color=INK, fill_opacity=.16, stroke_width=0, z_index=-10, key="wheel.shadow").shift((.17, -.2, 0)),
          P.Circle(RIM, color=CARD, fill_opacity=1, stroke_width=0, z_index=-9, key="bezel"),
          P.Circle(GROOVE_OUT + .03, color=INK, fill_opacity=1, stroke_width=0, z_index=-8, key="wheel"),
          P.Circle(R, color=GROOVE, stroke_width=100 * (GROOVE_OUT - GROOVE_IN), z_index=-7, key="groove"),
          P.Circle(GROOVE_IN - .04, color=FACE, fill_opacity=1, stroke_width=0, z_index=-6, key="face")]


def blade(k, n=11, steps=18):
    """A curved blade of the face, so that the eye sees it turn."""
    a = k * P.TAU / n
    r = [HUB + .1 + (GROOVE_IN - .16 - HUB - .1) * i / steps for i in range(steps + 1)]
    lean = [.62 * (q / GROOVE_IN)**1.5 for q in r]
    edge = [(q * math.cos(a - b), q * math.sin(a - b), 0) for q, b in zip(r, lean)]
    crown = [(r[-1] * math.cos(q), r[-1] * math.sin(q), 0) for q in [a - lean[-1] + .5 * P.TAU / n * i / 8 for i in range(1, 8)]]
    other = [(q * math.cos(a - b + .5 * P.TAU / n), q * math.sin(a - b + .5 * P.TAU / n), 0) for q, b in zip(r, lean)]
    return edge + crown + other[::-1]


blades = P.Polygram(*[blade(k) for k in range(11)], color=BLADE, fill_opacity=1, stroke_width=0, z_index=-5, key="blades")
blades.node.angle = theta
fine = P.VGroup(*[P.Line((2.92 * math.cos(a), 2.92 * math.sin(a), 0), (3.0 * math.cos(a), 3.0 * math.sin(a), 0), color=MUTED,
                         stroke_width=1.6, z_index=-4) for a in [.1 * i for i in range(63)]])
zero = P.Line((HUB, 0, 0), (RIM, 0, 0), color=MUTED, stroke_width=2.5, z_index=-3, key="zero")
arm = [P.Line(on_rim(HUB, theta), on_rim(GROOVE_IN + .02, theta), color=PAPER, stroke_width=6, z_index=30, key="arm"),
       P.Circle(HUB, color=PAPER, fill_opacity=1, stroke_width=0, z_index=31, key="hub"),
       P.Circle(.11, color=INK, fill_opacity=1, stroke_width=0, z_index=32, key="pin")]
bead = [P.Dot(on_rim(R, theta), radius=.215, color=INK, z_index=40, key="bead.edge"),
        P.Dot(on_rim(R, theta), radius=.165, color=PAPER, z_index=41, key="bead")]
scene.add(dots, *ground, blades, fine, zero, *arm, *bead)

# ---------------------------------------------------------------- 1. the angle, and the radius as its unit
tail = P.TAU * part(t1, *TURN["clear"])                         # what clears the picture runs round after it
reach = theta1 - windback                                       # as far as the arm: no gold ahead of it when it draws back
landed = TURN["bend"][0] + TURN["bend"][1]                      # when the radius has become the first arc
for k in range(math.ceil(P.TAU)):
    low, high = X.maximum(k, tail), clip(reach, k, k + 1)
    span = X.maximum(high - low, 0)
    wedge, laid = ((PALE_GOLD, GOLD), (GOLD, PALE_GOLD))[k % 2]
    scene.add(P.AnnularSector(inner_radius=0, outer_radius=GROOVE_IN - .04, start_angle=low, angle=span, color=wedge,
                              fill_opacity=1, stroke_width=0, z_index=-2, key=f"wedge{k}"))
    if k:                                                       # the first strip is the radius itself, below
        scene.add(P.Arc(radius=R, start_angle=low, angle=span, color=laid, stroke_width=100 * WIDE, z_index=2, key=f"laid{k}"))
        pop = part(theta1, k - .05, .3, rate=P.ease_out_back) if k > 1 else part(t1, landed - .1, .35, rate=P.ease_out_back)
        scene.add(P.Line(on_rim(RIM - .23, k), on_rim(RIM - .23 + .27 * pop, k), color=INK, stroke_width=5, z_index=5,
                         stroke_opacity=clip(pop * 3, 0, 1), key=f"tick{k}"),
                  P.MathTex(str(k), font_size=36, color=INK, key=f"rad{k}").move_to(on_rim(RIM + .3, k)).set_opacity(clip(pop, 0, 1)))

out, swing = part(t1, *TURN["radius"]), part(t1, TURN["bend"][0], .8 * TURN["bend"][1])
curl = part(t1, TURN["bend"][0] + .3 * TURN["bend"][1], .7 * TURN["bend"][1])
scene.add(*lifted((R, 0.), mix(P.PI, P.PI / 2, swing), curl / R, X.maximum(R * (1 - out), clip(tail * R, 0, R)), R, GOLD,
                  clip(4 * swing * (1 - curl), 0, 1), 18, over_bead=False))
half = X.maximum(clip(theta1, 0, 1) / 2, .2)
scene.add(P.MathTex(r"\theta", font_size=84, color=INK, z_index=3, key="theta").move_to(on_rim(1.45, half))
          .set_opacity(part(t1, 1.3, .6) * (1 - part(t1, TURN["clear"][0], .3))))

NOTE = 4.55
name1 = P.Text("angle", font_size=72, color=INK, key="angle")
name1.move_to((NOTE + name1.width / 2, .95, 0))
reading = P.VGroup(P.MathTex(r"\theta", "=", font_size=80, color=INK),
                   P.DecimalNumber(theta1, num_decimal_places=2, value_range=(0, 9), font_size=80, color=INK),
                   P.MathTex(r"\text{rad}", font_size=66, color=INK)).arrange(P.RIGHT, buff=.28)
reading[0][0].set_color(DEEP_GOLD)
reading.move_to((NOTE + reading.width / 2, -.35, 0))
whole = P.MathTex(r"\text{one turn} = 2\pi\ \text{rad}", font_size=54, color=MUTED, key="whole")
whole.move_to((NOTE + whole.width / 2, -1.6, 0))


# ---------------------------------------------------------------- the card, and the chart of 2 and 3
def on_chart(second, rad):
    return (X0 + PITCH * second, Y0 + R * rad, 0.)


def small(text, at, align=None, color=MUTED):
    m = P.MathTex(text, font_size=30, color=color)
    return m.move_to(at) if align is None else m.move_to(at, aligned_edge=align)


paper = [P.RoundedRectangle(corner_radius=.2, width=RIGHT - LEFT, height=TOP - BOTTOM, color=c, fill_opacity=o, stroke_width=0, z_index=z)
         .move_to(((LEFT + RIGHT) / 2 + dx, (TOP + BOTTOM) / 2 + dy, 0)) for c, o, z, dx, dy in ((INK, .16, -12, .14, -.16), (CARD, 1, -11, 0, 0))]
grid = [P.Line(on_chart(0, v), on_chart(SECONDS + .1, v), color=RULE, stroke_width=3, z_index=-3) for v in (.5, 1, 1.5, 2)]
grid += [small(rf"{v}\ \text{{rad}}", on_chart(-.16, v), P.RIGHT) for v in (1, 2)]
axis = [P.Line(on_chart(-.06, 0), on_chart(SECONDS + .1, 0), color=INK, stroke_width=4, z_index=25)]
axis += [P.Line(on_chart(k, 0), (on_chart(k, 0)[0], Y0 - .1, 0), color=INK, stroke_width=3, z_index=25) for k in range(SECONDS + 1)]
axis += [small(str(k), (on_chart(k, 0)[0], Y0 - .36, 0)) for k in range(SECONDS)]
axis += [small(rf"{SECONDS}\ \text{{s}}", (on_chart(SECONDS, 0)[0] + .1, Y0 - .36, 0))]
card = P.VGroup(*paper)
chart = P.VGroup(*grid, *axis)


def heading(words, symbol, value, unit, color, at, edge, size):
    """The title of a chart, and what the chart comes to, in the room its bars leave."""
    name = P.Text(words, font_size=44, color=INK)
    name.move_to((LEFT + .45, TOP - .58, 0), aligned_edge=P.LEFT)
    found = P.MathTex(symbol, f"= {value:g}", rf"\ \text{{{unit[0]}}}{unit[1]}", font_size=size, color=INK)
    found[0].set_color(color)
    return name, found.move_to(at, aligned_edge=edge)


# ---------------------------------------------------------------- 2 and 3. the strip of each second, on the rim and then on the chart
def seconds(t, swept, begin, clear, key, there, wipe, sink=0, hidden=0):
    """Paints the rim for each second of `t` from `begin` on, `swept` being the angles at its ends, and stands each second's strip on the
    chart. What it has more than the strip before it is red. `there`: how far the chart's playhead has come on, which goes
    at `clear`; `wipe`: the angle up to which the rim is clean again; `sink`: how far the bars have sunk; `hidden`: 1 once they are gone."""
    for k, (a, b) in enumerate(zip(swept, swept[1:])):
        up = begin + k + 1                                      # the second is over, and its strip lifts off
        before = min(b - a, a - swept[k - 1]) if k else b - a   # as long as the strip before it
        go = part(t, up, FLIGHT)
        straight = part(t, up, .7 * FLIGHT)
        x, y, _ = on_chart(k + .5, 0)
        at = (mix(R * math.cos(a), x, go), mix(R * math.sin(a), y, go) + .7 * go * (1 - go))
        turn = mix(a + P.PI / 2, P.PI / 2 if a < P.PI else 5 * P.PI / 2, go)
        painted = R * (wheel_in(t, begin) - a) * (1 - sink)
        lift = clip(5 * go * (1 - go), 0, 1)
        there_is = X.where(t > begin + k, X.where(X.maximum(sink, hidden) < 1, 1, 0), 0)
        style = dict(at=at, heading=turn, bend=(1 - straight) / R, lift=lift, z=20, visible=there_is)
        scene.add(P.Arc(radius=R, start_angle=X.maximum(a + .012, wipe), angle=X.maximum(b - X.maximum(a + .012, wipe), 0),
                        color=WORN_GOLD, stroke_width=100 * WIDE, z_index=1, stroke_opacity=X.where(t > up, 1, 0), key=f"{key}.worn{k}"))
        scene.add(*lifted(start=.03 * (1 - go), end=clip(painted, .03 * (1 - go), R * before), color=GOLD, **style))
        if b - a - before > 1e-9:
            scene.add(*lifted(start=R * before, end=clip(painted, R * before, R * (b - a)), color=RED, **style))
    for k, a in enumerate(swept):                               # each second is struck at the bead
        ring = part(t, begin + k, .6, rate=P.ease_out_cubic)
        scene.add(P.Circle(.2 + .5 * ring, color=INK, stroke_width=5, z_index=39,
                           stroke_opacity=X.where(t > begin + k, .8 * (1 - ring), 0), key=f"{key}.beat{k}").move_to(on_rim(R, a)))
    now = on_chart(clip(t - begin, 0, SECONDS), 0)
    shown = there * (1 - part(t, clear, .4))
    scene.add(P.Dot(now, radius=.15, color=INK, z_index=27, key=f"{key}.now.edge").set_opacity(shown),
              P.Dot(now, radius=.105, color=PAPER, z_index=28, key=f"{key}.now").set_opacity(shown))


def wheel_in(t, begin):
    s = clip(t - begin, 0, SECONDS)
    return SPEED * s if t is t2 else PUSH * s**2 / 2


swept2 = [SPEED * k for k in range(SECONDS + 1)]
seconds(t2, swept2, 0, STEADY["clear"][0], "second2", part(t1, TURN["ready"] - .5, .4), wipe=part(t2, STEADY["clear"][0], .9) * P.TAU,
        sink=part(t2, *STEADY["clear"]))
level = part(t2, *STEADY["line"]) * SECONDS
scene.add(P.Line(on_chart(0, SPEED), on_chart(level, SPEED), color=TEAL, stroke_width=10, z_index=26, key="level")
          .set_opacity(X.where(level > 0, 1 - part(t2, *STEADY["clear"]), 0)))
scene.add(*round_ends("level", on_chart(0, SPEED), on_chart(level, SPEED), TEAL, .05, X.where(level > 0, 1 - part(t2, *STEADY["clear"]), 0)))
name2, found2 = heading("angular speed", r"\omega", SPEED, ("rad/s", ""), TEAL, on_chart(SECONDS / 2, .5 * math.ceil(2 * SPEED) + .26), P.ORIGIN, 64)

swept = [PUSH * k**2 / 2 for k in range(SECONDS + 1)]
PUSHED = dict(line=(START3 + SECONDS + FLIGHT + .75, 1.1), join=(START3 + SECONDS + FLIGHT + 2.3, 1.1), length=START3 + SECONDS + FLIGHT + 5.4)
join = part(t3, PUSHED["join"][0] + .15, PUSHED["join"][1])     # the bars close up into the area under the line
wipe3 = part(t4, .1, .9) * P.TAU
seconds(t3, swept, START3, PUSHED["join"][0], "second3", part(t3, 0, .4), wipe=wipe3, hidden=X.where(t3 > PUSHED["join"][0] + .16, 1, 0))
for k, (a, b) in enumerate(zip(swept, swept[1:])):              # and that area is the angle turned, which lies on the rim again
    low = X.maximum(a + .012, wipe3)
    scene.add(P.Arc(radius=R, start_angle=low, angle=X.maximum(X.minimum(b, swept[-1] * join) - low, 0), color=GOLD,
                    stroke_width=100 * WIDE, z_index=2, key=f"again{k}"))
rise = part(t3, *PUSHED["line"]) * SECONDS                      # the line through the middles of the tops: the speed at every moment
for k in range(1, SECONDS):
    more = part(t3, START3 + k + 1 + FLIGHT, .4, rate=P.ease_out_back)
    seen = clip(more, 0, 1) * (1 - part(rise, k - .5, .4))      # until the line comes by, which says the same
    x, y, _ = on_chart(k + .5, PUSH * k)
    scene.add(P.DashedLine((x - PITCH + WIDE / 2 + .05, y - R * PUSH / 2, 0), (x - WIDE / 2 - .03, y - R * PUSH / 2, 0), color=MUTED,
                           stroke_width=3.5, dash_length=.09, z_index=19, key=f"was{k}").set_opacity(seen),
              P.MathTex(f"+{PUSH:g}", font_size=38, color=RED, z_index=24, key=f"more{k}")
              .move_to((x - .68 + .1 * (1 - more), y - .02, 0)).set_opacity(seen))
name3, found3 = heading("angular acceleration", r"\alpha", PUSH, ("rad/s", "^2"), RED, on_chart(.12, 1.75), P.LEFT, 50)

# ---------------------------------------------------------------- 4. the run: the bands of the three curves
BANDS = {"angle": (2.32, r"\theta", DEEP_GOLD, "#FBEFD2", ["angle"]),
         "speed": (0., r"\omega", TEAL, "#DFF0EA", ["angular", "speed"]),
         "push": (-2.32, r"\alpha", RED, "#FBE4DB", ["angular", "acceleration"])}
TALL, FROM, TO = 2.12, 7.0, 10.25                               # of a band, and where its curve runs
settle = part(t4, .2, 1.05)                                     # what was the whole chart becomes the first phase of the run


def on_band(name, second, share):
    """A point of a band's curve: seconds of the run, and the share (-1 to 1 for the push) of the most it reaches."""
    y = BANDS[name][0]
    low, high = (y, y + .68) if name == "push" else (y - .78, y + .78)
    return (FROM + (TO - FROM) * second / (3 * RUN), low + (high - low) * share, 0.)


def moving(second, rad):
    """A point of the chart of `push` on its way into the band of the speed."""
    a, b = on_chart(second, rad), on_band("speed", second * RUN / SECONDS, rad / (PUSH * SECONDS))
    return (mix(a[0], b[0], settle), mix(a[1], b[1], settle), 0.)


begun = part(t4, START4, .5)
marked = begun * (1 - part(t4, START4 + 3 * RUN + .3, .5))              # the marks of where the run is
ink3 = X.where(t3 > PUSHED["join"][0], part(t3, PUSHED["join"][0], .15), 0)
for k in range(SECONDS):
    v, w = PUSH * (k + .5), mix(WIDE / PITCH, 1, join) / 2
    c = k + .5
    scene.add(P.Polygon(moving(c - w, 0), moving(c + w, 0), moving(c + w, v + PUSH * w * join), moving(c - w, v - PUSH * w * join),
                        color=GOLD, stroke_width=0, z_index=22, key=f"area{k}").set_fill(opacity=ink3 * mix(1, .35, settle) * (1 - begun)))
drawn = X.where(rise > 0, mix(1, .35, settle) * (1 - begun), 0)
scene.add(P.Line(moving(0, 0), moving(rise, PUSH * rise), color=TEAL, z_index=26, key="rise", stroke_width=mix(10, 7, settle)).set_opacity(drawn),
          *round_ends("rise", moving(0, 0), moving(rise, PUSH * rise), TEAL, .05, X.where(settle > 0, 0, drawn)))
sum3 = P.MathTex(rf"\theta = {swept[-1]:g}\ \text{{rad}}", font_size=56, color=INK, z_index=27, key="theta.area")
sum3.move_to(on_chart(SECONDS - .25, .36), aligned_edge=P.RIGHT)

exact = X.where(s4 < RUN, 1, X.where(s4 < 2 * RUN, 0, X.where(s4 < 3 * RUN, -1, 0)))      # the push, in shares of RUN_PUSH
VALUES = {"angle": (theta4, RUN_PUSH * 2 * RUN**2, r"\text{rad}"), "speed": (omega4, RUN_PUSH * RUN, r"\text{rad/s}"),
          "push": (RUN_PUSH * exact * exact, RUN_PUSH, r"\text{rad/s}^2")}


def value(name, sign):
    """What a band's quantity is at every moment of the run, on the line of its sign, the numbers of the three bands under one another.
    The minus of the push has its own place before them, so that the number stands still when it comes on."""
    now, most, unit = VALUES[name]
    number = P.DecimalNumber(now, num_decimal_places=2, value_range=(0, most), font_size=34, color=INK)
    line = P.Readout(number, " ", P.MathTex(unit, font_size=34, color=INK))
    line.move_to((LEFT + 1.24, 0, 0), aligned_edge=P.LEFT)
    line.shift((0, sign.get_bottom()[1] - number.get_bottom()[1], 0)).set_z_index(1)
    if name != "push":
        return [line]
    minus = P.MathTex("-", font_size=34, color=INK, z_index=1).move_to((LEFT + 1.08, number.get_center()[1], 0))
    minus.node.visible = X.where(exact < 0, 1, 0)
    return [line, minus]


bands = {}
for name, (y, symbol, color, tint, words) in BANDS.items():
    box = P.RoundedRectangle(corner_radius=.14, width=RIGHT - LEFT - .4, height=TALL, color=tint, fill_opacity=1, stroke_width=0, z_index=-3)
    sign = P.MathTex(symbol, font_size=72, color=color, z_index=1)
    sign.move_to((LEFT + .42, y + .1, 0), aligned_edge=P.DL)
    said = P.VGroup(*[P.Text(w, font_size=23, color=INK).set_z_index(1) for w in words])
    lines = [w.move_to((LEFT + .42, y - .1 - .34 * i, 0), aligned_edge=P.UL) for i, w in enumerate(said)]
    base = P.Line(on_band(name, 0, 0), on_band(name, 3 * RUN, 0), color=INK, stroke_width=2.5, z_index=1)
    clock_name = P.MathTex("t", font_size=34, color=MUTED, z_index=1).move_to(on_band(name, 3 * RUN + .42, 0))
    bands[name] = P.VGroup(clock_name, box.move_to(((LEFT + RIGHT) / 2, y, 0)), sign, *value(name, sign), *lines, base)
phases = P.VGroup(*[P.DashedLine((on_band("push", k * RUN, 0)[0], -3.2, 0), (on_band("push", k * RUN, 0)[0], 3.2, 0), color=MUTED,
                                 stroke_width=2, dash_length=.08, z_index=0) for k in (1, 2)])


def speed_at(s):
    return (clip(s, 0, RUN) - clip(s - 2 * RUN, 0, RUN)) / RUN


def angle_at(s):
    return (clip(s, 0, RUN)**2 / 2 + RUN * clip(s - RUN, 0, 2 * RUN) - clip(s - 2 * RUN, 0, RUN)**2 / 2) / (2 * RUN**2)


corner = [clip(s4, 0, RUN), clip(s4, RUN, 2 * RUN), s4]
corner[1] = X.minimum(corner[1], X.maximum(s4, corner[0]))
scene.add(P.Polygon(on_band("speed", 0, 0), *[on_band("speed", c, speed_at(c)) for c in corner], on_band("speed", s4, 0),
                    color=PALE_GOLD, fill_opacity=1, stroke_width=0, z_index=2, key="speed.area"))
scene.add(P.ParametricFunction(lambda u: on_band("angle", u * s4, angle_at(u * s4)), color=GOLD, stroke_width=9, z_index=4, key="angle.curve"),
          P.ParametricFunction(lambda u: on_band("speed", u * s4, speed_at(u * s4)), color=TEAL, stroke_width=9, z_index=4, key="speed.curve"))
for name, curve, color in (("angle", angle_at, GOLD), ("speed", speed_at, TEAL)):
    scene.add(*round_ends(name, on_band(name, 0, 0), on_band(name, s4, curve(s4)), color, .045, begun, z=4))
for k, share in enumerate((1, 0, -1)):
    a, b = on_band("push", k * RUN, share), on_band("push", clip(s4, k * RUN, (k + 1) * RUN), share)
    phase = P.Line(a, b, color=RED, stroke_width=9, z_index=4, key=f"push.curve{k}")
    phase.node.visible = X.where(s4 > k * RUN, 1, 0)
    scene.add(phase,
              P.Polygon(on_band("push", k * RUN, 0), a, b, (b[0], on_band("push", 0, 0)[1], 0), color=RED, fill_opacity=.22, stroke_width=0,
                        z_index=2, key=f"push.area{k}"))

quick = [part(t4 - START4, k * RUN, .22) for k in range(4)]
pushing = quick[0] - quick[1] - quick[2] + quick[3]             # the push as it comes on, goes off, comes on the other way and goes
heads = {"angle": (angle_at(s4), DEEP_GOLD), "speed": (speed_at(s4), TEAL), "push": (pushing, RED)}
here = on_band("push", s4, 0)[0]
scene.add(P.Line((here, -3.25, 0), (here, 3.25, 0), color=INK, stroke_width=3, z_index=5, key="now").set_opacity(marked))
for name, (share, color) in heads.items():
    at = on_band(name, s4, share)
    scene.add(P.Dot(at, radius=.15, color=CARD, z_index=8, key=f"{name}.edge").set_opacity(marked),
              P.Dot(at, radius=.1, color=color, z_index=9, key=f"{name}.now").set_opacity(marked))


def touching(name, share, slope, color):
    """The tangent of a band's curve where the run is: its slope is the next band's curve."""
    at = on_band(name, s4, share)
    dx = on_band(name, 1, 0)[0] - on_band(name, 0, 0)[0]
    dy = (on_band(name, 0, 1)[1] - on_band(name, 0, 0)[1]) * slope
    far = .5 * begun * (1 - part(t4, START4 + 3 * RUN - .3, .3)) / X.sqrt(dx * dx + dy * dy)
    return P.Line((at[0] - far * dx, at[1] - far * dy, 0), (at[0] + far * dx, at[1] + far * dy, 0), color=color, stroke_width=6, z_index=7,
                  key=f"{name}.slope").set_opacity(marked)


scene.add(touching("angle", angle_at(s4), speed_at(s4) / (2 * RUN), TEAL), touching("speed", speed_at(s4), exact / RUN, RED))

# on the wheel: the angle wound up as a spiral, the speed as an arrow ahead of the bead, the push as one on the arm, against it in the end
total = RUN_PUSH * 2 * RUN**2
scene.add(P.ParametricFunction(lambda u: on_rim(.66 + 1.08 * u * theta4 / total, u * theta4), color=GOLD, stroke_width=20, z_index=-1, key="wound"))


def arrow(radius, length, color, width, key):
    """An arrow round the wheel from the arm, `length` in radians, backwards where negative; its head shrinks with it."""
    size = clip(X.maximum(length, -length) / .3, 0, 1)
    neck, tip = theta + length, theta + length + X.where(length < 0, -1, 1) * .5 * size / radius
    big = 1.15 * width * size
    return [P.Arc(radius=radius, start_angle=theta, angle=length, color=color, stroke_width=100 * width, z_index=6, key=key),
            P.Polygon(on_rim(radius - big, neck), on_rim(radius + big, neck), on_rim(radius, tip), color=color, fill_opacity=1,
                      stroke_width=0, z_index=6, key=key + ".head")]


AHEAD = .34                                                     # seconds of turning that the arrow of the speed shows
scene.add(*arrow(R, omega4 * AHEAD, TEAL, .2, "lead"), *arrow(2.08, .42 * pushing, RED, .16, "shove"))


# ---------------------------------------------------------------- the score, played
def clock(tracker, length):
    return tracker.animate(run_time=length, rate_func=P.linear).set_value(length)


frame = scene.camera.frame
frame.set(height=8).move_to((2.55, 0, 0))
leave = TURN["clear"][0]
away = 9 * P.RIGHT
P.VGroup(card, chart, name2).shift(away)
scene.add(card, chart, name2)
scene.play(clock(c1, TURN["ready"]),
           P.FadeIn(name1, run_time=.6).at(.3), P.FadeIn(reading, run_time=.6).at(.8),
           frame.animate(run_time=1.6).set(height=5.9).move_to((3.95, .6, 0)).at(2.2),
           frame.animate(run_time=1.6).set(height=8).move_to((2.55, 0, 0)).at(TURN["rest"][0] - .2),
           P.FadeIn(whole, run_time=.6).at(sum(TURN["rest"])),
           P.FadeOut(name1, reading, whole, run_time=.4).at(leave - .1),
           frame.animate(run_time=1.6).set(height=8.4).move_to((3.9, 0, 0)).at(leave),
           *[m.animate(run_time=1.5, rate_func=P.ease_out_cubic).shift(-away).at(leave + .2) for m in (card, chart, name2)])
begin2 = TURN["ready"]
scene.play(clock(c2, STEADY["length"]), P.FadeIn(found2, run_time=.5).at(begin2 + sum(STEADY["line"]) - .3),
           P.FadeOut(name2, found2, run_time=.5).at(begin2 + STEADY["clear"][0]),
           P.FadeIn(name3, run_time=.5).at(begin2 + STEADY["clear"][0] + .4))
begin3 = begin2 + STEADY["length"]
scene.play(clock(c3, PUSHED["length"]), P.FadeIn(found3, run_time=.5).at(begin3 + START3 + SECONDS + FLIGHT + .3),
           P.FadeIn(sum3, run_time=.5).at(begin3 + sum(PUSHED["join"])))
begin4 = begin3 + PUSHED["length"]
scene.play(clock(c4, START4 + 3 * RUN + 3.2), P.FadeOut(chart, name3, found3, sum3, run_time=.5),
           *[P.FadeIn(b, run_time=.5).at(begin4 + .75 + .12 * i) for i, b in enumerate(bands.values())],
           P.FadeIn(phases, run_time=.5).at(begin4 + 1.2))
P.run(scene)
