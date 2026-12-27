"""ALL THE CATS, EXPLAINED. Eight seconds: one eye, and every time it blinks it is another cat's.

All that changes hangs on one list, `BLINKS`: while the lids are shut the iris behind them is changed for the next one, and the
next coat runs out over the fur from the line where they meet, hair by hair. The pupils are slits in the small ones and round in
the large. What each eye mirrors is where that cat lives: a window, snow and firs, a plain, a moon. In the last one, the tiger's,
sits a small cat.
"""

import math

import numpy as np
import palladion as P
from palladion import expr as X

D = P.DEGREES

# ---- THE SHOT ------------------------------------------------------------------------------------------------------------------
#        house cat  siamese  lynx  cheetah  panther  tiger
BLINKS = (       1.95,    2.85, 3.65,    4.35,    5.05)               # the moments at which the lids are shut
WAKES, TIGER = .35, 5.45                                              # when the first eye begins to open, and the last


def once(value):
    """A value of the whole scene's, worked out once a frame, for what a hundred thousand hairs ask."""
    return P.ValueTracker(value).value


def by(*values, over=.02):
    """A value for each of the six cats, changed while the eye is shut."""
    at = {-1: values[0]}
    for t, a, b in zip(BLINKS, values, values[1:]):
        at |= {t - over: a, t + over: b}
    return P.stops(at)


opened = {-1: 0, WAKES: 0, WAKES + .5: 1, 1.5: .97}
for t, wide in zip(BLINKS[:-1], (1, .98, 1, 1)):
    opened |= {t - .13: wide - .02, t - .02: 0, t + .03: 0, t + .20: wide}
opened |= {BLINKS[-1] - .13: .98, BLINKS[-1] - .02: 0, TIGER: 0, TIGER + .62: 1, 8.5: .96}
# How far each lid goes from where they meet: the wide eyes of the small cats, the calmer ones of the large.
rise, sink = ({t: v*D*far[sum(t >= b for b in BLINKS)] for t, v in opened.items()} for far in ((50, 47, 46, 45, 47, 45), (27, 25, 26, 25, 25, 25)))
rise, sink = once(P.stops(rise)), once(P.stops(sink))
cat = once(sum(X.where(X.time() >= t, 1., 0.) for t in BLINKS))             # which one it is, from 0, and how long since the lids met
since = once(X.time() - sum(X.where(X.time() >= t, t - u, 0.) for t, u in zip(BLINKS, (0,) + BLINKS)))

pupil_wide = P.stops({-1: .40, .75: .40, 1.4: .085, 1.90: .08, 1.99: .30, 2.5: .13, 2.80: .12, 2.89: .33, 3.3: .20, 3.6: .19, 3.69: .33, 4.2: .23,
                      4.3: .23, 4.39: .47, 4.9: .40, 5.0: .40, 5.4: .42, 6.4: .27, 7.0: .27, 7.7: .34})
pupil_high = P.stops({-1: .52, 1.90: .52, 1.99: .50, 2.80: .50, 2.89: .37, 3.6: .33, 3.69: .33, 4.2: .23, 4.3: .23, 4.39: .47, 4.9: .40, 5.0: .40,
                      5.4: .42, 6.4: .27, 7.0: .27, 7.7: .34})
aside = P.stops({-1: -.16, 1.12: -.16, 1.20: .01, 2.35: .01, 2.41: .13, 2.80: .13, 2.90: 0, 3.7: 0, 3.75: -.10, 4.02: -.10, 4.07: .02, 5.4: 0, 8: 0})
upward = P.stops({-1: .07, 1.12: .07, 1.20: 0, 2.35: 0, 2.41: .03, 2.80: .03, 2.90: 0, 5.0: 0, 5.4: -.05, 6.25: -.05, 6.32: 0, 8: 0})

# ---- THE HEAD ROUND THE EYE ----------------------------------------------------------------------------------------------------
# In the eye's own size: its ball has the radius 1 and lies at the origin. We look along +y, and the nose is on the left.
CORNER, LID, SHUT, SLANT = .95, 1.07, -12*D, .11                      # where the lids meet aside, how thick they lie, where they shut


def smooth(a, b, x, m):
    t = m.clip((x - a)/(b - a), 0, 1)
    return t*t*(3 - 2*t)


def head(x, z, m):
    """How far the skin stands out towards us with the eye shut; `m` is numpy, or the library's own functions for what moves."""
    bump = lambda q: m.exp(-q*q)
    r2 = x*x + (z + .1)**2
    socket = .27*bump((m.sqrt(r2 + 1e-6) - 1.12)/.36)*(1 - bump((z + .16 - .08*x)/.30))          # the rim of bone and fat that the ball lies in
    face = (.50 + socket + .20*bump((z - 1.35 - .10*x)/.55)*smooth(2.6, .6, x, m) + .34*smooth(-1.2, -2.8, x, m)
            + .25*smooth(-.9, -2.2, z, m) - .35*smooth(1.1, 3.4, x, m) + .15*smooth(1.8, 3, z, m))
    ball = m.sqrt(m.maximum(LID**2 - x*x - z*z, 0) + 1e-6)
    h = m.clip(.5 + .5*(ball - face)/.36, 0, 1)
    return face + (ball - face)*h + .36*h*(1 - h)


def shut_at(x):
    return SHUT + SLANT*x


def seam(x, m):
    """The height of the line on which the lids meet."""
    return m.sin(shut_at(x))*m.sqrt(m.maximum(LID**2 - x*x, .02))


def reach(x, m):
    """How far each lid opens at a place aside, 1 in the middle and 0 at the corners."""
    a, q = m.maximum(1 - (x/CORNER)**2, 1e-6), x/CORNER
    return a**.72*(1 + .12*q), a**.80*(1 - .22*q)


def follows(angle, x, upper, m):
    """How much of the lid's way the skin goes at that angle: all of it at its margin, none of it at the brow or on the cheek."""
    w = m.clip((angle - shut_at(x))/((74 if upper else -66)*D - shut_at(x)), 0, 1)
    return 1 - .5*w - .5*w*w*(3 - 2*w)


def turned(y, z, a):
    """What lies at y, z, turned about the line through both corners by `a`, upwards."""
    return y*X.cos(a) + z*X.sin(a), z*X.cos(a) - y*X.sin(a)


def skin(upper):
    def at(u, v):
        x = -3.8 + 7.6*u
        z = seam(x, X) + ((3.2 if upper else -3.0) - seam(x, X))*v**1.3
        h = head(x, z, X)
        up, low = reach(x, X)
        # It lies a little deeper than the hair's roots, so that hair which the lid takes into its fold isn't cut by it.
        deep = X.sqrt(h*h + z*z)
        deep = 1 - X.clip(deep - X.sqrt(X.maximum(1 - x*x, 0)) - .03, 0, .15)*X.smoothstep(.02, .22, v)/deep
        return (x, *turned(-h*deep, z*deep, (up*rise if upper else -low*sink)*follows(X.arctan2(z, h), x, upper, X)))
    return P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 1), resolution=(140, 110), lines=False,
                               material=P.ShaderMaterial("cats.slang", "Skin", color=by("#33271b", "#1c110c", "#4a433b", "#3a2816", "#060606", "#2a160a", over=.05)))


def rim(upper):
    """The bare dark edge of a lid."""
    def at(u, v):
        x = CORNER*1.03*X.sin((u - .5)*math.pi)
        up, low = reach(x, X)
        a, r, q, t = shut_at(x) + (up*rise if upper else -low*sink), X.sqrt(1.03**2 - x*x), .034, math.tau*v
        return x, -(r + q*X.cos(t))*X.cos(a) + q*X.sin(t)*X.sin(a), (r + q*X.cos(t))*X.sin(a) + q*X.sin(t)*X.cos(a)
    return P.ParametricSurface(at, u_range=(0, 1), v_range=(0, 1), resolution=(110, 16), lines=False, color="#0b0706", roughness=.32)


# ---- SIX COATS -----------------------------------------------------------------------------------------------------------------
def mottle(x, z, scale, seed, octaves=3):
    """A smooth uneven field, 0 to 1."""
    total, weight = 0, 0
    for k in range(octaves):
        g = np.random.default_rng(seed + k).uniform(0, 1, (64, 64))
        u, v = x*scale*2**k + 31.7, z*scale*2**k + 27.3
        i, j = np.floor(u).astype(int), np.floor(v).astype(int)
        s, t = smooth(0, 1, u - i, np), smooth(0, 1, v - j, np)
        i, j, a, b = i % 64, j % 64, (i + 1) % 64, (j + 1) % 64
        total = total + (g[i, j]*(1 - s)*(1 - t) + g[a, j]*s*(1 - t) + g[i, b]*(1 - s)*t + g[a, b]*s*t)*.5**k
        weight += .5**k
    return total/weight


def line(x, z, points, wide):
    """1 on a stroke through the points, as wide at each as it says, 0 beside it."""
    on = np.zeros_like(x)
    for (ax, az), (bx, bz), wa, wb in zip(points, points[1:], wide, wide[1:]):
        t = np.clip(((x - ax)*(bx - ax) + (z - az)*(bz - az))/((bx - ax)**2 + (bz - az)**2), 0, 1)
        d, w = np.hypot(x - ax - t*(bx - ax), z - az - t*(bz - az)), wa + t*(wb - wa)
        on = np.maximum(on, smooth(1.15, .75, d/w, np))
    return on


def oval(x, z, at, size):
    return smooth(1.25, .75, np.hypot((x - at[0])/size[0], (z - at[1])/size[1]), np)


def rgb(text):
    return np.array([int(text[k:k + 2], 16) for k in (1, 3, 5)])/255


def coats(x, z, gap, g):
    """The colour of the hair that grows at each place, for each cat. `gap` is how far from the lids' edge that is."""
    n, below = len(x), z < seam(x, np)
    x, z = x + .11*(mottle(x, z, 2.2, 1) - .5)*2, z + .11*(mottle(x, z, 2.2, 5) - .5)*2          # no edge is drawn with a ruler
    over = lambda c, on, colour: c + (rgb(colour) - c)*np.clip(on, 0, 1)[:, None]
    flat = lambda colour: np.tile(rgb(colour), (n, 1))
    vary = lambda c, by_: np.clip(c*g.normal(1, by_, (n, 1)), 0, 1)
    each = g.uniform(0, 1, n)
    edge = smooth(.13, .05, gap, np)
    ring = lambda a, b: smooth(a - .08, a + .08, gap, np)*smooth(b + .15, b - .15, gap, np)
    around, off = np.arctan2(z + .05, x/1.15)/D, np.hypot(x/1.15, z + .05)                       # round the eye, in degrees, and out from it

    def arc(at, wide, start, end, lean=0.):
        """A stripe that bends round the eye at that distance, thin at its two ends."""
        t = (around - start)/(end - start)
        swell = np.sqrt(np.clip(4*t*(1 - t), 0, 1))
        return smooth(1.15, .75, np.abs(off - at - lean*(t - .5))/(wide*swell + 1e-3), np)*(swell > .02)

    # a brown tabby
    c = over(flat("#94765a"), (each < .30)*1., "#4a3827")
    c = over(c, (each > .80)*1., "#cdb48e")
    c = over(c, np.where(below, ring(.08, .50), ring(.05, .22))*.9, "#e2d0b0")
    marks = [line(x, z, [(.90, .05), (1.6, .16), (2.5, .10), (3.8, -.30)], [.09, .13, .17, .20]),
             line(x, z, [(.55, -1.02), (1.3, -1.10), (2.3, -1.35), (3.6, -1.9)], [.07, .13, .17, .18]),
             line(x, z, [(-.92, -.16), (-1.25, -.52), (-1.5, -1.0)], [.12, .09, .04])]
    marks += [line(x, z, [(a + .12, 1.16 + .10*abs(a + .6)), (a + .20, 1.7), (a + .42, 2.7)], [.08, .16, .18]) for a in (-2.95, -2.2, -1.45, -.70, .10, .95, 1.85, 2.7)]
    tabby = vary(over(over(c, np.maximum.reduce(marks)*(.80 + .20*(each < .8)), "#1d140d"), edge, "#17100b"), .13)

    # a siamese: a dark mask that pales over the brow and the cheek
    c = over(flat("#3d2418"), smooth(2.0, 3.7, .75*x + 1.0*np.abs(z - .2) + .9*(mottle(x, z, 1.1, 21) - .5), np)*.85, "#bfa384")
    siamese = vary(over(c, edge, "#0f0806"), .16)

    # a lynx in winter
    c = over(flat("#b2946f"), (each < .38)*1., "#efe6d8")
    c = over(c, (each > .84)*1., "#4a4038")
    c = over(c, np.maximum(np.where(below, ring(.09, .62), ring(.09, .30)), oval(x, z, (.5, -1.25), (1.5, .40)))*.92, "#f6f2ea")
    marks = [line(x, z, [(.92, .05), (1.35, .08), (1.95, -.14), (2.6, -.70), (2.9, -1.3)], [.09, .13, .15, .13, .06]), line(x, z, [(-.95, -.18), (-1.2, -.5)], [.12, .05])]
    marks += [line(x, z, [(a, b), (a + .10, b + .36)], [.10, .06])*.85 for a, b in (
        (-2.4, 1.3), (-1.7, 1.5), (-1.0, 1.75), (-.3, 1.55), (.5, 1.75), (1.3, 1.5), (-2.0, 2.0), (-1.4, 2.3), (0, 2.25), (.95, 2.2), (2.1, 1.7), (1.8, 2.3))]
    lynx = vary(over(over(c, np.maximum.reduce(marks)*.92, "#1e1814"), edge, "#120e0c"), .15)

    # a cheetah, with the dark line that runs from its eye to its mouth
    c = over(flat("#dba95f"), (each < .25)*1., "#b98440")
    pale = np.maximum(np.where(below, ring(.09, .74)*smooth(-1.15, -.75, x, np), ring(.05, .12)), oval(x, z, (.55, -1.02), (1.15, .38)))
    c = over(c, pale*.94, "#f7ead2")
    c = over(c, arc(1.28, .13, 45, 140)*.75, "#f1e0be")
    tear = line(x, z, [(-.86, -.10), (-1.10, -.50), (-1.32, -1.15), (-1.42, -1.9), (-1.30, -3.2)], [.15, .18, .20, .22, .25])
    dots, spot = np.zeros(n), np.random.default_rng(12)
    for i in range(-9, 10):
        for j in range(-7, 8):
            a, b = i*.46 + .23*(j % 2) + spot.uniform(-.09, .09), j*.42 + spot.uniform(-.09, .09)
            if b > 1.30 + .10*abs(a) or a > 1.65 + .3*abs(b):
                dots = np.maximum(dots, oval(x, z, (a, b), spot.uniform(.10, .15, 2)))
    cheetah = vary(over(over(c, np.maximum.reduce([tear, dots*.95, line(x, z, [(.90, .05), (1.35, .10)], [.11, .03])]), "#120b07"), edge, "#0b0705"), .14)

    # a black panther, whose rosettes are there all the same
    c = flat("#241e1b")
    for i in range(-5, 6):
        for j in range(-4, 5):
            a, b = i*.80 + .4*(j % 2), j*.72 + .2
            q = np.hypot((x - a)/.33, (z - b)/.29)
            c = over(c, np.exp(-((q - 1)/.28)**2)*.8, "#050404")
    panther = vary(over(c, edge, "#040303"), .2)

    # a tiger
    c = over(flat("#e08c3a"), (each < .22)*1., "#c06a24")
    c = over(c, (each > .88)*1., "#f5bd7c")
    white = [arc(1.16, .25, 24, 160), np.where(below, ring(.09, .78), ring(.05, .10))*smooth(-1.1, -.6, x, np), oval(x, z, (.35, -1.20), (1.30, .34)),
             smooth(-.55, -1.25, z + .10*(x - 1.5)**2 - .12*x, np)*smooth(1.0, 1.7, x, np)]
    c = over(c, np.maximum.reduce(white), "#fdf6ea")
    bars = [arc(1.46, .13, 20, 152, -.10), arc(1.90, .15, 44, 126, .30), arc(1.86, .10, 128, 162, .3), arc(2.48, .17, 30, 100, -.25), arc(2.50, .13, 108, 140, .2), arc(2.95, .18, 20, 75, .2),
            line(x, z, [(.90, .05), (1.30, .14), (1.62, .02), (1.82, -.38), (1.78, -.95)], [.12, .15, .16, .15, .04]),
            arc(2.10, .13, -30, 26, .2), arc(2.62, .15, -40, 14, -.2), arc(3.16, .17, -46, 20, .15),
            line(x, z, [(-.90, -.13), (-1.15, -.42), (-1.30, -.85)], [.14, .12, .04])]
    tiger = vary(over(over(c, np.maximum.reduce(bars), "#0d0806"), edge, "#070403"), .15)
    return tabby, siamese, lynx, cheetah, panther, tiger


# ---- FUR -----------------------------------------------------------------------------------------------------------------------
def strand(curve, wide, sides=3, steps=6):
    """One hair along z, 1 long, that bends towards x and gets thinner."""
    s, a = np.meshgrid(np.arange(steps)/steps, math.tau*np.arange(sides)/sides, indexing="ij")
    w = wide*(1 - s)**.55
    points = np.r_[np.c_[(curve*s*s + w*np.cos(a)).ravel(), (w*np.sin(a)).ravel(), s.ravel()], [(curve, 0, 1)]]
    faces = [f for k in range(steps - 1) for j in range(sides) for i in [(j + 1) % sides]
             for f in ((k*sides + j, k*sides + i, (k + 1)*sides + i), (k*sides + j, (k + 1)*sides + i, (k + 1)*sides + j))]
    return points, np.array(faces + [((steps - 1)*sides + j, (steps - 1)*sides + (j + 1) % sides, steps*sides) for j in range(sides)])


def unit(v):
    return v/np.linalg.norm(v, axis=1)[:, None]


def lies(x, z, pitch, flow):
    """How hairs that grow at x, z lie with the eye shut: where each begins, which way it goes and to which side it bends."""
    n, h, e = len(x), head(x, z, np), 1e-3
    normal = unit(np.c_[-(head(x + e, z, np) - h)/e, -np.ones(n), -(head(x, z + e, np) - h)/e])
    along = np.c_[flow[:, 0], np.zeros(n), flow[:, 1]]
    along = unit(along - normal*np.sum(along*normal, axis=1)[:, None])
    c, s = np.cos(pitch)[:, None], np.sin(pitch)[:, None]
    return np.c_[x, -h, z], along*c + normal*s, along*s - normal*c


WIDE = 48*D, 26*D                                                     # how far the lids stand open, as a rule


def carries(x, z, m=np):
    """How much of the upper and of the lower lid's way the skin at x, z goes."""
    (up, low), angle, upper, inside = reach(x, m), np.arctan2(z, head(x, z, m)), z > seam(x, m), np.abs(x) < CORNER
    return np.where(upper & inside, up*follows(angle, x, True, m), 0), np.where(~upper & inside, low*follows(angle, x, False, m), 0)


@P.cached
def ground(open_):
    """How far from the line through the corners the skin lies, by the place aside and the angle: a table, with the eye shut or open."""
    angles, sheet = np.linspace(-1.5, 1.5, 700), []
    z = np.linspace(-4, 4, 1600)
    for x in np.linspace(-4, 4, 321):
        up, low = carries(np.full(1600, x), z)
        h = head(np.full(1600, x), z, np)
        sheet.append(np.interp(angles, np.maximum.accumulate(np.arctan2(z, h) + open_*(up*WIDE[0] - low*WIDE[1])), np.hypot(z, h)))
    return np.array(sheet)


def clears(at, way, side, lift, length, bend):
    """Which hairs stay above the skin along their whole length, the eye shut and the eye open."""
    good = np.ones(len(at), bool)
    for open_, table in ((0, ground(0)), (1, ground(1))):
        c, s = np.cos(open_*lift), np.sin(open_*lift)
        for q in (.3, .55, .8, 1):
            x, y, z = (at + length[:, None]*(way*q + side*bend*q*q)).T
            y, z = y*c + z*s, z*c - y*s
            i, j = np.clip((x + 4)*40, 0, 319.99), np.clip((np.arctan2(z, -y) + 1.5)*699/3, 0, 698.99)
            a, b, u, v = i.astype(int), j.astype(int), i % 1, j % 1
            skin_ = (table[a, b]*(1 - u) + table[a + 1, b]*u)*(1 - v) + (table[a, b + 1]*(1 - u) + table[a + 1, b + 1]*u)*v
            good &= np.hypot(y, z) > skin_ + .07*length*min(q, .6)
    return good


def ruffled(r):
    """A hair stands up for a moment as the new coat comes by."""
    return .55*X.smoothstep(-.03, .05, since - r.late)*X.smoothstep(.30, .05, since - r.late)*X.minimum(cat, 1)


def bent(r, a=None):
    q = ruffled(r)
    way, side = [r.way[k] - q*r.side[k] for k in range(3)], [r.side[k] + q*r.way[k] for k in range(3)]
    if a is None:
        return P.turn(z=tuple(way), x=tuple(side))
    return P.turn(z=(way[0], *turned(way[1], way[2], a)), x=(side[0], *turned(side[1], side[2], a)))


def fur(count, bend, wide, seed):
    """`count` hairs of one kind: those on the lids, which go with them, and all the others."""
    g = np.random.default_rng(seed)
    many = int(1.6*count)
    x, z = g.uniform(-3.7, 3.7, many), g.uniform(-2.6, 2.8, many)
    lid = g.uniform(0, 1, many) < .22                                  # more of them where the skin unfolds as the eye shuts
    x, z = np.where(lid, g.uniform(-1.15, 1.15, many), x), np.where(lid, g.uniform(-1.0, 1.1, many), z)
    gap = np.hypot(np.maximum(np.abs(x) - CORNER, 0), z - seam(x, np))
    keep = np.flatnonzero(gap > .025)[:count]
    x, z, gap = x[keep], z[keep], gap[keep]
    n = len(x)
    # Hair grows away from the nose, round the eye, and back over the head.
    off = z - seam(x, np)
    flow = unit(np.c_[x + 4.6, z + 3.2])*.9 + unit(np.c_[x, off + np.where(off > 0, .35, -.35)])*(1.1*np.exp(-((x*x + off*off)/1.9)))[:, None]
    lock = (mottle(x, z, 3.1, 61, 2) - .5)*.9                          # neighbours lean together, in locks
    flow = unit(flow) + np.c_[-flow[:, 1], flow[:, 0]]*lock[:, None] + g.normal(0, .10, (n, 2))
    length = np.interp(gap, (0, .06, .22, .55, 1.2, 3), (.05, .085, .15, .28, .42, .55))*g.uniform(.7, 1.25, n)
    pitch = g.normal(.46, .10, n) + .35*(mottle(x, z, 2.4, 71, 2) - .5)
    lids = np.c_[carries(x, z)]
    lift = lids[:, 0]*WIDE[0] - lids[:, 1]*WIDE[1]
    for _ in range(9):                                                 # what would grow into the skin, in a fold, stands up more
        at, way, side = lies(x, z, pitch, unit(flow))
        pitch = pitch + .11*~clears(at, way, side, lift, length, bend)
    late = np.hypot(np.maximum(np.abs(x) - .6, 0), (z - seam(x, np))*1.15)/11 + g.uniform(0, .035, n)       # when the next coat gets there

    across, lines = 1024, -(-n//1024)
    table = np.zeros((6, lines*across, 4), np.float32)
    for k, colour in enumerate(coats(x, z, gap, g)):
        table[k, :n, :3] = np.where(colour <= .04045, colour/12.92, ((colour + .055)/1.055)**2.4)
    table = table.reshape(6*lines, across, 4)

    points, faces = strand(bend, wide)
    moves = lids.max(axis=1) > 1e-3
    fields = []
    for these in (moves, ~moves):
        columns = dict(at=at[these], way=way[these], side=side[these], late=late[these], hair=np.flatnonzero(these).astype(float), size=length[these])
        if these is moves:
            carried = lambda r: r.lids[0]*rise - r.lids[1]*sink
            columns |= dict(lids=lids[these], place=lambda r: (r.at[0], *turned(r.at[1], r.at[2], carried(r))), turn=lambda r: bent(r, carried(r)))
        else:
            columns |= dict(place=at[these], turn=bent)
        fields.append(P.Copies(lambda r: P.Mesh(points, faces, normals="smooth", material=P.ShaderMaterial(
            "cats.slang", "Hair", coats=table, number=r.hair, late=r.late, across=across, lines=lines, cat=cat, since=since, tip=.35,
            root=by(.22, .5, .35, .25, .5, .22), band=by(.8, .1, .5, .15, 0, .1), rough=by(.42, .42, .48, .62, .42, .60), length=r.size)), P.Rows(**columns)))
    return fields


def whiskers():
    """The long ones over the eye."""
    g = np.random.default_rng(8)
    x, z, up = np.array((-.62, -.44, -.30, -.16, 0, .12)), np.array((1.42, 1.30, 1.45, 1.28, 1.40, 1.26)), np.array((68, 57, 50, 41, 35, 26))*D
    at, way, side = lies(x, z, np.linspace(.75, .6, 6), np.c_[np.cos(up), np.sin(up)])
    points, faces = strand(.30, .0028, sides=5, steps=18)
    return P.Copies(P.Mesh(points, faces, normals="smooth", color="#fff6e8", roughness=.35),
                    P.Rows(place=at - .16*way, way=way, side=side, late=np.full(6, .1), size=g.uniform(2.2, 3.1, 6), turn=bent))


# ---- THE FILM ------------------------------------------------------------------------------------------------------------------
s = P.Scene(fps=60, background="#030303", fill_light=0)
view = s.camera
view.set(look_at=(0, 0, .02), distance=P.stops({-1: 9.9, 4.6: 8.6, 9: 6.6}, ratio=True), azimuth=P.stops({-1: -96, 9: -85})*D,
         elevation=P.stops({-1: 3, 9: -1})*D, fov=21*D, exposure=0)
view.finish = "film"

LAMP = (-4.2, -4.6, 4.4)
key = P.Lamp(LAMP, size=(1.8, 1.8), aim=P.ORIGIN, color=by("#fff0dc", "#ffeedd", "#f6f7ff", "#ffedd0", "#b4caff", "#fff1de", over=.1),
             strength=by(1.35, 2.1, 1.05, 1.6, 1.9, 1.6, over=.1))
edge = P.Lamp((5, -1.4, 2.4), size=(1, 2), aim=P.ORIGIN, color=by("#9fc0ff", "#9fc0ff", "#bcd4ff", "#ffd7a6", "#6f9dff", "#ffcf9e", over=.1),
              strength=by(.6, 1.2, .5, .6, 2.6, .8, over=.1))
under = P.Lamp((.6, -6, -4), size=(4, 2), aim=P.ORIGIN, color=by("#d8c8b4", "#c4b8b0", "#e4eaf4", "#eedcc0", "#46598a", "#ecdfd2", over=.1),
               strength=.34, specular=.2)

eye = P.ShaderMaterial(
    "cats.slang", "Eye", camera=view.at, lamp=LAMP, pupil=(pupil_wide, pupil_high),
    gaze=(view.at[0]/9 + aside, -1, view.at[2]/9 + upward), lids=(rise, sink, SHUT, SLANT), seed=by(1, 2, 3, 4, 5, 6),
    inner=by("#d8c257", "#8fd0f2", "#f0d060", "#f2a63a", "#f2e25a", "#ffd257"),
    middle=by("#94ab44", "#3f8fe0", "#c9a045", "#d8751f", "#d2c832", "#e8a42a"),
    outer=by("#44692f", "#1c4fb0", "#7d6430", "#8a3a10", "#7a8a26", "#96601a"),
    wood=by("#33271d", "#2d2620", "#1a2430", "#4a3218", "#04070a", "#1d0f08"), skyLow=by("#e6eef6", "#eef2f6", "#cfdcec", "#ffd9a0", "#24406e", "#ff9440"), skyHigh=by("#9dbce0", "#a8bcd8", "#6f8fba", "#7fa8cc", "#0a1630", "#8a4a5a"),
    ground=by("#33271d", "#2d2620", "#8b9db5", "#6a4a24", "#04070a", "#1d0f08"), mirror=by(.44, .42, .20, .24, .26, .58),
    window=by(1, 1, 0, 0, 0, 0), trees=by(0, 0, .75, .10, .55, .08), cat=by(0, 0, 0, 0, 0, 1), sits=(.03, -.03, .54),
    sun=by((9, 9, .1), (9, 9, .1), (9, 9, .1), (-.45, .42, .055), (-.35, .62, .12), (-.10, .22, .21)), glare=by(0, 0, 0, 14, 6, 2.0),
    sunColor=by("#ffffff", "#ffffff", "#ffffff", "#fff0cc", "#e8f0ff", "#ffc070"),
    tail=(1.6 + 2.9*(X.time() - 5.5), P.stops({-1: 0, 6.9: 0, 7.25: .22, 9: .22})),
    shine=by(0, 0, 0, 0, .07, 0), shineColor="#9dffb0")

s.add(skin(True), skin(False), rim(True), rim(False), P.Sphere(radius=1, material=eye), whiskers(),
      *(f for k, (c, w) in enumerate(((.35, .022), (.55, .027), (.15, .018))) for f in fur(42000, c, w, k)), key, edge, under)
view.add_effects(P.ShaderEffect("cats.slang", "Lens", middle=(0, 0), soft=.07, near=2.8, far=7.5, reach=.3))
s.wait(8)

if __name__ == "__main__":
    P.run(s)
