"""The clay tablet as numbers: how it was the moment it was written, and what five thousand years made of it.

Everything is worked out on one grid over the tablet's face, (u, v) in centimetres as one would lay a tape on it, round its edge too.
Nothing here is drawn; `scene.py` gives the arrays to `clay.slang`.
"""

import math
import os

import numpy as np
from scipy import ndimage as nd
from scipy.spatial import cKDTree

A, B, R = 6.0, 4.1, 1.35                 # half of the flat face, and the roundness of its edge
U, V = A + 1.9*R, B + 1.9*R              # how far the grid goes, down the side
W = int(os.environ.get("TABLET_W", 4096))
H = int(round(W*V/U/8))*8
STAR, ARM, DEEP = (1.05, -.15), 1.36, .25   # the sign that is written: its middle, half a stroke, how deep the reed goes
PX = W/(2*U)
K = W/4096                                # the filters below are said in points of the full grid


def axes():
    return np.linspace(-U, U, W, dtype=np.float32), np.linspace(-V, V, H, dtype=np.float32)


def cloudy(seed, size, rough=1.0, octaves=6, shape=(H, W)):
    """Noise in [-1, 1] or so whose largest forms are `size` centimetres wide."""
    rng = np.random.default_rng(seed)
    out, gain, total = np.zeros(shape, np.float32), 1.0, 0.0
    for k in range(octaves):
        cell = size*PX/2**k
        if cell < 1.5:
            break
        n = (int(shape[0]/cell) + 4, int(shape[1]/cell) + 4)
        coarse = rng.normal(size=n).astype(np.float32)
        y, x = (np.arange(shape[0], dtype=np.float32)/cell + 1), (np.arange(shape[1], dtype=np.float32)/cell + 1)
        # A cubic spline between the coarse numbers, one way after the other.
        big = _spline(_spline(coarse, y, 0), x, 1)
        out += gain*big
        total += gain*gain
        gain *= .5*rough
    return out/(math.sqrt(total)*1.5)


def _spline(a, at, axis):
    a = np.moveaxis(a, axis, 0)
    i = np.floor(at).astype(int)
    f = (at - i)[:, None]
    i = np.clip(i, 1, a.shape[0] - 3)
    w = ((1 - f)**3/6, (3*f**3 - 6*f**2 + 4)/6, (-3*f**3 + 3*f**2 + 3*f + 1)/6, f**3/6)
    return np.moveaxis(sum(c*a[i + k - 1] for k, c in enumerate(w)), 0, axis).astype(np.float32)


def smooth(a, b, x):
    t = np.clip((x - a)/(b - a), 0, 1)
    return t*t*(3 - 2*t)


# ---- what is written: strokes (x0, y0, x1, y1) from the head to the tip of the tail, in a box from -1 to 1; ("o", x, y, r) a round number

SIGNS = {
    "barley": [(0, 1, 0, -1)] + [(s*.55, y + .38, s*.05, y) for y in (.45, .05, -.35) for s in (-1, 1)],
    "mountain": [(-.5, .75, -.45, .1), (.5, .75, .55, .1), (0, -.1, .05, -.8)],
    "house": [(-.8, .8, .85, .8), (-.8, -.8, .85, -.8), (-.75, .9, -.75, -.85), (.75, .9, .75, -.85), (-.25, .85, -.25, -.75), (.25, .85, .25, -.75), (-.7, .1, .7, .1)],
    "water": [(-.35, .95, -.35, -.95), (.3, .95, .3, 0), (.3, 0, .3, -.95)],
    "reed": [(0, 1, 0, -1), (-.7, .55, .6, .55), (-.7, .2, .6, .2), (-.55, -.25, .0, -.55)],
    "ox": [(-.75, .3, 0, -.9), (.75, .3, .02, -.9), (-.6, .25, .7, .25), (-.95, .95, -.7, .3), (.95, .95, .7, .3), (0, .1, 0, -.5)],
    "sheep": [(-.75, 0, 0, .8), (0, .8, .75, 0), (-.75, 0, 0, -.8), (0, -.75, .8, 0), (-.55, 0, .55, 0), (0, .6, 0, -.6)],
    "great": [(-.8, .8, -.8, -.8), (-.8, .75, .8, .75), (-.8, .3, .8, .3), (-.8, -.15, .8, -.15), (-.8, -.6, .8, -.6)],
    "staff": [(0, .95, 0, -.95), (-.7, .6, .75, .6), (-.7, .25, .75, .25)],
    "hand": [(-.8, .7, .7, .7), (-.8, .35, .75, .35), (-.8, 0, .75, 0), (-.8, -.35, .7, -.35), (.8, .85, .8, -.7)],
    "bowl": [(-.8, .6, .8, .6), (-.7, .55, 0, -.75), (.75, .55, .02, -.75)],
    "land": [(-.8, 0, 0, .8), (0, .8, .8, 0), (-.8, 0, 0, -.8), (0, -.75, .85, 0), (-.45, .35, .4, -.45), (-.4, -.35, .45, .4), (-.15, .6, .65, -.2)],
    "fish": [(-.9, .1, .4, .55), (-.9, 0, .4, -.5), (.4, .6, .9, -.4), (.4, -.6, .9, .4), (-.4, .3, -.4, -.3), (0, .4, 0, -.4)],
    "one": [("d", 0, 0, .55)],
    "ones": [("d", -.55, .45, .42), ("d", .1, .45, .42), ("d", .75, .45, .42), ("d", -.55, -.5, .42), ("d", .1, -.5, .42)],
    "tens": [("o", -.5, .45, .4), ("o", .5, .45, .4), ("o", -.5, -.5, .4)],
    "ten": [("o", 0, 0, .55)],
    "three": [(-.6, .8, -.6, -.7), (0, .8, 0, -.7), (.6, .8, .6, -.7)],
}

COLUMNS = (-6.75, -4.0, -.85, 2.95, 5.05, 6.85)
ROWS = [(4.9, 3.0, 1.45, -.55, -2.3, -3.6, -4.95), (4.95, 2.75, .9, -.75, -2.75, -4.9), (4.95, 3.3, 1.75, -2.05, -3.45, -4.95),
        (4.9, 3.1, .95, -.6, -2.6, -4.9), (4.85, 2.4, .55, -1.5, -3.2, -4.85)]
WORDS = [["ones barley", "sheep", "tens fish", "house great", "water one", "reed staff"], ["hand reed", "ten ox", "bowl one", "land staff", "barley barley ones"],
         ["great house one", "tens barley", None, "fish water ten", "ox staff sheep"], ["ox", "ones", "mountain", "bowl hand", "sheep"],
         ["staff", "water", "land", "ten", "reed"]]


def strokes(seed=5):
    """All of the old writing but the star: wedges (x, y, dx, dy, length, deep), round numbers (x, y, r, deep, half), ruled lines."""
    rng = np.random.default_rng(seed)
    wedges, rounds, rules = [], [], []
    for c, (left, right) in enumerate(zip(COLUMNS, COLUMNS[1:])):
        for r, words in enumerate(WORDS[c]):
            top, low = ROWS[c][r], ROWS[c][r + 1]
            if r:
                rules.append((left, top, right, top))
            if words is None:
                continue
            names = words.split()
            wide, high = (right - left - .3)/len(names), top - low - .3
            size = min(wide*.5, high*.5, .95)
            for k, name in enumerate(names):
                x0, y0 = left + .15 + wide*(k + .5) + rng.normal(0, .04), .5*(top + low) + rng.normal(0, .05)
                sx, sy = min(size*1.08, .46*wide), min(size*1.05, .48*high)
                lean = rng.normal(0, .035)
                light = 1.12 if len(SIGNS[name]) < 4 else (4/len(SIGNS[name]))**.35
                for s in SIGNS[name]:
                    if s[0] in ("o", "d"):
                        rounds.append((x0 + sx*s[1], y0 + sy*s[2], .8*size*s[3], .55*size*s[3] + .03, s[0] == "d"))
                        continue
                    a, b = np.array([sx*s[0], sy*s[1]]) + rng.normal(0, .025, 2), np.array([sx*s[2], sy*s[3]]) + rng.normal(0, .025, 2)
                    a[0] += lean*a[1]
                    b[0] += lean*b[1]
                    way = b - a
                    n = float(np.hypot(*way))
                    wedges.append((x0 + a[0], y0 + a[1], way[0]/n, way[1]/n, n*rng.uniform(1, 1.12), light*(.105 + .05*size)*rng.uniform(.85, 1.12)))
    for x in COLUMNS[1:-1]:
        rules.append((x, 5.0, x, -5.0))
    return wedges, rounds, rules


def pressed(shape_of, x, y, reach, signed):
    """Puts one mark into the grid of signed depths `signed`: the deepest of all that pressed a place."""
    us, vs = axes()
    i0, i1 = np.searchsorted(us, (x[0] - reach, x[1] + reach))
    j0, j1 = np.searchsorted(vs, (y[0] - reach, y[1] + reach))
    if i1 <= i0 or j1 <= j0:
        return
    part = signed[j0:j1, i0:i1]
    np.maximum(part, shape_of(us[None, i0:i1], vs[j0:j1, None]), out=part)


def wedge(x, y, dx, dy, length, deep):
    def of(u, v):
        s, t = (u - x)*dx + (v - y)*dy, np.abs((v - y)*dx - (u - x)*dy)
        tail = .82*deep*(1 - s/length) - t
        head = 1.12*deep - 1.15*s - .72*t
        return np.minimum(np.maximum(tail, head), 1.12*deep + 2.6*s)
    return of


def written():
    """The signed depth of the old writing: how deep the clay is pressed, and outside, below 0, about how far the next mark is."""
    wedges, rounds, rules = strokes()
    signed = np.full((H, W), -1.0, np.float32)
    bend = .075*cloudy(3, 2.6, octaves=3)
    us, vs = axes()
    lines = np.full((H, W), -1.0, np.float32)
    for x0, y0, x1, y1 in rules:                       # a thread or the edge of a ruler, drawn by hand
        if x0 == x1:
            d = np.abs(us[None, :] + bend - x0)
            inside = (vs[:, None] < y0) & (vs[:, None] > y1)
        else:
            d = np.abs(vs[:, None] + bend - y0)
            inside = (us[None, :] > x0 - .02) & (us[None, :] < x1 + .02)
        np.maximum(lines, np.where(inside, .036 + .3*bend - .9*d, -1), out=lines)
    for w in wedges:
        x, y, dx, dy, n, deep = w
        pressed(wedge(*w), sorted((x, x + n*dx)), sorted((y, y + n*dy)), .45, signed)
    for x, y, r, deep, half in rounds:
        def of(u, v, x=x, y=y, r=r, deep=deep, half=half):
            d = np.hypot(u - x, (v - y)*(1.0 if not half else .82))
            bowl = deep*(1.25 - 1.25*(d/r)**2)
            bowl = np.minimum(bowl, 1.6*(r - d))
            return np.minimum(bowl, 1.7*(y + .55*r - v)) if half else bowl
        pressed(of, (x - r, x + r), (y - r, y + r), .45, signed)
    return signed, lines


def relief(signed, rim=.045, wide=.085):
    """The clay after the marks: pressed in, and risen a little beside them."""
    return -.016*np.logaddexp(0, signed/.016) + rim*np.exp(-(np.minimum(signed, 0)/wide)**2)*(signed < 0) + rim*(signed >= 0)*np.maximum(1 - signed/.05, 0)


def plates(seed, cell, warp, bend_seed):
    """Broken into plates: the nearest seed of each place, and how far the next crack is."""
    rng = np.random.default_rng(seed)
    us, vs = axes()
    nx, ny = int(2*U/cell) + 1, int(2*V/cell) + 1
    gx, gy = np.meshgrid(np.arange(nx), np.arange(ny))
    seeds = np.c_[(-U + cell*(gx.ravel() + rng.uniform(0, 1, gx.size))), (-V + cell*(gy.ravel() + rng.uniform(0, 1, gx.size)))]
    x = us[None, :] + warp*cloudy(bend_seed, cell, octaves=6, rough=1.15)
    y = vs[:, None] + warp*cloudy(bend_seed + 1, cell, octaves=6, rough=1.15)
    d, i = cKDTree(seeds).query(np.stack([x.ravel(), y.ravel()], 1), k=2, workers=-1)
    a, b = seeds[i[:, 0]], seeds[i[:, 1]]
    gap = (d[:, 1]**2 - d[:, 0]**2)/(2*np.maximum(np.hypot(*(a - b).T), 1e-3))
    pair = np.minimum(i[:, 0], i[:, 1])*7919 + np.maximum(i[:, 0], i[:, 1])
    return seeds, i[:, 0].reshape(H, W), gap.reshape(H, W).astype(np.float32), pair.reshape(H, W)


def by_lot(numbers, seed):
    """A number in [0, 1] for each whole number, always the same."""
    x = np.sin(numbers.astype(np.float64)*12.9898 + seed*78.233)*43758.5453
    return (x - np.floor(x)).astype(np.float32)


def tablet():
    """`heights` (new, old, when it is made whole, broken) and `looks` (four pictures of 0 to 1 in one)."""
    us, vs = axes()
    u, v = us[None, :], vs[:, None]
    signed, lines = written()

    # As it was written: smoothed by a wet thumb, along the tablet, with grit in it.
    swells = .05*cloudy(11, 2.6, octaves=3) + .11*cloudy(10, 6, octaves=1)
    n = cloudy(12, .55, octaves=5, shape=(H, W))
    streaks = nd.gaussian_filter1d(cloudy(13, .12, octaves=4, rough=1.4), 60*K, axis=1)
    fine = cloudy(14, .06, octaves=3, rough=1.5)
    grit = np.zeros((H, W), np.float32)
    for k, (share, wide, way) in enumerate(((5e-5, 1.6, 1), (2.6e-5, 2.6, -.8), (1.0e-5, 4.4, 1), (4e-6, 7, -.5))):       # what the hand left in it
        grit += way*np.minimum(nd.gaussian_filter((np.random.default_rng(15 + k).uniform(size=(H, W)) < share/K**2).astype(np.float32), wide*K)*2*math.pi*(wide*K)**2, 1)*wide/4.4
    scratch = nd.gaussian_filter1d(np.random.default_rng(25).normal(size=(H, W)).astype(np.float32), 90*K, axis=1)
    scratch = np.clip(nd.gaussian_filter1d(scratch, 1.2*K, axis=0)*14*math.sqrt(K) - 1.1, 0, 2)*smooth(.0, .8, cloudy(26, 2.4, octaves=3))
    skin = swells + .008*n + .012*streaks + .0014*fine - .024*grit - .006*scratch
    marks = np.maximum(signed, lines)
    new = skin + relief(signed) + relief(lines, rim=.014, wide=.05)*np.exp(-np.maximum(signed, 0)/.03)
    # The thumb that held it while it was soft: its lines are half a millimetre apart.
    a, b = .47*(u - 2.68) - .88*(v + 1.70), -.88*(u - 2.68) - .47*(v + 1.70)          # it came in from the right
    held = smooth(1.05, .55, np.sqrt((a/.54)**2 + (b/.78)**2) + .10*cloudy(72, .5, octaves=3))
    leg = np.where(b > -.05, np.sqrt(a*a + .75*(b + .05)**2), np.abs(a + .35*np.minimum(b + .05, 0)**2))   # a loop: arches over a core, legs below
    turns = (leg + .10*cloudy(73, .7, octaves=2) + .012*cloudy(75, .16, octaves=2))/.042
    lines_ = np.sin(2*math.pi*turns)
    new += held*(-.045 + .0040*np.clip(1.5*lines_, -1, 1)*smooth(-.75, .0, cloudy(74, .18, octaves=3)))
    away = np.hypot(u - STAR[0], v - STAR[1])

    # What time made of it: worn, cracked through, a corner lost, and the place where the star stood broken out.
    worn = nd.gaussian_filter(relief(marks, rim=.012), 3.2*K)
    rub = smooth(.15, .9, cloudy(21, 2.6, octaves=4))
    lumps = cloudy(22, .32, octaves=4, rough=1.2)
    old = swells + worn*(1 - .55*rub) + .018*lumps + .006*fine
    seeds, cell, gap, pair = plates(31, 3.3, .6, 32)
    lot = np.random.default_rng(33)
    lift, tx, ty = lot.normal(0, .05, len(seeds)), lot.normal(0, .02, len(seeds)), lot.normal(0, .02, len(seeds))
    whole = smooth(5.6, 1.5, away)                                   # the cracks are widest where it broke
    old += (lift[cell] + tx[cell]*(u - seeds[cell, 0]) + ty[cell]*(v - seeds[cell, 1]))*(.45 + .55*whole)
    open_ = smooth(.30, .55, by_lot(pair, 2) + .35*whole)            # not every seam has opened
    width = open_*(.035 + .05*whole)*(1 + .55*cloudy(35, .5, octaves=4))
    crack = np.clip(1 - gap/np.maximum(width, 1e-3), 0, 1)*(open_ > .02)
    old -= .5*np.sqrt(crack)*smooth(0, .03, width) + .05*np.exp(-(gap/.09)**2)*open_
    _, _, gap2, pair2 = plates(41, .85, .2, 42)
    hair = np.clip(1 - gap2/.014, 0, 1)*(by_lot(pair2, 5) < .25 + .5*whole)*smooth(-.3, .5, cloudy(43, 1.8, octaves=3) + .9*whole - .3)
    old -= .06*hair

    # The broken places: a floor with steps in it, as clay breaks, under a sharp rim.
    edge = away*(1 + .16*np.sin(3*np.arctan2(v - STAR[1], u - STAR[0]) + .8)) + .30*cloudy(51, 1.1, octaves=6, rough=1.2) - 1.72
    corner = 1.25 - np.hypot((u - 7.4), (v - 5.35)*1.15)*.55 + .22*cloudy(52, 1.2, octaves=6, rough=1.2)
    nick = .42 - np.hypot((u + 5.6), (v + 4.6)*1.2)*.6 + .16*cloudy(53, .9, octaves=6, rough=1.2)
    flakes = [(-edge, .40), (corner, 1.0), (nick, .35)] + [(r - np.hypot(u - x, (v - y)*1.3) + .16*cloudy(60 + k, .6, octaves=5, rough=1.2), .12)
                                                         for k, (x, y, r) in enumerate(((-3.1, 2.1, .33), (-1.7, -3.2, .42), (4.3, 1.9, .30), (3.7, -3.0, .38), (-5.2, .2, .3), (-.6, 3.2, .26)))]
    ledge = cloudy(54, .9, octaves=5, rough=1.1)
    floor = .16*(np.floor(ledge*2.6 + .35*cloudy(55, .3, octaves=3)) / 2.6) + .10*cloudy(56, .5, octaves=4, rough=1.35)
    broken = np.zeros((H, W), np.float32)
    for inside, deep in flakes:
        share = smooth(0, .05 + .06*deep, inside)
        target = -deep*(.35 + .65*smooth(0, .9*deep + .2, inside)) + floor*min(1, 1.6*deep)
        old = old*(1 - share) + np.minimum(old, target)*share
        broken = np.maximum(broken, share)
    old = old.astype(np.float32)

    # When a place is made whole again, 0 to 1: from the far edges in, the broken place last.
    far = np.hypot(us[None, [0, -1]].max() + abs(STAR[0]), V + abs(STAR[1]))
    when = 1 - np.clip(away/far, 0, 1)**.8 + .12*cloudy(71, 1.5, octaves=7, rough=1.2) + .03*(by_lot(cell, 9) - .5)
    when = np.clip((when - when.min())/(when.max() - when.min()), 0, 1).astype(np.float32)

    def hollow(h, wide):                                             # how deep a place lies among its neighbours
        return np.clip((nd.gaussian_filter(h, wide*PX) - h)/(.9*wide), 0, 1)

    looks = np.stack([hollow(new, .12), np.clip(hollow(old, .12) + .7*crack + .5*hair, 0, 1), np.clip(.5 + .5*cloudy(81, 1.1, octaves=7, rough=1.2), 0, 1), broken], -1)
    return np.stack([new, old, when, np.clip(.5 + .5*lumps, 0, 1)], -1).astype(np.float32), (255*looks + .5).astype(np.uint8)


def seen(h, sun=(-.75, .45, .35), ambient=.12):
    """A quick picture of a relief, to look at while working."""
    s = np.array(sun)/np.linalg.norm(sun)
    gy, gx = np.gradient(h, 1/PX)
    lit = np.clip((-gx*s[0] - gy*s[1] + s[2])/np.sqrt(1 + gx*gx + gy*gy), 0, 1)
    shade, level = np.ones_like(h), np.hypot(s[0], s[1])
    for k in range(1, 20):
        d = k*.035
        moved = np.roll(h, (round(-s[1]/level*d*PX), round(-s[0]/level*d*PX)), (0, 1))
        shade = np.minimum(shade, np.clip(1 - (moved - h - d*s[2]/level)/.02, 0, 1))
    return ambient + (1 - ambient)*lit*shade


def save(path, grey):
    import struct
    import zlib
    a = (255*np.clip(grey, 0, 1) + .5).astype(np.uint8)[::-1]
    rows = np.c_[np.zeros((a.shape[0], 1), np.uint8), a].tobytes()
    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", a.shape[1], a.shape[0], 8, 0, 0, 0, 0)) + part(b"IDAT", zlib.compress(rows, 6)) + part(b"IEND", b""))


if __name__ == "__main__":
    import time

    t = time.time()
    heights, looks = tablet()
    print(heights.shape, time.time() - t, [(float(heights[..., k].min()), float(heights[..., k].max())) for k in range(4)])
    os.makedirs("out", exist_ok=True)
    save("out/new.png", seen(heights[..., 0])**.5)
    save("out/old.png", seen(heights[..., 1])**.5)
    save("out/hollow.png", looks[..., 1]/255)
    save("out/when.png", heights[..., 2])
