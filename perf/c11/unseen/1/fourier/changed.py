"""Fourier series as linear algebra: a wave as a sum of perpendicular directions. The sawtooth.

Left, a space in which every point is a wave; right, the wave of the point we are at. The two axes of
the space are sin x and sin 2x: they stand at right angles because their product adds up to 0. A sawtooth
is a point of the same space, but off that plane, and the nearest mix of the two waves is straight below
it. Unfolded flat, every further wave is one more right-angled step towards it.

Every length on the left is exact: the k-th leg is 1/k, and what is still missing after it is
sqrt(pi^2/6 - the sum of the squared legs), both by the product (f, g) = 1/pi times the integral of f g.
"""
import dataclasses
import math

import palladion as P
from palladion import expr as X

# ------------------------------------------------------------------ the numbers of the sawtooth
N = 24                                                                   # how many waves the last sum has
ORDER = [j + 1 for j in range(N)]                                        # the waves it is made of: sin x, sin 2x, ...
LEG = [1 / k for k in ORDER]                                             # its coordinate along each
WHOLE = math.pi**2 / 6                                                   # its squared length: (pi - x)/2 from 0 to 2 pi
GAP = [math.sqrt(WHOLE - sum(c*c for c in LEG[:j])) for j in range(N + 1)]   # what is missing after j steps
SHAPE = ((0, 0), (0, 1), (1, -1), (1, 0))                                # its corners: share of the period, of the height
HEIGHT = math.pi / 2
ICON = ((0, 0), (0, 1), (.5, -1), (.5, 1), (1, -1), (1, 0))             # two teeth, to be known when small


def sin_tex(j):
    return r"\sin " + (f"{ORDER[j]}x" if ORDER[j] > 1 else "x")


# ------------------------------------------------------------------ colours and type
NIGHT, CREAM, MUTED, ROSE = "#0b101b", "#f6f0e2", "#8b93a7", "#ff5f78"
GOLD, TEAL, BLUE, VIOLET = "#ffc24d", "#38d9bd", "#6ea8ff", "#b48bff"
PLUS, MINUS = "#c4dc7c", "#8fa3cf"
LATER = [VIOLET, "#e18df0", "#ff9fc0", "#ffb98a", GOLD]                  # the waves after sin 7x, by turns

P.set_theme(dataclasses.replace(P.current_theme(), line_cap="round", line_join="round"))


def hue(j):
    if j < 4:
        return (GOLD, TEAL, BLUE, VIOLET)[j]
    s = (len(LATER) - 1) * (j - 3) / (N - 4)
    k = min(int(s), len(LATER) - 2)
    return P.interpolate_color(LATER[k], LATER[k + 1], s - k)


def dark(color, share):
    return P.interpolate_color(NIGHT, color, share)


# ------------------------------------------------------------------ small expressions
def ramp(v):
    return X.minimum(X.maximum(v, 0.), 1.)


def ease(v):
    t = ramp(v)
    return t * t * (3 - 2*t)


def add(p, q, k=1.):
    return tuple(a + k*b for a, b in zip(p, q))


def sub(p, q):
    return tuple(a - b for a, b in zip(p, q))


def mix(p, q, t):
    return tuple(a + (b - a)*t for a, b in zip(p, q))


def norm(v):
    return X.sqrt(sum(c*c for c in v) + 1e-12)


def unit_of(v):
    d = norm(v)
    return tuple(c / d for c in v)


scene = P.Scene(fps=60, background=NIGHT)
page = P.Grid(width=12.95, height=7.3, columns=(7.65, "1fr"), rows=(.7, "1fr", 1), column_gap=.15,
              areas=["say  say", "left right", "sum  rest"])
T = P.ValueTracker

# ------------------------------------------------------------------ the view into the space, left
turn, tilt = T(0), T(0)                                                  # radians; 0, 0 looks straight down
size, ox, oy = T(1.93), T(-3.28), T(0)                                   # frame units to one unit; where 0 is


def see(p):
    """Where in the frame the point `p` of the space is seen (without perspective)."""
    x, y, z = p
    across = x*X.cos(turn.value) - y*X.sin(turn.value)
    away = x*X.sin(turn.value) + y*X.cos(turn.value)
    return (ox.value + size.value*across,
            oy.value + size.value*(away*X.cos(tilt.value) + z*X.sin(tilt.value)), 0.)


def segment(p, q, color, width=6, opacity=1., z=2):
    return P.Line(see(p), see(q), color=color, stroke_width=width, stroke_opacity=opacity).set_z_index(z)


def arrow(p, q, color, width=7, opacity=1., head=.27, z=4):
    """An arrow between two points of the space, its head of one size on screen."""
    a, b = see(p), see(q)
    ux, uy, _ = unit_of(sub(b, a))
    h = head * ramp(norm(sub(b, a)) / (1.6*head))
    x, y = b[0] - h*ux, b[1] - h*uy
    return P.VGroup(
        P.Line(a, (b[0] - .8*h*ux, b[1] - .8*h*uy, 0.), color=color, stroke_width=width, stroke_opacity=opacity),
        P.Polygon(b, (x - .42*h*uy, y + .42*h*ux, 0.), (x + .42*h*uy, y - .42*h*ux, 0.),
                  color=color, stroke_width=0, fill_opacity=opacity)).set_z_index(z)


def corner(p, one, two, length, color=CREAM, opacity=1., width=3, z=5):
    """The mark of a right angle at `p`, between two unit directions of the space."""
    a, b, c = (see(q) for q in (add(p, one, length), add(add(p, one, length), two, length), add(p, two, length)))
    m = P.VMobject(color=color, stroke_width=width, stroke_opacity=opacity, expression_points=True)
    m.set_points_as_corners([a, b, c])
    return m.set_z_index(z)


def spot(p, radius=.1, color=CREAM, z=8, opacity=1.):
    return P.Dot(see(p), radius=radius, color=color, fill_opacity=opacity).set_z_index(z)


# ------------------------------------------------------------------ the window on the wave, right
LEFT, RIGHT = page.area("rest").x0, page.area("rest").x1
mid, unit = T(0), T(1.4)


def at(x, y, middle=None):
    return (LEFT + (RIGHT - LEFT) * x / P.TAU, (mid.value if middle is None else middle) + unit.value*y, 0.)


def wave(f, color, width=5, opacity=1., z=3, **where):
    return P.ParametricFunction(lambda x: at(x, f(x), **where), t_range=(0, P.TAU), color=color, stroke_width=width,
                                stroke_opacity=opacity).set_z_index(z)


def level(**where):
    return P.Line(at(0, 0, **where), at(P.TAU, 0, **where), color=MUTED, stroke_width=2, stroke_opacity=.55)


def wave_icon(x, y, w=.52, h=.17, width=4, color=CREAM):
    m = P.VMobject(color=color, stroke_width=width)
    m.set_points_as_corners([(x + a*w - w/2, y + b*h, 0.) for a, b in ICON])
    return m


# ------------------------------------------------------------------ words
said = []


def say(text, after=0.):
    """The caption at the top gives way to the next one, `after` seconds into the play."""
    new = page.area("say").place(P.Text(text, font_size=38, color=CREAM), align=P.LEFT)
    out = [P.FadeOut(said[-1], run_time=.35)] if said else []
    said.append(new)
    return P.Sequential(P.Wait(after), *out, P.FadeIn(new, run_time=.6, shift=.12*P.UP))


# ================================================================== 1: every point is a wave
a, b = T(0), T(0)                                                        # the point: a sin x + b sin 2x
field, ripple, near = T(1), T(0), T(1)
STEP = .5

thumbs = P.VGroup()
for i in range(-3, 4):
    for j in range(-2, 3):
        p, q = i*STEP, j*STEP
        if (i, j) == (0, 0):
            continue
        come = ease((ripple.value - math.hypot(p, q)) / .6)
        lit = near.value * X.exp(-((a.value - p)**2 + (b.value - q)**2) / .06)
        color = GOLD if j == 0 else TEAL if i == 0 else P.interpolate_color(GOLD, TEAL, q*q / (p*p + q*q))
        thumbs.add(P.ParametricFunction(
            lambda x, p=p, q=q, come=come: see((p + .19*(x/P.PI - 1), q + .085*come*(p*X.sin(x) + q*X.sin(ORDER[1]*x)), 0.)),
            t_range=(0, P.TAU), color=color, stroke_width=3,
            stroke_opacity=field.value * come * (.42 + .58*lit)))

below, axes_on = T(1.72), T(1)
reach = ease(ripple.value / 1.2)
END_X, END_Y = (1.85, 0., 0.), (0., 1.32, 0.)
axes = P.VGroup(
    segment((-below.value*reach, 0., 0.), (0., 0., 0.), GOLD, 2.5, .5*axes_on.value, z=1),
    arrow((0., 0., 0.), tuple(c*reach for c in END_X), GOLD, 2.5, .5*axes_on.value, head=.17, z=1),
    segment((0., -.75*below.value*reach, 0.), (0., 0., 0.), TEAL, 2.5, .5*axes_on.value, z=1),
    arrow((0., 0., 0.), tuple(c*reach for c in END_Y), TEAL, 2.5, .5*axes_on.value, head=.17, z=1))
name_x = P.MathTex(r"\sin x", font_size=36, color=GOLD).move_to(add(see(END_X), (-.12, -.33, 0.)))
name_y = P.MathTex(sin_tex(1), font_size=36, color=TEAL).move_to(
    add(see(END_Y), mix((.62, -.02, 0.), (-.1, .32, 0.), ease(tilt.value))))    # clear of the sawtooth once tilted

here = (a.value, b.value, 0.)
legs = P.VGroup(segment((0., 0., 0.), (a.value, 0., 0.), GOLD, 7), segment((a.value, 0., 0.), here, TEAL, 7))
hand = P.VGroup(segment((0., 0., 0.), here, CREAM, 6, z=4), spot(here, .24, opacity=.14, z=4), spot(here, .1))
base = level()
big = wave(lambda x: a.value*X.sin(x) + b.value*X.sin(ORDER[1]*x), CREAM, 7)
number = dict(num_decimal_places=2, value_range=(-1.5, 1.5), font_size=40)
row = page.area("sum")
along = P.DecimalNumber(a.value, color=GOLD, edge_to_fix=P.RIGHT, **number)          # a minus sign hangs in the margin
along.next_to((row.x0, (row.y0 + row.y1)/2, 0.), P.RIGHT, buff=0)
wave_x = P.MathTex(r"\sin x", font_size=40, color=GOLD).next_to(along, P.RIGHT, buff=.14, aligned_edge=P.DOWN)
up_by = P.DecimalNumber(b.value, color=TEAL, include_sign=True, **number)
up_by.next_to(wave_x, P.RIGHT, buff=.3, aligned_edge=P.DOWN)
wave_2x = P.MathTex(sin_tex(1), font_size=40, color=TEAL).next_to(up_by, P.RIGHT, buff=.14, aligned_edge=P.DOWN)
coords = P.VGroup(along, wave_x, up_by, wave_2x)

scene.add(axes, thumbs)
open_ = ripple.animate(run_time=1.9, rate_func=P.linear).set_value(2.5)
scene.play(open_, say("Every point is a wave", after=.3), P.Create(base, run_time=1.2),
           P.FadeIn(name_x, name_y, run_time=.6).at(1.1))
scene.play(P.Add(big, legs, hand), P.FadeIn(coords, run_time=.5), a.animate(run_time=1.3).set_value(1))
scene.wait(.2)
scene.play(b.animate(run_time=1.).set_value(.5))
scene.wait(.4)
for p, q in ((-.5, 1), (-1, -.5), (1, 1)):
    scene.play(a.animate(run_time=1.15).set_value(p), b.animate(run_time=1.15).set_value(q))
    scene.wait(.35)

# ================================================================== 2: why they are at right angles
m, sweep, seen, stack, cancel = T(1), T(0), T(0), T(0), T(0)
BARS, LOW, FOOT = 48, -1.42, -2.35                                       # the product's level, and the piles'
gold = P.VGroup(arrow((0., 0., 0.), (1., m.value, 0.), GOLD), wave(lambda x: X.sin(x) + m.value*X.sin(ORDER[1]*x), GOLD, 6))
teal = P.VGroup(arrow((0., 0., 0.), (m.value, 1., 0.), TEAL), wave(lambda x: m.value*X.sin(x) + X.sin(ORDER[1]*x), TEAL, 6))
low = level(middle=LOW + (FOOT - LOW)*ease(stack.value))
xs = [(k + .5) / BARS * P.TAU for k in range(BARS)]
product = [math.sin(x) * math.sin(ORDER[1]*x) for x in xs]
SHRINK = 1.75 / (.95 * sum(v for v in product if v > 0))                 # both piles come out as high as this
bars, high = P.VGroup(), {True: 0., False: 0.}
for k, (x, v) in enumerate(zip(xs, product)):
    up = v > 0
    grown = ease((sweep.value - x) / .3)
    x0, y0, _ = at(x, 0, middle=LOW)
    move = ease(1.7*stack.value - .7*k/BARS)
    pile, lift = (3.57 if up else 4.23), abs(v)*unit.value*SHRINK
    start = FOOT + high[up]*unit.value*SHRINK
    high[up] += abs(v)
    lo = mix((x0, y0, 0.), (pile, FOOT + (start - FOOT)*(1 - cancel.value), 0.), move)
    hi = mix((x0, y0 + v*unit.value*grown, 0.), (pile, FOOT + (start + lift - FOOT)*(1 - cancel.value), 0.), move)
    wide = 7.4 + (46 - 7.4)*move
    bars.add(P.Polygon((lo[0] - wide/200, lo[1], 0.), (lo[0] + wide/200, lo[1], 0.), (hi[0] + wide/200, hi[1], 0.),
                       (hi[0] - wide/200, hi[1], 0.), color=PLUS if up else MINUS, stroke_width=0,
                       fill_opacity=ramp(8*grown) * ramp(12*(1 - cancel.value))))
signs = P.VGroup(*(P.MathTex(t, font_size=34, color=c).move_to((x, FOOT + 1.75*(1 - cancel.value) + .24, 0.))
                   for t, c, x in (("+", PLUS, 3.57), ("-", MINUS, 4.23))))
s = X.minimum(sweep.value, P.TAU)
probe = P.VGroup(
    P.Line(at(s, 1.12), at(s, -1.12, middle=LOW), color=CREAM, stroke_width=2, stroke_opacity=.55*seen.value),
    *(P.Dot(at(s, y, **where), radius=.085, color=c, fill_opacity=seen.value) for y, c, where in (
        (X.sin(s), GOLD, {}), (X.sin(ORDER[1]*s), TEAL, {}), (X.sin(s)*X.sin(ORDER[1]*s), CREAM, {"middle": LOW})))).set_z_index(6)
integral = P.MathTex(r"\int_0^{2\pi}", r"\sin x", r"\cdot", sin_tex(1), r"\,dx", "=", "0", font_size=37, color=CREAM)
integral[1].set_color(GOLD)
integral[3].set_color(TEAL)
page.area("sum").place(integral, align=P.LEFT)
square_corner = corner((0., 0., 0.), (1., 0., 0.), (0., 1., 0.), .17, width=4)

split = m.animate(run_time=1.5).set_value(0)
scene.play(P.FadeOut(hand, legs, big, run_time=.5), P.FadeIn(gold, teal, run_time=.35), P.FadeOut(coords, run_time=.4),
           split, mid.animate(run_time=1.5).set_value(1.22), unit.animate(run_time=1.5).set_value(.95),
           field.animate(run_time=1.2).set_value(.45), near.animate(run_time=.6).set_value(0),
           say("Perpendicular: their product adds up to zero"), P.FadeIn(low, run_time=.6).at(split.end - .5))
scene.play(P.Add(bars, probe), P.FadeIn(integral[:5], run_time=.6), seen.animate(run_time=.3).set_value(1),
           sweep.animate(run_time=3.2, rate_func=P.linear).set_value(P.TAU + .3))
scene.play(seen.animate(run_time=.3).set_value(0), stack.animate(run_time=1.6, rate_func=P.linear).set_value(1))
scene.play(P.FadeIn(signs, run_time=.4))
scene.wait(.6)
gone = cancel.animate(run_time=.8, rate_func=P.ease_in_out_sine).set_value(1)
scene.play(gone, P.FadeOut(signs, run_time=.5), P.FadeIn(integral[5:], run_time=.5).at(gone.end - .3),
           P.Create(square_corner, run_time=.6).at(gone.end - .2))
scene.wait(.9)

# ================================================================== 3: the sawtooth, off the plane
C1, C3, R1, R2 = LEG[0], LEG[1], GAP[1], GAP[2]
target = (C1, C3, R2)                                                    # its third coordinate: all the rest
n, fold, shade = T(0), T(0), T(0)

# The faces, unfolded about the target: FLAT[j] is where the walk stands after j steps.
flat_target = (0., R1)
angle, FLAT = -math.pi/2, [(-C1, 0.), (0., 0.)]
for j in range(1, N):
    angle += math.atan(LEG[j] / GAP[j + 1])
    FLAT.append((GAP[j + 1]*math.cos(angle), R1 + GAP[j + 1]*math.sin(angle)))


def on_face(u, v):
    """A point of the unfolded faces, which lie in the plane of the first one."""
    return (C1 + u, v*C3/R1, v*R2/R1)


FIRST = (C1, 0., 0.)                                                     # after one step
swing = C3*R2/R1                                                         # the second face turns on its hinge
SECOND = (C1 + swing*X.sin(fold.value), C3*C3*C3/R1**2 + swing*X.cos(fold.value)*R2/R1,
          C3*C3*R2/R1**2 - swing*X.cos(fold.value)*C3/R1)
later = X.SampledTable(2, N, [on_face(*p) for p in FLAT[2:]])
rest = X.maximum(n.value, 2.)
walker = add(add((C1*ramp(n.value), 0., 0.), sub(SECOND, FIRST), ramp(n.value - 1)),
             sub(tuple(X.sampled(later, rest, c) for c in range(3)), on_face(*FLAT[2])))
missing = norm(sub(walker, target))

small = 1 - ease((n.value - 4) / 8)                                      # the marks shrink as the steps do
star = P.VGroup(spot(target, .3, opacity=.1*small), spot(target, .19, opacity=.16*small),
                P.Dot(see(target), radius=.05 + .045*small, color=CREAM).set_z_index(8))
f_icon = wave_icon(0, 0).move_to(add(see(target), (0., .5, 0.)))
foot = P.VGroup(P.DashedLine(see((C1, C3, 0.)), see(target), color=MUTED, stroke_width=2.5, dash_length=.1),
                spot((C1, C3, 0.), .07, MUTED, z=3))
floor = P.Polygon(*(see((x, y, 0.)) for x, y in ((-1.8, -1.28), (1.8, -1.28), (1.8, 1.28), (-1.8, 1.28))),
                  color=BLUE, stroke_width=0, fill_opacity=.07*ramp(tilt.value)).set_z_index(-3)
paper = T(0)                                                             # the unfolded faces
ray = segment((0., 0., 0.), target, CREAM, 5, 1 - paper.value, z=3)

leg1 = segment((0., 0., 0.), (C1*ramp(n.value), 0., 0.), GOLD, 8, ramp(40*n.value), z=5)
leg2 = segment(FIRST, mix(FIRST, SECOND, ramp(n.value - 1)), TEAL, 8, ramp(40*(n.value - 1)), z=5)
string = P.Line(see(walker), see(target), color=ROSE, stroke_width=5, stroke_opacity=shade.value).set_z_index(6)
feet = P.Dot(see(walker), radius=.055 + .045*small, color=CREAM).set_z_index(9)
turn1 = corner(FIRST, (-1., 0., 0.), (0., 1., 0.), .1)
turn2 = corner(SECOND, unit_of(sub(FIRST, SECOND)), unit_of(sub(target, SECOND)), .1)

TALL = 1.15                                                              # frame units to 1 while the sawtooth is shown
goal = P.VMobject(color=CREAM, stroke_width=4, stroke_opacity=.75)
goal.set_points_as_corners([(LEFT + (RIGHT - LEFT)*u, TALL*HEIGHT*v, 0.) for u, v in SHAPE])
goal.set_z_index(2)

total = wave(lambda x: X.summation(N, lambda k: ramp(n.value - k) / (k + 1) * X.sin((k + 1)*x)), CREAM, 4 + 2*small, z=5)
FINE, edge = 300, []
for i in range(FINE + 1):
    x = P.TAU * i/FINE
    partial = [sum(c*math.sin(o*x) for c, o in zip(LEG[:k], ORDER)) for k in range(N + 1)]
    edge.append((LEFT + (RIGHT - LEFT)*i/FINE, TALL*X.sampled(X.SampledTable(0, N, partial), n.value), 0.))
gaps = P.Polygon(*edge, (RIGHT, -TALL*HEIGHT, 0.), (LEFT, TALL*HEIGHT, 0.), color=ROSE, stroke_width=0,
                 fill_opacity=.34*shade.value)
gaps.set_z_index(1)
parts = P.VGroup(*(wave(lambda x, j=j: LEG[j]*ramp(n.value - j)*X.sin(ORDER[j]*x), hue(j), 3.5,
                        opacity=.95*ease(3*(n.value - j))*ease(2.2*(j + 1.75 - n.value)), z=4) for j in range(7)))

left_over = page.area("rest").place(P.Readout(
    "still missing ", P.DecimalNumber(missing, num_decimal_places=2, value_range=(0, 1.5), font_size=42, color=ROSE),
    font_size=32, color=ROSE), align=P.LEFT)

series = P.MathTex("=", sin_tex(0), "+", rf"\frac{{1}}{{2}}{sin_tex(1)}", "+", rf"\frac{{1}}{{3}}{sin_tex(2)}", "+",
                   r"\cdots", font_size=36, color=CREAM)
for k in range(3):
    series[2*k + 1].set_color(hue(k))
eq_icon = wave_icon(row.x0 + .28, (row.y0 + row.y1)/2)
series.next_to(eq_icon, P.RIGHT, buff=.25)

scene.play(P.FadeOut(gold, teal, low, integral, square_corner, bars, probe, run_time=.6),
           mid.animate(run_time=1.).set_value(0), unit.animate(run_time=1.).set_value(TALL),
           say("A sawtooth is a point too"))
scene.play(P.Create(goal, run_time=1.5))
scene.play(P.FadeIn(star, scale=.4, run_time=.7), P.FadeIn(f_icon, run_time=.7))
scene.wait(.6)
view = dict(run_time=2.6, rate_func=P.ease_in_out_cubic)
scene.play(P.Add(floor, foot), turn.animate(**view).set_value(-27*P.DEGREES), tilt.animate(**view).set_value(64*P.DEGREES),
           P.Sequential(P.Wait(.7), size.animate(run_time=2.4, rate_func=P.ease_in_out_sine).set_value(3.1)), ox.animate(**view).set_value(-6.), oy.animate(**view).set_value(.2),
           below.animate(**view).set_value(.35), field.animate(**view).set_value(.55),
           say("But it floats above this plane", after=1.))
scene.play(P.FadeIn(ray, run_time=.5))
scene.wait(.8)

# the walk: along one axis, along the other, and it stands straight below
scene.play(say("The nearest mix of the two is straight below it"), shade.animate(run_time=.6).set_value(1),
           P.FadeIn(left_over, feet, run_time=.6), P.Add(gaps, string, leg1, leg2, total, parts),
           P.FadeIn(eq_icon, series[0], run_time=.5))
scene.play(n.animate(run_time=1.6).set_value(1), P.FadeIn(series[1], run_time=.9))
scene.wait(.3)
scene.play(n.animate(run_time=1.4).set_value(2), P.FadeIn(series[2:4], run_time=.9))
scene.play(P.Create(turn1, run_time=.4), P.Create(turn2, run_time=.4))
scene.wait(1.5)

# ================================================================== 4: unfolded, one step after another
CENTRE = on_face(*flat_target)
faces, marks, steps, names = P.VGroup(), P.VGroup(), P.VGroup(), P.VGroup()
for j in range(N):
    p = {0: (0., 0., 0.), 1: FIRST}.get(j) or on_face(*FLAT[j])
    end = {0: FIRST, 1: SECOND}.get(j) or on_face(*FLAT[j + 1])
    t = ramp(n.value - j)
    q, shown = mix(p, end, t), X.where(t > 0., 1., 0.) * paper.value
    wide = max(2.2, 8 * (LEG[j]/LEG[1])**.35) if j > 1 else 8
    faces.add(P.Polygon(see(p), see(q), see(CENTRE), color=dark(hue(j) if j else "#ffae3c", .42), stroke_width=0, fill_opacity=shown),
              P.Line(see(q), see(CENTRE), color=NIGHT, stroke_width=2, stroke_opacity=.9*shown))
    if j == 0:
        faces.add(segment(p, CENTRE, CREAM, 5, paper.value))              # over its own face, under all later ones
    if j > 1:
        steps.add(P.Line(see(p), see(q), color=hue(j), stroke_width=wide, stroke_opacity=shown))
    if 1 < j < 7:
        marks.add(corner(q, unit_of(sub(p, end)), unit_of(sub(CENTRE, end)), .24*min(LEG[j], GAP[j + 1]),
                         width=2.5, opacity=ease(4*(t - .75))))
    if j < 6:
        u = unit_of(sub(end, CENTRE))
        lab = P.MathTex(sin_tex(j), font_size=(36, 32, 28, 25, 23, 21)[j], color=hue(j))
        out = (.3, .42, .42, .4, .36, .32)[j]
        c, d = see(mix(p, end, .5)), see(add(mix(p, end, .5), u, 1.))
        w = unit_of(sub(d, c))
        names.add(lab.move_to((c[0] + (out + .12)*w[0], c[1] + out*w[1], 0.)))
marks.add(corner(FIRST, (-1., 0., 0.), (0., C3/R1, R2/R1), .1, opacity=ease(2.5*fold.value - 2.4)))
faces.set_z_index(-1)
steps.set_z_index(5)

flat = dict(run_time=2.8, rate_func=P.ease_in_out_cubic)
scene.play(say("Unfolded, every new wave is one more right angle"), P.Add(faces, steps, marks),
           paper.animate(run_time=1.).set_value(1),
           P.FadeOut(foot, floor, turn1, name_x, name_y, f_icon, run_time=.8),
           axes_on.animate(run_time=1.).set_value(0), field.animate(run_time=1.4).set_value(0),
           turn.animate(**flat).set_value(0), tilt.animate(**flat).set_value(math.atan2(R2, C3)),
           fold.animate(**flat).set_value(P.PI/2),
           size.animate(**flat).set_value(3.1), ox.animate(**flat).set_value(-5.8), oy.animate(**flat).set_value(-1.6))
scene.play(P.FadeIn(names[0], names[1], run_time=.5))
scene.play(n.animate(run_time=1.6).set_value(3), P.FadeIn(names[2], series[4:6], run_time=1.))
scene.wait(.3)
scene.play(n.animate(run_time=1.2).set_value(4), P.FadeIn(names[3], series[6:], run_time=.9))
scene.wait(.2)
closer = dict(run_time=5.4, rate_func=P.ease_in_out_sine)
scene.play(n.animate(run_time=6.4, rate_func=P.ease_in_out_sine).set_value(N), P.FadeIn(names[4], names[5], run_time=1.5),
           size.animate(**closer).set_value(3.65), ox.animate(**closer).set_value(-6.45), oy.animate(**closer).set_value(-1.95))
apart = dict(run_time=2.2, rate_func=P.ease_in_out_cubic)
scene.play(size.animate(**apart).set_value(3.1), ox.animate(**apart).set_value(-5.8), oy.animate(**apart).set_value(-1.6),
           say("A sawtooth, made of right angles", after=.6))
scene.wait(2.6)
P.run(scene)
