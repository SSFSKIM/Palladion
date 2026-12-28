"""Eight seconds of Brahms's Romanze, opus 118 no. 5: a page of it gets up and becomes a country, and an old man made of the same ink
walks through the double bar into the evening, where somebody stands.

What happens, and when, is under THE SHOT. The signs are cut in `glyphs.py`, the two people in `people.py`, the paper is `land.slang`."""

import math

import numpy as np
import palladion as P
from palladion import expr as X

import glyphs as G
import people

D = P.DEGREES
SP = .45                                  # a staff space, in metres: a man is four of them high
INNER, APART = 1.45, 10.                  # from the middle of a system to its first line; from system to system
TREBLE, BASS = INNER, -INNER - 4*SP       # where each staff's lowest line runs
rng = np.random.default_rng(118)

# ================================================================ THE SHOT
RISE = .85                                # the first signs get up; the rest follow as they would sound
WALK, FROM, TO, HEADING = 2.15, (1.0, -5.75), 3.2, -10*D         # he sets out; from where, how far, and which way
HAT, WAVE, ON = 5.5, 6.45, 6.72           # he takes off his hat; she answers; and the music goes on, from her to him

VIEW, FOV = 50*D, 20*D                    # which way the camera looks in the end, from the staves' own way
AHEAD, ASIDE = np.array([math.cos(VIEW), math.sin(VIEW)]), np.array([math.sin(VIEW), -math.cos(VIEW)])
MAN = np.array(FROM) + TO*np.array([math.cos(HEADING), math.sin(HEADING)])
EYE = MAN - 17.5*AHEAD + 3.2*ASIDE        # where the camera comes to stand
SUN_AZ, SUN_EL = VIEW - 6.0*D, 4.2*D      # the disc
HER = EYE + 47*np.array([math.cos(SUN_AZ + .4*D), math.sin(SUN_AZ + .4*D)])

grow = P.stops({1.3: 0, 4.7: 1})          # the page heaves
bend = P.stops({1.2: 0, 4.6: 1})          # the staves swing round to the sun
LANE = -5.2                               # he walks between two systems, and the same white way runs up to her
WIDE, SLOPE = 2.6, math.tan(VIEW - 7.5*D)
FROMX = HER[0] - (HER[1] - LANE)/SLOPE    # where the staves begin to swing


# ---------------------------------------------------------------- the land, for numbers and for formulas alike
def swing(x, m=np):
    a = (x - FROMX)/WIDE
    return SLOPE*WIDE*m.log(1 + m.exp(m.minimum(a, 30))) + SLOPE*WIDE*m.maximum(a - 30, 0)


def height(x, y, m=np):
    dx, dy = x - EYE[0], y - EYE[1]
    s, q = dx*AHEAD[0] + dy*AHEAD[1], dx*ASIDE[0] + dy*ASIDE[1]
    hill = lambda s0, q0, ls, lq, h: h*m.exp(-((s - s0)/ls)**2 - ((q - q0)/lq)**2)  # noqa: E731
    z = -.9*m.exp(-((s - 2)/8)**2) + .25*m.sin(.21*x + .8)*m.sin(.17*y)*m.exp(-((s - 17)/40)**2)
    z = z + hill(31, 0, 7, 60, -2.0) + hill(48, 6, 9, 17, 4.6) + hill(44, -26, 13, 15, 5.0) + hill(60, 34, 16, 14, 5.5)
    z = z + hill(95, -46, 24, 30, 13) + hill(105, 62, 26, 28, 13) + hill(150, 20, 40, 60, 4)
    z = z + hill(210, -95, 40, 55, 34) + hill(230, 120, 50, 60, 36) + hill(330, -30, 60, 80, 22) + hill(360, 60, 60, 60, 20)
    return z


def land():
    out = lambda u: 7*(X.exp(u) - X.exp(-u))  # noqa: E731  finer about the page, coarser far away

    def at(u, v):
        x, w = out(u), out(v)
        y = w + bend*swing(x, X)
        return x, y, grow*height(x, y, X)

    bars = np.zeros((8, 4))
    bars[:len(BARS)] = BARS
    paper = P.ShaderMaterial("land.slang", "Paper", bend=bend, start=FROMX, wide=WIDE, slope=SLOPE, apart=APART, space=SP, inner=INNER, thick=.11*SP,
                             tooth=P.stops({2.5: 1, 5: .35}), through=P.stops({2.5: 0, 5: .30}), sun=toward(SUN_AZ, LAMP_EL), paper="#f3e6cc", ink="#120c10", warm="#ffa45c", bars=bars)
    return P.ParametricSurface(at, u_range=(-2.2, 4.2), v_range=(-2.4, 4.4), resolution=(420, 420), material=paper, lines=False)


def toward(az, el):
    """The way to a light `el` high in the direction `az`; `el` follows a value."""
    return math.cos(az)*X.cos(el), math.sin(az)*X.cos(el), X.sin(el)


# ================================================================ THE PAGE
things, page = [], []                     # what is cut, and where each stands: (which, x, foot)
BARS = []                                 # x, the system, half the width, 1
DOUBLE = -.9                              # the double bar


def centred(pieces):
    """A sign as a solid, standing on its lowest point over x = 0; and where that was."""
    v, f = G.mesh(pieces, SP)
    low, middle = v[:, 1].min(), (v[:, 0].min() + v[:, 0].max())/2
    return (v - (middle, low, 0), f), low, middle


def put(pieces, x, staff):
    """One sign of the page, `x` in metres, `staff` where the lowest line of its staff runs."""
    thing, low, middle = centred(pieces)
    things.append(thing)
    page.append((len(things) - 1, x + middle, staff + low))


def music():
    """The system in the middle of the page: F major to its last chord, the double bar, D major, and then nothing is written yet."""
    n = lambda *a, **k: G.note(*a, **k)  # noqa: E731
    t, b = TREBLE, BASS
    # the tune in the middle voices, an octave apart, between a slow treble and a slow bass
    tune, X0, X1, X2 = ([1, 2, 3, 4, 3, 2], [1, 3, 2, 1, 0, 1]), -19.6, -13.0, -6.5
    for x0, notes in zip((X0, X1), tune):
        for i, k in enumerate(notes):
            put(n([k], 4, False, long=3.2), x0 + 1.0*i, t)
            put(n([k + 5], 4, True, long=3.2), x0 + 1.0*i, b)
    for x, k in ((X0, 6), (X0 + 3, 5), (X1, 7), (X1 + 3, 5)):
        put(n([k], 2, True, 1), x, t)
    for x, k in ((X0, -1), (X0 + 3, 2), (X1, 0), (X1 + 3, -1)):
        put(n([k], 2, False, 1, long=3.0), x, b)
    put(G.slur(.2, 11.6, 10.6, 1.5), X0, t)
    put(G.slur(.2, 11.6, 10.8, 1.5), X1, t)
    for i, (hi, lo) in enumerate((([3, 5], [8]), ([2, 4], [7]), ([1, 3], [6]))):
        put(n(hi, 4, True, long=3.2), X2 + 1.0*i, t)
        put(n(lo, 4, True, long=2.8), X2 + 1.0*i, b)
    put(n([-1], 2, False, 1, long=3.0), X2, b)
    put(G.slur(.1, 5.0, 6.9, .8), X2, t)
    put(n([1, 3, 5], 2, False, 1, long=3.0), X2 + 3.3, t)
    put(n([-1, 3, 6], 2, True, 1), X2 + 3.3, b)
    put(G.fermata(0, 5.0), X2 + 3.3, t)
    put(G.hairpin(0, 6.2), X2 - .1, .46)
    BARS.extend([(X1 - .72, 0, .03, 1), (X2 - .72, 0, .03, 1), (DOUBLE, 0, .03, 1), (DOUBLE + .2, 0, .03, 1)])
    # the flat is taken back, two sharps
    for foot, low in ((t, 0), (b, -1)):
        put(G.natural(0, 2 + low), DOUBLE + .75, foot)
        put(G.sharp(0, 4 + low), DOUBLE + 1.25, foot)
        put(G.sharp(0, 2.5 + low), DOUBLE + 1.72, foot)


def elsewhere():
    """The systems above, written long ago: the same few signs over and over. None of them is on the page as the shot begins."""
    kinds = [G.note([s], k, up, long=3.3) for s, k, up in ((1, 4, True), (3, 4, True), (4, 4, False), (6, 4, False), (7, 2, False), (2, 2, True), (5, 4, False), (0, 4, True))]
    kinds += [G.note([1, 5], 4, True), G.note([3, 7], 2, False), G.beamed([0, 2, 4, 6], [3, 4, 5, 6], True), G.beamed([0, 2.2], [7, 6], False),
              G.beamed([0, 2.2, 4.4], [8, 6, 7], False), G.rest4(), G.flat(0, 2), G.slur(-6, 6, 0, 1.6)]
    often = np.array([4, 4, 4, 4, 2, 2, 4, 4, 3, 2, 3, 3, 2, 1, .6, .8])
    first, lows, wide = len(things), [], []
    for p in kinds:
        thing, low, _ = centred(p)
        things.append(thing)
        lows.append(low)
        wide.append(np.ptp(thing[0][:, 0]))
    for system in range(1, 14):
        for staff in (TREBLE, BASS):
            x = -32 + rng.uniform(0, 2)
            while x < 150:
                k = rng.choice(len(kinds), p=often/often.sum())
                page.append((first + k, x + wide[k]/2, staff + lows[k] + APART*system))
                x += wide[k] + rng.uniform(.6, 2.3)*(1 + max(x - 20, 0)/40)


def seen(x, y, z):
    """Where a point is in the last picture: aside and up from its middle, 1 the edge above; and how far off."""
    dx, dy = x - EYE[0], y - EYE[1]
    s, q = dx*AHEAD[0] + dy*AHEAD[1], dx*ASIDE[0] + dy*ASIDE[1]
    return q/s/math.tan(FOV/2), (z - EYE_Z)/s/math.tan(FOV/2), s


EYE_Z = 1.85


def hidden(x, y, z):
    """Whether the land stands before a point in the last picture."""
    u = np.linspace(.15, .97, 90)
    return bool((height(EYE[0] + u*(x - EYE[0]), EYE[1] + u*(y - EYE[1])) > EYE_Z + u*(z - EYE_Z)).any())


def signs():
    music()
    own = len(page)
    elsewhere()
    keep, taken = [], []
    him_q, her_q = seen(*MAN, 0)[0], seen(*HER, 0)[0]
    for i, (k, x, foot) in enumerate(page):
        v, y = things[k][0], foot + swing(x)
        z = height(x, y)
        q, _, s = seen(x, y, z)
        if i >= own:
            w = np.abs(v[:, 0]).max()/max(s, .1)/math.tan(FOV/2)
            if s < 9 or abs(q) > 2.3 or s > 190:
                continue
            if abs(q - him_q) < .24 + w and s < 75 or abs(q - him_q) < .9 and s < 34:      # nothing right behind him, nor where he comes from
                continue
            if q > .30 and s < 80 or abs(q - her_q) < .36 + w:            # nor about her
                continue
            h = v[:, 1].max()
            if hidden(x, y, z + .12*h) and not hidden(x, y, z + h):       # nor a stem that looks over a hill without its note
                continue
            if s < 110:                                                   # nor two in one place of it
                low, high = seen(x, y, z)[1], seen(x, y, z + h)[1]
                if any(abs(q - a) < w + b and low < d and c < high for a, b, c, d in taken):
                    continue
                taken.append((q, w, low, high))
        keep.append((k, x, foot, z, swing(x), RISE + .058*(x + 13) + .02*abs(foot) + rng.uniform(-.04, .04)))
    print(len(keep), "signs of", len(things), "kinds")
    return stand(things, keep)


INK = dict(color="#0b0810", roughness=.42, specular=.35)


def stand(kinds, rows, grown=False, shades=lambda i: True):
    """The signs get up from the page, each at its second, a little too far, and come to rest; `grown` ones come out of the ground as they do."""
    k, x, foot, z, b, late = (np.array(c, float) for c in zip(*rows))
    t, fast = X.time(), 1.5 if grown else 1

    def up(r):
        s = fast*X.maximum(t - r.late, 0)
        return P.PI/2*(1 - X.exp(-4.6*s)*(X.cos(6.2*s) + .74*X.sin(6.2*s)))

    def size(r):
        if grown:
            g = .82*X.smoothstep(0, .30, t - r.late)
            return g, g, g
        return 1, 1, .06 + .94*X.clip(1.6*r.angle/(P.PI/2) - .1, 0, 1)

    rows = P.Rows(which=k.astype(int), late=late, x=x, foot=foot, h=z, b=b, sway=rng.uniform(-.16, .16, len(k)), angle=up,
                  yaw=lambda r: (-22*D + r.sway)*X.clip(r.angle/(P.PI/2), 0, 1),
                  place=lambda r: (r.x, r.foot + bend*r.b, grow*r.h + .012),
                  turn=lambda r: P.turn(x=(X.cos(r.yaw), X.sin(r.yaw), 0), z=(X.sin(r.angle)*X.sin(r.yaw), -X.sin(r.angle)*X.cos(r.yaw), X.cos(r.angle))),
                  size=size)
    return P.Copies([P.Mesh(v, f, normals="smooth", crease=50*D, casts_shadows=shades(i), **INK) for i, (v, f) in enumerate(kinds)], rows)


def answer():
    """D major at last: the tune comes down her hill on the staff that runs to him."""
    kinds, rows = [], []
    one = lambda k, up=False: G.note([k], 4, up, long=2.9)  # noqa: E731
    tune = [(24.7, .75, one(5)), (23.3, .1, one(2)), (21.3, .95, G.beamed([0, 2.3], [5, 6], False, long=2.7)), (19.2, .2, one(3)), (17.9, 1.35, one(6)),
            (16.3, .5, one(4)), (14.3, .9, G.beamed([0, 2.3], [6, 5], False, long=2.9)), (12.3, 1.2, one(7)), (10.7, .8, one(5)), (9.2, .4, one(4))]
    for i, (x, foot, p) in enumerate(tune):
        x += FROMX - 10.23
        kinds.append(centred(p)[0])
        rows.append((i, x, foot + BASS, height(x, foot + BASS + swing(x)), swing(x), ON + .105*i))
    return stand(kinds, rows, grown=True, shades=lambda i: i > 7)          # the hill they stand on is in the shade


# ================================================================ THE TWO
def cut(figure, place, rise, fps=60, seconds=8.1, deep=.055):
    """A figure as one mesh of ink: its points at each frame, on the land where `place(t, points)` puts them, and its triangles."""
    first, last = figure.at(0.), figure.at(1.)
    F, n0 = [], 0
    for n, r in first.items():
        k = len(r)
        area = np.sum(r[:, 0]*np.roll(r[:, 1], -1) - np.roll(r[:, 0], -1)*r[:, 1])
        i = np.arange(k)
        j, c = (i + 1) % k, people.triangles(last[n])
        side = np.concatenate([np.stack([i, i + k, j + k], 1), np.stack([i, j + k, j], 1)])
        F += [c + n0, c[:, ::-1] + k + n0, (side if area > 0 else side[:, ::-1]) + n0]
        n0 += 2*k
    out = []
    for m in range(int(seconds*fps) + 2):
        t, a, V = m/fps, rise(m/fps), []
        for j, r in enumerate(figure.at(t).values()):
            d = deep*(1 + .12*j)/2*(.05 + .95*min(1, max(a, 0)/(math.pi/2)*1.4))
            V += [np.c_[r, np.full(len(r), d)], np.c_[r, np.full(len(r), -d)]]
        v = np.concatenate(V)
        out.append(place(t, np.stack([v[:, 0], v[:, 1]*math.cos(a) - v[:, 2]*math.sin(a), v[:, 1]*math.sin(a) + v[:, 2]*math.cos(a)], 1)))
    return np.array(out, np.float32), np.concatenate(F)


def smooth(t, a, b):
    return float(people.ease((t - a)/(b - a)))


@P.cached
def him():
    figure = people.Him(0, TO, WALK, hat=HAT)
    up = RISE + .70

    def rise(t):
        s = max(t - up, 0)
        return math.pi/2*(1 - math.exp(-4.6*s)*(math.cos(6.2*s) + .74*math.sin(6.2*s)))

    def place(t, v):
        a = HEADING*smooth(t, up, up + .7)
        g = GROW(t)
        x = FROM[0] + math.cos(a)*v[:, 0] - math.sin(a)*v[:, 1]
        y = FROM[1] + math.sin(a)*v[:, 0] + math.cos(a)*v[:, 1]
        b = BEND(t)                                                       # he stands on the land under his hips, and stays upright
        hip = float(np.interp(t, figure.t, figure.hips))
        hx, hy = FROM[0] + math.cos(a)*hip, FROM[1] + math.sin(a)*hip
        z = v[:, 2] + g*height(hx, hy + b*swing(hx)) + .012
        return np.stack([x, y + b*swing(hx), z], 1)
    return cut(figure, place, rise)


@P.cached
def her():
    figure = people.Her(WAVE)
    yaw = VIEW - 90*D

    def place(t, v):
        x, y = HER[0] + math.cos(yaw)*v[:, 0] - math.sin(yaw)*v[:, 1], HER[1] + math.sin(yaw)*v[:, 0] + math.cos(yaw)*v[:, 1]
        return np.stack([x, y, v[:, 2] + GROW(t)*height(*HER) - .03], 1)
    return cut(figure, place, lambda t: math.pi/2)


def _stops(a, b):
    """The same as P.stops({a: 0, b: 1}) for numbers."""
    return lambda t: float(np.clip((t - a)/(b - a), 0, 1)**2*(3 - 2*np.clip((t - a)/(b - a), 0, 1)))


GROW, BEND = _stops(1.3, 4.7), _stops(1.2, 4.6)
LAMP_EL = P.stops({0: 40, 1.2: 34, 3.2: 17, 5.5: 11, 9: 9.5})*D


def build():
    s = P.Scene(fps=60, background="#f0b98a", sky="#dcdcea")
    s.sky.strength = P.stops({.6: 1.5, 2.2: .54, 3.4: .52, 5: .66})
    s.sky.set_color(P.stops({1: "#e6e3e2", 4.6: "#b3b4e6"}))
    sun = P.Lamp(direction=toward(SUN_AZ, LAMP_EL), illuminance=P.stops({.2: 0, 1.2: 6, 2.6: 12, 5: 18}), color=P.stops({1: "#fff0dc", 5: "#ffb56e"}), angular_size=.009)
    heaven = P.ShaderMaterial("land.slang", "Sky", sun=toward(SUN_AZ, P.stops({4: SUN_EL + .4*D, 9: SUN_EL - .3*D})), size=3.1*D, bright=8, light=1.7,
                              low="#ffbe66", middle="#f8956a", high="#6f78b4", aura="#ffb452", disc="#ffdf94", edge="#ff9438", cloud="#d98a9a",
                              drift=.012*X.time(), eye=(*map(float, EYE), EYE_Z))
    dome = P.Sphere(radius=600, casts_shadows=False, material=heaven)
    air = [P.Haze(half_at=P.stops({1.5: 2000, 5: 150}, ratio=True), color="#f7b478", floor=-3, height=14),
           P.Haze(half_at=P.stops({2.6: 4000, 5.4: 34}, ratio=True), color="#f6c9ac", floor=-2.4, height=1.5)]          # mist in the hollows
    # an arc from overhead down to behind him
    view, look = s.camera, MAN + 3.2*ASIDE
    view.set(look_at=P.stops({.3: (-1.0, -1.95, 0), 5.5: (float(look[0]), float(look[1]), 2.2), 9: (float(look[0]), float(look[1]), 2.25)}),
             distance=P.stops({-1: 41, .8: 39.5, 2.6: 36, 5.5: 17.5, 9: 16.3}, ratio=True), azimuth=P.stops({.9: -90, 5.4: 50 - 180})*D,
             elevation=P.stops({.8: 90, 5.5: -1.2, 9: -1.4})*D, fov=FOV)
    view.set(bloom=1.5)
    ink = signs()                                                         # first: they say where the bar lines are
    two = [P.Mesh.from_samples(60, *figure(), normals="flat", color="#08060c", roughness=.7, casts_shadows=figure is him) for figure in (him, her)]
    for figure in two:
        figure.set(specular=.2)
    s.add(land(), dome, ink, answer(), *two, sun, *air)
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
