"""A gradient path down a landscape.

Night. A spark comes down on a summit and can see only the ground around it. It feels which way the ground falls
fastest, square to the level line it stands on, and goes that way, always, until there is no downhill left. Then the sun
comes up on the whole path. Three more sparks leave the same summit a hand's breadth apart and end in three other
valleys; then sparks fall everywhere, and their paths draw the rivers of the land.

The land is made here: rain erodes it (stream-power erosion with creep), so its valleys branch and no hollow but the
chosen ones holds water. Every path is integrated down the gradient of the very surface that is drawn.
"""

import math
from pathlib import Path

import numpy as np
from scipy.interpolate import PchipInterpolator
from scipy.ndimage import gaussian_filter, gaussian_filter1d

import palladion as P
from palladion import expr as X
from palladion.core import Light

# ------------------------------------------------------------------------------------------------ the score, in seconds
BEATS = dict(fall=6.2, feel=8.2, descend=11.6, dawn=8.0, fork=8.4, everyone=11.6, rest=3.0)
S = dict(zip(BEATS, np.cumsum([0, *BEATS.values()])))           # when each begins
END = sum(BEATS.values())
FPS = 60

# ------------------------------------------------------------------------------------------------ colours
VALLEYS = (  # a colour of its own for each hollow, in the order of `hollows`: no two valleys look like one
    "#2fe6cf", "#ffa53a", "#ff4f86", "#ff5a3c", "#a06cff", "#5cc4ff", "#f07bf5", "#3fdc6c", "#b6ee4a", "#dfe9ff", "#3f74ff", "#ffb8a0",
    "#c8e06a", "#e0707a", "#58b8a0", "#d9b26a", "#ffe45c", "#8f9bff", "#ff9ecb", "#a8f0d0", "#7ee0e8", "#c08050", "#b0a0e0")
TEAL, AMBER, ROSE, LIME = (VALLEYS[k] for k in (0, 1, 2, 8))                # the four that the first sparks run to
ICE = "#cfeaff"

# ------------------------------------------------------------------------------------------------ the land
SEED, HALF, CELLS, TALL = 25, 30.0, 400, .26
CELL = 2 * HALF / (CELLS - 1)
SUMMIT = (-1.3, 6.1)


def hollows():
    """Where the land's lowest places are."""
    rng = np.random.default_rng(SEED)
    out = [(3.5, -13.5), (-9.5, -11), (-17, -3), (12.5, -7.5), (18, 1), (1, 11.5), (-11, 13), (13.5, 13), (-20, 8), (22, -12),
           (-20, -16), (10, -22), (-6, -22), (23, 11), (-22, 20), (2, 22), (20, 23), (24, -24), (-28, -8), (-28, 25)]
    outer = [np.array(o) + rng.uniform(-1, 1, 2) for o in out]
    inner = np.array([(0, -3.6), (7.4, 3.0), (-7.2, 3.4)]) + rng.uniform(-1, 1, (3, 2))
    return np.array([*inner, *outer])


@P.cached
def eroded(seed, steps=100, m=.45, creep=.35, dt=.5, wander=.35):
    """Heights on the grid: uplift, rivers that cut in by the area they drain, and creep that rounds what stands."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import dijkstra

    n, rng = CELLS, np.random.default_rng(seed)
    axis = np.linspace(-HALF, HALF, n)
    x, y = np.meshgrid(axis, axis)
    index = np.arange(n * n).reshape(n, n)

    def noise(scale):
        g = gaussian_filter(rng.standard_normal((n, n)), scale / CELL, mode="wrap")
        return g / g.std()

    cost = np.exp(.5 * noise(2.0) + .4 * noise(.7)).ravel()
    pairs = []
    for dy, dx in ((0, 1), (1, 0), (1, 1), (1, -1), (0, -1), (-1, 0), (-1, -1), (-1, 1)):
        here = slice(max(0, -dy), n - max(0, dy)), slice(max(0, -dx), n - max(0, dx))
        there = slice(max(0, dy), n + min(0, dy)), slice(max(0, dx), n + min(0, dx))
        pairs.append((here, there, math.hypot(dx, dy) * CELL))
    a = [index[h].ravel() for h, _, _ in pairs[:4]]
    b = [index[t].ravel() for _, t, _ in pairs[:4]]
    w = [.5 * (cost[i] + cost[k]) * far for i, k, (_, _, far) in zip(a, b, pairs)]
    graph = coo_matrix((np.concatenate(w), (np.concatenate(a), np.concatenate(b))), shape=(n * n, n * n)).tocsr()

    sink, near = np.zeros((n, n), bool), np.full((n, n), 99.)
    for px, py in hollows():
        d = np.hypot(x - px, y - py)
        sink |= d < .4
        near = np.minimum(near, d)
    h = dijkstra(graph, directed=False, indices=index[sink], min_only=True) * .3
    sinks = sink.ravel()
    rise = (.12 + .88 * np.clip(near / 3.2, 0, 1) ** 1.5).ravel()
    weak = np.exp(.35 * noise(1.5)).ravel()
    for _ in range(steps):
        grid, best = h.reshape(n, n), np.zeros((n, n))
        down, far = index.copy(), np.ones((n, n))
        for here, there, length in pairs:  # each cell drains to a neighbour, by chance not always the lowest
            fall = np.full((n, n), -1.)
            fall[here] = (grid[here] - grid[there]) / length
            fall *= np.exp(wander * rng.standard_normal((n, n)))
            to = np.zeros((n, n), int)
            to[here] = index[there]
            more = fall > best
            best[more], far[more], down[more] = fall[more], length, to[more]
        down, far = down.ravel(), far.ravel()
        down[sinks] = np.nonzero(sinks)[0]
        depth, jump = (down != np.arange(n * n)).astype(int), down.copy()
        while True:
            further = jump[jump]
            if (further == jump).all():
                break
            depth, jump = depth + depth[jump], further
        order = np.argsort(depth, kind="stable")
        cuts = np.searchsorted(depth[order], np.arange(depth.max() + 2))
        area = np.full(n * n, CELL * CELL)
        for k in range(depth.max(), 0, -1):
            i = order[cuts[k]:cuts[k + 1]]
            np.add.at(area, down[i], area[i])
        cut = weak * area ** m / far * dt
        h[~sinks] += rise[~sinks] * dt
        for k in range(1, depth.max() + 1):
            i = order[cuts[k]:cuts[k + 1]]
            h[i] = (h[i] + cut[i] * h[down[i]]) / (1 + cut[i])
        grid = gaussian_filter(h.reshape(n, n), creep / CELL, mode="nearest")
        grid[sink] = 0
        h = grid.ravel().copy()
    return gaussian_filter(h.reshape(n, n), .25 / CELL, mode="nearest")


@P.cached
def spline(seed):
    from scipy.ndimage import spline_filter
    return spline_filter(TALL * eroded(seed), order=3, mode="nearest")


NET = spline(SEED)


def height(x, y, dx=0, dy=0, net=NET):
    """The land's height at (x, y), a cubic spline with a smooth slope, or its derivatives."""
    x, y = np.asarray(x, float), np.asarray(y, float)
    u, v = (np.clip((q + HALF) / CELL, 2, CELLS - 3.001) for q in (x, y))
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)

    def weights(t, d):
        if d:
            return -(1 - t) ** 2 / 2, (3 * t * t - 4 * t) / 2, (-3 * t * t + 2 * t + 1) / 2, t * t / 2
        return (1 - t) ** 3 / 6, (3 * t ** 3 - 6 * t * t + 4) / 6, (-3 * t ** 3 + 3 * t * t + 3 * t + 1) / 6, t ** 3 / 6

    a, b, out = weights(u - i, dx), weights(v - j, dy), 0
    for q in range(4):
        for p in range(4):
            out = out + a[p] * b[q] * net[j - 1 + q, i - 1 + p]
    return out / CELL ** (dx + dy)


def slope(x, y):
    return height(x, y, 1, 0), height(x, y, 0, 1)


def normal(x, y):
    gx, gy = slope(x, y)
    n = np.stack([-gx, -gy, np.ones_like(gx)], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


# ------------------------------------------------------------------------------------------------ the ways down it
@P.cached
def ways(x, y, step=.02, count=1000):
    """From each start, down the gradient in steps of `step` along the ground plan: places, count x starts x 2."""
    x, y = np.array(x, float), np.array(y, float)
    out = np.zeros((count, len(x), 2))
    for k in range(count):
        out[k] = np.stack([x, y], -1)
        gx, gy = slope(x, y)
        g = np.hypot(gx, gy) + 1e-9
        go = step * np.minimum(1, g / .04)
        mx, my = x - .5 * go * gx / g, y - .5 * go * gy / g
        gx, gy = slope(mx, my)
        g = np.hypot(gx, gy) + 1e-9
        x, y = x - go * gx / g, y - go * gy / g
    return out


def paced(way, seconds, gentle=.34):
    """One way as (places, moments): faster where it is steep, for `seconds` in all."""
    long = np.linalg.norm(np.diff(way, axis=0), axis=1)
    last = int(np.argmax(np.cumsum(long) > long.sum() - .015)) + 1
    way, long = way[:last + 1], long[:last]
    g = np.hypot(*slope(*(.5 * (way[1:] + way[:-1])).T))
    pace = np.maximum(g, .01) ** gentle
    left = np.cumsum(long[::-1])[::-1]
    gone = np.cumsum(long)
    pace *= np.clip(left / .5, .06, 1) ** .5 * np.clip(.14 + gone / 1.1, 0, 1)  # a soft start, and a soft end
    t = np.concatenate([[0], np.cumsum(long / pace)])
    return way, t * seconds / t[-1]


def shares(places):
    """Which share of a way lies behind each of its places, and how long it is."""
    gone = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(places, axis=0), axis=1))])
    return gone / gone[-1], float(gone[-1])


def sampled(values, over=(0, END)):
    """A row of values, evenly over a stretch of time or of a line, as something that can be followed."""
    table = X.SampledTable(*over, values)
    return lambda at, k=0: X.sampled(table, at, k)


FRAMES = np.arange(int(round(END * FPS)) + 1) / FPS


def soft(a, b, t):
    """0 up to `a`, 1 from `b` on, for numbers."""
    s = np.clip((t - a) / (b - a), 0, 1)
    return s * s * (3 - 2 * s)


def ramp(a, b):
    """0 before the moment `a`, 1 after `b`: a value that follows the scene's time."""
    return X.smoothstep(X.time(), over=(a, b))


def eased(t, sigma):
    """Rows, one a frame, with their corners rounded over `sigma` seconds."""
    return gaussian_filter1d(np.asarray(t, float), sigma * FPS, axis=0, mode="nearest")


# Four starts around the summit, a hand apart, each the head of another valley.
@P.cached
def heads(radius=.5):
    a = np.linspace(0, 2 * np.pi, 144, endpoint=False)
    x, y = SUMMIT[0] + radius * np.cos(a), SUMMIT[1] + radius * np.sin(a)
    w = ways(x, y, count=1000)
    ends = np.linalg.norm(w[-1][:, None] - hollows()[None], axis=2).argmin(1)
    return a, w, ends


ANGLES, FAN, ENDS = heads()


def head(hollow, share=.5):
    """The way from the ring of heads to `hollow`, from the middle of those that end there."""
    mine = np.nonzero(ENDS == hollow)[0]
    k = mine[int(share * (len(mine) - 1))]
    return FAN[:, k]


HERO, *OTHERS = head(1, .35), head(0), head(2, .5), head(8, .22)
RISE = .2                                               # between two level lines
on_line = RISE * math.floor(height(*HERO[0]) / RISE)    # the first spark comes down on one of them
HERO = HERO[int(np.argmax(height(*HERO.T) <= on_line)):]

# ------------------------------------------------------------------------------------------------ the first spark
way, moments = paced(HERO, BEATS["descend"] - .4)
along, _ = shares(way)
gone = np.interp(FRAMES, S["descend"] + moments, along)                        # its share of the way, a frame each
ground = np.stack([np.interp(gone, along, way[:, k]) for k in (0, 1)], 1)
ground = np.column_stack([ground, height(*ground.T)])
START_AT = ground[0]


def on_land(places, lift):
    """Places of the ground plan as places `lift` off the land, along its normal."""
    return np.column_stack([places, height(*places.T)]) + lift * normal(*places.T)


# ------------------------------------------------------------------------------------------------ the camera
# (moment, what it looks at, distance, azimuth, elevation): ("it", .5) is .5 above the spark. Between these it goes smoothly.
MID = np.array([2.2, 3.6, .9])
VIEWS = [
    (0, (-1.6, 6.2, 3.9), 17, -96, 7),
    (S["fall"] + 2.0, (-1.5, 6.2, 3.8), 11, -86, 12),
    (S["feel"] + .3, ("it", 0), 4.5, -72, 33),
    (S["feel"] + 4, ("it", -.12), 4.0, -60, 40),
    (S["descend"] - .2, ("it", -.1), 4.2, -56, 38),
    (S["descend"] + 2.8, ("it", .45), 6.4, -90, 25),
    (S["descend"] + 5.6, ("it", .75), 6.8, -138, 18),
    (S["descend"] + 8.2, ("it", .85), 7.0, -163, 14),
    (S["dawn"] + .3, ("it", .95), 6.9, -170, 12.2),
    (S["dawn"] + 2.0, ("it", 1.0), 7.2, -168, 12.4),
    (S["dawn"] + 7.2, MID + (0, 0, .5), 17, -102, 25),
    (S["fork"] + 2.2, MID + (-1.5, -.9, .1), 18.5, -89, 31),
    (S["everyone"] - .3, MID + (-2.4, -.8, -.4), 22, -81, 41),
    (S["everyone"] + 5, (-.6, .8, 0), 31, -74, 54),
    (S["rest"], (-.4, 1.0, 0), 40, -63, 64),
    (END, (-.4, 1.0, 0), 41.5, -57, 65.5)]


def camera_rows():
    it = eased(ground, .4)
    look = np.zeros((len(FRAMES), 3))
    for (t0, a, *_), (t1, b, *_) in zip(VIEWS, VIEWS[1:]):
        inside = (FRAMES >= t0) & (FRAMES <= t1)
        s = soft(t0, t1, FRAMES[inside])[:, None]
        pa, pb = (it[inside] + (0, 0, p[1]) if isinstance(p[0], str) else np.asarray(p, float) for p in (a, b))
        look[inside] = (1 - s) * pa + s * pb
    t = [v[0] for v in VIEWS]
    far, turn, up = (PchipInterpolator(t, f([v[k] for v in VIEWS]))(FRAMES) for k, f in ((2, np.log), (3, np.radians), (4, np.radians)))
    return np.column_stack([eased(look, .3), np.exp(eased(far, .5)), eased(turn, .7), eased(up, .6)])


CAMERA = camera_rows()
FAR = CAMERA[:, 3]
towards = np.stack([np.cos(CAMERA[:, 5]) * np.cos(CAMERA[:, 4]), np.cos(CAMERA[:, 5]) * np.sin(CAMERA[:, 4]), np.sin(CAMERA[:, 5])], 1)
EYE = CAMERA[:, :3] + FAR[:, None] * towards


t = X.time()
eye = sampled(np.column_stack([EYE, FAR]))

scene = P.Scene(fps=FPS, look="vivid")
view = sampled(CAMERA)
scene.camera.set(look_at=tuple(view(t, k) for k in range(3)), distance=view(t, 3), azimuth=view(t, 4), elevation=view(t, 5),
                 fov=34 * P.DEGREES)

# ------------------------------------------------------------------------------------------------ light
# The sun rises in the north-east as the first spark comes to rest, and is low in the west when the rivers are drawn.
dusk = ramp(S["everyone"] - 1, S["everyone"] + 6)
day = .30 * ramp(S["descend"] + 5, S["dawn"]) + .70 * ramp(S["dawn"] - .6, S["dawn"] + 5) - .55 * dusk   # how light the sky is
sunlit = ramp(S["dawn"] - .4, S["dawn"] + 3.6) * (1 - .62 * dusk)
SUN = [  # (moment, azimuth, elevation)
    (0, 22, -3), (S["descend"] + 8, 18, -4), (S["dawn"] - 1, 17, .8), (S["dawn"] + 2.8, 20, 4.6), (S["dawn"] + 5, 25, 10.5),
    (S["dawn"] + 7.6, 34, 16.5), (S["fork"] + 4, 50, 24), (S["everyone"], 120, 30), (S["rest"], 160, 15), (END, 163, 13)]
sun_path = np.stack([eased(np.radians(PchipInterpolator([s[0] for s in SUN], [s[k] for s in SUN])(FRAMES)), .5) for k in (1, 2)], 1)
SUN_TO = np.stack([np.cos(sun_path[:, 1]) * np.cos(sun_path[:, 0]), np.cos(sun_path[:, 1]) * np.sin(sun_path[:, 0]), np.sin(sun_path[:, 1])], 1)
sun_to = sampled(SUN_TO)


def facing(azimuth, elevation):
    """The turn of a lamp that shines from there."""
    turn, tilt = .5 * (azimuth + math.pi / 2), .5 * (math.pi / 2 - elevation)
    return X.cos(turn) * X.sin(tilt), X.sin(turn) * X.sin(tilt), X.sin(turn) * X.cos(tilt), X.cos(turn) * X.cos(tilt)


angles = sampled(sun_path)
moon = Light(kind="directional", key="moon", casts_shadows=True, angular_size=.13)  # wide, so that its shadows are soft
sun = Light(kind="directional", key="sun", casts_shadows=True, angular_size=.03)
moon.color, moon.illuminance = (.42, .58, 1.0), 3.1 * (1 - sunlit)
moon.rotation = facing(X.lift(math.radians(76)), X.lift(math.radians(34)))
sun.color, sun.illuminance = (1.0, .64 - .16 * dusk, .36 - .14 * dusk), 6.8 * sunlit
sun.rotation = facing(angles(t, 0), angles(t, 1))
sky = Light(kind="sky", key="sky", casts_shadows=True)
sky.color = tuple(a + (b - a) * day for a, b in zip((.10, .16, .42), (.24, .34, .86)))
sky.illuminance = .22 + .85 * day

# ------------------------------------------------------------------------------------------------ what things are made of
SLANG = """
import palladion.shader;

float3 air(float3 way, float3 sun, float day, float dusk) {   // the sky's light, and that of far mist
    const float up = max(way.z, 0.0);
    const float side = saturate(0.5 + 0.5 * dot(way, sun));
    const float3 night = lerp(float3(0.024, 0.040, 0.100), float3(0.0012, 0.0022, 0.011), smoothstep(-0.03, 0.24, up));
    const float3 low = lerp(float3(0.10, 0.12, 0.29), float3(0.90, 0.36, 0.18), pow(side, 3.0));
    const float3 high = lerp(float3(0.05, 0.10, 0.30), float3(0.26, 0.24, 0.44), pow(side, 4.0));
    const float3 morning = lerp(low, high, smoothstep(0.0, 0.42, up)) + float3(1.0, 0.55, 0.25) * (0.9 * pow(side, 60.0));
    const float3 rose = lerp(lerp(float3(0.13, 0.08, 0.27), float3(0.86, 0.23, 0.22), pow(side, 3.0)),
                             lerp(float3(0.06, 0.07, 0.24), float3(0.24, 0.13, 0.36), pow(side, 4.0)), smoothstep(0.0, 0.34, up))
                        + float3(1.0, 0.42, 0.20) * (0.55 * pow(side, 60.0));            // before the sun is well up, and after
    return lerp(night, lerp(rose, morning, smoothstep(0.35, 0.95, day)) * (1.0 - 0.55 * dusk), saturate(1.35 * day));
}

float hash(int3 c, uint k) {
    uint h = uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u;
    h ^= h >> 16; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return float(h & 0xffffffu) / 16777216.0;
}

struct Sky : ISurfaceMaterial {
    struct Params { float3 sun; float day; float dusk; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 way = normalize(at.own + float3(0.0, 0.0, 1e-6));
        const float pixel = max(length(at.ownX) / max(length(at.own), 1e-3), 1e-5);
        float3 c = air(way, p.sun, p.day, p.dusk);
        c += float3(1.0, 0.55, 0.25) * (7.0 * p.day * smoothstep(0.99980, 0.99987, 0.5 + 0.5 * dot(way, p.sun)));
        float light = 0.0;
        for (int k = 0; k < 2; ++k) {
            const float fine = k == 0 ? 34.0 : 71.0;
            const int3 cell = int3(floor(way * fine));
            const float3 star = normalize((float3(cell) + 0.2 + 0.6 * float3(hash(cell, 1u), hash(cell, 2u), hash(cell, 3u))) / fine);
            const float big = hash(cell, uint(4 + k));
            const float size = max(0.0009 * (0.5 + big), 0.9 * pixel);
            if (big > 0.62) light += pow(big, 9.0) * pow(0.0009 / size, 1.2) * exp(-2.0 * dot(way - star, way - star) / (size * size));
        }
        c += float3(0.75, 0.86, 1.0) * (2.2 * light * saturate(1.0 - 4.0 * p.day) * smoothstep(0.01, 0.14, way.z));
        return metalRough(float3(0.0), 0.0, 1.0).emitting(c);
    }
};

struct Land : ISurfaceMaterial {
    struct Params {
        [Color] float3 deep, mid, high, ink, level;
        float3 eye, sun;
        float day, dusk, mist, lines, clock;
        float4 lamps[4];            // where each spark is, and how strong its light
        float4 tints[4];            // its colour, and how far its trail has come
        float2 step;                // the height between two level lines, and how strong the one under the first spark is
        Tex2D first, second, rivers, valleys;   // beside each trail its glow and its share of the way; the rivers
        Sampler smooth;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        const float3 here = at.position;
        const float up = saturate(here.z / 3.9);
        const float steep = 1.0 - saturate(abs(at.normal.z));
        float3 rock = lerp(lerp(p.deep, p.mid, smoothstep(0.02, 0.42, up)), p.high, smoothstep(0.40, 0.92, up));
        rock *= lerp(1.0, 0.72, smoothstep(0.06, 0.30, steep));

        // level lines, every fifth one stronger
        const float across = max(length(float2(at.positionX.z, at.positionY.z)), 1e-6);
        const float number = here.z / p.step.x;
        const float off = abs(frac(number - 0.5) - 0.5) * p.step.x / across;
        const bool fifth = abs(frac(number / 5.0 - 0.5) - 0.5) * 5.0 < 0.5;
        const float line = (1.0 - smoothstep(fifth ? 0.7 : 0.3, fifth ? 1.9 : 1.3, off)) * resolved(p.step.x, across);

        // the light of the four sparks
        float3 pool = 0.0;
        float close = 0.0;
        for (int k = 0; k < 4; ++k) {
            const float3 to = p.lamps[k].xyz - here;
            const float d2 = dot(to, to);
            const float3 light = p.tints[k].rgb * p.lamps[k].w;
            pool += light * (0.25 + 0.75 * saturate(dot(at.normal, to) / sqrt(d2 + 1e-4))) / (0.12 + d2) * exp(-0.16 * d2);
            if (k == 0) close = saturate(p.lamps[k].w * 4.0) * exp(-0.55 * d2);
        }

        // what their trails and the rivers send onto the ground
        const float4 one = at.sample(p.first, p.smooth), two = at.sample(p.second, p.smooth);
        const float4 light = float4(one.x, one.z, two.x, two.z), share = float4(one.y, one.w, two.y, two.w);
        const float4 river = at.sample(p.rivers, p.smooth);
        const float3 tint = at.sample(p.valleys, p.smooth).rgb;
        float3 glow = 0.0;
        for (int k = 0; k < 4; ++k) glow += p.tints[k].rgb * (light[k] * smoothstep(-0.02, 0.03, p.tints[k].w - share[k]));
        const float ran = p.clock - river.g * 16.0;
        const float come = smoothstep(0.0, 0.25, ran);
        const float pulse = 0.5 + 0.5 * sin(6.2832 * (river.b * 16.0 + p.clock) / 1.6);
        const float fresh = exp(-max(ran, 0.0) * 1.1);
        const float off_it = river.r * 0.2, full = river.a * 0.08;
        const float wide = max(lerp(min(full, 0.017), full, smoothstep(0.3, 3.5, ran)), 0.001);  // it swells as more comes down
        const float pixel = 0.62 * max(length(at.positionX), length(at.positionY)), drawn = max(wide, pixel);
        const float body_of = sqrt(wide / drawn) * exp(-(off_it * off_it) / (drawn * drawn)) + 0.13 * exp(-(off_it * off_it) / 0.006) * saturate(full / 0.016);
        const float3 stream = tint * tint * (body_of * come * (0.75 + 1.3 * fresh + 0.9 * pulse * pulse * pulse));

        const float seen = lerp(p.lines, 1.0, close);
        const float3 body = lerp(rock, p.ink, line * seen * lerp(0.35, 0.55, p.day));
        const float apart = (here.z - p.lamps[0].z) / (0.55 * p.step.x);
        const float at_it = exp(-apart * apart) * close * p.step.y;
        float3 sent = body * pool + p.ink * (line * (close * 0.26 + p.lines * 0.05 * (1.0 - p.day))) + p.level * (line * at_it * 0.8);
        sent += body * glow * 0.8 + stream * 1.15;

        // the air between
        const float3 look = here - p.eye;
        const float far = length(look);
        const float low = exp(-max(here.z, 0.0) * 1.1);
        const float veil = 1.0 - exp(-pow(far * p.mist, 2.0) * (0.6 + 1.1 * low * (1.0 - 0.6 * p.day)));
        const float3 air_there = air(normalize(float3(look.xy, 0.0) + float3(0.0, 1e-5, 0.0)), p.sun, p.day, p.dusk);
        return metalRough(body * (1.0 - veil), 0.0, 0.92).emitting(sent * (1.0 - veil) + air_there * veil);
    }
};

struct Glow : ISurfaceMaterial {      // a thing that shines by itself; along a trail, brighter towards its head
    struct Params { [Color] float3 tint; float bright, head, core; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float along = lerp(1.0, 0.45 + 0.55 * pow(saturate(at.uv.x), 3.0), p.head);
        const float round = 0.62 + 0.38 * saturate(at.normal.z);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(lerp(p.tint, float3(1.0), p.core) * (p.bright * along * round));
    }
};

struct Ember : ISurfaceMaterial {     // white hot in its middle, its colour towards its rim
    struct Params { [Color] float3 tint; float3 eye; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float to = saturate(dot(normalize(at.normal + float3(0, 0, 1e-6)), normalize(p.eye - at.position + float3(0, 0, 1e-6))));
        const float hot = smoothstep(0.35, 0.95, to);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(lerp(p.tint * 1.6, lerp(p.tint, float3(1.0), 0.75) * 5.0, hot));
    }
};

struct Bloom : IFramePasses, IPassSize {   // light that spills from what is bright
    struct Params { [Range(0.0, 4.0)] float radius; float amount, from; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) {
                const float most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b));
                c.rgb *= smoothstep(p.from, 1.0, most) * (0.45 + 0.55 * saturate((most - least) * 2.0));
            }
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(1.0 - (1.0 - saturate(own.rgb)) * exp(-p.amount * mean.rgb), own.a);
    }
};
"""
LOOK = Path(__file__).absolute().with_name("look.slang")
if not LOOK.exists() or LOOK.read_text() != SLANG:
    LOOK.write_text(SLANG)


def rgb(color):
    """A colour's linear red, green and blue."""
    c = np.array(P.ManimColor(color).to_rgb())
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


# ------------------------------------------------------------------------------------------------ trails as pictures on the land
SPAN = 23.0        # the pictures lie over the land from -SPAN to SPAN
STEP = .03         # between two places of a river


def ground_grid(size):
    axis = (np.arange(size) + .5) / size * 2 * SPAN - SPAN
    return np.meshgrid(axis, axis)


@P.cached
def trail_glow(size=1280):
    """Beside each of the four trails how much it lights the ground, and which share of the way that is: two a picture."""
    from scipy.spatial import cKDTree
    x, y = ground_grid(size)
    out = np.zeros((2, size, size, 4), np.uint8)
    for k, w in enumerate((HERO, *OTHERS)):
        places, _ = paced(w, 1)
        far, at = cKDTree(places).query(np.column_stack([x.ravel(), y.ravel()]), distance_upper_bound=1.2)
        near_by = np.where(np.isfinite(far), .7 * np.exp(-(np.minimum(far, 9) / .16) ** 2) + .3 * np.exp(-np.minimum(far, 9) / .3), 0)
        share = np.append(shares(places)[0], 1)[at]
        out[k // 2, ..., 2 * (k % 2)] = np.round(255 * near_by).reshape(size, size)
        out[k // 2, ..., 2 * (k % 2) + 1] = np.round(255 * share).reshape(size, size)
    return out


@P.cached
def flood(count=41, seconds=7.4):
    """Sparks all over the land: their places at each thirtieth of a second, when each falls, the hollow it ends in, and
    their ways as one row of points: place, when it is passed, how long is left from there, and how many go through it."""
    rng = np.random.default_rng(8)
    a = np.linspace(-SPAN + .7, SPAN - .7, count)
    gap = a[1] - a[0]
    x, y = (q.ravel() for q in np.meshgrid(a, a))
    x, y = x + rng.uniform(-.42, .42, x.size) * gap, y + rng.uniform(-.42, .42, x.size) * gap
    all_ways = ways(x, y, step=STEP, count=900)
    ends = np.linalg.norm(all_ways[-1][:, None] - hollows()[None], axis=2)
    keep = (ends.min(1) < .7) & (np.linalg.norm(np.diff(all_ways, axis=0), axis=2).sum(0) > .5)
    all_ways, ends = all_ways[:, keep], ends.argmin(1)[keep]
    late = .8 + .12 * np.hypot(all_ways[0, :, 0] - SUMMIT[0], all_ways[0, :, 1] - SUMMIT[1]) + rng.uniform(0, .5, len(ends))
    clock = np.arange(int(30 * (seconds + 5)) + 1) / 30
    places, points = np.zeros((len(clock), len(ends), 3), np.float32), []
    for k in range(len(ends)):
        way, when = paced(all_ways[:, k], 1)
        # one law of pace for all, so that a long way takes longer
        when = when * seconds * min(1, (np.linalg.norm(np.diff(way, axis=0), axis=1).sum() / 11) ** .62 + .06)
        s = np.interp(clock - late[k], when, np.arange(len(when)))
        for c in (0, 1):
            places[:, k, c] = np.interp(s, np.arange(len(when)), way[:, c])
        points.append(np.column_stack([way, late[k] + when, when[-1] - when, np.full(len(way), k)]))
    places[..., 2] = height(places[..., 0], places[..., 1])
    points = np.concatenate(points)
    points = points[(np.abs(points[:, :2]) < SPAN + .9).all(1)]
    cell = .045
    side = int(2 * (SPAN + 1) / cell) + 1
    ij = ((points[:, :2] + SPAN + 1) / cell).astype(int)
    flat = ij[:, 1] * side + ij[:, 0]
    pairs = np.unique(np.column_stack([flat, points[:, 4].astype(int)]), axis=0)
    from scipy.ndimage import minimum_filter
    many = np.bincount(pairs[:, 0], minlength=side * side).reshape(side, side).astype(float)
    many = gaussian_filter(many, 2.0) * 5
    first = np.full(side * side, 99.)
    np.minimum.at(first, flat, points[:, 2])
    first = minimum_filter(first.reshape(side, side), 3).ravel()
    return places, late, ends, np.column_stack([points[:, :2], first[flat], points[:, 3], np.maximum(many.ravel()[flat], 1), points[:, 4]])


@P.cached
def rivers(size=5120):
    """The ways of all sparks as a picture: how far the nearest is, when it is first passed, how long is left from there to the
    hollow, and how wide it gets."""
    from scipy.ndimage import binary_dilation
    from scipy.spatial import cKDTree
    points = flood()[3]
    out = np.zeros((size, size, 4), np.uint8)
    out[..., 0] = 255
    x, y = ground_grid(size)
    scale = size / (2 * SPAN)
    col = np.clip(((points[:, 0] + SPAN) * scale).astype(int), 0, size - 1)
    row = np.clip(((points[:, 1] + SPAN) * scale).astype(int), 0, size - 1)
    mark = np.zeros((size, size), bool)
    mark[row, col] = True
    wide = binary_dilation(mark, iterations=int(.17 * scale))
    where = np.nonzero(wide)
    at = np.column_stack([x[where], y[where]])
    far, k = cKDTree(points[:, :2]).query(at, workers=-1)
    ahead = np.roll(points[:, :2], -1, axis=0) - points[:, :2]
    long = np.linalg.norm(ahead, axis=1, keepdims=True)
    ahead = np.where((long > 0) & (long < 3 * STEP), ahead / np.maximum(long, 1e-9), 0)
    rel = at - points[k, :2]
    side = np.clip((rel * ahead[k]).sum(1), -STEP / 2, STEP / 2)
    far = np.linalg.norm(rel - side[:, None] * ahead[k], axis=1)
    half = np.minimum(.016 * points[k, 4] ** .34, .08) * (1 - .999 * soft(SPAN - 6, SPAN - .5, np.hypot(*at.T)))
    out[where[0], where[1], 0] = np.round(255 * np.clip(far / .2, 0, 1))
    out[where[0], where[1], 3] = np.round(255 * np.clip(half / .08, 0, 1))
    out[where[0], where[1], 1] = np.round(255 * np.clip(points[k, 2] / 16, 0, 1))
    out[where[0], where[1], 2] = np.round(255 * np.clip(points[k, 3] / 16, 0, 1))
    return out


@P.cached
def valley_colors(hues, size=512):
    """The colour of the hollow that each place drains to, soft across the ridges."""
    from scipy.spatial import cKDTree
    points, ends = flood()[3], flood()[2]
    x, y = ground_grid(size)
    _, k = cKDTree(points[:, :2]).query(np.column_stack([x.ravel(), y.ravel()]))
    colors = np.array(hues)[ends[points[k, 5].astype(int)]].reshape(size, size, 3)
    return np.round(255 * np.clip(gaussian_filter(np.sqrt(colors), (1.5, 1.5, 0)), 0, 1)).astype(np.uint8)


# ------------------------------------------------------------------------------------------------ the things
def land_mesh(n=760):
    u = np.linspace(-1, 1, n)
    axis = (HALF - .5) * (.55 * u + .45 * u ** 3)  # finer where the camera comes close
    x, y = np.meshgrid(axis, axis)
    i = np.arange(n * n).reshape(n, n)
    a, b, c, d = i[:-1, :-1].ravel(), i[:-1, 1:].ravel(), i[1:, 1:].ravel(), i[1:, :-1].ravel()
    x, y = x.ravel(), y.ravel()
    return (np.column_stack([x, y, height(x, y)]), np.concatenate([np.column_stack([a, b, c]), np.column_stack([a, c, d])]),
            normal(x, y), np.column_stack([x, y]) / (2 * SPAN) + .5)


# each spark: where it is, and which share of its way is behind it
spark_colors = [AMBER, TEAL, ROSE, LIME]
BALL, LINE = .032 * FAR ** .5, .0115 * FAR ** .32         # how thick a spark and its trail are drawn, from so far away
lift = .9 * BALL
FALL = np.array([4.6, 2.5, 4.4])                         # where it comes from
drop = (1 - np.clip(FRAMES / (S["feel"] - 1.0), 0, 1)) ** 1.7
first_spark = ground + drop[:, None] * FALL + np.stack([.35 * np.sin(5 * FRAMES) * drop, 0 * drop, lift], 1)

marks, behind = [first_spark], [gone]
fades = 1 - soft(S["everyone"], S["everyone"] + 2, FRAMES)
strengths = [.068 * (1 + 1.1 * soft(S["feel"] - 1.6, S["feel"] - .4, FRAMES)) * (1 - .6 * soft(S["dawn"], S["dawn"] + 4, FRAMES)) * fades]
for k, w in enumerate(OTHERS):
    begin = S["fork"] + .5 + .35 * k
    places, when = paced(w, BEATS["fork"] - 1.6 - .2 * k)
    share, _ = shares(places)
    g = np.interp(FRAMES, begin + .6 + when, share)
    at = np.stack([np.interp(g, share, places[:, c]) for c in (0, 1)], 1)
    at = np.column_stack([at, height(*at.T) + lift])
    fly = (1 - np.clip((FRAMES - begin + .5) / 1.1, 0, 1)) ** 2
    marks.append(at + fly[:, None] * np.array([.6 * (k - 1), 0, 5.]))
    behind.append(g)
    strengths.append(.05 * soft(begin - .4, begin + .3, FRAMES) * fades)

trail_pictures = trail_glow()
hue_table = tuple(tuple(float(v) for v in rgb(c)) for c in VALLEYS)
land_look = P.ShaderMaterial(
    LOOK, "Land", deep="#1d2350", mid="#5e4f86", high="#f2c9a6", ink="#fff0d8", level=ICE,
    eye=tuple(eye(t, k) for k in range(3)), sun=tuple(sun_to(t, k) for k in range(3)), day=day, dusk=dusk,
    mist=.034 - .012 * day - .017 * ramp(S["everyone"] - 2, S["everyone"] + 4), lines=.14 + .5 * sunlit, clock=t - S["everyone"],
    lamps=[tuple(sampled(np.column_stack([m + (0, 0, .16), q]))(t, k) for k in range(4)) for m, q in zip(marks, strengths)],
    tints=[(*rgb(c), sampled(g)(t) - .05 * (1 - ramp(b, b + .5))) for c, g, b in
           zip(spark_colors, behind, (S["descend"], *[S["fork"] + .8 + .35 * k for k in range(3)]))],
    values={"step": (RISE, ramp(S["feel"], S["feel"] + 1) * (1 - ramp(S["dawn"], S["dawn"] + 2)))},
    first=trail_pictures[0], second=trail_pictures[1], rivers=rivers(), valleys=valley_colors(hue_table), smooth=P.ShaderSampler())

vertices, faces, normals, uvs = land_mesh()
land = P.Mesh(vertices, faces, normals=normals, uvs=uvs, material=land_look)
TURN, UP = np.meshgrid(np.linspace(0, 2 * np.pi, 97), np.radians(np.linspace(-90, 90, 49)))
ball_of_sky = np.stack([np.cos(UP) * np.cos(TURN), np.cos(UP) * np.sin(TURN), np.sin(UP)], -1).reshape(-1, 3)
corner = (np.arange(48)[:, None] * 97 + np.arange(96)).ravel()
dome = P.Mesh(300 * ball_of_sky, np.concatenate([np.stack([corner, corner + 98, corner + 1], 1), np.stack([corner, corner + 97, corner + 98], 1)]),
              normals=-ball_of_sky, casts_shadows=False,
              material=P.ShaderMaterial(LOOK, "Sky", sun=tuple(sun_to(t, k) for k in range(3)), day=day, dusk=dusk))


def glow(color, bright, head=0., core=0.):
    return P.ShaderMaterial(LOOK, "Glow", tint=color, bright=bright, head=head, core=core)


ball_size, line_size = sampled(BALL), sampled(LINE)


def tube(line, reach, thick, look, samples=300):
    """A shining line along `line`, a function of a share; `reach` is the shares it is drawn between; none where `thick` is 0."""
    body = P.Curve3D(line, t_range=reach, thickness=thick + 1e-4, samples=samples, casts_shadows=False)
    body.material = look
    body.node.visible = X.where(thick > 6e-4, 1., 0.)  # a line thinner than a pixel is a row of specks
    return body


things = [land, dome, P.Mobject(moon), P.Mobject(sun), P.Mobject(sky)]
for k, (m, g, color, w) in enumerate(zip(marks, behind, spark_colors, (HERO, *OTHERS))):
    at, done = sampled(m), sampled(g)(t)
    begin = 0 if k == 0 else S["fork"] + .1 + .35 * (k - 1)
    ball = P.Sphere(tuple(at(t, c) for c in range(3)), ball_size(t) * (1 if k == 0 else ramp(begin, begin + .3)) + 1e-4,
                    material=P.ShaderMaterial(LOOK, "Ember", tint=color, eye=tuple(eye(t, k) for k in range(3))), casts_shadows=False)
    places, _ = paced(w, 1)
    share, length = shares(places)
    even = np.linspace(0, 1, 700)
    line = sampled(on_land(np.stack([np.interp(even, share, places[:, c]) for c in (0, 1)], 1), .012), (0, 1))
    drawn = X.maximum(done - .75 * ball_size(t) / length, .0005)  # up to the spark's near side
    things += [tube(lambda s, line=line: tuple(line(s, c) for c in range(3)), (0, drawn),
                    line_size(t) * X.where(done > .001, 1., 0.), glow(color, 1.9, head=.45), 700), ball]

# ------------------------------------------------------------------------------------------------ feeling for the way down
FEEL, REACH = S["feel"], .72
foot = START_AT + .035 * normal(START_AT[0], START_AT[1])
gx, gy = (float(v) for v in slope(*START_AT[:2]))
steep = math.hypot(gx, gy)
DOWN = np.array([-gx, -gy, -steep ** 2]) / math.hypot(steep, steep ** 2)
LEVEL = np.array([-gy, gx, 0]) / steep

# The arrow turns from one level direction through the way down to the other and back, as long as the land falls that way.
swing = np.interp(FRAMES, *np.array([(FEEL + .5, -90), (FEEL + 1.0, -78), (FEEL + 3.3, 78), (FEEL + 3.8, 90), (FEEL + 4.1, 90), (FEEL + 5.4, 0)]).T)
swing = np.radians(eased(swing, .22))
turned = np.cos(swing)[:, None] * DOWN + np.sin(swing)[:, None] * LEVEL
fall = np.maximum(np.cos(swing), 0)[:, None] * REACH * turned
gx, gy = slope(*ground.T[:2])
g = np.hypot(gx, gy)
fall_on = np.stack([-gx, -gy, -g * g], 1) / np.maximum(np.hypot(g, g * g), 1e-6)[:, None] * (1.5 * g)[:, None]
going = soft(S["descend"] - .3, S["descend"] + 1.4, FRAMES)[:, None]
fall = (1 - going) * fall + going * eased(fall_on, .12)
fall *= (soft(FEEL + .4, FEEL + .6, FRAMES) * (1 - soft(S["dawn"] - 1.6, S["dawn"] - .4, FRAMES)))[:, None]
long = np.linalg.norm(fall, axis=1, keepdims=True)
way_out = fall / np.maximum(long, 1e-6)
middle = ground + .05 * normal(ground[:, 0], ground[:, 1])
tip = middle + fall + way_out * .004
tip[:, 2] = np.maximum(tip[:, 2], height(tip[:, 0], tip[:, 1]) + .07)  # where the land levels out, the arrow stays over it
ends = sampled(np.column_stack([middle + way_out * np.minimum(.085, .5 * long), tip]))
GOLD = "#ffd79a"
arrow = P.Arrow3D(tuple(ends(t, c) for c in range(3)), tuple(ends(t, c + 3) + (.002 if c == 2 else 0) for c in range(3)), thickness=.0105, height=.115,
                  base_radius=.034, material=glow(GOLD, 1.8, core=.2), casts_shadows=False)

swept = sampled(np.maximum.accumulate(swing) / math.pi + .5)
gone_again = 1 - ramp(S["descend"] - .5, S["descend"] + .7)


def petal(s):
    a = math.pi * (s - .5)
    far = REACH * X.cos(a)
    return tuple(foot[c] + far * (X.cos(a) * DOWN[c] + X.sin(a) * LEVEL[c]) for c in range(3))


things += [arrow, tube(petal, (0, .002 + .996 * swept(t)), .0065 * ramp(FEEL + .5, FEEL + .8) * (1 - ramp(FEEL + 4.9, FEEL + 5.8)), glow(AMBER, 1.1), 160)]


@P.cached
def level_line(x, y, step=.004):
    """The closed level line through (x, y), evenly along it, from the far side round by the point to the far side."""
    out, z = [(x, y)], height(x, y)
    for _ in range(20000):
        px, py = out[-1]
        gx, gy = slope(px, py)
        g = math.hypot(gx, gy)
        px, py = px - step * gy / g, py + step * gx / g
        off = height(px, py) - z
        gx, gy = slope(px, py)
        out.append((float(px - off * gx / (gx * gx + gy * gy)), float(py - off * gy / (gx * gx + gy * gy))))
        if len(out) > 50 and math.hypot(out[-1][0] - x, out[-1][1] - y) < step:
            break
    ring = np.array(out[:-1])
    ring = np.roll(ring, len(ring) // 2, axis=0)
    return ring[np.linspace(0, len(ring) - 1, 500).astype(int)]


ring = sampled(on_land(level_line(float(START_AT[0]), float(START_AT[1])), .016), (-1, 1))
round_it = .001 + .999 * ramp(FEEL + 4.8, FEEL + 7.0)
things.append(tube(lambda s: tuple(ring(s, c) for c in range(3)), (-round_it, round_it),
                   .0075 * ramp(FEEL + 4.8, FEEL + 5.0) * (1 - ramp(S["descend"] + .4, S["descend"] + 2.4)), glow(ICE, 1.4), 500))
SIDE = .14
for start, along, first in ((DOWN, LEVEL, FEEL + 6.3), (DOWN + LEVEL, -DOWN, FEEL + 6.65)):  # the square corner between the two
    things.append(tube(lambda s, a=foot + SIDE * start, b=SIDE * along: tuple(a[c] + s * b[c] for c in range(3)), (0, .002 + .998 * ramp(first, first + .35)),
                       .0055 * ramp(first, first + .05) * gone_again, glow(ICE, 1.4), 12))

# ------------------------------------------------------------------------------------------------ sparks everywhere
E = S["everyone"]
places, when, hollow, _ = flood()
moments = np.arange(len(places))[:, None] / 30
falling = np.clip((when - moments) / .8, 0, 1) ** 1.6
places = places + np.stack([.5 * falling, 0 * falling, .04 + 4.5 * falling], -1).astype(np.float32)
inside = 1 - soft(SPAN - 4, SPAN - .8, np.hypot(places[0, :, 0], places[0, :, 1]))
for k, color in enumerate(VALLEYS):
    mine = (hollow == k) & (inside > .1)
    if not mine.any():
        continue
    rows = P.Rows.from_samples(30, dict(place=places[:, mine]), time=X.maximum(t - E, 0), late=when[mine], big=inside[mine],
                               size=lambda r: .046 * r.big, shown=lambda r: t - E > r.late - .8)
    bead = P.Sphere(radius=1, resolution=10, color="#000000", casts_shadows=False)  # copies can't wear a shader yet
    bead.node.emission = tuple(float(v) for v in 2.4 * (.8 * rgb(color) + .2))
    things.append(P.Copies(bead, rows))

scene.add(*things)
scene.camera.add_effects(P.ShaderEffect(LOOK, "Bloom", radius=1.3, amount=2.2, smooth=P.ShaderSampler(), values={"from": .5}),
                         P.ShaderEffect(LOOK, "Bloom", radius=.22, amount=.8, smooth=P.ShaderSampler(), values={"from": .5}))
scene.wait(END)
P.run(scene)
