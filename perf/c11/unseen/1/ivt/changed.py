"""The intermediate value theorem, as a horizon that no unbroken path can avoid.

The frame is divided by a level: sea under it, sky over it. A path starts in the sea and ends in the sky.
  1  one path crosses, then tries hard not to;
  2  thirty paths at once: each keeps at least one light on the line;
  3  the line itself moves, from the height of one end to the height of the other: every height is reached;
  4  the path breaks, the line passes through the break and meets nothing; the path heals, and the light returns.

Everything that moves is a function of the clock, worked out here with NumPy (the paths, the line, and the points
where they meet, each followed from its birth to its end) and read by the picture through sampled tables.
"""

import itertools

import numpy as np

import palladion as P
from palladion import expr as X

# ---------------------------------------------------------------- the look
FONT = "Palladion Text"
CREAM, AQUA, AMBER = "#fff4e0", "#63dbe2", "#ffbd5c"
SKY = ("#4a2f52", "#3e2949", "#332340", "#291d37", "#20182f")       # from the horizon up
SEA = ("#16455c", "#123a50", "#0f3044", "#0c2739", "#0a1f2f")       # from the horizon down
STRATA = (0., .1, .25, .46, .72)                                     # where each band starts, as a share of the way out

# ---------------------------------------------------------------- the stage
XA, XB, YA, YB = -4.75, 5.55, -1.8, 1.8                              # the two ends of every path
FLOOR, BAR, BAR_W = -3.05, -5.8, .17                                  # the x axis, and the column of heights
CAPTION = (-6.45, 3.4)
GAP = .62                                                            # half the height the break leaves out
RIM = .125                                                           # the open end of the break: the radius of its ring

# ---------------------------------------------------------------- the clock, in seconds
T_LINE, T_A, T_B, T_DRAW, T_DRAWN = .15, 1.0, 2.1, 3.3, 5.5
T_TRY = 6.1                                                          # the path starts to look for another way
T_SLIP, T_SLID = 6.5, 8.3
T_BURST, T_WIDE, T_GATHER, T_ONE = 14.3, 16.4, 18.6, 20.5
T_AXES, T_DOWN, T_LOW, T_SWEEP, T_HIGH, T_HOME, T_MID = 20.9, 22.0, 23.3, 23.7, 29.3, 29.8, 31.0
T_BREAK, T_BROKEN = 32.0, 32.9
T_HEAL, T_WHOLE = 41.1, 42.2
T_SAY, END = 42.9, 50.5
RATE = 120                                                           # samples a second in the tables

clock = np.arange(int(END * RATE) + 1) / RATE
NOW = X.time()


def ease(t, a, b):
    u = np.clip((np.asarray(t, float) - a) / (b - a), 0, 1)
    return u * u * u * (u * (6 * u - 15) + 10)


def glide(t, a, b, soft=.22):
    """An even pace, but for a soft start and a soft stop."""
    u = np.clip((np.asarray(t, float) - a) / (b - a), 0, 1)
    v = 1 / (1 - soft)
    return np.where(u < soft, v * u * u / (2 * soft), np.where(u > 1 - soft, 1 - v * (1 - u)**2 / (2 * soft), v * (u - soft / 2)))


def keyed(stops):
    """The value that rests on each stop until the next one's move: (value,), then (start, end, value) and its pace."""
    out = np.full((clock.size, np.size(stops[0][0])), stops[0][0], float)
    for a, b, value, *pace in stops[1:]:
        out += (np.asarray(value, float) - out) * (pace or [ease])[0](clock, a, b)[:, None]
    return out


def live(values, a=0., b=END):
    """The value now, of an array sampled over the seconds from a to b."""
    return X.sampled(X.SampledTable(a, b, values), NOW)


# ---------------------------------------------------------------- the paths
TERMS = 14
s = np.linspace(0, 1, 1201)
waves = np.sin(np.pi * np.outer(s, np.arange(1, TERMS + 1)))
unwave = np.linalg.pinv(waves)


def through(*points):
    """The path from A to B through these points (share of the way, height), as weights of its waves."""
    xs, ys = zip((0, YA), *points, (1, YB))
    n, h, d = len(xs), np.diff(xs), np.diff(ys) / np.diff(xs)
    M, r = np.eye(n), np.zeros(n)                                    # a natural cubic spline's second derivatives
    for i in range(1, n - 1):
        M[i, i-1:i+2] = h[i-1], 2 * (h[i-1] + h[i]), h[i]
        r[i] = 6 * (d[i] - d[i-1])
    m = np.linalg.solve(M, r)
    i = np.clip(np.searchsorted(xs, s) - 1, 0, n - 2)
    xs, ys = np.array(xs), np.array(ys)
    p, q = (xs[i+1] - s) / h[i], (s - xs[i]) / h[i]
    y = p * ys[i] + q * ys[i+1] + ((p**3 - p) * m[i] + (q**3 - q) * m[i+1]) * h[i]**2 / 6
    return unwave @ (y - (YA + (YB - YA) * s))


def slip(q):
    """From the plain path (0) to one that keeps under the line for as long as it can (1), with one meeting throughout."""
    c = .46 + .45 * q
    under = ((.18, -1.7, -.72), (.45, -1.36, -.42), (.75, -.68, -.46))
    return through(*((share * c, y0 + (y1 - y0) * q) for share, y0, y1 in under), (c, 0.), ((1 + c) / 2, 1.38 - .5 * q))


DIRECT, SNEAK = slip(0.), slip(1.)
LEAP = through((.16, 1.35), (.42, -1.75), (.69, .1), (.86, 1.25))
WAVY = through((.1, .95), (.25, -1.2), (.42, 1.3), (.62, -1.45), (.82, 1.25))
CALM = through((.25, -1.0), (.5, .05), (.75, 1.1))
LESSON = through((.15, -.78), (.32, -1.4), (.5, 0.), (.68, 1.4), (.85, .78))

course = keyed([(DIRECT,), (T_SLIP, T_SLID, SNEAK), (8.7, 10.2, LEAP), (10.5, 11.9, WAVY), (12.6, 13.9, CALM),
                (T_GATHER, T_ONE, LESSON)])


def heights(weights):
    return YA + (YB - YA) * s + waves @ weights


def crossings(y, level, x=s):
    """Where a sampled path meets the level, as shares of the way."""
    y = y - level
    i = np.flatnonzero((y[:-1] < 0) != (y[1:] < 0))
    return x[i] + (x[i+1] - x[i]) * y[i] / (y[i] - y[i+1])


for k in np.flatnonzero((clock > T_SLIP) & (clock < T_SLID)):         # there its meeting glides along the line
    course[k] = slip(float(ease(clock[k], T_SLIP, T_SLID)))


class Branch:
    """One meeting point, from its birth to its end: the samples it lives for and its place at each."""

    def __init__(self, k, x):
        self.first, self.x = k, [x]

    def place(self, a, n):
        """Its place at n samples from sample a on, held before its birth and after its end."""
        return np.interp(np.arange(a, a + n), self.first + np.arange(len(self.x)), self.x)

    def presence(self, a, n, fade, born=True, dies=True):
        t = np.arange(a, a + n)
        up = ease(t, self.first - 1, self.first + fade * RATE) if born else 1.
        down = 1 - ease(t, self.first + len(self.x) - fade * RATE, self.first + len(self.x)) if dies else 1.
        return up * down * (t >= self.first - 1) * (t <= self.first + len(self.x))


def follow(found, first):
    """The branches of a run of samples' crossings, matched from one sample to the next."""
    alive, all_ = [], []
    for k, xs in enumerate(found, first):
        few = min(len(alive), len(xs))
        cost = lambda pair: sum(abs(alive[i].x[-1] - xs[j]) for i, j in zip(*pair))
        old, new = min(itertools.product(itertools.combinations(range(len(alive)), few),
                                         itertools.combinations(range(len(xs)), few)), key=cost)
        kept = dict(zip(new, (alive[i] for i in old)))
        alive = []
        for j, x in enumerate(xs):
            if j in kept:
                kept[j].x.append(x)
            else:
                kept[j] = Branch(k, x)
                all_.append(kept[j])
            alive.append(kept[j])
    return all_


# ---------------------------------------------------------------- the line, and the break
level = keyed([(0.,), (T_DOWN, T_LOW, YA), (T_SWEEP, T_HIGH, YB, glide), (T_HOME, T_MID, 0.),
               (33.8, 35.0, -1.18), (35.3, 36.9, 0., glide), (37.7, 39.0, 1.2, glide), (39.4, 40.5, 0.)])[:, 0]
torn = keyed([(0.,), (T_BREAK, T_BROKEN, GAP), (T_HEAL, T_WHOLE, 0.)])[:, 0]

whole = heights(LESSON)
BREAK = float(crossings(whole, 0.)[0])                               # the path breaks where it meets height 0
cut = int(np.searchsorted(s, BREAK))


def pull(u):
    """How much of the tear reaches a place: nothing at the two ends of the path, all of it at the break."""
    left, right = u / BREAK, (1 - u) / (1 - BREAK)
    return np.where(u < BREAK, -np.clip(left, 0, 1)**3, np.clip(right, 0, 1)**3)


# the meetings of the one path with the line, over the whole shot: of the whole path, and of its two torn halves
paths, left, right = [], [], []
for k in range(clock.size):
    c = min(max(level[k], YA + 1e-6), YB - 1e-6)
    paths.append(list(crossings(heights(course[k]), c)))
    halves = whole + torn[k] * pull(s)
    left.append(list(crossings(np.append(halves[:cut], -torn[k]), c, x=np.append(s[:cut], BREAK))))
    right.append(list(crossings(np.append(torn[k], halves[cut:]), c, x=np.append(BREAK, s[cut:]))))
over = [[BREAK] * bool(t > c - 1e-9) + r for r, t, c in zip(right, torn, level)]   # the right half may begin over the line
drawn = ease(clock, T_DRAW, T_DRAWN)                                 # how far the first path is drawn
found = [l + r if t > .06 else p if d > p[0] else [] for p, l, r, t, d in zip(paths, left, right, torn, drawn)]
branches = follow(found, 0)
met = np.array([bool(f) for f in found])

# ---------------------------------------------------------------- the picture
scene = P.Scene(fps=60, background=SEA[-1])


def at(u, y):
    return (XA + (XB - XA) * u, y, 0.)


def ribbon(y0, y1, color, x0=-7.3, x1=7.3, **kw):
    return P.Polygon((x0, y0, 0), (x1, y0, 0), (x1, y1, 0), (x0, y1, 0), color=color, fill_opacity=1, stroke_width=0, **kw)


C = live(level)
for i, (share, sky, sea) in enumerate(zip(STRATA, SKY, SEA)):
    scene.add(ribbon(C + share * (4.2 - C), 4.2, sky, key=f"sky{i}"),
              ribbon(C - share * (C + 4.2), -4.2, sea, key=f"sea{i}"))

# the x axis, the column of heights and the lines between: they come on with the third part
shown = live(ease(clock, T_AXES, T_AXES + .7))
grown = live(ease(clock, T_AXES, T_AXES + 1.1))
axis = P.Line(at(0, FLOOR), at(grown, FLOOR), color=CREAM, stroke_width=2.5, stroke_opacity=.75, key="axis")
posts = [P.Line(at(u, FLOOR), (at(u, 0)[0], FLOOR + (y - FLOOR) * grown, 0), color=color, stroke_width=1.6,
                stroke_opacity=.4 * shown, key=f"post{u}") for u, y, color in ((0, YA, AQUA), (1, YB, AMBER))]
rails = [P.Line(at(u, y), (at(u, 0)[0] + (BAR + BAR_W / 2 - at(u, 0)[0]) * grown, y, 0), color=color, stroke_width=1.6,
                stroke_opacity=.4 * shown, key=f"rail{u}") for u, y, color in ((0, YA, AQUA), (1, YB, AMBER))]
for mark in (axis, *posts, *rails):
    scene.add(mark)

track = P.Polygon(*((BAR + i * BAR_W / 2, y, 0) for i, y in ((-1, YA), (1, YA), (1, YB), (-1, YB))), color=CREAM,
                  stroke_width=1.5, stroke_opacity=.4 * shown, fill_color="#140f1f", fill_opacity=.55 * shown, key="track")
scene.add(track)
reached = np.where(clock < T_LOW, YA, np.where(clock < T_HIGH, level, YB))     # the heights the line has been at
for name, lo, hi in (("low", np.full_like(level, YA), -torn), ("high", torn.copy(), np.full_like(level, YB))):
    top = np.minimum(hi, reached)
    middle = np.clip(level, lo, np.maximum(top, lo))
    for part, a, b, color in (("under", lo, middle, AQUA), ("over", middle, np.maximum(top, middle), AMBER)):
        a, b = live(a), live(b)
        scene.add(ribbon(a, b, color, BAR - BAR_W / 2, BAR + BAR_W / 2, key=f"bar.{name}.{part}"))

# the horizon: drawn from the middle outward, dimmer while nothing on it is reached
span = live(7.3 * ease(clock, T_LINE, T_LINE + 1.2))
kernel = np.hanning(int(.36 * RATE)) / np.hanning(int(.36 * RATE)).sum()
lit = np.convolve(np.pad((met | (clock < clock[branches[0].first])).astype(float), 200, mode="edge"), kernel, mode="same")[200:-200]
glow = live(lit)
scene.add(P.Line((-span, C, 0), (span, C, 0), color=CREAM, stroke_width=3, stroke_opacity=.3 + .65 * glow, key="horizon"))


def bounds(found, lo=0., hi=1., front=None, back=None):
    """Where the pieces of a path begin and end, a row per sample: under the line, over it, under it, and so on.
    None of it shows past `front` or before `back`."""
    most = max(map(len, found))
    rows = np.array([[lo, *xs, *[hi] * (most + 1 - len(xs))] for xs in found])
    rows = rows if front is None else np.minimum(rows, front[:, None])
    return rows if back is None else np.maximum(rows, back[:, None])


def stroke(weights, ends, span, width, opacity, key, visible=1., tear=None, side=None):
    """A path in its two colours, piece by piece between its meetings with the line."""
    def point(u):
        y = YA + (YB - YA) * u + sum(w * X.sin(k * np.pi * u) for k, w in enumerate(weights, 1))
        if tear is not None:
            y = y + tear * (-(u / BREAK)**3 if side == "left" else ((1 - u) / (1 - BREAK))**3)
        return at(u, y)

    ends, out = X.SampledTable(*span, ends), []
    for i in range(ends.dims - 1):
        a, b = X.sampled(ends, NOW, i), X.sampled(ends, NOW, i + 1)
        curve = P.ParametricFunction(point, t_range=(a, b, .005), color=AMBER if i % 2 else AQUA,
                                     stroke_width=width, stroke_opacity=opacity, key=f"{key}.{i}")
        curve.node.visible = X.where(b > a, visible, 0.)
        out.append(curve)
    return out


# ---------------------------------------------------------------- thirty paths
STRANDS = 30
rng = np.random.default_rng(11)
burst = slice(int(T_BURST * RATE), int(T_ONE * RATE) + 1, 2)
t_burst = clock[burst]
spread = (ease(t_burst, T_BURST, T_WIDE) * (1 - ease(t_burst, T_GATHER, T_ONE)))[:, None]
in_burst = X.where((NOW >= t_burst[0]) & (NOW < t_burst[-1]), 1., 0.)
strands, sparks, n = [], [], 0
while n < STRANDS:
    order = np.arange(1, TERMS + 1)
    offset = rng.normal(size=TERMS) * 1.5 / order**1.05 * (order <= 7)
    if not (-2.75 < heights(CALM + offset).min() and heights(CALM + offset).max() < 2.45):
        continue
    sway = rng.uniform(0, 2 * np.pi, TERMS), .16 / order * (order <= 6)
    alive = offset + sway[1] * np.sin(1.7 * t_burst[:, None] + sway[0])
    weights = course[burst] + spread * alive
    table = X.SampledTable(t_burst[0], t_burst[-1], weights)
    met_at = [list(crossings(heights(w), 0.)) for w in weights]
    strands += stroke([X.sampled(table, NOW, k) for k in range(TERMS)], bounds(met_at), (t_burst[0], t_burst[-1]), 2.4,
                      live(.62 * np.minimum(1, 4 * spread[:, 0]), t_burst[0], t_burst[-1]), f"strand{n}", in_burst)
    for j, b in enumerate(follow(met_at, 0)):
        many = len(weights)
        size = b.presence(0, many, .07, b.first > 0, b.first + len(b.x) < many)
        spark = P.Dot(at(live(b.place(0, many), t_burst[0], t_burst[-1]), 0.),
                      radius=.062 * live(size, t_burst[0], t_burst[-1]), color=CREAM, key=f"spark{n}.{j}")
        spark.node.visible = in_burst
        sparks.append(spark)
    n += 1
scene.add(*strands, *sparks)

# ---------------------------------------------------------------- the one path
table = X.SampledTable(0, END, course)
now = [X.sampled(table, NOW, k) for k in range(TERMS)]
is_torn = (NOW >= T_BREAK) & (NOW < T_WHOLE)
front, tear = live(drawn), live(torn)
opened = ease(clock, T_BREAK, T_BREAK + .35) * (1 - ease(clock, T_WHOLE - .3, T_WHOLE))
near = np.linspace(BREAK, BREAK + .03, 200)                          # where the right half leaves the ring of its open end
rise = np.interp(near, s, whole)
rim = np.array([near[np.searchsorted(np.hypot((XB - XA) * (near - BREAK), rise + g * (pull(near) - 1)), RIM * o)]
                if o > 0 else BREAK for g, o in zip(torn, opened)])
scene.add(*stroke(now, bounds(paths, front=drawn), (0, END), 7.5, 1., "path",
                  X.where(is_torn, 0., X.where(NOW > T_DRAW, 1., 0.))))
for side, ends in (("left", bounds(left, 0., BREAK)), ("right", bounds(over, BREAK, 1., back=rim))):
    scene.add(*stroke([float(w) for w in LESSON], ends, (0, END), 7.5, 1., f"path.{side}",
                      X.where(is_torn, 1., 0.), tear, side))

# the heights that go missing, from the column to the break
low_end, high_end = (X.where(C < y, AMBER, AQUA) for y in (-tear, tear))
for name, sign in (("low", -1), ("high", 1)):
    scene.add(P.DashedLine((BAR + .16, sign * tear, 0), (at(BREAK, 0)[0] - .2, sign * tear, 0), color=low_end if sign < 0 else high_end,
                           stroke_width=2, stroke_opacity=.55 * live(torn / GAP), key=f"missing.{name}"))

# lines from each meeting to its place on the axis, and the lights themselves
rail_on = ease(clock, T_AXES + .3, T_AXES + 1.2)
feet, lights = [], []
for j, b in enumerate(branches):
    a, m = max(b.first - 2, 0), min(len(b.x) + 4, clock.size - max(b.first - 2, 0))
    t0, t1 = clock[a], clock[a + m - 1]
    lasts = b.first + len(b.x) >= clock.size
    x = live(b.place(a, m), t0, t1)
    p, slow = (live(b.presence(a, m, fade, dies=not lasts), t0, t1) for fade in (.05, .14))
    y = live(level[a:a + m], t0, t1)
    here = X.where((NOW >= t0) & (NOW <= t1), 1., 0.)
    mine = []
    if t1 > T_AXES:
        on = live(rail_on[a:a + m], t0, t1) * slow
        mine += [P.Line(at(x, y), at(x, y + (FLOOR - y) * on), color=CREAM, stroke_width=2.2, stroke_opacity=.55 * on, key=f"drop{j}"),
                 P.Dot(at(x, FLOOR), radius=.065 * on, color=CREAM, key=f"foot{j}")]
        feet += mine
    big = [P.Dot(at(x, y), radius=.3 * p, color=CREAM, fill_opacity=.16, key=f"halo{j}"),
           P.Dot(at(x, y), radius=.13 * p, color=CREAM, key=f"light{j}")]
    lights += big
    # rings on the line where a meeting is born: three for the first of all and for the one that comes back, and
    # one more, now and then, while the last picture stands
    special = b is branches[0] or b is branches[-1]
    start = clock[b.first]
    rings = [start, start + .22, start + .44] if special else [start]
    if lasts:
        rings += [T_SAY + 2.2, T_SAY + 4.4]
    for r, begin in enumerate(rings):
        q = X.minimum(X.maximum((NOW - begin) / 1.1, 0.), 1.)
        ring = P.Circle(radius=.12 + (1.15 if special else .6) * (1 - (1 - q)**2), color=CREAM, stroke_width=2.5,
                        stroke_opacity=.7 * (1 - q)**2 * p, key=f"ring{j}.{r}").move_to(at(x, y))
        ring.node.visible = X.where((q > 0.) & (q < 1.), 1., 0.)
        lights.append(ring)
    for mark in (*mine, *big):
        mark.node.visible = here
scene.add(*feet)

# the two torn ends: one is kept, one is left open
edge = live(opened)
scene.add(P.Dot(at(BREAK, -tear), radius=.125 * edge, color=low_end, key="kept"),
          P.Circle(radius=RIM * edge, color=high_end, stroke_width=5 * edge, key="open").move_to(at(BREAK, tear)))

# the pen of the first path, and the two ends
pen = [X.sampled(X.SampledTable(0, END, np.array([np.interp(d, s, heights(DIRECT)) for d in drawn])), NOW)][0]
writing = live(ease(clock, T_DRAW, T_DRAW + .2) * (1 - ease(clock, T_DRAWN - .2, T_DRAWN)))
scene.add(P.Dot(at(front, pen), radius=.1 * writing, color=CREAM, key="pen"))
for name, u, y, color, t in (("A", 0, YA, AQUA, T_A), ("B", 1, YB, AMBER, T_B)):
    pop = ease(clock, t, t + .45) * (1 + .5 * np.sin(np.pi * ease(clock, t + .1, t + .8)))
    ring = ease(clock, t + .1, t + 1.1)
    scene.add(P.Circle(radius=.15 + live(.6 * ring), color=color, stroke_width=3, stroke_opacity=live(.8 * (1 - ring) * (ring > 0)),
                       key=f"pulse{name}").move_to(at(u, y)),
              P.Dot(at(u, y), radius=.17 * live(pop), color=color, key=f"end{name}"))
scene.add(*lights)


# ---------------------------------------------------------------- the words
def say(text, *colors, y=CAPTION[1], size=36):
    """A caption from the left margin, some of its words in colour."""
    line = P.Text(text, font_size=size, color=CREAM, font=FONT)
    squeezed = text.replace(" ", "")
    for word, color in colors:
        i = squeezed.index(word.replace(" ", ""))
        line.chars[i:i + len(word.replace(" ", ""))].set_color(color)
    return line.move_to((CAPTION[0], y, 0), aligned_edge=P.LEFT)


def label(tex, x, y, color=CREAM, size=40, **kw):
    return P.MathTex(tex, font_size=size, color=color).move_to((x, y, 0), **kw)


script = []


def during(mob, a, b=None):
    script.append(P.FadeIn(mob, shift=.12 * P.UP, run_time=.6).at(a))
    if b is not None:
        script.append(P.FadeOut(mob, run_time=.4).at(b))


TWO = CAPTION[1] - .55
during(say("Start below the line.", ("below", AQUA)), T_A - .1, T_TRY - .3)
during(say("End above it.", ("above", AMBER), y=TWO), T_B - .1, T_TRY - .3)
during(say("Can a path get across without touching it?"), T_TRY + .2, T_BURST - .5)
during(say("Every unbroken path meets the line."), T_BURST + .4, T_AXES - .3)
during(say("Put the line at any height between the ends:"), T_AXES + .2, T_BREAK - .5)
during(say("the path still meets it.", y=TWO), T_SWEEP + 1.6, T_BREAK - .5)
during(say("Break the path,"), T_BREAK, T_HEAL - .1)
during(say("and some heights are never reached.", y=TWO), T_BROKEN + .3, T_HEAL - .1)

for mob in (label("f(a)", BAR, YA - .34, AQUA), label("f(b)", BAR, YB + .34, AMBER),
            label("a", at(0, 0)[0], FLOOR - .53, AQUA, aligned_edge=P.DOWN),
            label("b", at(1, 0)[0], FLOOR - .53, AMBER, aligned_edge=P.DOWN)):
    during(mob, T_AXES + .5)
c_name = P.MathTex("c", font_size=44, color=CREAM).move_to((6.55, C + .3, 0))
during(c_name, T_AXES + .5)

# how many times the one path meets the line, counted as it happens
count = live([len(f) for f in found])


def tally():
    number = P.DecimalNumber(count, num_decimal_places=0, value_range=(0, 5), font_size=48, color=CREAM)
    line = P.Readout("crossings: ", number, font_size=36, color=CREAM, font=FONT)
    return line.move_to((-CAPTION[0], CAPTION[1] - .01, 0), aligned_edge=P.RIGHT)


during(tally(), T_DRAW - .2, T_BURST)
during(tally(), T_AXES + .2, T_SAY - .1)

title = say("The intermediate value theorem")
law = P.MathTex(r"f\text{ continuous},\;", "f(a)", "<", "c", "<", "f(b)", r"\;\Longrightarrow\;", "f(x)", "=", "c",
                r"\text{ for some }x\text{ between }", "a", r"\text{ and }", "b", font_size=38, color=CREAM)
for i, color in ((1, AQUA), (5, AMBER), (-3, AQUA), (-1, AMBER)):
    law[i].set_color(color)
law.move_to((CAPTION[0], TWO - .08, 0), aligned_edge=P.LEFT)
during(title, T_SAY)
during(law, T_SAY + .8)
during(label("x", at(BREAK, 0)[0], FLOOR - .53, aligned_edge=P.DOWN), T_SAY + 1.4)

scene.play(P.Wait(END), *script)

if __name__ == "__main__":
    P.run(scene)
