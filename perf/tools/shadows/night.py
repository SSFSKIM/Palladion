"""Scenes lit by many local lamps: a reading room with 27 desk lamps, a street with some 60, the classroom under its tubes. In lumens, lux and metres; the camera's exposure is the engine's, 1 / (1.2 x 2^EV100)."""
import math, os, re, sys, types
import numpy as np
from scenes import ROOT, Sun, nrm, hexlin, move, rot, mul

ON = lambda t: 1.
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
    q = float(L.level(t)); return [*L.at, L.kind, *L.u, L.half[0], *L.v, L.half[1], *L.w, 0, *L.rim, math.sqrt(L.most * q * x / (math.pi * eps)) if eps else 0, L.clear, *(L.E * q), 0, 0, 0, 0, q]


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
def join(L): n = np.cumsum([0] + [len(v) for v, _ in L]); return np.concatenate([v for v, _ in L]), np.concatenate([f + k for (_, f), k in zip(L, n)])
def put(s, name, shapes, color, g=0, cast=True, metal=0., rough=.7, glow=(0, 0, 0)):
    V, F = join(shapes) if isinstance(shapes, list) else shapes; s.objs.append(((name, np.asarray(V, float), np.asarray(F, np.int64), hexlin(color) if isinstance(color, str) else tuple(color), metal, rough, 1, tuple(glow), False), g, cast))
def turned(shape, a, at=(0, 0, 0)): c, d = math.cos(a), math.sin(a); return shape[0] @ np.array([[c, d, 0], [-d, c, 0], [0, 0, 1]]) + at, shape[1]
def seated(rng):
    """A reader who sits at the origin and faces +x, over a book half a metre before: clothes, skin, hair."""
    k = rng.uniform(.95, 1.06); lean = rng.uniform(.05, .16); h = np.array([.10 + lean, 0, 1.16 * k]); body = [tube([(0, 0, .44), (-.03, 0, .60), (lean * .4, 0, .82), (lean * .8, 0, 1.0), (lean * .9, 0, 1.06)], (.16, .155, .17, .15, .06), 16)]
    for y in (-1, 1): body += [tube([(0, .09 * y, .47), (.42, .11 * y, .49), (.45, .11 * y, .42), (.43, .11 * y, .06)], (.08, .07, .062, .05), 10), tube([(lean * .8, .19 * y, .99), (.14 + lean, .25 * y, .80), (.40, .15 * y, .80)], (.055, .045, .035), 10), box((.36, .11 * y - .045, 0), (.60, .11 * y + .045, .07))]
    skin = [ball(h, (.082, .11)), tube([h - (.05, 0, .14), h], .05, 10)] + [ball((.42, .14 * y, .80), .04, 6) for y in (-1, 1)]; return body, skin, [ball(h + (-.02, 0, .035), (.088, .10))]
def walker(s, name, path, cloth, skin='#c08a66', hair='#2a1c14', pace=1.75, scale=1.):
    """Somebody who walks: path(t) gives place and heading. Body, two legs and two arms move apart."""
    g0 = len(s.groups); step = lambda t: 2 * math.pi * pace / 2 * t; at = lambda t: (lambda p, a: np.column_stack([np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]) * scale, (p[0], p[1], .012 * math.cos(2 * step(t)))]))(*path(t))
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
    d = room_parts(); START = float(os.environ.get('START', 14.)); at_ = lambda t: min(max((START + t) * 60, 0), 56 * 60); val = lambda a, t: float(np.interp(at_(t), np.arange(56 * 60 + 1), a)); s.kind = 7; s.objs = []; rng = np.random.default_rng(8); C = d['COLOURS']; TOP, RIM = d['TOP'], d['RIM']
    path = d['path'];
    def cam(t): x, y, z, yaw, tilt, v = (np.interp(at_(t), np.arange(len(path)), path[:, k]) for k in range(6)); f = np.array([math.sin(yaw) * math.cos(tilt), math.cos(yaw) * math.cos(tilt), math.sin(tilt)]); r = nrm(np.cross(f, (0, 0, 1.))); return np.array([x, y, z]), r, np.cross(r, f), -f, float(v)
    s.cam = cam; ROUGH = {'floor': .30, 'table': .38, 'brass': .3, 'inlay': .3, 'brass lamp': .25, 'gold': .3, 'china': .2, 'tea': .1}; METAL = {'brass': 1., 'inlay': 1., 'brass lamp': 1., 'gold': 1.}
    for (name, _), shapes in d['still'].items():
        if name in ('glass', 'milk') or 'mirrored' in name: continue
        P, T, N, shade = d['join'](shapes); q = np.clip(np.round(shade[T].mean(1) * 4), 1, 5).astype(int)
        for k in np.unique(q): u, i = np.unique(T[q == k], return_inverse=True); put(s, f'{name} {k}', (P[u], i.reshape(-1, 3)), np.minimum(np.array(C[name]) * k / 4, .9), metal=METAL.get(name, 0.), rough=ROUGH.get(name, .7))
    s.L = []; shade_casts = 'shade' in how
    for i, (x, y) in enumerate(d['LAMPS']):
        a = math.pi / 2 if i == d['HERO'] else 0.; on = np.broadcast_to(np.asarray(d['burning'](i), float), 56 * 60 + 1); level = (lambda t, on=on: val(on, t)) if 'all' not in how else ON
        for part, colour, glow in (('glass', C['glass'], np.array((.10, .95, .34)) * 5), ('milk', C['milk'], np.array((1., .70, .40)) * 250)): p, t_, n_, _ = d['moved'](d['LAMP'][part], (x, y, TOP), a); put(s, f'{part}!{i}', (p, t_), colour, rough=.15 if part == 'glass' else .6, glow=glow)
        s.L.append(Ball((x, y, TOP + RIM + .02), 420, (1., .70, .40), .025, cone=None if shade_casts or 'globes' in how else (62, 80), clear=.03 if shade_casts else .13, level=level))
    sits = [i for i, (j, *_) in enumerate(d['seats']) if rng.random() < .34 and d['LAMPS'][j][1] > 3]; CLOTH = ('#3a4a63', '#6b3b34', '#4d5a45', '#75694f', '#50405c', '#2f3338', '#8a7f72'); SKIN = ('#c79274', '#8a5a3f', '#e0b092', '#6b4632'); HAIR = ('#2a1c14', '#4a3222', '#15120f', '#8a6a42', '#77706a')
    for i, (j, at, turn, now) in enumerate(d['seats']):
        c = d['CHAIR']; far = np.stack([np.broadcast_to(np.asarray(q, float), 56 * 60 + 1) for q in now], 1); a, b = int(START * 60), int((START + 5) * 60) + 2
        if i in sits: body, skin, hair = seated(rng); T = lambda L: [turned(q, turn, at) for q in L]; put(s, f'cloth{i}', T(body), CLOTH[rng.integers(7)]); put(s, f'skin{i}', T(skin), SKIN[rng.integers(4)], rough=.5); put(s, f'hair{i}', T(hair), HAIR[rng.integers(5)]); put(s, f'chair{i}', d['moved'](c, at, turn)[:2], '#57321d', rough=.45); continue
        p, t_ = d['moved'](c, (0, 0, 0), turn)[:2]
        if np.ptp(far[a:b], 0).max() > 1e-4 and len(s.groups) < 50: s.groups.append(lambda t, far=far: move([np.interp(at_(t), np.arange(56 * 60 + 1), far[:, k]) for k in range(3)])); put(s, f'chair{i}', (p, t_), '#57321d', len(s.groups) - 1, rough=.45)
        else: put(s, f'chair{i}', (p + far[a], t_), '#57321d', rough=.45)
    walker(s, 'reader', lambda t: ((1.72, 13.5 - 1.2 * t), -math.pi / 2), '#7a4436'); walker(s, 'keeper', lambda t: ((-1.75, 1.6 + 1.05 * t), math.pi / 2), '#31465e', skin='#8a5a3f', hair='#77706a')
    m = Sun((-.22, .86, .46), .6, .6, (.62, .75, 1.)); s.L.append(m); s.lamps = lambda t: s.L; s.ev = -math.log2(1.2) - float(os.environ.get('EV', 4.6)); s.bg = (.03, .045, .085); s.sky = np.array((.45, .6, 1.)) * .5; s.fill = np.array((1., .74, .5)) * 5.; s.reach = 1.5
    s.moon = m
