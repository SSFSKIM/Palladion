"""What makes a set of things a space you can add and stretch in.

Light is the set. Arrows add and stretch; keep only a disc of them, and a sum lands in the dark. Keep a
quarter of the plane, and sums stay in, but a stretch by -1 gets out. On a line through 0 nothing does. Then the same with waves: the arrows
on the left and the waves on the right are one space, moved by the same numbers.

Everything on screen is read from the few trackers below: the two arrows (`ux, uy, vx, vy`) and how far
each is stretched (`a, b`), the shape of the light, and where the plane stands (`zoom`).
"""

import math

import palladion as P
from palladion import expr as X

NIGHT, LIGHT, DULL, INK = "#14152e", "#f8f1e1", "#6d6f92", "#1b1c3a"
CORAL, BLUE, VIOLET, SPECK = "#fb5a4b", "#2491ee", "#9a55ff", "#8d8aa6"
VIOLET_TYPE = "#c39bff"                        # the sum's colour in words on the dark
FONT = "Noto Serif"

U, V = (3., 1.), (-1., 2.)                     # the two arrows, on the whole plane and among the waves
DISC, DISC_U, DISC_V = 2.2, (1.75, .75), (-.55, 1.85)
QUARTER_U, QUARTER_V = (2.3, .7), (.7, 1.7)    # two arrows of the quarter to the right of 0 and above it
TILT, OFF = math.radians(22), 1.3              # the line: its slope, and how far it starts from 0
ON_U, ON_V = 2.7, -1.5                         # where the two arrows end along it
HOME = (0., -.3)                               # where 0 stands at first

CARD_Y, CARD_H = .55, 5.3                      # the two lit rooms at the end
LEFT_ROOM, RIGHT_ROOM = (-6.55, -1.25), (-.85, 6.55)
SCALE, PERIOD = .58, 3.3                       # one unit of the plane in its room; the waves' length

E, N = (math.cos(TILT), math.sin(TILT)), (-math.sin(TILT), math.cos(TILT))


def on_line(along, off):
    return (along*E[0] + off*N[0], along*E[1] + off*N[1])


scene = P.Scene(fps=60, background=NIGHT)
T = P.ValueTracker
lerp = P.interpolate


# ---------------------------------------------------------------- the numbers everything is read from
ux, uy, vx, vy = T(U[0]), T(U[1]), T(V[0]), T(V[1])
a, b = T(1), T(1)                              # how far each arrow is stretched
grow_u, grow_v, grow_s = T(0), T(0), T(0)      # how much of each arrow is drawn
carry = T(0)                                   # the second arrow, from 0 to the end of the first
show_u, show_v, show_carry, show_s = T(1), T(1), T(0), T(1)
stretch, turn = T(1), T(0)                     # what is done to the sum at the end
zoom = T(0)                                    # the whole plane, 0, or its room beside the waves, 1
thick, length, off, lit = T(9.5), T(0), T(0), T(1)      # the light: a disc, drawn out into a line
sweep = T(0)                                   # how far the line has turned about 0

room_c = (sum(LEFT_ROOM)/2, CARD_Y)
ox, oy = lerp(HOME[0], room_c[0], zoom.value), lerp(HOME[1], room_c[1], zoom.value)       # where 0 is on screen
unit = lerp(1., SCALE, zoom.value)

au, bv = (a.value*ux.value, a.value*uy.value), (b.value*vx.value, b.value*vy.value)
total = (au[0] + bv[0], au[1] + bv[1])
c, s = X.cos(turn.value), X.sin(turn.value)
summed = (stretch.value*(c*total[0] - s*total[1]), stretch.value*(s*total[0] + c*total[1]))


def drawn(tracker):
    """1 once a tracker has left 0: what has no size yet is not there."""
    return X.where(tracker.value > .001, 1., 0.)


def at(p):
    """A point of the plane, on screen."""
    return (ox + unit*p[0], oy + unit*p[1])


def times(k, p):
    return (k*p[0], k*p[1])


def plus(p, q):
    return (p[0] + q[0], p[1] + q[1])


# ---------------------------------------------------------------- shapes
def shape(points, color, opacity=1., **kw):
    return P.Polygon(*((x, y, 0.) for x, y in points), stroke_width=0, fill_color=color, fill_opacity=opacity, **kw)


def arrow(tail, tip, color, *, width=.105, head=.42, opacity=1., **kw):
    """One flat arrow between two points that may move. Its head shrinks with it."""
    dx, dy = tip[0] - tail[0], tip[1] - tail[1]
    size = X.sqrt(dx*dx + dy*dy + 1e-8)
    ex, ey = dx/size, dy/size
    h = X.minimum(head, .6*size)
    w, wing = X.minimum(width/2, .2*size), .40*h

    def p(back, side):
        return (tip[0] - back*ex - side*ey, tip[1] - back*ey + side*ex)

    return shape([(tail[0] - w*ey, tail[1] + w*ex), p(.86*h, w), p(h, wing), tip, p(h, -wing), p(.86*h, -w),
                  (tail[0] + w*ey, tail[1] - w*ex)], color, opacity, **kw)


def band(grow, color, opacity):
    """The light: every point nearer than `thick` to a stretch of the line. No length makes it a disc."""
    h, l = thick.value + grow, length.value
    ex, ey = X.cos(TILT + sweep.value), X.sin(TILT + sweep.value)
    cx, cy = ox + off.value*N[0], oy + off.value*N[1]
    points, n = [], 48
    for end in (1, -1):
        for i in range(n + 1):
            t = -math.pi/2 + math.pi*i/n
            along, side = end*(l + h*math.cos(t)), end*h*math.sin(t)
            points.append((cx + along*ex - side*ey, cy + along*ey + side*ex))
    return shape(points, color, opacity)


def room(x0, x1, y0, y1, r, color, opacity=1.):
    points = []
    for cx, cy, start in ((x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)):
        points += [(cx + r*math.cos(math.radians(start + i*9)), cy + r*math.sin(math.radians(start + i*9)))
                   for i in range(11)]
    return shape(points, color, opacity)


# ---------------------------------------------------------------- the light
# The disc opens into a quarter of the plane, and that closes onto the line: one wedge, seen while `quarter` is 1.
quarter, edged = T(0), T(0)
half, reach, facing = T(math.pi), T(DISC), T(math.pi/4)        # half its angle, its radius, where it points
tail_x, tail_y = T(0), T(0)                                    # its corner, from 0

flare = T(0)
HALO = 14
glow = [band(.42*((i + 1)/HALO)**1.5*(1 + 1.6*flare.value), LIGHT, .026*(1 + .6*flare.value)*lit.value*(1 - quarter.value)) for i in range(HALO)]
shade = P.interpolate_color(DULL, LIGHT, lit.value)
light = band(0., shade, 1.)


def wedge():
    x, y = HOME[0] + tail_x.value, HOME[1] + tail_y.value
    return shape([(x, y)] + [(x + reach.value*X.cos(facing.value + half.value*k/48),
                              y + reach.value*X.sin(facing.value + half.value*k/48)) for k in range(-48, 49)],
                 shade, quarter.value)


def corner(g, opacity):
    """The glow of the quarter: what is nearer to it than `g`."""
    x, y = HOME
    return shape([(x + 12, y - g), *((x - g*math.sin(math.radians(9*i)), y - g*math.cos(math.radians(9*i))) for i in range(11)),
                  (x - g, y + 12), (x + 12, y + 12)], LIGHT, opacity)


quarter_glow = [corner(.42*((i + 1)/HALO)**1.5, .026*edged.value*lit.value) for i in range(HALO)]


def fan(side):
    """What the line has passed over while it turned."""
    points = [(ox, oy)]
    for i in range(41):
        t = TILT + side*math.pi + sweep.value*i/40
        points.append((ox + 11*X.cos(t), oy + 11*X.sin(t)))
    return shape(points, LIGHT, X.where(sweep.value > .0005, 1., 0.))


# The line itself, left where it stood before it turned.
first_line = shape([(HOME[0] + k*11*E[0] + q*.075*N[0], HOME[1] + k*11*E[1] + q*.075*N[1])
                    for k, q in ((-1, -1), (1, -1), (1, 1), (-1, 1))], LIGHT, X.where(sweep.value > .0005, 1., 0.))
fans = [first_line, fan(0), fan(1)]

W, H = P.config.frame_width/2 + .1, P.config.frame_height/2 + .1
z = zoom.value
edge = (lerp(-W, LEFT_ROOM[0], z), lerp(W, LEFT_ROOM[1], z), lerp(-H, CARD_Y - CARD_H/2, z), lerp(H, CARD_Y + CARD_H/2, z))
whole = T(0)                                   # 1 once the light is the whole plane
plane_room = room(*edge, .22*z + .001, LIGHT, whole.value)

specks = []
for i in range(-8, 9):
    for j in range(-5, 6):
        x, y = at((float(i), float(j)))
        inside = X.logical_and(X.logical_and(x > edge[0] + .12, x < edge[1] - .12),
                               X.logical_and(y > edge[2] + .12, y < edge[3] - .12))
        shown = zoom.value if j == -3 and abs(i) < 4 else 1.       # the line of words stands here at first
        specks.append(P.Dot((x, y, 0.), radius=.034, color=SPECK, fill_opacity=.55*shown*X.where(inside, 1., 0.)))
zero = P.Circle(radius=.085, color=INK, stroke_width=3.5, fill_color=LIGHT, fill_opacity=1).move_to((ox, oy, 0.))

# ---------------------------------------------------------------- the arrows
u_arrow = arrow(at((0., 0.)), at(times(grow_u.value, au)), CORAL, opacity=show_u.value*drawn(grow_u))
v_arrow = arrow(at((0., 0.)), at(times(grow_v.value, bv)), BLUE, opacity=show_v.value*drawn(grow_v))
v_carried = arrow(at(times(carry.value, au)), at(plus(times(carry.value, au), bv)), BLUE, opacity=show_carry.value)
s_arrow = arrow(at((0., 0.)), at(times(grow_s.value, summed)), VIOLET, width=.13, head=.5,
                opacity=show_s.value*drawn(grow_s))
gap = T(0)                                     # from the end of the sum straight to the line
gap_line = P.DashedLine((*at(total), 0.), (*at((total[0] - off.value*N[0], total[1] - off.value*N[1])), 0.),
                        color=LIGHT, stroke_width=3.5, dash_length=.13, stroke_opacity=gap.value)

ping, px, py, by_u = T(1), T(0), T(0), T(0)    # a ring that leaves the point where something got out
ring = P.Circle(radius=.1 + .8*ping.value, color=P.interpolate_color(VIOLET_TYPE, CORAL, by_u.value),
                stroke_width=6, stroke_opacity=1 - ping.value)
ring.move_to((px.value, py.value, 0.))

# ---------------------------------------------------------------- the waves
opened, columns, carried_w, show_columns = T(0), T(0), T(0), T(1)
wave_u, wave_v, wave_s = T(0), T(0), T(0)
link_u, link_v, link = T(0), T(0), T(0)        # from the end of an arrow to where its wave starts
X0, X1 = RIGHT_ROOM[0] + .55, RIGHT_ROOM[1] - .4

wave_room = room(RIGHT_ROOM[0], lerp(RIGHT_ROOM[0] + .5, RIGHT_ROOM[1], opened.value), CARD_Y - CARD_H/2,
                 CARD_Y + CARD_H/2, .22, LIGHT, drawn(opened))
axis = P.Line((X0, CARD_Y, 0), (lerp(X0, X1, opened.value), CARD_Y, 0), color=INK, stroke_width=2.5,
              stroke_opacity=.4*drawn(opened))
wall = P.Line((X0, CARD_Y - 2.2*opened.value, 0), (X0, CARD_Y + 2.2*opened.value, 0), color=INK, stroke_width=2.5,
              stroke_opacity=.4*drawn(opened))


def height(p, x):
    """The wave an arrow stands for: the height of its tip as it turns, once in every `PERIOD`."""
    t = (x - X0)*math.tau/PERIOD
    return SCALE*(p[0]*X.sin(t) + p[1]*X.cos(t))


def wave(p, color, progress, opacity, width=7):
    return P.ParametricFunction(lambda q: (X0 + (X1 - X0)*q*progress.value,
                                           CARD_Y + height(p, X0 + (X1 - X0)*q*progress.value), 0.),
                                t_range=(0, 1), color=color, stroke_width=width, stroke_opacity=opacity*drawn(progress))


behind = carried_w.value*show_columns.value     # while the small arrows add up, the two waves step back
u_wave = wave(au, CORAL, wave_u, show_u.value*(1 - .5*behind))
v_wave = wave(bv, BLUE, wave_v, show_v.value*(1 - .7*behind))
s_wave = wave(summed, VIOLET, wave_s, 1., 9)

small = dict(width=.06, head=.2)
stacks = []
COLUMNS = 12
for i in range(COLUMNS):
    x = X0 + (X1 - X0)*(i + .5)/COLUMNS
    up = X.minimum(X.maximum(columns.value*1.6 - .6*i/COLUMNS, 0.), 1.)
    fu, fv = height(au, x), height(bv, x)
    stacks.append(arrow((x - .05, CARD_Y), (x - .05, CARD_Y + up*fu), CORAL, opacity=show_columns.value*drawn(columns), **small))
    base = CARD_Y + carried_w.value*fu
    stacks.append(arrow((x + .05, base), (x + .05, base + up*fv), BLUE, opacity=show_columns.value*drawn(columns), **small))


def linked(p, color, shown):
    """From the end of an arrow straight across to where its wave starts: the two are as high."""
    x, y = at(p)
    return [P.DashedLine((x, y, 0.), (X0, y, 0.), color=color, stroke_width=3, dash_length=.12, stroke_opacity=.8*shown.value),
            P.Dot((X0, y, 0.), radius=.11, color=color, fill_opacity=shown.value)]


links = [*linked(au, CORAL, link_u), *linked(bv, BLUE, link_v), *linked(summed, VIOLET, link)]


def crest(p):
    """The first top of a wave, and its height."""
    size, start = math.hypot(*p), math.atan2(p[1], p[0])/math.tau
    return X0 + PERIOD*((.25 - start) % 1), CARD_Y + SCALE*size


rule, rule_x, rule_y = T(0), T(crest(U)[0]), T(crest(U)[1])       # a rule as long as one wave, from top to top
x0, x1, y = rule_x.value, rule_x.value + PERIOD, rule_y.value + .2
ruler = [P.Line((x0, y, 0.), (x1, y, 0.), color=INK, stroke_width=4, stroke_opacity=rule.value),
         *(P.Line((x, y + .1, 0.), (x, y - .14, 0.), color=INK, stroke_width=4, stroke_opacity=rule.value) for x in (x0, x1))]


# ---------------------------------------------------------------- words
def words(text, color=LIGHT, size=36):
    """A line under the picture; `{sum}` is written in the sum's colour."""
    plain = text.replace("{", "").replace("}", "")
    line = P.Text(plain, font=FONT, weight="BOLD", font_size=size, color=color).move_to((0, -3.36, 0))
    if "{" in text:
        start = len(text[:text.index("{")].replace(" ", ""))
        inside = text[text.index("{") + 1:text.index("}")].replace(" ", "")
        line.chars[start:start + len(inside)].set_color(VIOLET_TYPE if color == LIGHT else VIOLET)
    return line


def mark(tex, p, color, size=46):
    return P.MathTex(tex, font_size=size, color=color).move_to((HOME[0] + p[0], HOME[1] + p[1], 0))


said = []


def say(text, color=LIGHT, wait=0.):
    """The next line of words, in place of the last."""
    new = words(text, color)
    old = [later(wait, P.FadeOut(said[-1], run_time=.25))] if said else []
    said.append(new)
    return [*old, later(wait + (.25 if old else 0), P.FadeIn(new, shift=.12*P.UP, run_time=.4))]


def hush(seconds=.3):
    return P.FadeOut(said.pop(), run_time=seconds)


def move(tracker, value, seconds=1., ease=P.smooth):
    return tracker.animate(run_time=seconds, rate_func=ease).set_value(value)


def later(seconds, *steps):
    return P.Sequential(P.Wait(seconds), *steps) if seconds else P.Sequential(*steps)


def put(tracker, value):
    return tracker.animate(run_time=0).set_value(value)


def got_out(p, wait, who=0):
    """Rings leave the point `p` of the plane, `wait` seconds from now."""
    return [put(px, HOME[0] + p[0]), put(py, HOME[1] + p[1]), put(by_u, who),
            later(wait, put(ping, 0), move(ping, 1, .8, P.rush_from), put(ping, 0), move(ping, 1, .8, P.rush_from))]


# ---------------------------------------------------------------- the shot
scene.add(*glow, light, *quarter_glow, wedge(), *fans, plane_room, *specks, wave_room, axis, wall, *stacks, u_wave, v_wave, s_wave,
          *links, *ruler, gap_line, u_arrow, v_arrow, v_carried, s_arrow, zero, ring)

# Arrows add, and arrows stretch.
u_name, v_name = mark(r"\mathbf{u}", (1.5, .08), CORAL), mark(r"\mathbf{v}", (-.68, .5), BLUE)
sum_name = mark(r"\mathbf{u}+\mathbf{v}", (2., 3.4), VIOLET)
scene.wait(.25)
scene.play(move(grow_u, 1, .8), later(.35, P.FadeIn(u_name, run_time=.4)),
           later(.45, move(grow_v, 1, .8)), later(.8, P.FadeIn(v_name, run_time=.4)))
scene.play(*say("Arrows add.", INK), put(show_carry, 1), move(carry, 1, 1.1), later(.95, move(grow_s, 1, .8)),
           later(1.5, P.FadeIn(sum_name, run_time=.4)))
scene.wait(.9)

twice, back = mark(r"2\mathbf{u}", (5.75, 2.5), CORAL), mark(r"-\mathbf{u}", (-3.1, -.45), CORAL)
scene.play(*say("Arrows stretch.", INK), P.FadeOut(sum_name, v_name, run_time=.4),
           *(move(t, 0, .4) for t in (show_carry, show_v, show_s)),
           later(.45, move(a, 2, .9)), later(1.1, P.FadeIn(twice, run_time=.3)))
scene.wait(.4)
scene.play(P.FadeOut(twice, u_name, run_time=.3), move(a, -1, 1.2), later(.95, P.FadeIn(back, run_time=.3)))
scene.wait(.5)

# Keep only a disc of them: the sum gets out.
scene.play(*say("Now keep only some of them.", wait=.9), P.FadeOut(back, run_time=.3), move(thick, DISC, 1.7),
           move(a, 1, 1.), move(ux, DISC_U[0], 1.4), move(uy, DISC_U[1], 1.4), put(vx, DISC_V[0]), put(vy, DISC_V[1]),
           put(carry, 0), put(grow_s, 0), later(.9, move(show_v, 1, .5)))
scene.wait(.6)
out = plus(DISC_U, DISC_V)
scene.play(put(show_carry, 1), put(show_s, 1), move(carry, 1, .8), later(.65, move(grow_s, 1, .7, P.ease_out_cubic)),
           *got_out(out, 1.05), *say("The {sum} gets out.", wait=.8), later(1.7, move(lit, 0, .6)))

# Keep a quarter of them, which goes on for ever: now the sum stays in, but the stretch by -1 does not.
scene.play(*say("Keep a quarter of them."), put(thick, 0), put(quarter, 1), move(half, math.pi/4, 1.1), later(.3, move(reach, 12, 1.)),
           later(.3, move(lit, 1, .8)), later(.8, move(edged, 1, .5)), move(show_carry, 0, .3), move(show_s, 0, .3),
           move(show_v, 0, .3), later(.3, move(ux, QUARTER_U[0], .8)), later(.3, move(uy, QUARTER_U[1], .8)),
           later(.35, put(vx, QUARTER_V[0]), put(vy, QUARTER_V[1]), put(carry, 0), put(grow_s, 0), move(show_v, 1, .5)))
scene.play(put(show_carry, 1), put(show_s, 1), move(carry, 1, .8), later(.65, move(grow_s, 1, .7, P.ease_out_cubic)),
           *say("The {sum} stays in.", wait=.6))
scene.wait(.4)
scene.play(*(move(t, 0, .4) for t in (show_carry, show_v, show_s)), later(.35, move(a, -1, .9, P.ease_in_out_sine)),
           *got_out(times(-1, QUARTER_U), 1.1, who=1), *say("But a stretch gets out.", wait=.7), later(1.5, move(lit, 0, .6)))

# A line that misses 0: the sum gets out again. Let it slide until it meets 0.
miss_u, miss_v = on_line(ON_U, OFF), on_line(ON_V, OFF)
nought = mark("0", (.22, -.4), LIGHT, 40)
scene.play(*say("Keep only a line of them.", wait=.3), later(.6, put(thick, .075), put(off, OFF), move(length, 11, .7)),
           move(half, 0, 1.3), move(facing, TILT, 1.3), move(reach, 28, 1.3), move(tail_x, OFF*N[0] - 14*E[0], 1.3),
           move(tail_y, OFF*N[1] - 14*E[1], 1.3), later(1.3, put(quarter, 0)), put(edged, 0),
           move(a, 1, 1.1), move(ux, miss_u[0], 1.3), move(uy, miss_u[1], 1.3), put(vx, miss_v[0]), put(vy, miss_v[1]),
           put(carry, 0), put(grow_s, 0), later(.9, move(show_v, 1, .5)), later(.9, P.FadeIn(nought, run_time=.4)))
scene.play(put(show_carry, 1), put(show_s, 1), move(carry, 1, .8), later(.65, move(grow_s, 1, .7, P.ease_out_cubic)),
           *got_out(plus(miss_u, miss_v), 1.05), *say("The {sum} gets out again,", wait=.8), later(1.4, move(gap, .9, .4)))
scene.wait(.4)
hit_u, hit_v = on_line(ON_U, 0), on_line(ON_V, 0)
slide = 2.4
scene.play(*say("until the line runs through 0."), later(.4, P.Parallel(
    *(move(t, value, slide, P.ease_in_out_sine) for t, value in (
        (off, 0), (ux, hit_u[0]), (uy, hit_u[1]), (vx, hit_v[0]), (vy, hit_v[1]))))),
           later(slide - .1, move(gap, 0, .3)), later(slide + .3, move(lit, 1, .35)),
           later(slide + .3, move(flare, 1, .25), move(flare, 0, .9)))
scene.wait(.4)
scene.play(*say("Now nothing gets out."), move(show_carry, 0, .4),
           later(.3, move(a, 1.9, 1.1), move(a, -1.5, 1.6), move(a, 1.7, 1.4)),
           later(.3, move(b, -.7, 1.1), move(b, 1.2, 1.6), move(b, 1.1, 1.4)))

# Turn that line through every direction, and its light covers the whole plane.
scene.play(hush(), P.FadeOut(nought, run_time=.3), move(show_u, 0, .4), move(show_v, 0, .4),
           later(.2, P.Parallel(move(sweep, math.pi + .02, 2.6, P.ease_in_out_sine), move(turn, math.pi, 2.6, P.ease_in_out_sine))))
scene.play(put(whole, 1), *say("The whole plane works too.", INK), move(show_s, 0, .3),
           later(.3, put(turn, 0), put(grow_s, 0), put(grow_u, 0), put(grow_v, 0), put(a, 1), put(b, 1), put(carry, 0),
                 put(ux, U[0]), put(uy, U[1]), put(vx, V[0]), put(vy, V[1]), put(show_u, 1), put(show_v, 1),
                 P.Parallel(move(grow_u, 1, .7), later(.15, move(grow_v, 1, .7)))))
scene.wait(.5)

# The same plane beside its waves.
scene.play(hush(), put(thick, 0), put(length, 0), put(lit, 0), put(sweep, 0), move(zoom, 1, 1.4),
           later(1.1, move(opened, 1, .9)), *say("The things need not be arrows.", wait=1.1))
scene.wait(.8)
top_u, top_v, top_s = crest(U), crest(V), crest(plus(U, V))
scene.play(*say("Take waves of one length."),
           later(.1, move(link_u, 1, .3)), later(.3, move(wave_u, 1, 1.)), later(1., move(rule, 1, .3)),
           later(1.1, move(link_u, 0, .3)), later(1.1, move(link_v, 1, .3)), later(1.3, move(wave_v, 1, 1.)),
           later(2.1, P.Parallel(move(rule_x, top_v[0], .7), move(rule_y, top_v[1], .7))), later(2.1, move(link_v, 0, .3)))
scene.wait(.4)
scene.play(*say("Waves add."), move(rule, 0, .3), put(show_carry, 1), put(show_s, 1), move(columns, 1, .9),
           later(.9, P.Parallel(move(carry, 1, 1.3), move(carried_w, 1, 1.3))),
           later(2.2, P.Parallel(move(grow_s, 1, .8), move(wave_s, 1, 1.3))))
scene.play(*say("The {sum} is one of them."), put(rule_x, top_s[0]), put(rule_y, top_s[1]), move(show_carry, 0, .5), move(show_columns, 0, .5),
           move(show_u, .25, .5), move(show_v, .25, .5), later(.3, move(rule, 1, .3)))
scene.wait(1.1)
scene.play(*say("Waves stretch."), *(move(t, 0, .5) for t in (rule, show_u, show_v)), move(link, 1, .5),
           later(.5, move(stretch, .35, .9), move(stretch, -1, 1.4)))
scene.wait(.4)
scene.play(*say("Every arrow here is a wave there."), move(turn, math.tau, 4.5, P.ease_in_out_sine),
           move(stretch, -.45, 2.2, P.ease_in_out_sine), later(2.2, move(stretch, -1, 2.3, P.ease_in_out_sine)))
scene.play(*say("Add, stretch, nothing gets out: a {vector space}."),
           move(turn, math.tau + math.pi, 3.8, P.ease_in_out_sine))
scene.wait(1.)
P.run(scene)
