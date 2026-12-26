"""Molarity, seen three ways at once: the color of a solution, the ions in it, and the number.

Copper sulfate is dissolved, diluted and poured. A few values drive every picture: the liters in the beaker, how much
salt has dissolved, how much has been poured off. The level, the color, the specks, the ions under the lens and the
fraction all follow from those, so they can't disagree."""

import copy

import numpy as np

import palladion as P
from palladion import expr as X

# ---- the chemistry ------------------------------------------------------------------------------------------------
MOLES, FIRST, FULL, TAKEN = .5, .5, 1.0, .2       # mol of salt; liters at first, after adding water, poured off
IONS = 8                                          # of each kind under the lens at the first molarity

# ---- the look -----------------------------------------------------------------------------------------------------
INK = "#22284a"
CLEAR, HALF, STRONG = "#dcebee", "#58b3ee", "#0a5cc7"      # the solution at none, half and all of the first molarity
MOL, LITER = "#b0400f", "#0f56b8"                          # moles are written in copper, liters in blue
FLOOR, HORIZON = -2.9, -2.2                                # where the glasses stand, and the back edge of the table
EYE = .13                                                  # how far round things open towards us
LENS, REACH = np.array([2.72, 1.72, 0]), 1.82              # the lens, and its radius
PLAIN = dict(fill_opacity=1, stroke_width=0)

# ---- the glassware: volume is width squared times height, so a level in one can be read in the other --------------
BEAKER = dict(x=-4.1, w=2.9, H=4.3)
GLASS = dict(x=-1.2, w=1.7, H=2.7)
PER_LITER = 3.2 * BEAKER["w"]**2
LIP = np.array([BEAKER["x"] + BEAKER["w"] / 2, FLOOR + BEAKER["H"], 0])
OVER = np.array([-1.57, .76, 0])                           # where the beaker's lip goes to pour


def height(volume, ware):
    return volume * PER_LITER / ware["w"]**2


P.set_theme(font="Noto Sans", number_font="Noto Sans", background="#efc094")
scene = P.Scene(fps=60)
VOICE = dict(provider="elevenlabs", model="eleven_multilingual_v2", voice="JBFqnCBsd6RMkjVDRZzb")

liters = P.ValueTracker(FIRST - .03)       # made up in the beaker, before any is poured off
poured, caught = P.ValueTracker(0), P.ValueTracker(0)      # what has left it, and what has reached the glass
melted, rising = P.ValueTracker(0), P.ValueTracker(.04)    # how much salt has dissolved, how far up it has spread
drop = P.ValueTracker(0)                   # seconds since the first crystal was let go
lean, carry = P.ValueTracker(0), P.ValueTracker(0)         # 1 tipped until the liquid is at the lip; 1 over the glass
wink = P.ValueTracker(0)                   # the specks shown up for a moment
chosen = P.ValueTracker(0)                 # which the fraction is about: 0 the beaker, 1 the glass

strength = melted.value * FIRST / liters.value             # molarity, as a share of the first
level = height(liters.value - poured.value, BEAKER)
slope = lean.value * X.arctan((BEAKER["H"] - level) / (BEAKER["w"] / 2))


def solution(c, light=0.):
    """The color of a solution at the share `c` of the first molarity, mixed with `light` of white."""
    mixed = X.where(c < .5, P.interpolate_color(CLEAR, HALF, X.clip(2 * c, 0, 1)),
                    P.interpolate_color(HALF, STRONG, X.clip(2 * c - 1, 0, 1)))
    return P.interpolate_color(mixed, "#ffffff", light) if light else mixed


@P.cached
def scattered(n, width, seed):
    """`n` places in a strip, evenly spread but in no rows: x from the middle, and the share of the height."""
    g = np.random.default_rng(seed)
    got = [g.uniform(0, 1, 2)]
    while len(got) < n:
        tries = g.uniform(0, 1, (40, 2))
        got.append(tries[int(np.argmax([min(((t - q)**2).sum() for q in got) for t in tries]))])
    return np.array([((a - .5) * width, b) for a, b in got])


# ---- the room -----------------------------------------------------------------------------------------------------
wall = P.Rectangle(width=30, height=17, fill_color=P.LinearGradient("#f3cda6", "#edb888"), **PLAIN)
panes = P.VGroup(*(P.Polygon(*((x + .42 * y + a, y + b, 0) for a, b in ((0, 0), (2.5, 0), (2.5 + .42 * 2.9, 2.9), (.42 * 2.9, 2.9))),
                             fill_color="#fff0d8", fill_opacity=.5, stroke_width=0).set_edge(.3)
                   for x in (-5.6, -2.75) for y in (-1.7, 1.5)))
table = P.Rectangle(width=30, height=6, fill_color=P.LinearGradient({0: "#f7e3cb", .3: "#fbeedd", 1: "#fdf5ea"}), **PLAIN).move_to((0, HORIZON - 3, 0))
crease = P.Rectangle(width=30, height=.5, fill_color=P.LinearGradient(("#a8623a", 0), ("#a8623a", .22)), **PLAIN).move_to((0, HORIZON + .25, 0))
scene.add(wall, panes, crease, table)


def shade(ware, c, there, dx=0., stands=1.):
    """What a glass throws on the table: its shadow, and in it the light its liquid has colored."""
    x, w = ware["x"], ware["w"]
    dark = P.Ellipse(width=1.5 * w, height=.2 * w, fill_color="#a5653f", stroke_width=0).move_to((x + .3 * w, FLOOR - .1, 0))
    foot = P.Ellipse(width=1.02 * w, height=.17 * w, fill_color="#7a3f2c", stroke_width=0).move_to((x + .02 * w, FLOOR - .05, 0))
    core = P.RadialGradient((solution(c, .5), 1), (solution(c, .22), .9), (solution(c, .12), .55), (solution(c, .12), 0), focus=.3 * P.LEFT)
    blue = P.Ellipse(width=1.5 * w, height=.2 * w, fill_color=core, stroke_width=0).move_to((x + .42 * w, FLOOR - .11, 0))
    dark.set_fill(opacity=.42 * there).set_edge(.4)
    foot.set_fill(opacity=.4 * stands).set_edge(.16)
    blue.set_fill(opacity=.85 * there * X.clip(1.6 * c + .15, 0, 1))
    return P.VGroup(dark, blue, foot).shift((dx, 0, 0))


def profile(ware, inset=0.):
    """The outline of a glass from the side, from its left rim round the foot to its right rim."""
    x, a, b = ware["x"], ware["w"] / 2 - inset, EYE * ware["w"] / 2 + .05 - inset
    s = np.linspace(-1, 1, 81)
    s = np.sign(s) * (1 - (1 - abs(s))**2)                                 # close together at the corners
    foot = [(x + a * t, FLOOR - b * (1 - abs(t)**2.6)**(1 / 2.6), 0) for t in s]
    return [(x - a, FLOOR + ware["H"], 0), *foot, (x + a, FLOOR + ware["H"], 0)]


def vessel(ware, h, c, slope, marks, *, inside=(), falling=(), wet=1.):
    """A glass with liquid up to `h` at its middle, its surface tipped by `slope` against the glass, as one picture."""
    x, w, H = ware["x"], ware["w"], ware["H"]
    left, right, rim = x - w / 2, x + w / 2, (x, FLOOR + H, 0)
    rise = w / 2 * X.tan(slope)
    brim = [(x + w / 2 * np.cos(a), FLOOR + H + EYE * w / 2 * np.sin(a), 0) for a in np.linspace(0, -np.pi, 41)[1:-1]]
    behind = P.Polygon(*profile(ware), *brim, fill_color=P.LinearGradient({0: ("#ffffff", .5), .2: ("#ffffff", .2), .8: ("#ffffff", .2), 1: ("#ffffff", .45)}, direction=P.RIGHT), **PLAIN)
    back = P.Ellipse(width=w, height=EYE * w, fill_color="#ffffff", fill_opacity=.3, stroke_color="#6a5f7c", stroke_width=2).move_to(rim)

    corners = [(left, FLOOR - .4, 0), (right, FLOOR - .4, 0), (right, FLOOR + h + rise, 0), (left, FLOOR + h - rise, 0)]
    round_it = P.LinearGradient({0: solution(c, .34), .16: solution(c, .16), .36: solution(c), .62: solution(c), .86: solution(c, .2), 1: solution(c, .42)}, direction=P.RIGHT)
    filled = P.Polygon(*corners, fill_color=round_it, fill_opacity=.94, stroke_width=0)
    deep = P.Polygon(*corners, fill_color=P.LinearGradient(("#062a86", 0), ("#062a86", .34 * X.clip(c, 0, 1))), **PLAIN)
    liquid = P.Layer(filled, deep, *inside, clip=P.Polygon(*profile(ware, .05)), opacity=wet)
    surface = P.Ellipse(width=(w - .1) / X.cos(slope), height=EYE * w).move_to((x, FLOOR + h, 0))
    surface.set_fill(P.LinearGradient(solution(c, .62), solution(c, .34)), .96 * wet).set_stroke("#ffffff", 1.6, .85 * wet).rotate(slope)

    outline = P.VMobject().set_points_as_corners(profile(ware)).set_stroke("#54587f", 2.6, .8)
    inner = P.VMobject().set_points_as_corners(profile(ware, .04)).set_stroke("#ffffff", 2, .6)
    shine = P.RoundedRectangle(corner_radius=.05 * w, width=.1 * w, height=H * .72, fill_color="#ffffff", fill_opacity=.6,
                               stroke_width=0).move_to((left + .13 * w, FLOOR + H * .5, 0)).set_edge(.1)
    thin = P.RoundedRectangle(corner_radius=.02, width=.05, height=H * .62, fill_color="#ffffff", fill_opacity=.6,
                              stroke_width=0).move_to((right - .055 * w, FLOOR + H * .47, 0)).set_edge(.05)
    front = P.Ellipse(width=w, height=EYE * w).move_to(rim).set_stroke("#ffffff", 5, .95)
    edge = P.Ellipse(width=w + .06, height=EYE * w + .06).move_to(rim).set_stroke("#54587f", 1.8, .75)
    return P.Layer(behind, back, liquid, surface, *falling, inner, outline, shine, thin, *marks, edge, front)


def scale_marks(ware, step, upto, long):
    x = ware["x"] + ware["w"] * .5 - .24
    return [P.Line((x - (.5 if k % long == 0 else .28), FLOOR + height(k * step, ware), 0), (x, FLOOR + height(k * step, ware), 0),
                   stroke_color="#ffffff", stroke_width=3.4 if k % long == 0 else 2.2, stroke_opacity=.95) for k in range(1, round(upto / step) + 1)]


def rings(x, y, w, on, rate=1.1):
    """Rings running out over a surface that something falls into."""
    out = []
    for i in range(3):
        run = X.mod(rate * X.time() + i / 3, 1.)
        out.append(P.Ellipse(width=.1 + w * run, height=(.1 + w * run) * EYE).move_to((x, y, 0)).set_stroke("#ffffff", 2.4, .9 * on * (1 - run)))
    return out


# ---- the beaker ---------------------------------------------------------------------------------------------------
rng = np.random.default_rng(11)
SPECKS = 150
specks = []
for dx, share in scattered(SPECKS, BEAKER["w"] - .34, 3):
    a, b = rng.uniform(0, 6.28, 2)
    f = share * liters.value / (liters.value - poured.value)        # how high in what is left; above 1 it has gone
    y = FLOOR - .02 + f * rising.value * (level + dx * X.tan(slope) - .1) + .03 * X.sin(1.1 * X.time() + b)
    specks.append(P.Dot((BEAKER["x"] + dx + .03 * X.sin(.9 * X.time() + a), y, 0), radius=.027 * (1 + .7 * wink.value), color="#ffffff").set_opacity(
        .85 * X.clip(3 * melted.value - 1.6 * share, 0, 1) * X.clip((1 - f) * 14 + .6, 0, 1)))


def crystal(i):
    """One crystal, let go a moment after the one before: it falls, slows in the water, comes to rest and dissolves."""
    g = np.random.default_rng(40 + i)
    r, dx, spin, phase = g.uniform(.13, .2), g.uniform(-.75, .75), g.uniform(-4, 4), g.uniform(0, 6)
    top, under = 3.3, FLOOR + height(FIRST - .03, BEAKER)
    rest = FLOOR - .02 + g.uniform(0, .12)
    t = X.maximum(drop.value - .14 * i, 0)
    into = float(np.sqrt((top - under) / 7))
    sunk = 1 - X.exp(-3.4 * X.maximum(t - into, 0))
    y = X.where(t < into, top - 7 * t * t, under + (rest - under) * sunk)
    turn = phase + spin * X.minimum(t, into) + .35 * spin * sunk
    at = np.array([[0, 1.15], [.95, .45], [.8, -.7], [-.1, -1.1], [-.95, -.4], [-.75, .6], [.1, .1]]) * r
    face = lambda ks, color: P.Polygon(*((*at[k], 0) for k in ks), fill_color=color, **PLAIN)
    body = P.VGroup(face((0, 1, 6, 5), "#7cc6f5"), face((5, 6, 3, 4), "#2f8be0"), face((1, 2, 3, 6), "#0d57bd"))
    size = X.clip(1.25 - 1.3 * melted.value - .025 * i, 0, 1)
    return body.scale(X.maximum(size, .001)).rotate(turn).shift((BEAKER["x"] + dx * (1 + .25 * sunk), y, 0)).set_opacity(X.where(t > 0, 1., 0.))


crystals = [crystal(i) for i in range(10)]
splash = X.clip(4 * (drop.value - .75), 0, 1) * X.clip(1.6 * (2.9 - drop.value), 0, 1)
cloud = P.Rectangle(width=BEAKER["w"], height=1.9, fill_color=P.LinearGradient({0: ("#1f78dc", 0), .55: ("#1f78dc", .55), 1: ("#0a5cc7", 1)}), stroke_width=0).move_to((BEAKER["x"], FLOOR + .6, 0))
cloud.set_fill(opacity=X.clip(4 * melted.value, 0, 1) * X.clip(2 * (1 - melted.value), 0, 1))

jet_head, jet_tail = P.ValueTracker(0), P.ValueTracker(0)                  # water from above: its lower and upper end
jet_x, jet_top = BEAKER["x"] - .35, 4.6
jet = [P.Line((jet_x + a, jet_top + (FLOOR + level - jet_top) * jet_tail.value, 0), (jet_x + a, jet_top + (FLOOR + level - jet_top) * jet_head.value, 0),
              stroke_color=color, stroke_width=width, stroke_opacity=.95)
       for a, color, width in ((0, "#9cc3d6", 17), (0, "#dff0f5", 12), (-.03, "#ffffff", 3.5))]
jetting = X.clip(8 * (jet_head.value - .9), 0, 1) * X.clip(8 * (1 - jet_tail.value), 0, 1)

beaker = vessel(BEAKER, level, strength, slope, scale_marks(BEAKER, .1, 1.1, 5), inside=[cloud, *specks],
                falling=[*rings(BEAKER["x"], FLOOR + level, 2.4, splash), *rings(jet_x, FLOOR + level, 1.9, jetting, 1.7), *jet, *crystals])
beaker.rotate(-slope, about_point=LIP).shift(((OVER - LIP)[0] * carry.value, (OVER - LIP)[1] * carry.value + .55 * X.sin(P.PI * carry.value), 0))

# ---- the glass, and what is poured into it ------------------------------------------------------------------------
filled_to = height(caught.value, GLASS)
taken = [P.Dot((GLASS["x"] + dx + .02 * X.sin(.9 * X.time() + 9 * dx), FLOOR - .02 + share * (height(TAKEN, GLASS) - .1), 0), radius=.027 * (1 + .7 * wink.value), color="#ffffff").set_opacity(
         .85 * X.clip((caught.value / TAKEN - share) * 14, 0, 1)) for dx, share in scattered(round(SPECKS * TAKEN), GLASS["w"] - .3, 8)]
flow_head, flow_tail = P.ValueTracker(0), P.ValueTracker(0)
flow = [P.ParametricFunction(lambda t, a=a: (OVER[0] - .07 + a + .42 * t, OVER[1] - .05 + (FLOOR + filled_to - OVER[1] + .05) * t * t, 0),
                             t_range=(flow_tail.value, flow_head.value), stroke_color=color, stroke_width=width, stroke_opacity=1)
        for a, color, width in ((0, solution(strength, .08), 17), (-.02, solution(strength, .5), 5))]
flowing = X.clip(8 * (flow_head.value - .9), 0, 1) * X.clip(8 * (1 - flow_tail.value), 0, 1)
glass = vessel(GLASS, filled_to, strength, 0 * lean.value, scale_marks(GLASS, .05, .25, 4), inside=taken, wet=X.clip(80 * caught.value, 0, 1),
               falling=[*rings(OVER[0] + .34, FLOOR + filled_to, 1., flowing, 1.7), *flow])

# ---- the lens -----------------------------------------------------------------------------------------------------
SPOT = .15                                                                 # the radius of what the lens enlarges


@P.cached
def crowd(n, seed, start=None):
    """`n` places in the unit disc, as far apart as they go, then each a little out of its place."""
    g = np.random.default_rng(seed)
    around = g.uniform(-1, 1, (9000, 2))
    around = around[(around**2).sum(1) < 1]
    p = around[:n].copy() if start is None else np.array(start)
    for _ in range(60):
        nearest = ((around[:, None] - p[None])**2).sum(-1).argmin(1)
        p = np.array([around[nearest == k].mean(0) if (nearest == k).any() else p[k] for k in range(n)])
    return p + g.normal(0, .07 / np.sqrt(n), p.shape)


def two_kinds(p):
    """Which places are copper, so that neighbors differ as often as they can."""
    best, found = 1e9, None
    g = np.random.default_rng(1)
    near = 1 / (((p[:, None] - p[None])**2).sum(-1) + np.eye(len(p)) * 1e9)
    for _ in range(4000):
        kind = g.permutation([1, -1] * (len(p) // 2))
        if (cost := kind @ near @ kind) < best:
            best, found = cost, kind
    return found


INNER = REACH - .02                                                        # ions stay whole inside the rim
before = crowd(2 * IONS, 5) * INNER
kinds = two_kinds(before)
order = np.argsort((before**2).sum(1))
stay = [*[i for i in order if kinds[i] > 0][:IONS // 2], *[i for i in order if kinds[i] < 0][:IONS // 2]]
after = np.zeros_like(before)
after[stay] = crowd(IONS, 2, before[stay] * 1.3 / INNER) * INNER
room = X.clip((liters.value - FIRST) / (FULL - FIRST), 0, 1)
leaves = {}                                                                # of the others, the outermost first: when it crosses the rim
for sort in (1, -1):
    for k, i in enumerate([i for i in order[::-1] if kinds[i] == sort and i not in stay]):
        leaves[i] = (FIRST * IONS / (IONS - k - .5) - FIRST) / (FULL - FIRST)      # the count is the molarity's, rounded


def way(i, room=room):
    """Where the ion `i` is, from the middle of the lens, as the water spreads the ions out."""
    if i in stay:
        return P.interpolate((*before[i], 0), (*after[i], 0), room)
    r = float(np.linalg.norm(before[i]))
    when, late = leaves[i], X.maximum(room - leaves[i], 0)
    speed = 2 * (REACH - r) / when
    push = max(0, .55 - speed * (1 - when)) / (1 - when)**2                 # so that all of it is out of sight in the end
    out = X.where(room < when, r + (REACH - r) * (room / when)**2, X.minimum(REACH + speed * late + push * late * late, REACH + .8))
    return (before[i][0] / r * out, before[i][1] / r * out, 0)




def ball(r, light, color, dark):
    return P.Circle(r, fill_color=P.RadialGradient(light, color, dark, focus=.4 * P.UL), **PLAIN)


def copper(size=1.):
    return P.VGroup(ball(.215, "#ffc79b", "#e2722c", "#a63f10"), P.Text("2+", font_size=17, weight=P.BOLD, color="#ffffff")).scale(size)  # lint: ok TEXT_STRUCK[*] ions slip out under the lens's rim


def sulfate(size=1.):
    oxygens = [ball(.115, "#ffffff", "#ffe9c4", "#e2b173").shift(.185 * np.array([np.cos(a), np.sin(a), 0])) for a in np.arange(4) * P.PI / 2 + .5]
    return P.VGroup(*oxygens, ball(.135, "#fff2a8", "#f6c93a", "#c98d10")).scale(size)


def view(room, c, rng):
    """What the lens shows of a solution at the share `c` of the first molarity: its color, the water and the ions."""
    ions, waters = [], []
    for i, kind in enumerate(kinds):
        a, b, d = rng.uniform(0, 6.28, 3)
        wobble = (.05 * X.sin(1.3 * X.time() + a) + .03 * X.sin(2.3 * X.time() + b), .05 * X.sin(1.5 * X.time() + d) + .03 * X.sin(2.1 * X.time() + a), 0)
        ion = copper() if kind > 0 else sulfate().rotate(.25 * X.sin(.8 * X.time() + b) + a)
        ions.append(ion.shift(LENS).shift(way(i, room)).shift(wobble))
    for dx, dy in crowd(46, 9) * (REACH + .02):
        a, b = rng.uniform(0, 6.28, 2)
        turn = a + .5 * X.sin(.5 * X.time() + b)
        drop_of = P.VGroup(P.Circle(.105), *(P.Circle(.062).shift((.125 * np.cos(q), .125 * np.sin(q), 0)) for q in (.9, .9 + 1.82)))
        drop_of.set_fill("#ffffff", .17).set_stroke(width=0)
        waters.append(drop_of.rotate(turn).shift(LENS + (dx, dy, 0)).shift((.05 * X.sin(.9 * X.time() + b), .05 * X.cos(.8 * X.time() + a), 0)))
    ground = P.Circle(REACH, fill_color=P.RadialGradient(solution(c, .2), solution(c, .06), solution(c), focus=.3 * P.UL), **PLAIN).move_to(LENS)
    return P.Layer(ground, *waters, *ions, clip=P.Circle(REACH).move_to(LENS))


rim_glow = P.ValueTracker(0)
bezel = P.Circle(REACH + .03, stroke_color="#fffaf2", stroke_width=11).move_to(LENS).set_shadow(color="#6b3416", opacity=.45, blur=.35, offset=(.08, -.14))
hair = P.Circle(REACH + .1, stroke_color="#54587f", stroke_width=1.8, stroke_opacity=.8).move_to(LENS)
flare = P.Circle(REACH + .12, stroke_color=P.WHITE, stroke_width=5, stroke_opacity=rim_glow.value, glow=P.Glow(color="#ffffff", size=.4, strength=.75 * rim_glow.value)).move_to(LENS)
same = copy.deepcopy(rng)                                                  # the two lenses start as one picture
sight = P.Layer(bezel, view(room, strength, rng), bezel.copy().set_shadow(False), hair)

# What the lens showed before the water: it leaves the lens, small, and stays beside it to be compared with.
KEPT, SMALL = np.array([-1.72, 2.62, 0]), .43
kept = P.ValueTracker(0)
old_bezel = P.Circle(REACH + .03, stroke_color="#fffaf2", stroke_width=11 - 4 * kept.value).move_to(LENS).set_shadow(color="#6b3416", opacity=.45, blur=.25, offset=(.05, -.09))
memory = P.Layer(old_bezel, view(0., 1., same), old_bezel.copy().set_shadow(False), hair.copy())
memory.scale(1 - (1 - SMALL) * kept.value, about_point=LENS).shift(tuple(kept.value * v for v in KEPT - LENS))


flare.set_z_index(2.5)


def beam(spot, wide):
    """The light from a spot of radius `SPOT` out to the lens, as far as `wide` says, and the ring round the spot."""
    spot = np.array(spot)
    apex = (spot * REACH - LENS * SPOT) / (REACH - SPOT)                   # where the two edges would meet
    grown = SPOT / REACH + (1 - SPOT / REACH) * wide
    gap = LENS - spot
    turn, half = np.arctan2(gap[1], gap[0]), np.arccos((SPOT - REACH) / np.linalg.norm(gap))
    ends = [np.array([np.cos(turn + s * half), np.sin(turn + s * half), 0]) for s in (1, -1)]
    near = [spot + SPOT * e for e in ends]
    away = [apex + (LENS + REACH * e - apex) * grown for e in ends]
    cone = P.Polygon(near[0], away[0], away[1], near[1], fill_color=P.LinearGradient(("#ffffff", .5), ("#ffffff", .16), start=spot, end=LENS), **PLAIN)
    edges = [P.Line(n, a, stroke_color="#ffffff", stroke_width=2.2, stroke_opacity=.9) for n, a in zip(near, away)]
    ring = P.Circle(SPOT, stroke_color="#ffffff", stroke_width=4.5).move_to(spot)
    return P.VGroup(cone, *edges, ring), apex, grown


IN_BEAKER, IN_GLASS = (BEAKER["x"] + .5, FLOOR + 1.1, 0), (GLASS["x"] + .3, FLOOR + 1.45, 0)
opened, opened2 = P.ValueTracker(0), P.ValueTracker(0)
beam1, apex, grown = beam(IN_BEAKER, opened.value)
beam2, *_ = beam(IN_GLASS, opened2.value)
sight.scale(grown, about_point=apex)

# ---- what the lens has caught -------------------------------------------------------------------------------------


def inside(kind):
    """How many ions of a kind lie under the lens, counted from where they are."""
    total = 0
    for i, k in enumerate(kinds):
        if k == kind:
            x, y, _ = way(i)
            total = total + X.where(x * x + y * y < REACH**2, 1., 0.)
    return total


KEY_X = LENS[0] + REACH + .52
legend = {}
for name, kind, make, words, y in (("copper", 1, copper, "Cu<sup>2+</sup>", .82), ("sulfate", -1, sulfate, "SO<sub>4</sub><sup>2−</sup>", 0.)):
    sign = P.MarkupText(words, font_size=25, color=INK)
    count = P.DecimalNumber(inside(kind), num_decimal_places=0, value_range=(0, IONS), font_size=36, weight=P.BOLD, color=INK)
    icon = make(1.15).move_to((KEY_X, LENS[1] + y, 0))
    count.move_to((KEY_X + .55, LENS[1] + y, 0))
    legend[name] = P.VGroup(icon, count, sign.next_to(count, P.RIGHT, buff=.14))

water = P.VGroup(P.Circle(.115), *(P.Circle(.068).shift((.137 * np.cos(q), .137 * np.sin(q), 0)) for q in (.9, .9 + 1.82))).set_fill("#ffffff", .8).set_stroke(width=0)
water.move_to((KEY_X, LENS[1] - .78, 0))
legend["water"] = P.VGroup(water, P.MarkupText("H<sub>2</sub>O", font_size=25, color=INK).next_to((KEY_X + .32, LENS[1] - .8, 0), P.RIGHT, buff=.06))

# ---- the fraction -------------------------------------------------------------------------------------------------
shown_liters = liters.value * (1 - chosen.value) + TAKEN * chosen.value
molarity = strength * MOLES / FIRST
MID = -1.45


def number(value, unit, color, size):
    return P.DecimalNumber(value, num_decimal_places=2, value_range=(0, 1), unit=unit, font_size=size, weight=P.BOLD, color=color)


def words(text, color, size, **kw):
    return P.Text(text, font_size=size, color=color, **kw)


def over(top, low):
    """Two things one over the other, with a line as long as the longer."""
    wide = max(top.get_width(), low.get_width()) + .16
    return P.VGroup(top.move_to((0, .36, 0)), P.Line((-wide / 2, 0, 0), (wide / 2, 0, 0), stroke_color=INK, stroke_width=3.6), low.move_to((0, -.38, 0)))


def row(*things, gap=.18):
    """Things side by side about the middle of the right half, at the height of the fraction's line."""
    wide, x = sum(t.get_width() for t in things) + gap * (len(things) - 1), 0
    for t in things:
        t.shift(((3.5 - wide / 2 + x + t.get_width() / 2) - t.get_x(), MID, 0))
        x += t.get_width() + gap


name, said = words("molarity", INK, 30, weight=P.BOLD), words("=", INK, 32)
in_words = over(words("moles of solute", MOL, 28), words("liters of solution", LITER, 28))
row(name, said, in_words)
name2, said2 = name.copy().move_to(P.ORIGIN), said.copy().move_to(P.ORIGIN)
in_numbers = over(number(molarity * shown_liters, " mol", MOL, 32), number(shown_liters, " L", LITER, 32))
equals, result = words("=", INK, 32), number(molarity, " M", INK, 36)
row(name2, said2, in_numbers, equals, result)

# ---- the volume at the level of the beaker, and the tags in front of both glasses --------------------------------
at_level = (BEAKER["x"] - BEAKER["w"] / 2 - .1, FLOOR + level, 0)
in_beaker = P.VGroup(P.Polygon(*(np.array(at_level) + d for d in ((0, 0, 0), (-.15, .09, 0), (-.15, -.09, 0))), fill_color=LITER, **PLAIN),
                     number(liters.value - poured.value, " L", LITER, 25).move_to((at_level[0] - .76, at_level[1], 0)))


def tags(beaker_value, glass_value, unit, color):
    return P.VGroup(*(number(v, unit, color, 28).move_to((ware["x"], FLOOR - .66, 0)) for v, ware in ((beaker_value, BEAKER), (glass_value, GLASS))))


volumes, molarities = tags(liters.value - poured.value, caught.value, " L", LITER), tags(molarity, molarity, " M", INK)
was = P.VGroup(words("before", INK, 21), number(MOLES / FIRST, " M", INK, 25)).arrange(P.DOWN, buff=.1).next_to(KEPT + SMALL * REACH * P.DOWN, P.DOWN, buff=.18)
salt = P.MarkupText("0.50 mol CuSO<sub>4</sub>", font_size=30, weight=P.BOLD, color=MOL).move_to((BEAKER["x"] + 3.35, 1.0, 0))

# ---- the shot -----------------------------------------------------------------------------------------------------
beaker_shade = shade(BEAKER, strength, 1 - .55 * X.sin(P.PI / 2 * carry.value), -.75 * carry.value, X.clip(1 - 3 * carry.value, 0, 1))
glass_shade = shade(GLASS, X.where(caught.value > .001, strength, 0.), 1.)
frame = scene.camera.frame
frame.set(width=9.6).move_to((-3.15, -.95, 0))
scene.add(beaker_shade, beaker, flare)
for back, thing in zip((1, 2, 3, 3.5, 4, 4, 4), (beam1, beam2, sight, memory, *legend.values())):
    thing.set_z_index(back)

one = scene.narrate("dissolve", "Dissolve half a mole of copper sulfate in water, half a liter in all, and it turns blue.", **VOICE)
scene.play(one,
           P.FadeIn(salt, shift=.2 * P.DOWN, run_time=.6).at(one.cue("half a mole")),
           drop.animate(run_time=4, rate_func=P.linear).set_value(4).at(one.cue("half a mole") + .1),
           melted.animate(run_time=(.5, 9), rate_func=P.smooth).set_value(1).at(one.cue("in water") + .2).until(one.cue("blue") + .4),
           rising.animate(run_time=(.5, 9), rate_func=P.smooth).set_value(1).at(one.cue("in water") + .2).until(one.cue("blue") + .6),
           liters.animate(run_time=1.2).set_value(FIRST).at(one.cue("copper sulfate")),
           P.FadeIn(in_beaker, run_time=.6).at(one.cue("half a liter")))

two = scene.narrate("ions", "Look inside that blue: a crowd of ions, copper and sulfate, spread all through the water.", **VOICE)
scene.play(two,
           P.FadeOut(salt, run_time=.5),
           frame.animate(run_time=2.2, rate_func=P.smooth).set(width=P.config.frame_width).move_to(P.ORIGIN),
           P.Sequential(P.FadeIn(beam1, sight, run_time=.3).at(two.cue("inside")),
                        opened.animate(run_time=1.4, rate_func=P.smooth).set_value(1)),
           P.FadeIn(legend["copper"], shift=.2 * P.RIGHT, run_time=.5).at(two.cue("copper")),
           P.FadeIn(legend["sulfate"], shift=.2 * P.RIGHT, run_time=.5).at(two.cue("sulfate")),
           P.FadeIn(legend["water"], shift=.2 * P.RIGHT, run_time=.5).at(two.cue("water")))

scene.wait(.4)

three = scene.narrate("molarity", "Molarity says how crowded they are: moles of solute, over liters of solution. "
                                  "Here, that's half a mole in half a liter: one molar.", **VOICE)
home = in_numbers[0].get_x()
in_numbers[0].set_x(in_words[1].get_x())
swap = P.FadeOut(in_words[0], shift=.15 * P.UP, run_time=.3).at(three.cue("half a mole") - .1)
swap2 = P.FadeOut(in_words[2], shift=.15 * P.DOWN, run_time=.3).at(three.cue("half a liter") - .1)
scene.play(three,
           P.FadeIn(name, said, shift=.2 * P.UP, run_time=.6).at(three.cue("Molarity")),
           P.FadeIn(in_words[0], shift=.15 * P.UP, run_time=.5).at(three.cue("moles of solute")),
           P.Create(in_words[1], run_time=.5).at(three.cue("over")),
           P.FadeIn(in_words[2], shift=.15 * P.DOWN, run_time=.5).at(three.cue("liters of solution")),
           swap, P.FadeIn(in_numbers[0], shift=.15 * P.UP, run_time=.45).at(swap.end - .05),
           swap2, P.AnimationGroup(P.ReplacementTransform(in_words[1], in_numbers[1]), in_numbers[0].animate.set_x(home),
                                   name.animate.move_to(name2), said.animate.move_to(said2), run_time=.6).at(swap2.start + .1),
           P.FadeIn(in_numbers[2], shift=.15 * P.DOWN, run_time=.45).at(swap2.end),
           P.FadeIn(equals, result, shift=.2 * P.RIGHT, run_time=.5).at(three.cue("one molar")))
scene.wait(.6)

four = scene.narrate("dilute", "Now add water, slowly, all the way to one liter. Every ion is still in there, but each gets more room. "
                               "The blue fades, the lens catches fewer and fewer, and the number falls. "
                               "Half as crowded: half the molarity.", **VOICE)
fill = liters.animate(run_time=(1, 20), rate_func=P.linear).set_value(FULL).at(four.cue("water") + .1).until(four.cue("falls") + .3)
scene.play(four,
           P.Add(memory), kept.animate(run_time=1.1, rate_func=P.smooth).set_value(1).at(four.start),
           P.FadeIn(was, shift=.12 * P.DOWN, run_time=.5).at(four.start + .9),
           jet_head.animate(run_time=.45, rate_func=P.rush_into).set_value(1).at(four.cue("add")),
           fill,
           jet_tail.animate(run_time=.4, rate_func=P.rush_into).set_value(1).at(fill.end - .15),
           wink.animate(run_time=1.5, rate_func=P.there_and_back).set_value(1).at(four.cue("Every ion")),
           P.Indicate(in_numbers[0], scale_factor=1.12, color=MOL, run_time=1).at(four.cue("still")),
           rim_glow.animate(run_time=1.2, rate_func=P.there_and_back).set_value(1).at(four.cue("Half as crowded")),
           P.Indicate(P.VGroup(legend["copper"][1], legend["sulfate"][1]), scale_factor=1.2, color=INK, run_time=1).at(four.cue("Half as crowded")),
           P.Indicate(result, scale_factor=1.1, color=INK, run_time=1).at(four.cue("half the molarity")))
scene.wait(.6)

five = scene.narrate("pour", "Now pour some into a glass. That's fewer moles, in fewer liters, but just as crowded. "
                             "Same blue, same picture, same number.", **VOICE)
tip = P.AnimationGroup(carry.animate(rate_func=P.smooth).set_value(1), lean.animate(rate_func=P.smooth).set_value(1), run_time=1.3).at(five.start + .45)
run = 1.9
scene.play(five,
           P.FadeOut(beam1, in_beaker, memory, was, run_time=.4),
           P.FadeIn(glass_shade, glass, shift=.4 * P.LEFT, run_time=.6),
           tip,
           flow_head.animate(run_time=.35, rate_func=P.rush_into).set_value(1).at(tip.end - .05),
           poured.animate(run_time=run, rate_func=P.linear).set_value(TAKEN).at(tip.end),
           caught.animate(run_time=run, rate_func=P.linear).set_value(TAKEN).at(tip.end + .3),
           flow_tail.animate(run_time=.35, rate_func=P.rush_into).set_value(1).at(tip.end + run - .1),
           P.AnimationGroup(carry.animate(rate_func=P.smooth).set_value(0), lean.animate(rate_func=P.smooth).set_value(0), run_time=1.3).at(tip.end + run + .1),
           chosen.animate(run_time=1.6, rate_func=P.smooth).set_value(1).at(five.cue("fewer moles") + .2),
           P.FadeIn(volumes, shift=.12 * P.UP, run_time=.5).at(five.cue("fewer liters")),
           P.Sequential(P.FadeIn(beam2, run_time=.2).at(five.cue("crowded") - .3), opened2.animate(run_time=1, rate_func=P.smooth).set_value(1)),
           wink.animate(run_time=1.3, rate_func=P.there_and_back).set_value(.6).at(five.cue("Same blue")),
           rim_glow.animate(run_time=1.1, rate_func=P.there_and_back).set_value(1).at(five.cue("same picture")),
           P.Indicate(result, scale_factor=1.1, color=INK, run_time=1).at(five.cue("same number")),
           P.AnimationGroup(P.FadeOut(volumes, shift=.12 * P.UP), P.FadeIn(molarities, shift=.12 * P.UP), run_time=.5).at(five.cue("same number")))
scene.wait(.5)

six = scene.narrate("close", "Molarity isn't how much you have. It's how crowded it is.", **VOICE)
scene.play(six,
           P.VGroup(in_numbers[0], in_numbers[2]).animate(run_time=.8).set_opacity(.35).at(six.cue("how much")),
           rim_glow.animate(run_time=1.4).set_value(.8).at(six.cue("how crowded")),
           wink.animate(run_time=1.4).set_value(.5).at(six.cue("how crowded")),
           result.animate(run_time=.8, rate_func=P.ease_out_back).scale(1.1, about_edge=P.LEFT).at(six.cue("how crowded")))
scene.wait(1.6)

if __name__ == "__main__":
    P.run(scene)
