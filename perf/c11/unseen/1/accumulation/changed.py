"""Accumulation: how a rate, added up over time, becomes a quantity.

A tap runs, now fast, now slow, now shut. How fast it runs is a curve; how much there is is a tank. Every second of
the curve is a piece of area, and the same piece, reshaped, is a layer of the tank: the colour says which second it was.
"""

import dataclasses
import math

import numpy as np

import palladion as P
from palladion import expr as X

P.set_theme(dataclasses.replace(P.current_theme(), line_cap="round", line_join="round"))

# ------------------------------------------------------------------ what is shown
T = 10.0                         # seconds the tap is watched
TOTAL = 24.0                     # litres it gives in them
SHUT = (4.6, 5.6)                # it is shut between these
COARSE = 10                      # pieces at first, then twice as many, three times over
FINEST = COARSE * 2**4             # the curve itself is drawn with these

BG = "#0d1124"
INK = "#eef1fb"
MUTE = "#8791b5"
FAINT = "#262d4d"
GLASS = "#141a33"
STEEL, STEEL_LIGHT, STEEL_DARK = "#98a4c9", "#c3cce6", "#6b769d"
WATER = "#9dbdf2"
RAMP = ["#4b5cff", "#2f9bff", "#22c9d6", "#4fdca0", "#f2df6b", "#ffb04a", "#ff7a59", "#f4538a"]


def first(t):
    return np.where(t < SHUT[0], 3.6 * np.sin(np.pi * (t + 1.87) / (SHUT[0] + 1.87))**2, 0.0)


def second(t):
    v = np.clip(2 * (t - SHUT[1]) / (T - SHUT[1]) - 1, -1, 1)
    return (1 - v**4)**2


_t = np.linspace(0, T, 100001)
_whole = lambda f: float(np.trapezoid(f(_t), _t))
PEAK = (TOTAL - _whole(first)) / _whole(second)


def rate(t):
    t = np.asarray(t, dtype=float)
    return first(t) + PEAK * second(t)


# ------------------------------------------------------------------ where it stands (1/135 of a unit is a pixel at 1080p)
PX = 1 / 135
X0, UX = -7.1111 + 104 * PX, 104 * PX          # time: the axis, and a second's width
RB, UR = .90, .50                              # rate: its base line, and a litre per second's height
QB = -3.36                                     # quantity: its base line
TX0, TX1 = 2.05, 5.40                          # the tank, inside its walls
W, TCX = TX1 - TX0, (TX0 + TX1) / 2
UQ = UX * UR / W                               # so a piece has the same area in the curve and in the tank
RIM = QB + TOTAL * UQ + .42
SPOUT = 1.62


def tx(t):
    return X0 + UX * t


def ry(r):
    return RB + UR * r


def qy(q):
    return QB + UQ * q


# ------------------------------------------------------------------ small tools
def clamp(v, lo=0.0, hi=1.0):
    return X.minimum(X.maximum(v, lo), hi)


def ease(v):
    v = clamp(v)
    return v * v * v * (v * (6 * v - 15) + 10)


def lerp(a, b, u):
    return a + (b - a) * u


def ramp(t):
    u = min(max(t / T, 0), 1) * (len(RAMP) - 1)
    i = min(int(u), len(RAMP) - 2)
    return P.interpolate_color(RAMP[i], RAMP[i + 1], u - i)


def dim(color, k=.27):
    return P.interpolate_color(BG, color, k)


def shape(*points, color, z=0.0, opacity=1.0):
    return P.Polygon(*[(x, y, 0.0) for x, y in points], color=color, fill_opacity=opacity, stroke_width=0, z_index=z)


def box(x0, y0, x1, y1, **style):
    return shape((x0, y0), (x1, y0), (x1, y1), (x0, y1), **style)


def show(mobs, when):
    for m in mobs if isinstance(mobs, (list, tuple)) else [mobs]:
        m.node.visible = X.where(when, 1.0, 0.0)


def table(xs_lo, xs_hi, ys):
    t = X.SampledTable(xs_lo, xs_hi, ys)
    return lambda v: X.sampled(t, v)


scene = P.Scene(fps=60, background=BG)

# ------------------------------------------------------------------ the clocks everything reads
act = P.ValueTracker(1)          # 1 the tap runs, 2 its time in pieces, 3 it runs again and each moment is a layer
pour = P.ValueTracker(-.3)       # the tap's time in act 1
empty = P.ValueTracker(0)        # the first water leaves
lead = P.ValueTracker(0)         # the first piece's flight, 0 to 1.4
fall = P.ValueTracker(0)         # the others' flights, in seconds
rise = P.ValueTracker(0)         # the pieces come up under the curve, in seconds
relight = P.ValueTracker(0)      # the pieces' places light up again
fine = P.ValueTracker(0)         # 1, 2, 3: twice as many pieces; 4: the curve itself
clock = P.ValueTracker(T + .5)        # the tap's time in act 3
pulse = P.ValueTracker(-1.3)       # a light that runs through the same moments above and below

_s = np.linspace(-1, T + 1, 4801)
flow_values = np.where((_s >= 0) & (_s <= T), rate(np.clip(_s, 0, T)), 0)
flow_values = np.where(_s < 0, np.interp(_s, [-.22, 0], [0, float(rate(0))]), flow_values)
flow = table(-1, T + 1, flow_values)                            # litres per second, 0 outside
jet = table(-1, T + 1, np.where(_s < 0, float(rate(0)) * np.sqrt(np.clip(1 - (_s / .04)**2, 0, 1)), flow_values))   # the same, but the water starts at once
_q = np.concatenate([[0], np.cumsum((rate(_t)[1:] + rate(_t)[:-1]) / 2 * np.diff(_t))])
amount = table(0, T, np.interp(np.linspace(0, T, 1001), _t, _q))
nodes = np.linspace(0, T, FINEST + 1)
node_q = np.interp(nodes, _t, _q)
amount_drawn = table(0, T, node_q)                              # along the polyline that is drawn

# ------------------------------------------------------------------ the two graphs' furniture
def sans(text, size, color=INK, weight=0.0):
    """Words in the sans that goes with the formulas' face; `weight` thickens them."""
    m = P.MathTex(rf"\textsf{{{text}}}", font_size=size, color=color)
    return m.set_stroke(color, width=weight) if weight else m


def number(text, x, y, align=P.ORIGIN, color=MUTE, size=27):
    m = sans(text, size, color)
    m.move_to((x, y, 0))
    if align is not P.ORIGIN:
        m.align_to((x, y, 0), align)
    return m


def heading(words, letter, unit, y):
    base = P.Line((X0, y, 0), (X0 + .1, y, 0))
    a, b, c = sans(words, 45, weight=1.3), P.MathTex(letter, font_size=47, color=INK), sans(unit, 30, MUTE)
    a.next_to(base, P.UP, buff=0).align_to(base, P.LEFT)
    b.next_to(a, P.RIGHT, buff=.2).align_to(base, P.DOWN)
    c.next_to(b, P.RIGHT, buff=.24).align_to(base, P.DOWN)
    drop = {"Q": .055}.get(letter, 0)
    return a, b.shift(drop * P.DOWN), c.shift((.07 if "p" in unit else 0) * P.DOWN)


rate_grid = [P.Line((X0, ry(r), 0), (tx(T), ry(r), 0), color=FAINT, stroke_width=1.6, z_index=-5) for r in (2, 4)]
rate_marks = [number(str(r), X0 - .2, ry(r), P.RIGHT) for r in (0, 2, 4)]
rate_base = P.Line((X0, RB, 0), (tx(T), RB, 0), color=MUTE, stroke_width=2.5, z_index=6)
ticks = [P.Line((tx(t), RB, 0), (tx(t), RB - .08, 0), color=MUTE, stroke_width=2.5, z_index=6) for t in range(11)]
seconds = [number(f"{t}" if t < T else "10 s", tx(t), RB - .27) for t in range(0, 11, 2)]
how_fast = heading("How fast", "r", "litres per second", 3.3)

much_grid = [P.Line((X0, qy(q), 0), (TX0, qy(q), 0), color=FAINT, stroke_width=1.6, z_index=-5) for q in (8, 16, 24)]
room = P.ValueTracker(0)         # the lines at 16 and 24 give way to the formula
clear = [box(X0 - .05, qy(q) - .03, TX0, qy(q) + .03, color=BG, z=-4.5) for q in (16, 24)]
for m in clear:
    m.node.opacity = room.value
much_marks = [number(str(q), X0 - .2, qy(q), P.RIGHT) for q in (0, 8, 16, 24)]
much_base = P.Line((X0, QB, 0), (tx(T), QB, 0), color=MUTE, stroke_width=2.5, z_index=6)
much_ticks = [P.Line((tx(t), QB, 0), (tx(t), QB - .08, 0), color=MUTE, stroke_width=2.5, z_index=6) for t in range(11)]
much_seconds = [number(f"{t}" if t < T else "10 s", tx(t), QB - .27) for t in range(0, 11, 2)]
how_much = heading("How much", "Q", "litres", -.36)

# ------------------------------------------------------------------ the rate curve
CURVE = np.linspace(0, T, 241)
drawn = X.where(act.value < 1.5, clamp(pour.value, 0, T), T)
curve = P.VMobject(expression_points=True, color=INK, stroke_width=5.5, z_index=8)
curve.set_points_as_corners([P.mobject.point([tx(X.minimum(t, drawn)), ry(flow(X.minimum(t, drawn))), 0.0]) for t in CURVE])
pen_at = clamp(pour.value, 0, T)
pen = P.Dot((tx(pen_at), ry(flow(pen_at)), 0.), radius=.095, color=INK, z_index=9)
pen_line = P.Line((tx(pen_at), RB, 0.), (tx(pen_at), ry(flow(pen_at)), 0.), color=INK, stroke_width=3, z_index=7)
show([pen, pen_line], X.logical_and(act.value < 1.5, pour.value > 0))

# ------------------------------------------------------------------ the tap and the tank
running = X.where(act.value < 1.5, pour.value, X.where(act.value > 2.5, clock.value, T + 1))
PIPE_Y = 2.72


def pipe(points, color, width, z):
    m = P.VMobject(color=color, stroke_width=width, z_index=z)
    m.set_points_as_corners([np.array((x, y, 0.)) for x, y in points])
    return m


def bent(r, dx=0.0, dy=0.0):
    cx, cy = TCX + r, PIPE_Y - r
    turn = [(cx - r * math.sin(a), cy + r * math.cos(a)) for a in np.linspace(0, math.pi / 2, 48)]
    return [(x + dx, y + dy) for x, y in [(8.2, PIPE_Y), *turn, (TCX, SPOUT + .34)]]


tap = P.VGroup(
    pipe(bent(.5), STEEL_DARK, 47, 20),
    pipe(bent(.5, dx=-.02, dy=.035), STEEL, 39, 20.1),
    box(TCX - .235, SPOUT + .1, TCX + .235, SPOUT + .45, color=STEEL_DARK, z=20.05),
    box(TCX - .215, SPOUT + .1, TCX + .175, SPOUT + .45, color=STEEL, z=20.15),
    pipe([(x - .075, y + .11) for x, y in bent(.5)[:-1]], STEEL_LIGHT, 6, 20.2),
    P.RoundedRectangle(corner_radius=.07, width=.68, height=.22, color=STEEL_DARK, fill_opacity=1, stroke_width=0,
                       z_index=20.3).move_to((TCX, SPOUT + .11, 0)),
    P.RoundedRectangle(corner_radius=.05, width=.6, height=.12, color=STEEL_LIGHT, fill_opacity=1, stroke_width=0,
                       z_index=20.4).move_to((TCX - .02, SPOUT + .14, 0)),
)
VALVE = (TCX + 1.55, PIPE_Y)
open_ = flow(running) / 4.6
turned = P.PI / 2 * (1 - .92 * open_)
collar = P.RoundedRectangle(corner_radius=.08, width=.72, height=.66, color=STEEL_DARK, fill_opacity=1, stroke_width=0,
                            z_index=20.5).move_to((*VALVE, 0))
lever = P.Line((VALVE[0], VALVE[1], 0.), (VALVE[0] + .86 * X.cos(turned), VALVE[1] + .86 * X.sin(turned), 0.),
               color="#ff6f61", stroke_width=19, z_index=20.8)
hub = P.Dot((*VALVE, 0), radius=.17, color="#ff6f61", z_index=20.9)
hub_eye = P.Dot((*VALVE, 0), radius=.065, color="#ffd3cc", z_index=21)

WALL = .0325
glass = box(TX0 - WALL, QB - WALL, TX1 + WALL, RIM - .08, color=GLASS, z=-6)
LIP = .17
lip = [(LIP * (1 - math.cos(a)), LIP * math.sin(a)) for a in np.linspace(math.pi / 2, 0, 9)]
tank = pipe([*[(TX0 - WALL - x, RIM - LIP + y) for x, y in lip], (TX0 - WALL, QB - WALL), (TX1 + WALL, QB - WALL),
             *[(TX1 + WALL + x, RIM - LIP + y) for x, y in lip[::-1]]], INK, 6.5, 12)
sheen = P.RoundedRectangle(corner_radius=.05, width=.1, height=RIM - QB - .5, color="#ffffff", fill_opacity=.14, stroke_width=0,
                           z_index=11.5).move_to((TX0 + .2, (RIM + QB) / 2 - .04, 0))

# ------------------------------------------------------------------ act 1: plain water
stirring = flow(running - .2)


def ripple(x, base):
    d = X.sin(11 * abs(x - TCX) - 10 * X.time()) * math.exp(-.7 * abs(x - TCX))
    return base + stirring * .011 * (1 + d)


ACROSS = np.linspace(TX0, TX1, 101)
water_top = amount(clamp(pour.value - .12, 0, T)) * (1 - empty.value)
water = shape((TX0, QB), (TX1, QB), *[(float(x), ripple(float(x), qy(water_top))) for x in ACROSS[::-1]], color=WATER, z=1)
show(water, act.value < 1.5)

now = X.where(act.value < 1.5, qy(water_top), qy(amount_drawn(clamp(clock.value, 0, T))))
_c = np.linspace(-1, T + 1, 481)
tint = [table(-1, T + 1, [ramp(t)[k] for t in _c]) for k in range(3)]
plain = P.ManimColor(WATER)
stream_color = tuple(X.where(act.value < 1.5, float(plain[k]), tint[k](running)) for k in range(3))
DROPS = 64
half = [(lerp(SPOUT + .1, now, k / DROPS), .056 * jet(running - .32 * (k / DROPS)**.6)) for k in range(DROPS + 1)]
stream = shape(*[(TCX - w, y) for y, w in half], *[(TCX + w, y) for y, w in half[::-1]], color=stream_color, z=10)
show(stream, X.logical_or(act.value < 1.5, act.value > 2.5))


# ------------------------------------------------------------------ the pieces
def pieces(n):
    """Their edges, their heights (the rate at the middle of each) and the amounts up to each edge."""
    edges = np.linspace(0, T, n + 1)
    heights = rate((edges[1:] + edges[:-1]) / 2)
    return edges, heights, np.concatenate([[0], np.cumsum(heights) * T / n])


edges, heights, sums = pieces(COARSE)
colors = [ramp((a + b) / 2) for a, b in zip(edges[:-1], edges[1:])]
GAP, CUT = .035, .015                          # between pieces under the curve, and between layers
FLIGHT, EVERY = 1.15, .62                      # how long a piece flies, and how often one leaves
HOVER = (TCX, RIM + .42)


def flight(i):
    """How far piece i is on its way: 0 to .7 it travels, to .92 it drops, then its layer reaches back."""
    return lead.value if i == 0 else X.maximum(fall.value - (i - 1) * EVERY, 0.0) / FLIGHT


flying, ghosts, bands, steps = [], [], [], []
landed = []
for i, (a, b, r, color) in enumerate(zip(edges[:-1], edges[1:], heights, colors)):
    u = flight(i)
    landed.append(ease((u - .88) / .16))
    if r * UR < .02:
        r = 0.0
    else:
        go, drop = ease(u / .72), clamp((u - .72) / .2)**2
        turn = ease((go - .05) / .85)
        up = ease((rise.value - (.5 + .09 * (i - 1) if i else 0)) / .5)
        w0, h0 = UX * (b - a), UR * r
        cx, cy = tx((a + b) / 2), RB + h0 / 2
        mx, my = lerp(cx, HOVER[0], .5), max(cy, HOVER[1]) + lerp(1.15, -.1, i / (COARSE - 1))   # the later ones pass under the tap
        x = (1 - go)**2 * cx + 2 * go * (1 - go) * mx + go**2 * HOVER[0]
        y = (1 - go)**2 * cy + 2 * go * (1 - go) * my + go**2 * HOVER[1]
        w = w0 * X.exp(turn * math.log(W / w0))
        h = w0 * h0 / w
        y = lerp(y, qy(sums[i]) + h0 * w0 / W / 2, drop)
        inset = GAP / 2 * (1 - drop)
        piece = box(x - w/2 + inset, y - h/2, x + w/2 - inset, y + h/2 - CUT * drop, color=color, z=9.4)
        show(piece, X.logical_and(u > 0, X.logical_and(act.value < 2.5, fine.value <= 0)))
        flying.append(piece)
        left = X.where(u > 0, .22 + .78 * relight.value, 1.0)
        rest = box(tx(a) + GAP / 2, RB, tx(b) - GAP / 2, RB + h0 * up, color=dim(color, left), z=2)
        show(rest, X.logical_and(X.logical_and(act.value > 1.5, act.value < 2.5), X.logical_and(up > 0, fine.value <= 0)))
        ghosts.append(rest)
    reach = ease((u - .95) / .42)
    if r:
        low, high = lerp(TX0 - WALL, tx(a), reach), lerp(TX0 - WALL, tx(b), reach)
        band = shape((low, qy(sums[i])), (TX0 - WALL, qy(sums[i])), (TX0 - WALL, qy(sums[i + 1]) - CUT), (high, qy(sums[i + 1]) - CUT),
                     color=dim(color), z=2)
        show(band, X.logical_and(u > .95, X.logical_and(act.value < 2.5, fine.value <= 0)))
        bands.append(band)
    go = ease((u - 1.12) / .28)
    step = P.Line((tx(a), qy(sums[i]), 0.), (lerp(tx(a), tx(b), go), qy(lerp(sums[i], sums[i + 1], go)), 0.), color=INK,
                  stroke_width=5.5, z_index=8)
    show(step, X.logical_and(u > 1.12, X.logical_and(act.value < 2.5, fine.value <= 0)))
    steps.append(step)

# ------------------------------------------------------------------ twice as many, and again, and again
CLOSE = .35                                    # of a step: how long the finest cuts take to close
finer = []
before = (heights, sums, colors)
for k in (1, 2, 3):
    n = COARSE * 2**k
    e, hs, qs = pieces(n)
    cs = [ramp((a + b) / 2) for a, b in zip(e[:-1], e[1:])]
    old_h = np.repeat(before[0], 2)
    old_q = np.interp(e, np.linspace(0, T, n // 2 + 1), before[1])
    m = ease((fine.value - (k - 1)) / .85)
    here = X.logical_and(act.value < 2.5, X.logical_and(fine.value > k - 1, fine.value <= (k if k < 3 else 3 + CLOSE)))
    shut = 1 - clamp((fine.value - 3) / CLOSE) if k == 3 else 1.0       # the last cuts close
    was, gap = GAP / 2**(k - 1), GAP / 2**k * shut
    line_was, line = CUT / 2**(k - 1), CUT / 2**k * shut
    group = []
    q = [lerp(float(a), float(b), m) for a, b in zip(old_q, qs)]
    for j in range(n):
        if max(old_h[j], hs[j]) * UR < .02:
            continue
        color = P.interpolate_color(before[2][j // 2], cs[j], m)
        weak = P.interpolate_color(dim(before[2][j // 2]), dim(cs[j]), m)
        # the cut opens between two halves; the cuts that were there get finer
        left = lerp(was if j % 2 == 0 else 0.0, gap, m) / 2
        right = lerp(was if j % 2 else 0.0, gap, m) / 2
        cut = lerp(line_was if j % 2 else 0.0, line, m)
        group += [box(tx(e[j]) + left, RB, tx(e[j + 1]) - right, ry(lerp(float(old_h[j]), float(hs[j]), m)), color=color, z=2),
                  box(TX0, qy(q[j]), TX1, qy(q[j + 1]) - cut, color=color, z=2),
                  shape((tx(e[j]), qy(q[j])), (TX0 - WALL, qy(q[j])), (TX0 - WALL, qy(q[j + 1]) - cut), (tx(e[j + 1]), qy(q[j + 1]) - cut),
                        color=weak, z=2)]
    path = P.VMobject(expression_points=True, color=INK, stroke_width=5.5, z_index=8)
    path.set_points_as_corners([P.mobject.point([float(tx(t)), qy(v), 0.0]) for t, v in zip(e, q)])
    group.append(path)
    show(group, here)
    finer += group
    before = (hs, qs, cs)

# ------------------------------------------------------------------ the curve itself, and act 3's clock
m = ease((fine.value - 3 - CLOSE) / .6)
c = clamp(clock.value, 0, T)
here = fine.value > 3 + CLOSE
smooth_ = []
e = nodes
top = rate(e)
old_h, old_q = np.repeat(before[0], 2), np.interp(e, np.linspace(0, T, FINEST // 2 + 1), before[1])
q = [lerp(float(a), float(b), m) for a, b in zip(old_q, node_q)]
own = [ramp((a + b) / 2) for a, b in zip(e[:-1], e[1:])]


def lit(j, base, k=.6):
    d = (float(e[j]) - pulse.value) / .42
    return P.interpolate_color(base, "#ffffff", k * X.exp(-d * d))


def strip(j):
    """Piece j's right edge and the heights of its two sides, up to the clock."""
    a, b = float(e[j]), float(e[j + 1])
    part = clamp((c - a) / (b - a))
    l, r = (lerp(float(old_h[j]), float(top[i]), m) for i in (j, j + 1))
    return tx(lerp(a, b, part)), ry(l), ry(lerp(l, r, part))


for j in range(FINEST):
    if max(top[j], top[j + 1], old_h[j]) * UR < .004:
        continue
    a, b = float(e[j]), float(e[j + 1])
    color = P.interpolate_color(before[2][j // 2], own[j], m)
    weak = P.interpolate_color(dim(before[2][j // 2]), dim(own[j]), m)
    # each goes on under the next one, so that no seam shows between them
    right, l, r = strip(j)
    corners = [(right, r), (tx(a), l)]
    if j + 1 < FINEST:
        right2, l2, r2 = strip(j + 1)
        corners, right = [(right2, r2), (right, l2), *corners], right2
    j2 = float(e[min(j + 2, FINEST)])
    high = X.where(c < j2, qy(amount_drawn(c)), qy(q[min(j + 2, FINEST)]))
    middle = X.where(c < b, qy(amount_drawn(c)), qy(q[j + 1]))
    trio = [shape((tx(a), RB), (right, RB), *corners, color=lit(j, color), z=2),
            box(TX0, qy(q[j]), TX1, high, color=lit(j, color), z=2),
            shape((tx(a), qy(q[j])), (TX0 - WALL, qy(q[j])), (TX0 - WALL, high), (tx(X.minimum(j2, c)), high),
                  (tx(X.minimum(b, c)), middle), color=lit(j, weak, .45), z=2)]
    show(trio, X.logical_and(here, c > a))
    smooth_ += trio

path = P.VMobject(expression_points=True, color=INK, stroke_width=5.5, z_index=8)
path.set_points_as_corners([P.mobject.point([tx(X.minimum(float(t), c)), X.where(c < float(t), qy(amount_drawn(c)), qy(v)), 0.0])
                            for t, v in zip(e, q)])
show(path, here)
smooth_.append(path)

cap = shape((TX0, now - .02), (TX1, now - .02), *[(float(x), ripple(float(x), now)) for x in ACROSS[::-1]], color=stream_color, z=2.5)
moving = X.logical_and(act.value > 2.5, X.logical_and(clock.value > .2, clock.value < T + .3))
show(cap, moving)
live = P.ValueTracker(0)                       # how much of act 3's pointers shows
at_top, at_low = (tx(c), ry(flow(c)), 0.), (tx(c), qy(amount_drawn(c)), 0.)
stand = [P.Line((p[0], base, 0.), p, color=INK, stroke_width=3.5, z_index=7) for p, base in ((at_top, RB), (at_low, QB))]
level_line = P.Line(at_low, (TX0 - WALL, at_low[1], 0.), color=INK, stroke_width=2.5, z_index=7)
slope = flow(c) * UQ / UX
run_ = .56 / X.sqrt(1 + slope * slope)
back = X.minimum(run_, at_low[0] - X0)
tangent = P.Line((at_low[0] - back, at_low[1] - back * slope, 0.), (at_low[0] + run_, at_low[1] + run_ * slope, 0.), color=INK,
                 stroke_width=4, z_index=8.5)
dots = [P.Dot(p, radius=.105, color=INK, z_index=9) for p in (at_top, at_low)]
eyes = [P.Dot(p, radius=.06, color=stream_color, z_index=9.1) for p in (at_top, at_low)]
level_line.node.opacity = .55 * live.value
for mob in (*stand, tangent, *dots, *eyes):
    mob.node.opacity = live.value

# ------------------------------------------------------------------ the level, in litres
total = sum((s1 - s0) * l for s0, s1, l in zip(sums[:-1], sums[1:], landed))
stages = [float(pieces(COARSE * 2**k)[2][-1]) for k in range(4)] + [TOTAL]
refined = stages[0]
for k in range(1, 5):
    refined = refined + (stages[k] - stages[k - 1]) * ease((fine.value - (k - 1)) / .85)
litres = X.where(act.value < 1.5, water_top, X.where(act.value < 2.5, X.where(fine.value > 0, refined, total), amount_drawn(c)))
level = qy(litres)
arrow = shape((TX1 + .17, level), (TX1 + .36, level + .11), (TX1 + .36, level - .11), color=INK, z=12)
GX, DIGIT = TX1 + .46, .215
shown = X.floor(litres * 10 + .5)
slip = X.where(shown < 100, -DIGIT, 0.0)                      # below ten the number starts where its tens would
gauge = []
for place, x in ((100, 0), (10, 1), (1, 2.45)):                 # tens, ones, tenths
    for d in range(10):
        if place == 100 and not 0 < d < 3:
            continue
        glyph = sans(str(d), 42).move_to((GX + (x + .5) * DIGIT, 0, 0))
        at = float(glyph.get_center()[1])
        glyph.shift((slip, level - at, 0))
        glyph.node.visible = X.where(X.eq(X.mod(X.floor(shown / place), 10), float(d)), 1.0, 0.0)
        gauge.append(glyph)
point = P.Dot((GX + 2.22 * DIGIT + slip, level - .125, 0.), radius=.026, color=INK)  # lint: ok JUMPS the number gains its tens digit at 10
gauge += [point, sans("L", 36, MUTE).move_to((GX + 4.2 * DIGIT, 0, 0)).shift((slip, level - .022, 0))]
gauge = P.VGroup(*gauge)
ask = sans("?", 56, weight=1.3)
ask.always.next_to(arrow, P.RIGHT, buff=.14)

# ------------------------------------------------------------------ the sum, written where the second graph leaves room
FORMULA = (X0, -1.18, 0)


def written(tex, size=44, **style):
    m = P.MathTex(*([tex] if isinstance(tex, str) else tex), font_size=size, color=INK, **style)
    return m.move_to(FORMULA).align_to(FORMULA, P.LEFT)


one = written([r"\mathsf{3\,L/s}", r"\times", r"\mathsf{1\,s}", "=", r"\mathsf{3\,L}"])
summed = written(["Q", "=", r"\sum", r"r\,\Delta t"])
integral = written(["Q", "=", r"\int_0^{10}", r"r\,dt"])
answer = written(["Q", "=", r"\int_0^{10}", r"r\,dt", "=", r"\mathsf{24\,L}"])

def measure(a, b, cap=.075):
    """A dimension line from a to b, with a cap at each end."""
    (x0, y0), (x1, y1) = a, b
    n = np.array((y0 - y1, x1 - x0)) / math.hypot(x1 - x0, y1 - y0) * cap
    ends = [((x0 - n[0], y0 - n[1]), (x0 + n[0], y0 + n[1])), (a, b), ((x1 - n[0], y1 - n[1]), (x1 + n[0], y1 + n[1]))]
    return P.VGroup(*[P.Line((*p, 0), (*q, 0), color=INK, stroke_width=4, z_index=9) for p, q in ends])


tall = measure((tx(1) + .16, RB + .02), (tx(1) + .16, ry(3)))
tall_label = P.MathTex(r"\mathsf{3\,L/s}", font_size=40, color=INK).next_to(tall, P.RIGHT, buff=.12)
wide = measure((tx(0) + .02, RB - .16), (tx(1) - .02, RB - .16))
wide_label = P.MathTex(r"\mathsf{1\,s}", font_size=38, color=INK).next_to(wide, P.DOWN, buff=.1)

# how wide a piece is, over the one that starts at 7 s: the sum's delta t, halved as the pieces are
WIDTHS = [r"\mathsf{1\,s}", *(rf"\mathsf{{1/{2**k}\,s}}" for k in (1, 2, 3))]
wide_now = 1.0
for k in (1, 2, 3):
    wide_now = wide_now - .5**k * ease((fine.value - (k - 1)) / .85)
FROM, OVER = 7, ry(PEAK) + .17
ends = tx(FROM) + .02, tx(FROM + wide_now) - .02
span = [P.Line((ends[0], OVER, 0.), (ends[1], OVER, 0.), color=INK, stroke_width=4, z_index=9),
        *[P.Line((x, OVER - .075, 0.), (x, OVER + .075, 0.), color=INK, stroke_width=4, z_index=9) for x in ends]]
sizes = [P.MathTex(r"\Delta t", "=", w, font_size=38, color=INK) for w in WIDTHS]
for size in sizes:
    size.shift(np.array((tx(FROM), OVER + .3, 0)) - size[0].get_corner(P.DL) - np.array((0, .14, 0)))

# ------------------------------------------------------------------ the film
view = scene.camera.frame
view.set(width=6.6).move_to((4.45, 2.0, 0))
top_row = [*rate_grid, *rate_marks, rate_base, *ticks, *seconds, *how_fast]
low_row = [*much_grid, *much_marks, much_base, *much_ticks, *much_seconds]
scene.add(glass, water, stream, tap, collar, lever, hub, hub_eye, sheen, tank, curve, pen_line, pen)
scene.add(*clear, *ghosts, *bands, *flying, *steps, *finer, *smooth_, cap, *stand, level_line, tangent, *dots, *eyes)

go = pour.animate(run_time=8.2, rate_func=P.linear).set_value(T + .5)
scene.play(go.at(.5), view.animate(run_time=2.6, rate_func=P.smooth).set(width=P.config.frame_width).move_to(P.ORIGIN).at(1.3),
           P.FadeIn(*top_row, run_time=1.3).at(1.8))
scene.play(P.FadeIn(arrow, ask, run_time=.5), P.FadeIn(*how_much, run_time=.6))
scene.wait(.9)
scene.play(P.FadeOut(ask, run_time=.3), empty.animate(run_time=1.0).set_value(1), P.FadeOut(arrow, run_time=.3))
scene.play(act.animate(run_time=0).set_value(2), P.FadeIn(*low_row, run_time=.8))

# one second
scene.play(rise.animate(run_time=.5, rate_func=P.linear).set_value(.5))
scene.play(P.Create(tall, run_time=.5), P.FadeIn(tall_label, run_time=.5))
scene.play(P.FadeOut(*seconds[:2], run_time=.3), P.Create(wide, run_time=.5), P.FadeIn(wide_label, run_time=.5))
scene.wait(.5)
said = P.FadeIn(one[0], shift=.15 * P.DOWN, run_time=.45)
times = P.FadeIn(one[1], shift=.15 * P.DOWN, run_time=.45).at(said.end - .1)
scene.play(said, P.Indicate(tall_label, scale_factor=1.15, color=INK, run_time=.6), times,
           P.FadeIn(one[2], shift=.15 * P.DOWN, run_time=.45).at(times.end - .1),
           P.Indicate(wide_label, scale_factor=1.15, color=INK, run_time=.6).at(times.end - .1))
scene.wait(.4)
measured = P.FadeOut(tall, tall_label, wide, wide_label, run_time=.4)
scene.play(measured, lead.animate(run_time=2.4, rate_func=P.linear).set_value(.92).at(measured.end - .15))
scene.play(P.FadeIn(one[3], one[4], run_time=.5), 
           lead.animate(run_time=.35, rate_func=P.linear).set_value(1.1))
scene.play(lead.animate(run_time=.6, rate_func=P.linear).set_value(1.4), P.FadeIn(arrow, gauge, run_time=.5), P.FadeIn(*seconds[:2], run_time=.4))
scene.wait(.5)

# the other nine
scene.play(rise.animate(run_time=1.3, rate_func=P.linear).set_value(1.8), P.FadeOut(one, run_time=.5))
last = (COARSE - 2) * EVERY + 1.4 * FLIGHT
scene.play(fall.animate(run_time=last, rate_func=P.linear).set_value(last))
scene.play(relight.animate(run_time=.6).set_value(1), P.FadeIn(summed, *span, sizes[0], run_time=.6), room.animate(run_time=.5).set_value(1))
scene.wait(.9)

# finer
for k in (1, 2, 3):
    scene.play(fine.animate(run_time=1.15, rate_func=P.linear).set_value(k), P.Sequential(
        P.FadeOut(sizes[k - 1][2] if k == 1 else shown_size, run_time=.3), P.FadeIn(sizes[k][2], run_time=.4)))
    shown_size = sizes[k][2]
    scene.wait(.4)
to_curve = fine.animate(run_time=1.3, rate_func=P.linear).set_value(4)
scene.play(to_curve, P.Sequential(
    P.FadeOut(*span, *sizes[0][:2], shown_size, run_time=.35).at(to_curve.end - 1.3),
    P.FadeOut(summed[2], summed[3], shift=.12 * P.UP, run_time=.35).at(to_curve.end - .95),
    P.FadeIn(integral[2], integral[3], shift=.12 * P.UP, run_time=.45)))
scene.wait(1.2)

# all of it at once, as it happens
scene.play(act.animate(run_time=0).set_value(3))
scene.play(clock.animate(run_time=1.5, rate_func=P.smooth).set_value(-.3), P.FadeOut(*summed[:2], *integral[2:], run_time=.5),
           room.animate(run_time=.5).set_value(0))
scene.play(live.animate(run_time=.4).set_value(1))
scene.play(clock.animate(run_time=8.8, rate_func=P.linear).set_value(T + .5))
scene.play(live.animate(run_time=.5).set_value(0), P.FadeIn(answer, run_time=.7), room.animate(run_time=.5).set_value(1))
scene.play(pulse.animate(run_time=4.4, rate_func=P.linear).set_value(T + 1.3))
scene.wait(1.6)

if __name__ == "__main__":
    P.run(scene)
