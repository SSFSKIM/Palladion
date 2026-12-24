"""Scenes lit by many local lamps: a reading room with 27 desk lamps, a street with some 60, the classroom under its tubes. In lumens, lux and metres; the camera's exposure is the engine's, 1 / (1.2 x 2^EV100)."""
import math, os, re, sys, types
import numpy as np
from scenes import ROOT, Sun, nrm, hexlin, move, rot, mul

ON = lambda t: 1.
STEADY = int(os.environ.get('STEADY', 1))  # rays by a lamp's full level (heed in many.slang)
class Ball:
    """A lamp in a place: a ball of `radius` that sends `lumens` evenly to all sides, or into a cone about `axis` (its half angles, where the rim starts and where it ends)."""
    def __init__(s, at, lumens, color, radius, axis=(0, 0, -1.), cone=None, clear=0., level=ON):
        s.sun = False; s.kind = 2.; s.at = np.array(at, float); s.w = nrm(axis); a = (0, 0, 1.) if abs(s.w[2]) < .9 else (0, 1., 0); s.u = nrm(np.cross(s.w, a)); s.v = np.cross(s.u, s.w); s.half = np.array([radius] * 2); s.clear, s.level = clear, level; c = np.array(color, float); c = c / (c @ (.2126, .7152, .0722))
        if cone: i, o = (math.cos(math.radians(x)) for x in cone); s.rim = (o, 1 / (i - o)); solid = 2 * math.pi * ((1 - i) + (i - o) / 3)
        else: s.rim = (0., 0.); solid = 4 * math.pi
        s.E = c * lumens / solid; s.most = lumens / solid
class Panel:
    """A rectangle that sends `lumens` to one side."""
    def __init__(s, at, axis, size, lumens, color, along=(0, 0, 1.), clear=0., level=ON):
        s.sun = False; s.kind = -1.; s.at = np.array(at, float); s.w = nrm(axis); s.u = nrm(np.cross(s.w, along)); s.v = np.cross(s.u, s.w); s.half = np.array(size, float) / 2; s.clear, s.level = clear, level; s.rim = (0., 0.); c = np.array(color, float); c = c / (c @ (.2126, .7152, .0722)); s.E = c * lumens / (math.pi * size[0] * size[1]); s.most = lumens / math.pi
def record(L, t, x, eps):
    """The kernels' 112 bytes of one lamp at time t. It has faded to nothing where a white surface facing it would show less than `eps` of the picture's white; nobody states a reach."""
    if L.sun: return [0, 0, 0, 1, *L.u, L.half[0], *L.v, L.half[1], *L.w, 0, 0, 0, 0, 0, *(L.E / 1.2), 0, 0, 0, 0, 1]
    if not hasattr(L, 'kind'): return [*L.at, 0, *L.u, L.half[0], *L.v, L.half[1], *L.w, 0, 0, 0, 0, 0, *L.E, 0, 0, 0, 0, 1]  # the first study's rectangles
    q = float(L.level(t)); return [*L.at, L.kind, *L.u, L.half[0], *L.v, L.half[1], *L.w, min(1, 8 * q) / q if q > 0 and STEADY else 0, *L.rim, math.sqrt(L.most * q * x / (math.pi * eps)) if eps else 0, L.clear, *(L.E * q), 0, 0, 0, 0, q]


# ---- shapes: points and triangles
def box(lo, hi, R=None, c=(0, 0, 0)):
    q = np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])], float); q = q if R is None else q @ np.asarray(R).T
    return q + c, np.array([(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)])
def tube(P, r, n=10):
    """A round thing along the points P with a radius at each, closed at its ends."""
    P = np.asarray(P, float); r = np.broadcast_to(np.asarray(r, float), len(P)); d = np.gradient(P, axis=0); V = []; q = np.arange(n) * 2 * math.pi / n; u = nrm(np.cross(d[0], (.31, .22, 1.) if abs(nrm(d[0])[2]) < .9 else (1., .2, 0)))
    for p, w, k in zip(P, d, r): w = nrm(w); u = nrm(u - w * (u @ w)); v = np.cross(w, u); V.append(p + (np.cos(q)[:, None] * u + np.sin(q)[:, None] * v) * k)
    m = len(P); F = [t for i in range(m - 1) for k in range(n) for t in ((i * n + k, i * n + (k + 1) % n, (i + 1) * n + k), (i * n + (k + 1) % n, (i + 1) * n + (k + 1) % n, (i + 1) * n + k))]; V = np.concatenate([*V, [P[0], P[-1]]]); F += [t for k in range(n) for t in ((m * n, (k + 1) % n, k), (m * n + 1, (m - 1) * n + k, (m - 1) * n + (k + 1) % n))]; return V, np.array(F)
def ball(c, r, n=12): a = np.linspace(-.999, .999, n); z = np.sin(a * math.pi / 2); return tube([np.asarray(c, float) + (0, 0, r_ * z_) for r_, z_ in ((np.atleast_1d(r)[-1], q) for q in z)], np.atleast_1d(r)[0] * np.sqrt(np.maximum(1 - z * z, 1e-6)), 2 * n)
def join(L):
    if not L: return np.zeros((0, 3)), np.zeros((0, 3), np.int64)
    n = np.cumsum([0] + [len(v) for v, _ in L]); return np.concatenate([v for v, _ in L]), np.concatenate([f + k for (_, f), k in zip(L, n)])
def put(s, name, shapes, color, g=0, cast=True, metal=0., rough=.7, glow=(0, 0, 0)):
    V, F = join(shapes) if isinstance(shapes, list) else shapes
    if not len(F): return
    s.objs.append(((name, np.asarray(V, float), np.asarray(F, np.int64), hexlin(color) if isinstance(color, str) else tuple(color), metal, rough, 1, tuple(glow), False), g, cast))
def turned(shape, a, at=(0, 0, 0)): c, d = math.cos(a), math.sin(a); return shape[0] @ np.array([[c, d, 0], [-d, c, 0], [0, 0, 1]]) + at, shape[1]
def seated(rng):
    """A reader who sits at the origin and faces +x, over a book half a metre before: clothes, skin, hair."""
    k = rng.uniform(.95, 1.06); lean = rng.uniform(.05, .16); h = np.array([.10 + lean, 0, 1.16 * k]); body = [tube([(0, 0, .44), (-.03, 0, .60), (lean * .4, 0, .82), (lean * .8, 0, 1.0), (lean * .9, 0, 1.06)], (.16, .155, .17, .15, .06), 16)]
    for y in (-1, 1): body += [tube([(0, .09 * y, .47), (.42, .11 * y, .49), (.45, .11 * y, .42), (.43, .11 * y, .06)], (.08, .07, .062, .05), 10), tube([(lean * .8, .19 * y, .99), (.14 + lean, .25 * y, .80), (.40, .15 * y, .80)], (.055, .045, .035), 10), box((.36, .11 * y - .045, 0), (.60, .11 * y + .045, .07))]
    skin = [ball(h, (.082, .11)), tube([h - (.05, 0, .14), h], .05, 10)] + [ball((.42, .14 * y, .80), .04, 6) for y in (-1, 1)]; return body, skin, [ball(h + (-.02, 0, .035), (.088, .10))]
def walker(s, name, path, cloth, skin='#c08a66', hair='#2a1c14', pace=1.75, scale=1., still=False):
    """Somebody who walks: path(t) gives place and heading. Body, two legs and two arms move apart."""
    g0 = len(s.groups); step = lambda t: 2 * math.pi * pace / 2 * (0.2 if still else t); at = lambda t: (lambda p, a: np.column_stack([np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]) * scale, (p[0], p[1], .012 * math.cos(2 * step(t)))]))(*path(t))
    s.groups.append(at)
    for y, q in ((-1, 0), (1, math.pi)): s.groups.append(lambda t, y=y, q=q: mul(at(t), rot((0, 1, 0), -.42 * math.sin(step(t) + q), (0, .09 * y, .92)))); s.groups.append(lambda t, y=y, q=q: mul(at(t), rot((0, 1, 0), .34 * math.sin(step(t) + q), (0, .2 * y, 1.40))))
    put(s, f'{name} body', [tube([(0, 0, .86), (0, 0, 1.05), (.01, 0, 1.28), (0, 0, 1.44), (0, 0, 1.50)], (.15, .15, .175, .13, .06), 18)], cloth, g0); put(s, f'{name} head', [ball((.02, 0, 1.66), (.085, .115)), tube([(0, 0, 1.46), (.01, 0, 1.6)], .05)], skin, g0); put(s, f'{name} hair', [ball((-.005, 0, 1.69), (.092, .105))], hair, g0)
    for k, y in enumerate((-1, 1)): put(s, f'{name} leg{k}', [tube([(0, .09 * y, .92), (.02, .09 * y, .5), (0, .09 * y, .06)], (.09, .06, .045), 12), box((-.07, .09 * y - .045, 0), (.17, .09 * y + .045, .08))], '#23262e', g0 + 1 + 2 * k); put(s, f'{name} arm{k}', [tube([(0, .2 * y, 1.40), (0, .23 * y, 1.12), (.05, .22 * y, .86)], (.055, .042, .035), 10)], cloth, g0 + 2 + 2 * k)


# ---- 1. the reading room
def room_parts():
    """What the author's own scene (perf/c11/unseen/1/reading_room) computes before it bakes its light: read from its script, with the library it draws by replaced by arrays over the scene's time, 60 a second."""
    src = open(f'{ROOT}/room.py').read(); a = src.index('for (colour, mirror), shapes in still.items():'); cam0, cam1 = src.index('KEYS = np.array('), src.index('eye = Camera('); T = np.arange(56 * 60 + 1) / 60
    X = types.SimpleNamespace(time=lambda: T, minimum=np.minimum, maximum=np.maximum, where=np.where, mod=np.mod, sin=np.sin, cos=np.cos, logical_and=np.logical_and, const=float); X.SampledTable = lambda a, b, y: types.SimpleNamespace(y=np.atleast_2d(np.asarray(y, float).T).T, a=a, b=b, dims=np.atleast_2d(np.asarray(y, float).T).T.shape[1]); X.sampled = lambda tab, f, j=0: np.interp(f, np.linspace(tab.a, tab.b, len(tab.y)), tab.y[:, j])
    core = types.ModuleType('palladion.core'); core.Camera = core.Light = core.Surface = object; pal = types.ModuleType('palladion'); pal.expr = X; pal.core = core; sys.modules.update({'palladion': pal, 'palladion.core': core})
    plain = "    m, n = (1, 1) if min(np.ravel(cell)) > .02 or True else (0, 0)\n"; src = re.sub(r"    m, n = max\(1, math.ceil\(lu / cu\)\).*\n", plain, src[:a]) + '\n' + src[cam0:src.index('x, y, z, yaw, tilt, view =')]  # flat pieces were cut finely to carry baked light: here they are two triangles
    d = {'__name__': 'room'}; exec(compile(src, 'room.py', 'exec'), d); [sys.modules.pop(k) for k in ('palladion', 'palladion.core')]; return d

def library(s, O, how):
    """27 desk lamps in a room of 13 by 28 metres. The five seconds begin at `START` of the author's fifty-six: the camera draws back as lamps go on."""
    d = room_parts(); START = float(os.environ.get('START', 14.)); at_ = lambda t: min(max((START + (4. if 'dim' in how else t)) * 60, 0), 56 * 60);  # @dim: all stands still but one lamp that goes out in a second
    val = lambda a, t: float(np.interp(at_(t), np.arange(56 * 60 + 1), a)); s.kind = 7; s.objs = []; rng = np.random.default_rng(8); C = d['COLOURS']; TOP, RIM = d['TOP'], d['RIM']
    path = d['path'];
    def cam(t): x, y, z, yaw, tilt, v = (np.interp(at_(t), np.arange(len(path)), path[:, k]) for k in range(6)); f = np.array([math.sin(yaw) * math.cos(tilt), math.cos(yaw) * math.cos(tilt), math.sin(tilt)]); r = nrm(np.cross(f, (0, 0, 1.))); return np.array([x, y, z]), r, np.cross(r, f), -f, float(v)
    s.cam = cam; ROUGH = {'floor': .30, 'table': .38, 'brass': .3, 'inlay': .3, 'brass lamp': .25, 'gold': .3, 'china': .2, 'tea': .1}; METAL = {'brass': 1., 'inlay': 1., 'brass lamp': 1., 'gold': 1.}
    for (name, _), shapes in d['still'].items():
        if name in ('glass', 'milk') or 'mirrored' in name: continue
        P, T, N, shade = d['join'](shapes); q = np.clip(np.round(shade[T].mean(1) * 4), 1, 5).astype(int)
        for k in np.unique(q): u, i = np.unique(T[q == k], return_inverse=True); put(s, f'{name} {k}', (P[u], i.reshape(-1, 3)), np.minimum(np.array(C[name]) * k / 4, .9), metal=METAL.get(name, 0.), rough=ROUGH.get(name, .7))
    s.L = []; shade_casts = 'shade' in how
    for i, (x, y) in enumerate(d['LAMPS']):
        a = math.pi / 2 if i == d['HERO'] else 0.; on = np.broadcast_to(np.asarray(d['burning'](i), float), 56 * 60 + 1); level = (lambda t: 1 - min(max(t, 0), 1)) if 'dim' in how and i == 11 else (lambda t, on=on: val(on, t)) if 'all' not in how else ON
        for part, colour, glow in (('glass', C['glass'], np.array((.10, .95, .34)) * 5), ('milk', C['milk'], np.array((1., .70, .40)) * 250)): p, t_, n_, _ = d['moved'](d['LAMP'][part], (x, y, TOP), a); put(s, f'{part}!{i}', (p, t_), colour, rough=.15 if part == 'glass' else .6, glow=glow)
        s.L.append(Ball((x, y, TOP + RIM + .02), 420, (1., .70, .40), .025, cone=None if shade_casts or 'globes' in how else (62, 80), clear=.03 if shade_casts else .13, level=level))
    sits = [i for i, (j, *_) in enumerate(d['seats']) if rng.random() < .34 and d['LAMPS'][j][1] > 3]; CLOTH = ('#3a4a63', '#6b3b34', '#4d5a45', '#75694f', '#50405c', '#2f3338', '#8a7f72'); SKIN = ('#c79274', '#8a5a3f', '#e0b092', '#6b4632'); HAIR = ('#2a1c14', '#4a3222', '#15120f', '#8a6a42', '#77706a')
    for i, (j, at, turn, now) in enumerate(d['seats']):
        c = d['CHAIR']; far = np.stack([np.broadcast_to(np.asarray(q, float), 56 * 60 + 1) for q in now], 1); a, b = int(START * 60), int((START + 5) * 60) + 2
        if i in sits: body, skin, hair = seated(rng); T = lambda L: [turned(q, turn, at) for q in L]; put(s, f'cloth{i}', T(body), CLOTH[rng.integers(7)]); put(s, f'skin{i}', T(skin), SKIN[rng.integers(4)], rough=.5); put(s, f'hair{i}', T(hair), HAIR[rng.integers(5)]); put(s, f'chair{i}', d['moved'](c, at, turn)[:2], '#57321d', rough=.45); continue
        p, t_ = d['moved'](c, (0, 0, 0), turn)[:2]
        if np.ptp(far[a:b], 0).max() > 1e-4 and len(s.groups) < 50: s.groups.append(lambda t, far=far: move([np.interp(at_(t), np.arange(56 * 60 + 1), far[:, k]) for k in range(3)])); put(s, f'chair{i}', (p, t_), '#57321d', len(s.groups) - 1, rough=.45)
        else: put(s, f'chair{i}', (p + far[a], t_), '#57321d', rough=.45)
    T_ = (lambda t: 4.) if 'dim' in how else (lambda t: t); walker(s, 'reader', lambda t: ((1.72, 13.5 - 1.2 * T_(t)), -math.pi / 2), '#7a4436', still='dim' in how); walker(s, 'keeper', lambda t: ((-1.75, 1.6 + 1.05 * T_(t)), math.pi / 2), '#31465e', skin='#8a5a3f', hair='#77706a', still='dim' in how)
    m = Sun((-.22, .86, .46), .6, .6, (.62, .75, 1.)); s.L.append(m); s.lamps = lambda t: s.L; s.ev = -math.log2(1.2) - float(os.environ.get('EV', 4.6)); s.bg = (.03, .045, .085); s.sky = np.array((.45, .6, 1.)) * .5; s.fill = np.array((1., .74, .5)) * 5.; s.reach = 1.5
    s.moon = m


# ---- 2. a street that ends at a harbour
def tree(at, h, rng):
    """Bare branches, thin at their ends."""
    L = []
    def grow(p, d, l, r, k):
        q = [np.asarray(p, float)]; m = 4
        for i in range(m): d = nrm(d + rng.normal(0, .13, 3) + (0, 0, .05)); q.append(q[-1] + d * l / m)
        L.append(tube(q, np.linspace(r, r * .62, m + 1), 8 if k < 2 else 5))
        if k < 4:
            for i in range(3 if k else 5): a = rng.uniform(.35, .95); s = nrm(np.cross(d, rng.normal(0, 1, 3))); grow(q[-1] if i < 2 else q[-2], d * math.cos(a) + s * math.sin(a), l * rng.uniform(.62, .8), r * .55, k + 1)
    grow(at, (0, 0, 1.), h * .34, h * .022, 0); return L
def cable(a, b, sag, r, n=14): a, b = np.asarray(a, float), np.asarray(b, float); u = np.linspace(0, 1, n)[:, None]; return tube(a + (b - a) * u - np.array([0, 0, 1.]) * sag * 4 * u * (1 - u), r, 5)
def car(s, name, color, g, at=None):
    """A car that faces +x, its middle at the origin."""
    side = np.array([(-2.1, .35), (-2.1, .82), (-1.75, .92), (-1.1, 1.38), (.35, 1.42), (1.05, .95), (1.95, .80), (2.15, .62), (2.15, .35)]); n = len(side); V = np.concatenate([np.column_stack([side[:, 0], np.full(n, y), side[:, 1]]) for y in (-.86, .86)]); V[[3, 4, 3 + n, 4 + n], 1] *= .80
    F = [t for i in range(n) for t in ((i, (i + 1) % n, i + n), ((i + 1) % n, (i + 1) % n + n, i + n))] + [t for i in range(1, n - 1) for t in ((0, i + 1, i), (n, n + i, n + i + 1))]; T = (lambda q: q) if at is None else (lambda q: turned(q, at[2], (at[0], at[1], 0)))
    put(s, f'{name} body', [T((V, np.array(F)))], color, g, rough=.25); put(s, f'{name} glass', [T(box((-.98, -.70, .98), (.32, .70, 1.33)))], '#0b0d10', g, rough=.1); put(s, f'{name} wheels', [T(tube([(x, y - .1, .33), (x, y + .1, .33)], .33, 20)) for x in (-1.35, 1.35) for y in (-.8, .8)], '#101010', g, rough=.8)

def street(s, O, how):
    """Some sixty lamps of very different reach: tall street lamps, lanterns, a cafe's string of bulbs, shop windows, signs, traffic lights, cars that drive. Posts, wires, railings and branches cast thin shadows."""
    s.kind = 8; s.objs = []; s.L = []; rng = np.random.default_rng(5); W = 5.2; SIDE = 9.0; LONG = (-12., 78.); lamp = s.L.append
    put(s, 'road', box((LONG[0], -W, -.2), (LONG[1], W, 0)), '#3b3c40', rough=.45); put(s, 'pavement', [box((LONG[0], y0, -.2), (LONG[1], y1, .14)) for y0, y1 in ((-SIDE, -W), (W, SIDE))], '#77736b', rough=.75); put(s, 'marks', [box((x, -.07, 0), (x + 2.2, .07, .004)) for x in np.arange(LONG[0], LONG[1], 5.)] + [box((22.4 + .8 * i - 1, -W + .4, 0), (22.8 + .8 * i - 1, W - .4, .004)) for i in range(5)], '#d8d6cd')
    WALL = ('#a3674f', '#c2a879', '#8b8f96', '#b5876a', '#6f7f77', '#cfc6b2', '#93584a')
    for sgn in (-1, 1):
        x = LONG[0]
        while x < LONG[1] - 4:
            w = rng.uniform(8, 13); h = rng.uniform(8.5, 14); y0, y1 = sorted((sgn * SIDE, sgn * (SIDE + 8))); c = WALL[rng.integers(7)]; put(s, f'house{sgn}{x:.0f}', box((x, y0, 0), (x + w - .02, y1, h)), c, rough=.85)
            def f(a, b, z0, z1, d0, d1): q = sorted((sgn * (SIDE - d0), sgn * (SIDE - d1))); return box((a, q[0], z0), (b, q[1], z1))
            n = int(w // 2.4); fr, gl, wa = [f(x, x + w - .02, h - .35, h, .28, 0), f(x, x + w - .02, 3.55, 3.8, .16, 0)], [], []
            for i in range(n):
                for z in np.arange(4.5, h - 1.8, 2.9): a = x + w * (i + .5) / n - .55; fr += [f(a - .1, a + 1.2, z - .12, z, .16, 0), f(a - .1, a, z, z + 1.6, .07, 0), f(a + 1.1, a + 1.2, z, z + 1.6, .07, 0), f(a - .1, a + 1.2, z + 1.6, z + 1.72, .10, 0), f(a + .52, a + .58, z, z + 1.6, .05, 0)]; (wa if rng.random() < .22 else gl).append(f(a, a + 1.1, z, z + 1.6, .01, 0))
            put(s, 'frames', fr, '#c9c3b5'); put(s, 'panes', gl, '#10141c', rough=.08)
            if wa: put(s, 'lit panes', wa, '#3a2c18', glow=np.array((1., .62, .28)) * rng.uniform(1.5, 5))
            x += w
    put(s, 'end', box((LONG[1], -40, 0), (LONG[1] + 1, 40, 5)), '#5b5f66')
    # tall lamps on both sides, one after the other
    for i, x in enumerate(np.arange(-6, 76, 11.5)):
        for sgn in (-1, 1): x_ = x + (5.7 if sgn > 0 else 0); y = sgn * (W + .5); put(s, 'posts', [tube([(x_, y, 0), (x_, y, 5.6), (x_, y - sgn * .3, 6.1), (x_, y - sgn * 1.6, 6.3)], (.08, .055, .05, .04), 10), box((x_ - .14, y - sgn * 1.75 - .28, 6.24), (x_ + .14, y - sgn * 1.75 + .28, 6.34))], '#2b2e33', metal=.6, rough=.45); lamp(Ball((x_, y - sgn * 1.75, 6.18), 5200 if i % 3 else 4200, (1., .72, .42) if (i + (sgn > 0)) % 4 else (1., .86, .70), .10, cone=(58, 78), clear=.02, level=(lambda t: .15 + .85 * (abs(math.sin(9 * t) * math.sin(23 * t)) > .25) if t < 2.4 else 1.) if (i, sgn) == (2, 1) else ON)); put(s, f'bowl!{len(s.L) - 1}', tube([(x_, y - sgn * 1.75, 6.20), (x_, y - sgn * 1.75, 6.24)], .13, 14), '#ffffff', cast=False, glow=(60, 44, 27))
    # the cafe: tables under a net of small bulbs
    X0, X1, Y0, Y1 = 8., 16.5, 5.6, 8.8; poles = [(X0, Y0), (X1, Y0), (X0, Y1), (X1, Y1), ((X0 + X1) / 2, Y0), ((X0 + X1) / 2, Y1)]; put(s, 'poles', [tube([(x, y, .1), (x, y, 3.0)], .025, 8) for x, y in poles], '#3a332b')
    for k, (a, b) in enumerate((((X0, Y0), ((X0 + X1) / 2, Y1)), (((X0 + X1) / 2, Y1), (X1, Y0)), ((X0, Y1), ((X0 + X1) / 2, Y0)), (((X0 + X1) / 2, Y0), (X1, Y1)))):
        put(s, 'string', cable((*a, 2.95), (*b, 2.95), .35, .006), '#15130f')
        for i in range(5): u = (i + .5) / 5; p = np.array([a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u, 2.95 - .35 * 4 * u * (1 - u) - .07]); lamp(Ball(p, 90, (1., .62, .30), .03, clear=.035, level=lambda t, q=k * 5 + i: .75 + .25 * math.sin(2.1 * t + 1.7 * q))); put(s, f'bulb!{len(s.L) - 1}', ball(p, .03, 6), '#ffffff', cast=False, glow=(190, 115, 55))
    for x, y in ((9.3, 6.5), (11.3, 7.9), (13.2, 6.4), (15.2, 7.7)):
        put(s, 'tables', [tube([(x, y, .84), (x, y, .87)], .42, 24), tube([(x, y, .14), (x, y, .84)], .03, 8), tube([(x, y, .14), (x, y, .17)], .22, 16), tube([(x + .1, y, .87), (x + .1, y, .97)], .035, 10), tube([(x - .16, y + .1, .87), (x - .16, y + .1, 1.09)], (.04, .018), 10)], '#6d6256', rough=.4)
        for a in (0, 2.2, 4.3)[:2 + int(rng.random() < .5)]:
            c = np.array([x + .62 * math.cos(a), y + .62 * math.sin(a)]); body, skin, hair = seated(rng); T = lambda L: [turned(q, a + math.pi, (*c, .14)) for q in L]; put(s, 'guest', T(body), ('#4b5a74', '#7a3f37', '#59624a', '#8b7a55')[rng.integers(4)]); put(s, 'guest skin', T(skin), ('#c79274', '#8a5a3f', '#e0b092')[rng.integers(3)], rough=.5); put(s, 'guest hair', T(hair), '#2a1c14'); put(s, 'stools', T([tube([(0, 0, .40), (0, 0, .44)], .2, 16)] + [tube([(.14 * math.cos(q), .14 * math.sin(q), .4), (.19 * math.cos(q), .19 * math.sin(q), 0)], .012, 6) for q in (0, 1.57, 3.14, 4.71)]), '#3a3a3c')
    # lanterns on walls, shop windows, signs
    for x, sgn in ((-3, 1), (5.5, -1), (19, 1), (27, -1), (33, 1), (41, -1), (47, 1), (58, -1)): p = np.array([x, sgn * (SIDE - .32), 2.75]); lamp(Ball(p, 650, (1., .66, .36), .07, clear=.12)); put(s, f'lantern!{len(s.L) - 1}', ball(p, .07, 8), '#ffffff', cast=False, glow=(75, 48, 26)); put(s, 'cages', [tube([p + (0, 0, .13), p + (0, 0, .22)], (.13, .02), 6), tube([p + (0, 0, .2), p + (0, sgn * .3, .26)], .012, 6)] + [tube([p + (.1 * math.cos(a), .1 * math.sin(a), -.13), p + (.12 * math.cos(a), .12 * math.sin(a), .13)], .006, 5) for a in np.arange(6) * math.pi / 3], '#1c1c1e')
    for x, sgn, c, lm in ((1, -1, (1., .86, .66), 5200), (12.2, 1, (1., .74, .46), 3000), (15.5, -1, (.82, .92, 1.), 6000), (36, -1, (1., .80, .55), 4200), (51, 1, (.80, 1., .88), 5000)): y = sgn * (SIDE - .06); lamp(Panel((x, y, 1.75), (0, -sgn, 0), (3.0, 1.9), lm, c, clear=.02)); put(s, f'shop!{len(s.L) - 1}', box((x - 1.5, y - .03, .8), (x + 1.5, y + .03, 2.7)), '#ffffff', cast=False, glow=np.array(c) * lm / 3000 * 6); put(s, 'mullions', [box((x + q - .03, y - .05 * sgn - .03, .8), (x + q + .03, y - .05 * sgn + .03, 2.7)) for q in (-1.5, -.5, .5, 1.5)], '#22201d'); put(s, 'wares', [box((x + q - .16, y - sgn * .42 - .12, .14), (x + q + .16, y - sgn * .42 + .12, .14 + h)) for q, h in ((-1.1, .7), (-.35, 1.0), (.5, .55), (1.15, .85))], '#8a5f3e')
    for x, sgn, c in ((20.5, -1, (1., .08, .22)), (30, 1, (.05, .75, 1.)), (44, -1, (.25, 1., .35))): y = sgn * (SIDE - .7); lamp(Panel((x - .06, y, 3.6), (-1, 0, 0), (.9, .5), 420, c, clear=.02, level=(lambda t: 1. if (t * 1.25) % 1 < .6 else .05) if x == 30 else ON)); put(s, f'sign!{len(s.L) - 1}', box((x - .05, y - .45, 3.35), (x, y + .45, 3.85)), '#ffffff', cast=False, glow=np.array(c) * 9); put(s, 'sign arms', [tube([(x, y, 3.9), (x, y + sgn * .7, 3.9)], .015, 6)], '#1c1c1e')
    # traffic lights that change
    clip = lambda v: min(max(v, 0.), 1.); LIGHT = (lambda t: clip((1.6 - t) * 12), lambda t: clip((t - 1.6) * 12) * clip((2.4 - t) * 12), lambda t: clip((t - 2.4) * 12))
    for k, (c, z) in enumerate((((1., .05, .03), 2.95), ((1., .55, .04), 2.67), ((.05, 1., .45), 2.39))): p = (21.0 - .17, -W - .35, z); lamp(Ball(p, 160, c, .09, axis=(-1, 0, 0), cone=(40, 75), clear=.02, level=LIGHT[k])); put(s, f'light!{len(s.L) - 1}', tube([(p[0] + .02, p[1], z), (p[0] - .005, p[1], z)], .09, 14), '#ffffff', cast=False, glow=np.array(c) * 40)
    put(s, 'signal', [box((20.85, -W - .47, 2.22), (21.1, -W - .23, 3.12)), tube([(21., -W - .35, .1), (21., -W - .35, 2.3)], .05, 10)], '#1a1b1d')
    # cars: two parked, two that drive with their lamps
    car(s, 'red', '#7d1f1c', 0, (3.4, -4.1, 0)); car(s, 'grey', '#5e6670', 0, (29.5, 4.1, math.pi)); s.follow = []
    for name, c, x0, y, v, a in (('blue', '#25446e', 44., 1.9, -7.0, math.pi), ('white', '#c9c9c4', -9., -1.9, 5.0, 0.)):
        g = len(s.groups); s.groups.append(lambda t, x0=x0, y=y, v=v, a=a: np.column_stack([rot((0, 0, 1), a)[:, :3], (x0 + v * t, y, 0)])); car(s, name, c, g)
        for q in (-.62, .62): s.follow.append((len(s.L), g, (2.17, q, .66), (1, 0, -.10))); lamp(Ball((0, 0, 0), 900, (.92, .96, 1.), .06, cone=(8, 30), clear=.02)); put(s, f'head!{len(s.L) - 1}', tube([(2.13, q, .66), (2.165, q, .66)], .08, 12), '#ffffff', g, cast=False, glow=(260, 270, 285))
        for q in (-.66, .66): s.follow.append((len(s.L), g, (-2.12, q, .72), (-1, 0, 0))); lamp(Ball((0, 0, 0), 45, (1., .04, .03), .05, cone=(50, 80), clear=.02)); put(s, f'tail!{len(s.L) - 1}', box((-2.115, q - .1, .66), (-2.10, q + .1, .76)), '#ffffff', g, cast=False, glow=(30, 1., .8))
    # thin things
    put(s, 'wires', [cable((x, -SIDE, 7.4), (x, SIDE, 7.4), .5, .008) for x in np.arange(-8, 76, 14)] + [cable((LONG[0], y, 6.9), (LONG[1], y, 6.9), .6, .011, 40) for y in (-1.6, 1.6)], '#101114'); rail = []
    for x in np.arange(23.5, 40, .14): rail.append(tube([(x, W + .15, .14), (x, W + .15, 1.02)], .008, 5))
    rail += [tube([(23.5, W + .15, z), (40, W + .15, z)], .02, 8) for z in (.2, 1.04)]; put(s, 'railing', rail, '#26282c', metal=.5, rough=.4)
    for x, y in ((2.2, 7.1), (18.6, -7.2), (32, 7.4), (46, -7.2)): put(s, 'trees', tree((x, y, .1), 6.6, rng), '#4a3a2c')
    walker(s, 'woman', lambda t: ((3.5 + 1.25 * t, 6.4), 0.), '#8a2f3f'); walker(s, 'man', lambda t: ((14.5 - 1.1 * t, -6.7), math.pi), '#2f4460', skin='#8a5a3f'); walker(s, 'crossing', lambda t: ((23.2, 4.4 - 1.15 * t), -math.pi / 2), '#58603f')
    def lamps(t):
        import copy
        L = list(s.L)
        for i, g, p, d in s.follow: m = s.groups[g](t); k = copy.copy(L[i]); k.at = m[:, :3] @ np.array(p, float) + m[:, 3]; k.w = nrm(m[:, :3] @ np.array(d, float)); k.u = nrm(np.cross(k.w, (0, 0, 1.))); k.v = np.cross(k.u, k.w); L[i] = k
        return L
    s.lamps = lamps; v0 = math.radians(38)
    def cam(t): e = np.array([-6.5 + 1.5 * t, -2.6 + .35 * t, 1.75 + .05 * t]); f = nrm(np.array([13., 1.9 - .1 * t, 2.25]) + (1.1 * t, 0, 0) - e); r = nrm(np.cross(f, (0, 0, 1.))); return e, r, np.cross(r, f), -f, v0
    s.cam = cam; s.ev = -math.log2(1.2) - float(os.environ.get('EV', 3.6)); s.bg = (.035, .05, .10); s.sky = np.array((.35, .5, 1.)) * .35; s.fill = np.array((1., .8, .6)) * .5; s.reach = 1.5


# ---- 3. the classroom at night, under its tubes
def classroom_night(s, O, how):
    s.s1_classroom(O); s.kind = 9; s.L = []; s.bg = (.02, .03, .07)
    for i, y in enumerate((-4.2, -2., .2, 2.4)):
        for j, x in enumerate((-2.1, 2.1)): lv = (lambda t: min(max((t - 1.) * 8, 0), 1) * (.35 + .65 * (abs(math.sin(31 * t)) > .3) if t < 1.8 else 1.)) if (i, j) == (3, 1) else (lambda t: min(max((3.4 - t) * 5, 0), 1)) if i == 0 else ON; p = (x, y, 2.86); s.L.append(Panel(p, (0, 0, -1), (.24, 1.45), 2900, (1., .95, .86), along=(0, 1, 0), clear=.01, level=lv)); put(s, f'tube!{len(s.L) - 1}', box((x - .12, y - .725, 2.865), (x + .12, y + .725, 2.885)), '#ffffff', cast=False, glow=(22, 21, 19))
    walker(s, 'teacher', lambda t: ((-.9 + .55 * t, 3.4), 0.), '#4b5a74', scale=.98); walker(s, 'pupil', lambda t: ((.05, 1.6 - .8 * t), -math.pi / 2), '#7a3f37', hair='#15120f', scale=.86)
    s.lamps = lambda t: s.L; s.ev = -math.log2(1.2) - float(os.environ.get('EV', 6.4)); s.sky = np.array((.4, .55, 1.)) * .3; s.fill = np.array((1., .93, .84)) * 38.; s.reach = 1.2


# ---- 4. a shot by an author who knew nothing of this: a bicycle's hub gear under eight suns
def hub_gear(s, O, how):
    """hub_gear@FRAME: one frame of perf/c11/unseen/1/hub_gear, all in its place (hub_gear.py writes the parts)."""
    d = np.load(f'{ROOT}/mesh/hub{how}.npz'); s.kind = 10; s.objs = []; c = d['cam']; s.cam = lambda t: (c[0], c[1], c[2], c[3], float(d['fov'])); s.L = []
    for i in range(sum(k[0] == 'v' for k in d.files)): m = d[f'm{i}']; put(s, f'part{i}', (d[f'v{i}'].astype(float), d[f't{i}']), tuple(m[:3]), metal=float(m[3]), rough=float(m[4]))
    for q in d['suns']: s.L.append(Sun(q[:3], .53, 1., q[3:6] * q[6]))
    s.lamps = lambda t: s.L; s.ev = float(os.environ.get('EV', 0.)); s.bg = (.0024, .003, .005); s.sky = d['sky'][:3] * d['sky'][3]; s.fill = s.sky * .5; s.reach = 8.
