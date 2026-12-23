"""An orbit is a fall that keeps missing the ground.

A ball is thrown from a tower, harder each time. The ground bends away under it, until one throw
falls exactly as fast as the ground does and comes back to where it started. Then why that path is a
circle: straight on and fall, straight on and fall, in ever smaller steps. Then harder still.

Every flight is a true solution of Newton's law for a point thrown level from `TOWER`; a throw is one
line of `THROWS`, and the beats, the camera and the chart at the left follow from it.
"""

import math

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Group, ParametricCurve

TAU, FPS = math.tau, 60
TOWER = 1.13                      # the launch height from the planet's centre; its radius is 1, and G M is 1
CIRCLE = 1 / math.sqrt(TOWER)     # the speed that keeps that height
EARTH = 7.91                      # that speed close over the Earth's ground, in km/s: the numbers of the chart

SPACE, ICE, PINK, INK = "#0b1033", "#dff4ff", "#ff5c93", "#f6f3ea"
CORAL, GOLD, MINT, LILAC = "#ff8a65", "#ffd666", "#8df0b5", "#c9a5ff"

# name: speed, as a share of the circular one; its colour; how much of the planet's time passes in a second
THROWS = {"a": (.30, "#ff7a5c", .50), "b": (.50, "#ff8e62", .50), "c": (.75, "#ffa069", .62), "d": (.95, "#ffb070", .95),
          "e": (1.0, GOLD, 1.0), "f": (1.2, MINT, 1.9), "g": (math.sqrt(2), LILAC, 1.9)}
FALLS = "abcd"
CHARGE = .85                      # seconds a throw is aimed for


# ---------------------------------------------------------------- the flights
class Flight:
    """The conic a level throw follows, clockwise from the top: `at(turn)` its point, `turn(age)` when."""

    def __init__(self, share):
        self.e = share**2 - 1
        self.p = TOWER * share**2
        down = np.linspace(0, TAU if self.e < 1 - 1e-9 else 2.45, 6001)
        r = self.p / (1 + self.e * np.cos(down))
        rate = r**2 / (TOWER * share * CIRCLE)                            # Kepler's second law: dt for a small turn
        self.age = np.concatenate([[0], np.cumsum((rate[1:] + rate[:-1]) / 2 * np.diff(down))])
        self.down = down
        hit = np.nonzero(r < 1)[0]
        self.lands = len(hit) > 0
        self.end = float(down[hit[0]] if self.lands else down[-1])        # the turn it stops at, or a lap
        self.time = float(np.interp(self.end, down, self.age))
        self.laps = not self.lands and self.e < 1 - 1e-9

    def turn(self, age):
        age = np.maximum(age, 0)
        if self.laps:
            return TAU * np.floor(age / self.time) + np.interp(age % self.time, self.age, self.down)
        return np.minimum(np.interp(age, self.age, self.down), self.end)

    def at(self, turn, lib=np):
        r = self.p / (1 + self.e * lib.cos(turn))
        return r * lib.sin(turn), r * lib.cos(turn)


flights = {k: Flight(share) for k, (share, _, _) in THROWS.items()}


# ---------------------------------------------------------------- the beats, in seconds
class Beat:
    def __init__(self, charge, flight_seconds):
        self.charge, self.go = charge, charge + CHARGE
        self.end = self.go + flight_seconds


beats, now = {}, 1.5
for k, pause in zip(FALLS, (.45, .55, .7, .8)):
    beats[k] = Beat(now, flights[k].time / THROWS[k][2])
    now = beats[k].end + pause
LAP = flights["e"].time / THROWS["e"][2] / .92                              # it slows to a halt at the end of the lap
beats["e"] = Beat(now, LAP)
STEPS = 8                                                                 # corners of the first "straight on and fall"
steps_from = beats["e"].end + 1.1
straight_for = np.array([1.25, .8, .5, .34, .28, .25, .25, .25])
fall_for = np.array([.75, .5, .32, .24, .2, .18, .18, .18])
rest_for = np.array([.35, .12, .04, 0, 0, 0, 0, 0])
step_at = steps_from + np.concatenate([[0], np.cumsum(straight_for + fall_for + rest_for)])
halve_at = [step_at[-1] + wait for wait in (.5, 1.55, 2.45)]              # 8 steps, then 16, 32, 64
HALVE = .65
arrows_at = halve_at[-1] + HALVE + .35                                    # the ball goes on, with its two arrows
away_at = arrows_at + 5.2                                                 # the view draws back and turns
beats["f"] = Beat(away_at + 2.0, flights["f"].time / 1.9)
beats["g"] = Beat(beats["f"].charge + 3.1, 6)
LENGTH = beats["f"].end + 2.4

T = np.arange(0, LENGTH + .1, 1 / (2 * FPS))
clock = X.time()


def sig(values):
    """Numbers over `T` as one the picture reads at every frame."""
    return X.sampled(X.SampledTable(T[0], T[-1], values), clock)


def ease(a, b, t=T):
    """0 before `a`, 1 after `b`, without a jerk at either end."""
    u = np.clip((np.asarray(t) - a) / (b - a), 0, 1)
    return u**3 * (u * (6 * u - 15) + 10)


def shown(a, b, into=.4, out=.4):
    """An opacity: in from `a`, gone at `b`."""
    return ease(a, a + into) * (1 - ease(b - out, b))


def pop(a, into=.45):
    """A size: from nothing past 1 and back."""
    u = np.clip((T - a) / into, 0, 1)
    return 1 + 2.4 * (u - 1)**3 + 1.4 * (u - 1)**2


# ---------------------------------------------------------------- the camera: centre, height, turn
view = np.tile((.125, 1.068, .292, 0.), (len(T), 1))


def look(a, b, x, y, height, turn=0.):
    """From where the view stands at `a` to a new place at `b`, about one fixed point of the picture."""
    global view
    s, start = ease(a, b), view.copy()
    h = start[:, 2]**(1 - s) * height**s
    k = np.where(abs(start[:, 2] - height) > 1e-9, (h - height) / np.where(start[:, 2] == height, 1, start[:, 2] - height), 1 - s)
    view = np.stack([x + (start[:, 0] - x) * k, y + (start[:, 1] - y) * k, h, start[:, 3] + (turn - start[:, 3]) * s], 1)


b = beats
look(-1.5, b["a"].end + 1.0, .125, 1.068, .272)
look(b["b"].charge + .2, b["c"].charge + .7, .36, .955, .68)
look(b["c"].end - .3, b["d"].go + 2.1, -.22, 0, 3.12)
look(steps_from - 1.0, steps_from + .5, -.42, 0, 3.72)
look(away_at, away_at + 3.2, 0, .27, 4.36, TAU / 4)
look(b["g"].go, LENGTH + 4, 0, .29, 4.75, TAU / 4)
view[:, 2] *= 1 + .02 * np.sin(T * .35)                                   # never quite still
zoom = 8 / view[:, 2]
c, s = np.cos(view[:, 3]), np.sin(view[:, 3])
origin = np.stack([-(c * view[:, 0] - s * view[:, 1]) * zoom, -(s * view[:, 0] + c * view[:, 1]) * zoom], 1)   # the planet's centre


def screen(x, y):
    """Where a point of the planet's world stands in the frame, at every time."""
    return np.stack([(c * x - s * y) * zoom + origin[:, 0], (s * x + c * y) * zoom + origin[:, 1]], 1)


def in_world(key):
    g = Group(key=key)
    g.translation, g.scale, g.angle = (sig(origin[:, 0]), sig(origin[:, 1]), 0.), (sig(zoom), sig(zoom), 1.), sig(view[:, 3])
    return g


# ---------------------------------------------------------------- drawing
def mix(p, q, k):
    p, q = ([int(h[i:i + 2], 16) for i in (1, 3, 5)] for h in (p, q))
    return "#" + "".join(f"{round(m + (n - m) * k):02x}" for m, n in zip(p, q))


def flat(color, *outlines, opacity=1.):
    """Closed shapes of one flat colour, each an n x 2 array."""
    return P.Polygram(*(np.column_stack([o, np.zeros(len(o))]) for o in outlines), color=color, stroke_width=0, fill_opacity=opacity).node


def stroke(along, end, color, width, opacity=1.):
    """The curve `along(u)`, u from 0 to `end`, as a line with round ends whose width is the frame's, at any zoom."""
    path = ParametricCurve(along, (0, end), cap="round", join="round")
    path.stroke_color, path.stroke_width = P.ManimColor(color), width * .01
    path.stroke_opacity, path.fill_opacity = opacity, 0
    return path


def segment(p, q, color, width, opacity=1.):
    """A straight line between two points; each of their coordinates is a number, or numbers over `T`."""
    (x0, y0), (x1, y1) = ((v if np.ndim(v) == 0 else sig(v) for v in point) for point in (p, q))
    return stroke(lambda u: (x0 + (x1 - x0) * u, y0 + (y1 - y0) * u), 1, color, width, opacity)


def disc(radius, color, opacity=1., at=(0, 0)):
    return P.Circle(radius=radius, color=color, stroke_width=0, fill_opacity=opacity).shift((*at, 0)).node


def rim(turn, height=0., along=0.):
    """A point over the ground: `turn` clockwise from the top, `height` up, `along` to the right there."""
    turn, height, along = np.broadcast_arrays(*map(np.asarray, (turn, height, along)))
    up, right = np.stack([np.sin(turn), np.cos(turn)], -1), np.stack([np.cos(turn), -np.sin(turn)], -1)
    return up * (1 + height)[..., None] + right * along[..., None]


def pill(turn, height, long, thick, n=24):
    """A cloud: a bar with round ends that follows the ground."""
    a = np.linspace(0, math.pi, 25)
    r = thick / 2
    top, low = np.linspace(-long / 2, long / 2, n), np.linspace(long / 2, -long / 2, n)
    along = np.concatenate([top, long / 2 + r * np.sin(a), low, -long / 2 - r * np.sin(a)])
    up = np.concatenate([np.full(n, r), r * np.cos(a), np.full(n, -r), -r * np.cos(a)])
    return rim(turn + along / (1 + height), height + up)


rng = np.random.default_rng(11)
SUN = np.array([.62, .60, .50]) / np.linalg.norm([.62, .60, .50])         # from upper right, towards us; upper left once turned

# ---------------------------------------------------------------- the planet's face
def patch(turn, tilt, size, rough=.18, seed=0, waves=7, n=220):
    """A blob on the globe, `turn` clockwise from the top and `tilt` from the middle (90 degrees is the rim),
    as it looks from here; what lies behind the rim is folded onto it."""
    r = np.random.default_rng(seed)
    a = np.linspace(0, TAU, n, endpoint=False)
    wide = sum(r.normal() / q**.8 * np.cos(q * a + r.uniform(0, TAU)) for q in range(2, waves + 2))
    wide = size * (1 + rough * wide / 1.2)
    middle = np.array([math.sin(tilt) * math.sin(turn), math.sin(tilt) * math.cos(turn), math.cos(tilt)])
    u = np.cross(middle, (.3, .2, .93)); u /= np.linalg.norm(u)
    v = np.cross(middle, u)
    p = np.cos(wide)[:, None] * middle + np.sin(wide)[:, None] * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * v)
    far = np.linalg.norm(p[:, :2], axis=1)
    return np.where((p[:, 2] < 0)[:, None], p[:, :2] / far[:, None], p[:, :2])


D = math.radians
LANDS = [(D(8), D(66), D(36), .16, 3), (D(108), D(78), D(25), .22, 5), (D(214), D(50), D(31), .22, 8), (D(296), D(70), D(22), .2, 13),
         (D(150), D(30), D(9), .22, 2), (D(330), D(17), D(12), .26, 19), (D(168), D(80), D(9), .25, 40)]


def inside(outline, points):
    """Which of the points lie in the outline."""
    x, y = points.T
    x0, y0 = outline.T
    x1, y1 = np.roll(outline, -1, 0).T
    cross = (y0 > y[:, None]) != (y1 > y[:, None])
    at = x0 + (y[:, None] - y0) / np.where(y1 == y0, 1, y1 - y0) * (x1 - x0)
    return (cross & (x[:, None] < at)).sum(1) % 2 == 1


coasts = [patch(t, d, z * 1.07, w, k) for t, d, z, w, k in LANDS]
lands = [patch(t, d, z, w, k) for t, d, z, w, k in LANDS]
woods = [patch(t, d, z * .62, w * 1.5, k) for t, d, z, w, k in LANDS]
OCEAN, LAND, COAST, WOOD = "#2368ad", "#3fae8c", "#a5e3bd", "#2f957f"
ring = rim(np.linspace(0, TAU, 720, endpoint=False))
ground = np.any([inside(o, .995 * ring) for o in lands], axis=0)          # where the rim is dry


def dry(turn):
    return bool(ground[int(round(turn / TAU * 720)) % 720])


def night(level, n=240):
    """The part of the globe where the sun is lower than `level`."""
    u = np.cross(SUN, (0, 0, 1)); u /= np.linalg.norm(u)
    v = np.cross(SUN, u)
    a = np.linspace(0, TAU, 2 * n, endpoint=False)
    p = level * SUN + math.sqrt(1 - level**2) * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * v)
    front = p[:, 2] >= 0
    first = int(np.nonzero(front & ~np.roll(front, 1))[0][0])
    p = np.roll(p, -first, 0)[:front.sum(), :2]
    a0, a1 = (math.atan2(q[1], q[0]) for q in (p[-1], p[0]))
    dark = math.atan2(-SUN[1], -SUN[0])
    sweep = (a1 - a0) % TAU
    if (dark - a0) % TAU > sweep:
        sweep -= TAU
    edge = a0 + np.linspace(0, sweep, n)
    return np.vstack([p, np.column_stack([np.cos(edge), np.sin(edge)])])


def hills(turns, low, high, seed):
    """A skyline over the dry ground."""
    r = np.random.default_rng(seed)
    a = np.linspace(0, TAU, 2880, endpoint=False)
    h = sum(np.cos(a * q + r.uniform(0, TAU)) for q in turns) / len(turns)
    h = low + (high - low) * (h + 1) / 2
    wet = np.interp(a, np.arange(720) * TAU / 720, np.convolve(np.r_[ground, ground, ground].astype(float), np.hanning(27) / 13, "same")[720:1440])
    wet = np.clip(wet * 1.7 - .7, 0, 1)
    return rim(a, h * wet**.6 - .004 * (1 - wet) - .0005)


world = in_world("world")
AIR = 90
for i in range(AIR):                                                      # the air: thin shells, more of them lower down
    u = i / (AIR - 1)
    world.add(disc(1 + .19 * (1 - u)**1.7 + .002, mix("#3a5bd0", "#a8ecf2", u**1.6), .012 + .022 * u))
for i in range(10):
    world.add(disc(1.2 + .16 * i, "#4a5fd8", .012))
world.add(flat("#5cb7bf", hills((37, 61, 90), .004, .030, 4)), flat("#3f9f9d", hills((53, 88, 140), .002, .017, 9)))
world.add(disc(1, OCEAN))
for level, tone in ((.55, .05), (.75, .05), (.9, .05)):                   # where the sun stands high
    a = np.linspace(0, TAU, 160, endpoint=False)
    u = np.cross(SUN, (0, 0, 1)); u /= np.linalg.norm(u)
    q = level * SUN + math.sqrt(1 - level**2) * (np.cos(a)[:, None] * u + np.sin(a)[:, None] * np.cross(SUN, u))
    world.add(flat("#8fe0ff", q[:, :2] / np.maximum(1, np.linalg.norm(q[:, :2], axis=1))[:, None], opacity=tone))
world.add(flat(COAST, *coasts), flat(LAND, *lands), flat(WOOD, *woods))

# fields and paths under the opening view, and a lighter edge where the grass meets the sky
turf = []
for t0 in np.nonzero(ground & ~np.roll(ground, 1))[0]:
    run = 0
    while ground[(t0 + run) % 720] and run < 720:
        run += 1
    a = np.linspace(t0, t0 + run - 1, 6 * run) * TAU / 720
    swell = np.minimum(1, 30 * np.minimum(a - a[0], a[-1] - a))
    turf.append(np.vstack([rim(a, .0012), rim(a[::-1], -.0075 * swell[::-1] - .001 * np.sin(170 * a[::-1]))]))
world.add(flat("#7fd6a4", *turf))
furrows = [pill(D(t), h, D(w), z) for t, h, w, z in ((3.4, -.017, 3.2, .0035), (5.2, -.024, 2.2, .003), (-3.0, -.019, 2.4, .0035), (10.5, -.016, 2.6, .003),
                                                     (9.0, -.026, 3.6, .0035), (14.5, -.018, 3.4, .003), (0.4, -.034, 4.2, .0035), (-6.0, -.028, 3.0, .003),
                                                     (6.4, -.043, 3.0, .003), (13.5, -.036, 2.4, .0035), (18.5, -.021, 2.6, .003), (22, -.031, 3.4, .0035))]
world.add(flat("#5cc49a", *furrows))

lamps = rng.uniform(-1, 1, (900, 2))
z = np.sqrt(np.maximum(0, 1 - (lamps**2).sum(1)))
lamps = lamps[((lamps**2).sum(1) < .93) & (lamps @ SUN[:2] + z * SUN[2] < -.12) & np.any([inside(o, lamps) for o in woods], axis=0)][:46]
for level in (.42, .30, .18, .06, -.06, -.18, -.30, -.42):
    world.add(flat("#0c1244", night(level), opacity=.135))
world.add(flat("#ffd98a", *(q + rng.uniform(.0035, .0065) * rim(np.linspace(0, TAU, 9)[:-1]) for q in lamps), opacity=.9))

# ---------------------------------------------------------------- what stands on it
clear = [0.] + [flights[k].end for k in FALLS]                            # the tower, and where the balls come down
trees = {}
for t in np.concatenate([rng.uniform(0, TAU, 230), rng.uniform(-.16, .5, 46)]):
    if not dry(t) or min(abs((t - q + math.pi) % TAU - math.pi) for q in clear) < .022:
        continue
    light = round(float(np.clip((rim(t) @ SUN[:2] + .35) / .6, 0, 1)) * 3) / 3
    tall = rng.uniform(.013, .024)
    if rng.uniform() < .55:                                               # a pine: three skirts
        for i, (w, lo, hi) in enumerate(((.36, .16, .58), (.29, .40, .80), (.20, .63, 1.0))):
            trees.setdefault(("pine", light), []).append(rim(t, tall * np.array([lo, lo, hi]), tall * np.array([-w, w, 0])))
        trees.setdefault(("trunk", light), []).append(rim(t, tall * np.array([0, 0, .2, .2]) - .001, tall * np.array([-.045, .045, .045, -.045])))
    else:
        a = np.linspace(0, TAU, 22)[:-1]
        trees.setdefault(("round", light), []).append(rim(t, tall * (.62 + .30 * np.sin(a)), tall * .27 * np.cos(a)))
        trees.setdefault(("shine", light), []).append(rim(t, tall * (.70 + .17 * np.sin(a)), tall * (.07 + .15 * np.cos(a))))
        trees.setdefault(("trunk", light), []).append(rim(t, tall * np.array([0, 0, .4, .4]) - .001, tall * np.array([-.04, .04, .04, -.04])))
TREE = {"trunk": "#7b5a5e", "pine": "#1f8576", "round": "#38a884", "shine": "#63c99a"}
for (kind, light), shapes in sorted(trees.items(), key=lambda kv: list(TREE).index(kv[0][0])):
    world.add(flat(mix("#152a5e", TREE[kind], .25 + .75 * light), *shapes))

for t, w, h, roof in ((-.040, .0105, .0075, "#ff8a65"), (-.0545, .008, .0095, "#f3b562"), (.047, .009, .007, "#ff8a65"), (.0615, .0115, .0085, "#e86f6f"),
                      (.104, .009, .008, "#f3b562"), (.215, .010, .0075, "#ff8a65"), (.229, .0085, .0095, "#e86f6f"), (.40, .011, .008, "#f3b562")):
    world.add(flat("#fdf3e0", rim(t, np.array([-.002, -.002, h, h]), w / 2 * np.array([-1, 1, 1, -1]))),
              flat("#dfcfc4", rim(t, np.array([-.002, -.002, h, h]), w / 2 * np.array([-1, -.45, -.45, -1]))),
              flat(roof, rim(t, h + np.array([-.0006, -.0006, .0048]), w * np.array([-.66, .66, 0]))),
              flat("#4a6fa5", *(rim(t, h * .52 + .0011 * np.array([-1, -1, 1, 1]), w * q + .0010 * np.array([-1, 1, 1, -1])) for q in (.02, .28))))

HIGH = TOWER - 1
at = lambda *p: np.array([(x, 1 + y) for x, y in p])  # noqa: E731
half = lambda y: .0088 - .0050 * y / HIGH  # noqa: E731, the mast's half width at a height
mast = lambda lo, hi, a=-1, b=1: at((a * half(lo), lo), (b * half(lo), lo), (b * half(hi), hi), (a * half(hi), hi))  # noqa: E731
deck = HIGH - .0068                                                       # the ball lies on this
world.add(flat("#e3d3cb", at((-.019, -.002), (.019, -.002), (.0125, .008), (-.0125, .008))), flat("#fdf3e0", mast(.006, deck - .004)),
          flat(CORAL, *(mast(HIGH * q, HIGH * (q + .11)) for q in (.17, .39, .61))),
          flat("#1c2f66", mast(.006, deck - .004, .25, 1), opacity=.16),
          flat("#4a6fa5", *(at(*((.0014 * math.cos(q), HIGH * m + .0026 * math.sin(q)) for q in np.linspace(0, TAU, 17)[:-1])) for m in (.335, .555))),
          flat("#4a6fa5", at((-.0022, .008), (.0022, .008), (.0022, .0155), (0, .0172), (-.0022, .0155))),
          flat("#fdf3e0", at((-.0036, deck - .009), (.0036, deck - .009), (.0100, deck - .0030), (-.0100, deck - .0030))),
          flat(CORAL, at((-.0112, deck - .0032), (.0112, deck - .0032), (.0112, deck), (-.0112, deck))))

def cloud(t, h, size):
    """A flat base and three puffs."""
    a = np.linspace(0, TAU, 40, endpoint=False)
    puff = lambda x, y, r: rim(t + size * (x + r * np.sin(a)) / (1 + h), h + size * (y + r * np.cos(a)))  # noqa: E731
    return [pill(t, h, .040 * size, .0110 * size), puff(-.0055, .0062, .0112), puff(.0088, .0040, .0086), puff(-.0165, .0022, .0068)]


sky = Group(key="clouds")
sky.angle = -.0035 * clock
sky.add(flat("#e4edfa", *sum((cloud(*q) for q in (
    (-.075, .066, 1.), (.145, .083, .8), (.262, .056, 1.1), (.44, .058, 1.5), (.95, .066, 2.3), (1.42, .058, 1.6), (2.02, .068, 2.4), (2.62, .06, 1.7),
    (3.3, .068, 2.2), (3.95, .06, 1.7), (4.62, .068, 2.4), (5.2, .058, 1.6), (5.72, .066, 2.0))), [])))
over_sea = [(-.50, .60, 3.4), (.98, .66, 4.0), (2.42, .60, 3.6), (4.86, .47, 3.0)]
sky.add(flat("#0d2560", *sum((cloud(t, r - 1.026, z) for t, r, z in over_sea), []), opacity=.20),
        flat("#d6e3f5", *sum((cloud(t, r - 1, z) for t, r, z in over_sea), [])))
world.add(sky)

# ---------------------------------------------------------------- stars: far away, so they turn with the view and hardly grow
far = Group(key="stars")
far.angle, closer = sig(view[:, 3]), sig(zoom**.07 / 1.05)
far.scale = (closer, closer, 1.)
spots = rng.uniform(-8.6, 8.6, (560, 2))


def under_words(x, y):
    """Where the chart and its names stand, and the words of the steps: a star there would read as a comma."""
    return ((x < -3.6) & (y > .4)) | ((x < -2.0) & (y > .5) & (y < 3.3)) | ((x > .9) & (x < 3.7) & (y > 1.6) & (y < 3.2)) | ((x > 4.2) & (x < 6.5) & (abs(y) < 1))


spots = spots[~under_words(*spots.T) & ~under_words(-spots[:, 1], spots[:, 0])]
sizes = .009 + .024 * rng.uniform(size=len(spots))**5
for level, tint in ((.35, "#b9c8ff"), (.6, "#dfe8ff"), (.95, "#fff4dc")):
    pick = rng.permutation(len(spots))[:len(spots) * 2 // 5] if level != .35 else np.arange(len(spots))
    a = np.linspace(0, TAU, 13)[:-1]
    far.add(flat(tint, *(spots[i] + sizes[i] * rim(a) for i in pick), opacity=level))
for i in range(16):
    glint = disc(.026, "#ffffff", at=spots[i * 7])
    glint.opacity = .5 + .5 * X.sin(clock * rng.uniform(1.1, 2.6) + rng.uniform(0, 6))
    far.add(glint)

# ---------------------------------------------------------------- paths, balls and arrows
under, over = in_world("falls"), in_world("orbits")                       # under and over the veil that dims the planet
fallen, front, chart, words = (Group(key=k) for k in ("fallen", "front", "chart", "words"))   # in the frame's own units


def trail(k, turns, parent):
    """The path flown so far, and a glow that thins out behind the ball."""
    f, color, bt = flights[k], THROWS[k][1], beats[k]
    end = f.end if not f.laps else TAU
    path = stroke(lambda u: f.at(u, X), end, color, 5)
    strength = 1 - .45 * ease(bt.end, bt.end + .8) if f.lands else 1 - .7 * studying if k == "e" else 1.
    path.trim_end, path.stroke_opacity = sig(np.minimum(turns, end) / end), sig(strength * (T >= bt.go))
    parent.add(path)
    moving = ease(bt.go, bt.go + .2)
    if f.lands:
        moving = shown(bt.go, bt.end + .5, .2, .5)
    elif k == "e":
        moving = shown(bt.go, bt.end + .4, .2, .8) + ease(arrows_at + .4, arrows_at + 1.2)
    for j in range(1, 9):
        tail = np.maximum(turns - min(.75, .8 * f.end) * j / 8, 0)
        first, last = sig(tail), sig(turns)
        parent.add(stroke(lambda u: f.at(first + (last - first) * u, X), 1, color, 11, sig(.075 * moving)))


def ball(k, xy, size, parent):
    color = THROWS[k][1]
    g = Group(key=f"ball.{k}")
    g.add(disc(2.6, color, .10), disc(1.8, color, .20), disc(1, mix(color, "#ffffff", .30)), disc(.52, "#ffffff", .55, (-.2, .22)))
    g.translation, g.scale = (sig(xy[:, 0]), sig(xy[:, 1]), 0.), (sig(size), sig(size), 1.)
    parent.add(g)


def burst(color, xy, at_time, size, parent, specks=0, heading=0.):
    """Two rings that open and thin out where something happened, and dust thrown up."""
    for delay, reach in ((0, 1.), (.12, .62)):
        u = np.clip((T - at_time - delay) / .75, 0, 1)
        r = P.Circle(radius=1, color=color, stroke_width=4).node
        r.translation, wide = (sig(xy[:, 0]), sig(xy[:, 1]), 0.), sig(size * reach * (1 - (1 - u)**3) + 1e-4)
        r.scale, r.stroke_opacity = (wide, wide, 1.), sig(.85 * (1 - u)**1.5 * (u > 0))
        parent.add(r)
    u = np.clip((T - at_time) / .7, 0, 1)
    for i in range(specks):
        a = heading + math.pi * (.12 + .76 * (i + .5) / specks)
        go = size * (.75 + .5 * (i * 7 % 5) / 5) * (1 - (1 - u)**2)
        d = disc(.045 - .004 * (i % 3), color)
        d.translation = (sig(xy[:, 0] + go * np.cos(a)), sig(xy[:, 1] + go * np.sin(a)), 0.)
        d.opacity = sig((1 - u) * (u > 0))
        parent.add(d)


def arrow(color, tail, heading, length, opacity=1., width=.062, key=None):
    """From `tail` along `heading`; its head keeps its size, and shrinks only when there is no room for it."""
    length = np.broadcast_to(length, T.shape)
    head = np.minimum(length, .30)
    neck, notch, end = sig(length - head), sig(length - .84 * head), sig(length)
    barb, half = sig(.44 * head), sig(width / 2 * np.minimum(1, length / .12))
    g = Group(key=key)
    g.add(P.Polygon((0, half, 0), (notch, half, 0), (neck, barb, 0), (end, 0., 0), (neck, -barb, 0), (notch, -half, 0), (0, -half, 0),
                    color=color, stroke_width=0, fill_opacity=1).node)
    g.translation, g.angle, g.opacity = (sig(tail[:, 0]), sig(tail[:, 1]), 0.), sig(heading), sig(np.broadcast_to(opacity, T.shape))
    return g


SPEED, CHART = 1.95, 1.42                                                 # how long the circular speed's arrow is, at the ball and in the chart
BALL = np.interp(np.log(zoom), np.log([1.7, 2.6, 12, 29]), [.095, .115, .135, .165])
rows = {k: 3.02 - .40 * i for i, k in enumerate(THROWS)}
LEFT = -6.65
studying = shown(steps_from - .8, arrows_at + .2, .8, .8)                 # while the steps are taken, all else is dim
veil = P.Rectangle(width=15, height=9, color=SPACE, stroke_width=0, fill_opacity=1).node
veil.opacity = sig(.62 * ease(steps_from - .8, steps_from) - .30 * ease(arrows_at - .4, arrows_at + .6) - .32 * ease(away_at - .4, away_at + .8))

for k, (share, color, pace) in THROWS.items():
    f, bt = flights[k], beats[k]
    if k == "e":                                                          # once round, a halt, and on when the arrows come
        pace = np.clip((bt.end - T) / (.16 * LAP), 0, 1)
        pace = np.where((T >= bt.go) & (T < bt.end), pace, 0)
        speed = .62 * ease(arrows_at + .2, arrows_at + 1.2) + 1.28 * ease(away_at, away_at + 2.5)
        turn = TAU * np.cumsum(pace) / pace.sum() + np.cumsum(speed) / (2 * FPS) * TAU / f.time
        first_lap = np.where(T < bt.end, turn, TAU)
    else:
        turn = f.turn((T - bt.go) * pace)
    x, y = f.at(turn)
    if k == "e":                                                          # straight on, then straight down, eight times
        for i in range(STEPS):
            a0, t0 = i * TAU / STEPS, step_at[i]
            on = np.clip((T - t0) / straight_for[i], 0, 1)
            drop = np.clip((T - t0 - straight_for[i]) / fall_for[i], 0, 1)**2
            lx, ly = TOWER * math.tan(TAU / STEPS) * on, TOWER
            lx, ly = lx + (TOWER * math.sin(TAU / STEPS) - lx) * drop, ly + (TOWER * math.cos(TAU / STEPS) - ly) * drop
            here = (T >= t0) & (T < step_at[i + 1])
            x, y = np.where(here, math.cos(a0) * lx + math.sin(a0) * ly, x), np.where(here, math.cos(a0) * ly - math.sin(a0) * lx, y)
    xy = screen(x, y)
    aim = ease(bt.charge + .1, bt.go - .12)                               # drawn back a little, then let go
    pull = BALL * (.4 + .7 * share) * aim * (1 - ease(bt.go - .07, bt.go + .02))
    xy -= pull[:, None] * np.column_stack([np.cos(view[:, 3]), np.sin(view[:, 3])])
    size = BALL * np.maximum(pop(bt.charge - .3) if k != "a" else np.ones(len(T)), 1e-4)
    if f.lands:
        size = size * (1 - .42 * ease(bt.end, bt.end + .3))
    trail(k, turn, under if f.lands else over)
    mine = fallen if f.lands else front

    comb = {"c": 6, "d": 6, "e": 6}.get(k)                              # how high it still is, left standing as it goes
    if comb:
        for a in np.arange(comb, math.degrees(f.end) - .4, comb):
            q = math.radians(a)
            when = float(np.interp(q, turn if k != "e" else first_lap, T))
            foot, head = rim(q), np.array(f.at(q))
            gone = {"c": beats["d"].go + .6, "d": beats["e"].charge, "e": bt.end + .5 + .5 * a / 360}[k]
            under.add(segment(foot, foot + (head - foot) * .96, ICE, 2.2, sig(.62 * shown(when, gone, .12, .5))))

    if f.lands:
        burst(color, xy, bt.end, .55, mine, specks=7, heading=-f.end)
    elif k in "ef":                                                       # back where it started
        burst(color, screen(0, TOWER), bt.end - (.22 if k == "e" else .05), .8, mine)
    grown = 2 * ease(bt.charge, bt.go - .1) - ease(bt.charge, bt.go - .1)**2
    leave = 1 - ease(bt.go, bt.go + .28)
    mine.add(arrow(ICE, xy, view[:, 3], SPEED * share * grown + 1e-3, leave * (T >= bt.charge - .01)))
    chart.add(arrow(color, np.tile((LEFT, rows[k]), (len(T), 1)), np.zeros(len(T)), CHART * share * grown + 1e-3, ease(bt.charge, bt.charge + .1), .05))
    if k == "e":
        place, round_to = xy, turn
        riders = Group(key="riders")                                      # its two arrows and the radius go under the ball
        front.add(riders)
    ball(k, xy, size, mine)

# ---------------------------------------------------------------- the circle, taken apart: a straight line and a fall, again and again
halving = [ease(t, t + HALVE) for t in halve_at]


def tooth(start, bend, when, on=1., drop=1.):
    """From the point of the circle at `start`: along the tangent until `bend` further round, and down to the circle."""
    g = Group()
    g.angle, g.opacity = -start, sig(when * (1 - ease(arrows_at - .1, arrows_at + .7)))
    corner = np.stack([TOWER * np.tan(bend), np.full(len(T), TOWER)], 1)
    foot = TOWER * np.stack([np.sin(bend), np.cos(bend)], 1)
    tip, low = np.stack([corner[:, 0] * on, corner[:, 1]], 1), corner + (foot - corner) * np.broadcast_to(drop, T.shape)[:, None]
    g.add(segment((0, TOWER), tip.T, ICE, 5), segment(corner.T, low.T, PINK, sig(6 * np.minimum(1, np.linalg.norm(low - corner, axis=1) / .02))))
    over.add(g)


bend = TAU / STEPS * np.prod([1 - q / 2 for q in halving], axis=0)
for i in range(STEPS):
    on = np.clip((T - step_at[i]) / straight_for[i], 0, 1)
    drop = np.clip((T - step_at[i] - straight_for[i]) / fall_for[i], 0, 1)**2
    tooth(i * TAU / STEPS, bend, (T >= step_at[i]) * 1., on, drop)
for j, q in enumerate(halving):                                           # between every two steps another one opens
    n = STEPS * 2**j
    later = np.prod([1 - p / 2 for p in halving[j + 1:]], axis=0) if j < 2 else 1.
    for i in range(n):
        tooth((i + .5) * TAU / n, TAU / n / 2 * q * later, (T >= halve_at[j]) * 1.)

# ---------------------------------------------------------------- the two arrows of circular motion
with_arrows = shown(arrows_at + .1, away_at + .3, .5, .6)
grow = ease(arrows_at + .1, arrows_at + .9)
ahead, inward = view[:, 3] - round_to, view[:, 3] - round_to - math.pi / 2
V, A = 1.30, .92
middle = screen(0, 0)
way = np.stack([np.cos(inward), np.sin(inward)], 1)
side = np.stack([np.cos(ahead), np.sin(ahead)], 1)
end = middle + (place - middle) * ease(arrows_at + .5, arrows_at + 1.4)[:, None]
radius = segment(middle.T, end.T, INK, 3, sig(.75 * with_arrows))
hub = disc(.06, INK)
hub.translation, hub.opacity = tuple(map(sig, middle.T)) + (0.,), sig(with_arrows)
riders.add(radius, hub, arrow(ICE, place, ahead, V * grow + 1e-3, with_arrows, .07), arrow(PINK, place, inward, A * grow + 1e-3, with_arrows, .07))


def letter(tex, at_points, color, opacity, size=50):
    m = P.MathTex(tex, font_size=size, color=color).node
    m.translation, m.opacity = tuple(map(sig, at_points.T)) + (0.,), sig(opacity)
    words.add(m)


letter("v", place + side * (V * grow + .33)[:, None], ICE, with_arrows * grow)
letter("a", place + way * (A * .68) + side * .42, PINK, with_arrows * grow)
letter("r", middle + (place - middle) * .32 + side * .34, INK, with_arrows * ease(arrows_at + 1., arrows_at + 1.5))

law = P.MathTex(r"a = \frac{v^2}{r}", font_size=84, color=INK)
law.select_tex("a").set_color(PINK)
law.select_tex("v^2").set_color(ICE)
law.move_to((5.35, 0, 0))
law.node.opacity = sig(shown(arrows_at + 1.6, away_at + .5, .6, .6))
words.add(law.node)


def say(text, x, y, color, opacity, size=27, left=True):
    t = P.Text(text, font_size=size, color=color)
    high, low = .76 if set(text) & set("bdfhkl") else .54, .24 if set(text) & set("gjpqy") else 0        # so that rows share their baselines
    t.move_to((x, y + size / 72 * ((high - low) / 2 - .27), 0), **({"aligned_edge": P.LEFT} if left else {}))
    t.node.opacity = sig(opacity)
    words.add(t.node)


corner = (TOWER * math.tan(TAU / STEPS), TOWER)
kk = 8 / 3.72
at_top = lambda x, y: ((x + .42) * kk, y * kk)  # noqa: E731, a point of the planet's world in the view of the steps
x, y = at_top(corner[0] / 2, TOWER)
say("straight on", x + .03, y + .34, ICE, shown(step_at[0] + .25, halve_at[0] + .3), 28, left=False)
x, y = at_top(corner[0] * .86, TOWER * .86)
say("fall", x + .28, y - .12, PINK, shown(step_at[0] + straight_for[0], halve_at[0] + .3), 28)

quiet = 1 - .72 * studying
chart.opacity = sig(quiet)
longer = sum(ease(beats[k].charge - .2, beats[k].charge + .2) for k in "bcdefg")
base = segment((LEFT - .06, rows["a"] + .2), (LEFT - .06, rows["a"] - .2 - .4 * longer), ICE, 2.5, sig(.7 * ease(beats["a"].charge - .2, beats["a"].charge + .2)))
chart.add(base)
NAMES = -3.62
bar = segment((NAMES - .16, rows["a"] + .12), (NAMES - .16, rows["d"] - .12), THROWS["c"][1], 3, sig(quiet * ease(beats["d"].end + .1, beats["d"].end + .5)))
words.add(bar)
say("falls back", NAMES, (rows["a"] + rows["d"]) / 2, THROWS["c"][1], quiet * ease(beats["d"].end + .2, beats["d"].end + .6))
say("speed on Earth, km/s", LEFT - .06, rows["a"] + .5, ICE, .75 * quiet * ease(beats["a"].charge - .2, beats["a"].charge + .3), 24)
for k, (share, color, _) in THROWS.items():                               # each speed at the end of its arrow, as the ball leaves
    say(f"{EARTH * share:.1f}", LEFT + CHART * share + .12, rows[k], color, quiet * ease(beats[k].go - .25, beats[k].go + .1), 22)
say("circle", NAMES, rows["e"], GOLD, quiet * ease(beats["e"].end - .2, beats["e"].end + .2))
say("ellipse", NAMES, rows["f"], MINT, ease(beats["f"].go + 3.9, beats["f"].go + 4.4))
say("escape", NAMES, rows["g"], LILAC, ease(beats["g"].go + 1.3, beats["g"].go + 1.8))

scene = P.Scene(fps=FPS, background=SPACE)
scene.add(*map(P.Mobject, (far, world, under, fallen, veil, over, front, chart, words)))
scene.timeline = P.Wait(LENGTH)

if __name__ == "__main__":
    P.run(scene)
