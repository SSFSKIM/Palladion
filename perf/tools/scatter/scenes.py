"""The test scenes of the scatter study: closed meshes with a medium inside, thin sheets, lamps, a camera, motion. Metres and seconds."""
import json, math, os
import numpy as np
ROOT = os.path.expanduser(os.environ.get('SCATTER_ROOT', '~/3d-scatter'))
nrm = lambda v: np.asarray(v, float) / np.linalg.norm(v)


class Thing:
    """V: points at rest; at(t): points now (None: they stay). medium: mean free path by colour (m) and g; its albedo follows from the colour. sheet: how much of the light passes, by colour."""
    def __init__(s, name, V, F, color, rough=.5, spec=.04, mfp=None, g=0., N=None, uv=None, tex=None, at=None, sheet=None, inner=None, glow=None, bump=0., same=None, pose=None):
        s.name, s.V, s.F, s.color, s.rough, s.spec, s.mfp, s.g, s.uv, s.tex, s.at, s.sheet, s.inner, s.glow, s.bump = name, np.asarray(V, float), np.asarray(F, np.int64), color, rough, spec, mfp, g, uv, tex, at, sheet, inner, glow, bump; s.same, s.pose = same, pose  # same: the thing whose shape this one is a copy of, set by pose (turn, move)
        s.N = smooth(s.V, s.F) if N is None else N


class Lamp:
    """rect: at, look, size, radiance; ball: at, radius, candela (even all round); sun: direction to it, angle, illuminance."""
    def __init__(s, kind, E, at=(0, 0, 0), look=(0, 0, 0), size=(0, 0), radius=0., to=(0, 0, 1), angle=.5):
        s.kind, s.E = kind, np.asarray(E, float); s.at = np.asarray(at, float)
        w = -nrm(to) if kind == 'sun' else nrm(np.asarray(look, float) - s.at) if kind == 'rect' else np.array([0, 0, 1.]); u = nrm(np.cross(w, (0, 0, 1.) if abs(w[2]) < .99 else (1., 0, 0))); s.w, s.u, s.v = w, u, np.cross(u, w)
        s.half = (radius, radius) if kind == 'ball' else (math.tan(math.radians(angle / 2)),) * 2 if kind == 'sun' else (size[0] / 2, size[1] / 2)
    def row(s): return [*s.at, dict(rect=0, sun=1, ball=2)[s.kind], *s.u, s.half[0], *s.v, s.half[1], *s.w, 0, *s.E, 0]


def albedo_of(c, g=0.): c = np.clip(np.asarray(c, float), 0, .999); s = 4.09712 + 4.20863 * c - np.sqrt(9.59217 + 41.6808 * c + 17.7126 * c * c); return (1 - s * s) / (1 - g * s * s)
def smooth(V, F):
    k, i = np.unique(np.round(V, 9), axis=0, return_inverse=True); i = i.reshape(-1); f = i[F]; n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); m = np.zeros((len(k), 3))
    for c in range(3): np.add.at(m, f[:, c], n)
    m /= np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-30); return m[i]
def flat(V, F, crease=35.):
    """Corners split where faces meet at more than the crease."""
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); a = np.linalg.norm(n, axis=1); u = n / np.maximum(a, 1e-30)[:, None]; k = np.unique(np.round(V, 9), axis=0, return_inverse=True)[1].reshape(-1); at = [[] for _ in range(k.max() + 1)]
    for f, t in enumerate(k[F]): [at[c].append(f) for c in t]
    c = math.cos(math.radians(crease)); P = V[F].reshape(-1, 3); N = np.zeros_like(P)
    for f, t in enumerate(k[F]):
        for q in range(3): g = np.array(at[t[q]]); g = g[u[g] @ u[f] > c]; N[f * 3 + q] = nrm(n[g].sum(0)) if len(g) else u[f]
    return P, np.arange(len(P)).reshape(-1, 3), N
def obj(name):
    p = f'{ROOT}/mesh/{name}'
    if not os.path.exists(p + '.npz'):
        V, F = [], []
        for l in open(p + '.obj'):
            q = l.split()
            if q and q[0] == 'v': V.append([float(x) for x in q[1:4]])
            if q and q[0] == 'f': F.append([int(x.split('/')[0]) - 1 for x in q[1:4]])
        np.savez(p + '.npz', V=np.array(V), F=np.array(F))
    z = np.load(p + '.npz'); return z['V'], z['F']
def rot(axis, a, c=(0, 0, 0)):
    x, y, z = nrm(axis); K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]]); R = np.eye(3) + math.sin(a) * K + (1 - math.cos(a)) * K @ K; c = np.asarray(c, float); return R, c - R @ c
def box(lo, hi):
    q = np.array([[x, y, z] for x in (0, 1) for y in (0, 1) for z in (0, 1)], float) * (np.asarray(hi, float) - lo) + lo; return q, np.array([(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)])
def roundbox(lo, hi, r, n=6, m=24):
    """A box with rounded edges, closed: a cube's grid pushed onto the rounded shape."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float); c, h = (lo + hi) / 2, (hi - lo) / 2; g = np.r_[-1 + np.linspace(0, 1, n + 1)[:-1] * 0, 0]; V, F = [], []
    s = np.concatenate([-1 + (1 - np.cos(np.linspace(0, math.pi / 2, n + 1))) * 0 + 0 * np.linspace(0, 1, n + 1)]); k = n * 2 + m; t = np.linspace(0, 1, n + 1)
    for ax in range(3):
        a, b = (ax + 1) % 3, (ax + 2) % 3
        def line(q): inner = h[q] - r; e = np.tan((t - 1) * math.pi / 4); return np.concatenate([-inner + r * e, np.linspace(-inner, inner, m + 1)[1:-1], inner - r * e[::-1]])
        A, B = line(a), line(b)
        for sg in (-1, 1):
            X, Y = np.meshgrid(A, B, indexing='ij'); p = np.zeros((X.size, 3)); p[:, a], p[:, b], p[:, ax] = X.ravel(), Y.ravel(), sg * h[ax]; q = np.clip(p, -(h - r), h - r); d = p - q; p = q + d / np.linalg.norm(d, axis=1, keepdims=True) * r
            i, j = np.meshgrid(np.arange(len(A) - 1), np.arange(len(B) - 1), indexing='ij'); o = (i * len(B) + j).ravel(); w = len(B); f = np.concatenate([np.stack([o, o + w, o + w + 1], 1), np.stack([o, o + w + 1, o + 1], 1)]); f = f if sg > 0 else f[:, ::-1]; F.append(f + sum(map(len, V))); V.append(p + c)
    return np.concatenate(V), np.concatenate(F)
def lathe(prof, n, wob=None):
    """Closed at both ends on the axis. wob(angle, i): a change of radius and height."""
    a = np.arange(n) * 2 * math.pi / n; V = [[0, 0, prof[0][1]]]
    for i, (r, z) in enumerate(prof[1:-1]): dr, dz = wob(a, i + 1, r, z) if wob else (0 * a, 0 * a); V += np.stack([(r + dr) * np.cos(a), (r + dr) * np.sin(a), z + dz], 1).tolist()
    V.append([0, 0, prof[-1][1]]); F = []; m = len(prof) - 2; j = np.arange(n); k = (j + 1) % n
    F.append(np.stack([0 * j, 1 + k, 1 + j], 1)); F += [f for i in range(m - 1) for f in (np.stack([1 + i * n + j, 1 + i * n + k, 1 + (i + 1) * n + k], 1), np.stack([1 + i * n + j, 1 + (i + 1) * n + k, 1 + (i + 1) * n + j], 1))]; F.append(np.stack([1 + (m - 1) * n + j, 1 + (m - 1) * n + k, 0 * j + len(V) - 1], 1)); return np.array(V), np.concatenate(F)
def rods(P, r, sides=3):
    """Strands (n, points, 3) with radii as tubes."""
    n, m, _ = P.shape; t = np.gradient(P, axis=1); t /= np.maximum(np.linalg.norm(t, axis=2, keepdims=True), 1e-12); u = np.cross(t, (.31, .17, .93)); u /= np.maximum(np.linalg.norm(u, axis=2, keepdims=True), 1e-12); v = np.cross(t, u); a = np.arange(sides) * 2 * math.pi / sides
    V = P[:, :, None] + (np.cos(a)[:, None] * u[:, :, None] + np.sin(a)[:, None] * v[:, :, None]) * r[:, :, None, None]; N = (V - P[:, :, None]); N /= np.maximum(np.linalg.norm(N, axis=3, keepdims=True), 1e-12)
    s, i, k = np.meshgrid(np.arange(n), np.arange(m - 1), np.arange(sides), indexing='ij'); b = (s * m * sides + i * sides + k).ravel(); c = (s * m * sides + i * sides + (k + 1) % sides).ravel(); F = np.concatenate([np.stack([b, c, c + sides], 1), np.stack([b, c + sides, b + sides], 1)]); return V.reshape(-1, 3), F, N.reshape(-1, 3)
def grid_noise(shape, seed, cells):
    from scipy.ndimage import zoom
    r = np.random.default_rng(seed).normal(size=(cells + 3,) * len(shape)); return zoom(r, [s / (cells + 3) for s in shape], order=3)[tuple(slice(0, s) for s in shape)]


class Scene:
    """things, lamps(t), cam(t) = eye, look, vertical angle; sky: radiance above and below; ev."""
    def __init__(s, name):
        name, _, s.how = name.partition('@'); s.name = name; s.tex = []; s.sky = ((0, 0, 0), (0, 0, 0)); s.ev = 0.; s.fps = 24; s.bg = (0, 0, 0); s.dur = 2.; getattr(s, name)()
    def camera(s, t):
        e, l, v = s.cam(t); e, l = np.asarray(e, float), np.asarray(l, float); b = nrm(e - l); r = nrm(np.cross((0, 0, 1.), b)); return e, r, np.cross(b, r), b, math.radians(v)
    def orbit(s, eye, look, deg, v):
        def cam(t): a = math.radians(deg) * (t / s.dur - .5); d = np.asarray(eye, float) - look; c, q = math.cos(a), math.sin(a); return np.array([c * d[0] - q * d[1], q * d[0] + c * d[1], d[2]]) + look, look, v
        s.cam = cam

    def candle(s):
        """Wax lit by its own flame from above and inside its rim, a cool window from the left, a short unlit candle before it."""
        H, R = .085, .021; k = lambda a, seed, m: sum(np.cos(a * q + 7.1 * q * seed) / q for q in range(1, m))
        prof = [(0, 0), (.6 * R, 0), (R * .97, 0), (R, .0008)] + [(R, z) for z in np.linspace(.002, H - .002, 90)] + [(R * .985, H - .0006), (R * .93, H), (R * .87, H - .0008), (R * .82, H - .004), (R * .74, H - .0075), (R * .55, H - .0095), (R * .3, H - .0102), (R * .12, H - .0104), (0, H - .0104)]
        def wob(a, i, r, z):
            top = np.clip((z - H * .75) / (H * .25), 0, 1); rim = .0022 * k(a, 1.3, 5) * top**2; dr = .0004 * k(a, 2.1, 6) * (r > .9 * R); x = np.zeros_like(a)
            for c, w, l, d in ((.6, .16, .055, .0032), (2.4, .13, .036, .0026), (3.9, .2, .068, .0035), (5.3, .11, .02, .0022)):  # wax that ran down
                q = np.abs((a - c + math.pi) % (2 * math.pi) - math.pi); end = H - l; body = np.clip((z - end) / .004, 0, 1); drop = np.exp(-((z - end - .002) / .0035)**2); x += d * np.exp(-(q / w)**2) * (.65 * body**.5 + .6 * drop) * (r > .9 * R) * min(1, z / .002)
            return dr + x, rim * (r > .7 * R)
        V, F = lathe(prof, 256, wob); wax = dict(color=(.93, .80, .58), rough=.32, mfp=(.0045, .0026, .0014)); s.things = [Thing('candle', V, F, **wax)]
        V2, F2 = lathe([(0, 0), (.6 * .017, 0), (.0165, 0), (.017, .001)] + [(.017, z) for z in np.linspace(.002, .028, 24)] + [(.0165, .0295), (.0155, .0300), (.013, .0296), (.008, .0288), (.004, .0286), (0, .0286)], 160, lambda a, i, r, z: (.0003 * k(a, 3.3, 5) * (r > .015), .0006 * k(a, 4.1, 4) * (z > .025)))
        s.things.append(Thing('stub', V2 + (-.052, -.022, 0), F2, **wax)); w, f, n = rods(np.array([[(0, 0, H - .013), (.0004, 0, H - .006), (.001, .0003, H - .001), (.0022, .0006, H + .0022)]]), np.full((1, 4), .0007), 8); s.things.append(Thing('wick', w, f, (.02, .015, .012), N=n))
        w, f, n = rods(np.array([[(-.052, -.022, .026), (-.052, -.022, .031), (-.0515, -.0218, .034)]]), np.full((1, 3), .0007), 8); s.things.append(Thing('wick2', w, f, (.05, .04, .03), N=n))
        V3, F3 = box((-.6, -.5, -.02), (.6, .6, 0)); s.things.append(Thing('table', *flat(V3, F3)[:2], (.16, .085, .045), rough=.4, N=flat(V3, F3)[2])); V4, F4 = box((-.6, .45, -.02), (.6, .5, .6)); s.things.append(Thing('wall', *flat(V4, F4)[:2], (.20, .17, .15), rough=.8, N=flat(V4, F4)[2]))
        def lamps(t): f = 1 + .12 * math.sin(9 * t) + .06 * math.sin(23.1 * t + 1); return [Lamp('ball', np.array((1., .50, .17)) * .36 * f, at=(.0022 + .0016 * math.sin(3.1 * t), .0006 + .0012 * math.sin(4.3 * t + 1), H + .0165 + .001 * math.sin(5 * t)), radius=.0045), Lamp('rect', np.array((.35, .55, 1.)) * 5., at=(-.5, -.25, .32), look=(0, 0, .05), size=(.25, .4))]
        s.lamps = lamps; s.sky = ((.010, .014, .024), (.006, .004, .003)); s.ev = -2.7; s.orbit((.05, -.25, .135), (-.017, 0, .046), 24, 27)

    def melt(s):
        """The candle sinks to half its height within the scene and grows as much thicker: as large a change of shape as points alone can make."""
        s.candle(); c = s.things[0]; V = c.V; H = V[:, 2].max(); L = s.lamps; k = lambda t: 1 - .5 * min(max(t / 2, 0), 1)
        def at(t): q = k(t); P = V.copy(); P[:, 2] *= q; P[:, :2] *= 1 / math.sqrt(q); return P
        c.at = at; w = s.things[2]; W = w.V; w.at = lambda t: W + (0, 0, H * (k(t) - 1))
        def lamps(t): a = L(t); a[0].at = a[0].at + (0, 0, H * (k(t) - 1)); return a
        s.lamps = lamps
    # ---- the apprentice (Rain, Blender Studio, CC-BY): head, hands, curls, from the film shot's own arrays
    def rain(s, head=True, hair=True):
        z = s.z = np.load(f'{ROOT}/mesh/rain.npz'); T = np.arange(100, 151); s.fps = 24; s.dur = 2.; fr = lambda t: 100 + min(max(t, 0), 2.08) * 24
        def moving(key):
            def at(t): f = fr(t); a = int(min(math.floor(f), 149)); u = f - a; return z[f'{key}.v{a}'] * (1 - u) + z[f'{key}.v{a + 1}'] * u if f'{key}.v{a}' in z.files else z[f'{key}.v126']
            return at
        skin = dict(rough=.46, spec=.035, mfp=(.0055, .002035, .001045)); s.things = []
        for k, tex in (('head', 0), ('body', 1)):
            if k == 'head' and not head: continue
            uv = z[k + '.uv'].astype(float).copy(); V = z[k + '.v100'].astype(float); s.tex.append(z['tex.' + k])
            if k == 'body': uv[:, 0] -= math.floor(uv[:, 0].min() + 1e-3); uv[:, 0] /= 2
            s.things.append(Thing(k, V, z[k + '.f'], (.40, .19, .11), N=z[k + '.n100'].astype(float), uv=uv, tex=len(s.tex) - 1, at=moving(k), **skin))
        if head:
            s.tex.append(z['tex.eyes']); s.things.append(Thing('eyes', z['eyes.v100'], z['eyes.f'], (.5, .5, .5), rough=.12, uv=z['eyes.uv'], tex=len(s.tex) - 1, at=moving('eyes')))
            cloth = lambda k, c: s.things.append(Thing(k, z[k + '.v126'], z[k + '.f'], c, rough=.85)); cloth('shirt', (.42, .34, .245)); cloth('scarf', (.05, .11, .19))
        if hair:
            L = [k[:-2] for k in z.files if k.startswith(('lock', 'brow')) and k.endswith('.r')]
            def strands(t): f = fr(t); a = int(min(math.floor(f), 149)); u = f - a; R = [rods(z[f'{k}.P{a}'].astype(float) * (1 - u) + z[f'{k}.P{a + 1}'] * u, z[k + '.r'].astype(float) * (1. if k[0] == 'b' else 1.25)) for k in L]; return R
            R = strands(0.); n = np.cumsum([0] + [len(r[0]) for r in R]); s.things.append(Thing('curls', np.concatenate([r[0] for r in R]), np.concatenate([r[1] + o for r, o in zip(R, n)]), (.022, .013, .009), rough=.35, spec=.03, N=np.concatenate([r[2] for r in R]), at=lambda t: np.concatenate([r[0] for r in strands(t)])))
            H = [(z[k + '.P'][::q].astype(float), z[k + '.r'][::q].astype(float) * g) for k, q, g in (('combed', 2, 1.5), ('knot', 2, 1.5))]; R = [rods(*h) for h in H]; n = np.cumsum([0] + [len(r[0]) for r in R]); HV = np.concatenate([r[0] for r in R]); rt, hm = z['rt'], z['headm']
            def hairat(t):
                f = fr(t); m = np.array([np.interp(f, rt, hm[:, c]) for c in range(hm.shape[1])]); x, y, zz, w = m[3:7] / np.linalg.norm(m[3:7]); M = np.array([[1 - 2 * (y * y + zz * zz), 2 * (x * y - w * zz), 2 * (x * zz + w * y)], [2 * (x * y + w * zz), 1 - 2 * (x * x + zz * zz), 2 * (y * zz - w * x)], [2 * (x * zz - w * y), 2 * (y * zz + w * x), 1 - 2 * (x * x + y * y)]]); return (HV * m[7:10]) @ M.T + m[:3]
            s.things.append(Thing('hair', hairat(0.), np.concatenate([r[1] + o for r, o in zip(R, n)]), (.022, .013, .009), rough=.4, spec=.02, N=smooth(HV, np.concatenate([r[1] + o for r, o in zip(R, n)])), at=hairat))
        def lamp(name, t, kind, scale, **k):
            l = z['lamp:' + name]; f = fr(t); m = np.array([np.interp(f, z['rt'], l[:, c]) for c in range(11)]); x, y, q, w = m[3:7] / np.linalg.norm(m[3:7]); d = -np.array([2 * (x * q + w * y), 2 * (y * q - w * x), 1 - 2 * (x * x + y * y)]); c = next(j for j in json.loads(str(z['lamps'])) if j['name'] == name)
            if kind == 'ball': return Lamp('ball', np.array(c['color']) * m[10] / (4 * math.pi**2) * scale, at=m[:3], radius=k.get('radius', c['radius']))
            return Lamp('rect', np.array(c['color']) * m[10] / (math.pi * c['size'][0] * max(c['size'][1], c['size'][0] if c['size'][1] == 0 else 0)) * scale, at=m[:3], look=m[:3] + d, size=(c['size'][0], c['size'][1] or c['size'][0]))
        s.lamp = lamp
        def shotcam(t): f = fr(t); m = np.array([np.interp(f, z['rt'], z['cam'][:, c]) for c in range(10)]); x, y, q, w = m[3:7] / np.linalg.norm(m[3:7]); return m[:3], -np.array([2 * (x * q + w * y), 2 * (y * q - w * x), 1 - 2 * (x * x + y * y)]), m[7]
        s.shotcam = shotcam
    def face(s):
        """The shot itself, closer: her face by candle, curls' shadows on her forehead, a cold window behind."""
        s.rain(); s.lamps = lambda t: [s.lamp('candle', t, 'ball', 1.), s.lamp('brass-back', t, 'rect', 1.), s.lamp('skylight', t, 'rect', .8), s.lamp('moon-rim', t, 'rect', .5)]
        def cam(t): e, d, f = s.shotcam(t); look = s.z['head.v126'].mean(0) + (.012, 0, .01); return e + (look - e) * .30, look + .004 * math.sin(t) * np.array((1, 0, 0)), 20.5
        s.cam = cam; s.sky = ((.006, .008, .014), (.004, .003, .002)); s.ev = 2.3
    def mouth(s):
        """Her mouth stands open in the dark, a lamp beside the cheek and behind the lips: what is seen in the mouth and the nostrils came through the flesh. mouth@shut: at rest the lips are closed."""
        from scipy.sparse import coo_matrix, diags; from scipy.sparse.linalg import spsolve
        s.rain(hair=False); h = s.things[0]; V, F = h.V, h.F; k = np.unique(np.round(V, 6), axis=0, return_index=True, return_inverse=True); at, k = k[1], k[2].reshape(-1); P = V[at]; f = k[F]; n = len(at); e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]); A = coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (n, n)).tocsr(); A = ((A + A.T) > 0).astype(float)
        jaw = (np.abs(P[:, 0] - .036) < .030) & (P[:, 1] < -.262) & (P[:, 2] < .152) & (P[:, 2] > .125); still = (P[:, 2] > .186) | (P[:, 1] > -.19) | (P[:, 2] < .100); fix = jaw | still; free = np.flatnonzero(~fix); L = (diags(np.asarray(A.sum(1)).ravel()) - A).tocsr(); w = jaw.astype(float); w[free] = spsolve(L[free][:, free].tocsc(), -(L[free][:, np.flatnonzero(jaw)] @ np.ones(jaw.sum()))); w = w[k]  # the skin's own smooth passage from the jaw to the head: along the surface, so the lips part
        def open_(a): R, c = rot((1, 0, 0), a, (0, -.205, .200)); return V + w[:, None] * (V @ R.T + c - V)
        big = math.radians(17); h.at = lambda t: open_(big * (.80 + .20 * math.sin(3 * t))); h.V = V if 'shut' in s.how else open_(big * .8); h.N = smooth(h.V, h.F); s.things = [q for q in s.things if q.name in ('head', 'eyes')]; s.things[1].at = None; s.things[1].V = s.z['eyes.v100'].astype(float)
        s.lamps = lambda t: [Lamp('ball', np.array((1., .62, .30)) * .022, at=(.142 + .006 * math.sin(2 * t), -.272, .158), radius=.006), Lamp('rect', np.array((.35, .5, 1.)) * .02, at=(-.4, -.6, .5), look=(.04, -.3, .17), size=(.3, .3))]; s.sky = ((.0008, .001, .0016), (.0004, .0003, .0002)); s.bg = (.0004, .0005, .0008); s.ev = 2.2; c = np.array((.040, -.300, .160)); s.cam = lambda t: (c + (.03 - .02 * t, -.23, -.006), c, 20)
    def hand(s):
        """Her fingers with the flame right behind them: the light that comes through is most of what is seen."""
        s.rain(head=False, hair=False); c = np.array((-.110, -.505, .214))
        s.lamps = lambda t: [Lamp('ball', np.array((1., .52, .19)) * .20, at=(-.116 + .006 * math.sin(2 * t), -.468, .176), radius=.006), Lamp('rect', np.array((.4, .6, 1.)) * .9, at=c + (-.4, -.25, .3), look=c, size=(.3, .3))]
        if 'cut' in s.how:  # her arm alone: what the rest of her body costs in places is a question of its own
            b = s.things[0]; f = b.V[b.F].mean(1); m = (f[:, 1] < -.36) & (f[:, 0] < .02); b.F = b.F[m]
        s.sky = ((.010, .014, .024), (.006, .004, .002)); s.ev = .2; s.orbit(c + (.03, -.24, .05), c, 16, 34)

    def jade(s):
        """A carved dragon that turns, a hard sun from behind and a soft panel before: tails, claws and folds of every thickness."""
        V, F = obj('xyzrgb_dragon'); V = V[:, [0, 2, 1]] * (1, -1, 1); V = (V - (V.min(0) + V.max(0)) / 2) / np.ptp(V[:, 0]) * .16; V[:, 2] -= V[np.unique(F), 2].min(); at = lambda t: V @ rot((0, 0, 1), .25 * (t - 1))[0].T
        s.things = [Thing('dragon', V, F, (.50, .80, .52), rough=.22, mfp=(.0012, .0022, .0013), at=at)]; V3, F3 = box((-1, -1, -.02), (1, 1, 0)); s.things.append(Thing('table', *flat(V3, F3)[:2], (.30, .28, .26), rough=.5, N=flat(V3, F3)[2]))
        s.lamps = lambda t: [Lamp('sun', np.array((1., .93, .82)) * 6, to=(.45, .75, .55), angle=.53), Lamp('rect', np.array((.75, .86, 1.)) * 1.4, at=(-.4, -.6, .5), look=(0, 0, .04), size=(.35, .35))]; s.sky = ((.10, .11, .13), (.03, .03, .03)); s.bg = (.16, .17, .19); s.ev = 0.; s.orbit((.03, -.34, .13), (0, 0, .043), 0, 24)
    def marble(s):
        """A bust and a block under a hard sun, with wires that swing over the block: sharp shadows on something thick, flat and curved."""
        V, F = obj('max-planck'); lo, hi = V.min(0), V.max(0); k = int(np.argmax(hi - lo)); V = (V - (lo + hi) / 2) / (hi - lo).max() * .30; s.maxraw = (lo, hi)
        V = V[:, [0, 2, 1]] * (1, -1, 1); V[:, 2] -= V[:, 2].min(); V = V @ rot((0, 0, 1), math.pi + .35)[0].T + (-.085, .06, 0); m = dict(color=(.95, .92, .86), rough=.3, mfp=(.0016, .0012, .0009)); s.things = [Thing('bust', V, F, **m)]
        V2, F2 = roundbox((.09, -.09, 0), (.21, .03, .05), .003); s.things.append(Thing('block', V2, F2, **m)); V3, F3 = box((-2, -2, -.02), (2, 2, 0)); s.things.append(Thing('ground', *flat(V3, F3)[:2], (.35, .32, .29), rough=.7, N=flat(V3, F3)[2]))
        if 'bust' in s.how: del s.things[1]
        def wires(t): a = .10 * math.sin(3 * t); return rods(np.array([[(.05, -.085 + .018 * j + .02 * a * 5, .075 + .003 * j), (.25, -.075 + .018 * j - .02 * a * 5, .085 + .003 * j)] for j in range(6)]), np.repeat(np.array([[.0004], [.0008], [.0015], [.0025], [.004], [.0012]]), 2, 1), 10)
        w = wires(0.); s.things.append(Thing('wires', w[0], w[1], (.05, .05, .055), rough=.3, N=w[2], at=lambda t: wires(t)[0]))
        s.lamps = lambda t: [Lamp('sun', np.array((1., .92, .78)) * 7, to=(-.62, -.35, .62), angle=.53)]; s.sky = ((.35, .45, .65), (.10, .09, .08)); s.bg = (.20, .27, .38); s.ev = -1.5; s.orbit((.16, -.80, .30), (.045, 0, .125), 10, 26)
    def leaf(s):
        """Leaves a third of a millimetre thick with the sun behind them, one swaying so that its shadow crosses the others."""
        def blade(L, W, th, bend, seed):
            n, m = 240, 81; u = np.linspace(0, 1, n); x = np.linspace(-1, 1, m); U, X = np.meshgrid(u, x, indexing='ij'); wd = W * np.sin(math.pi * U**.8)**.75 * (1 - .12 * U) + 2e-4; P = np.stack([X * wd, U * L, bend * (U**2) * -L + .10 * wd * (np.abs(X)**1.6) * 4 * .25 + .0016 * np.sin(U * 26 + seed) * np.abs(X)**2], -1); N = np.cross(np.gradient(P, axis=1), np.gradient(P, axis=0)); N /= np.maximum(np.linalg.norm(N, axis=2, keepdims=True), 1e-15); N *= np.sign(N[..., 2:3].mean())
            rib = np.exp(-(X * wd / .0011)**2) * (1 - U)**.5 * .0011 + sum(np.exp(-((U * L - .012 * q - np.abs(X) * wd * .8) / .00035)**2) * .00022 * (1 - np.abs(X)) for q in range(1, int(L / .012))); edge = np.clip((1 - np.abs(X)) * 18, 0, 1) * np.clip(U * 60, 0, 1) * np.clip((1 - U) * 60, 0, 1); h = (th * .5 + rib * .5) * np.sqrt(edge) + 1e-5
            T, B = P + N * h[..., None] * .4, P - N * h[..., None] * 1.6 * .5; V = np.concatenate([T.reshape(-1, 3), B.reshape(-1, 3)]); i, j = np.meshgrid(np.arange(n - 1), np.arange(m - 1), indexing='ij'); o = (i * m + j).ravel(); f = np.concatenate([np.stack([o, o + 1, o + m + 1], 1), np.stack([o, o + m + 1, o + m], 1)]); k = n * m; F = [f, f[:, ::-1] + k]
            ring = np.concatenate([np.arange(m), np.arange(1, n) * m + m - 1, (n - 1) * m + np.arange(m - 2, -1, -1), np.arange(n - 2, 0, -1) * m]); r2 = np.roll(ring, -1); F += [np.stack([ring, ring + k, r2 + k], 1), np.stack([ring, r2 + k, r2], 1)]; F = np.concatenate(F); vol = np.einsum('ij,ij->i', V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum(); return V, F if vol > 0 else F[:, ::-1]
        g = dict(color=(.13, .30, .035), rough=.38, mfp=(.00016, .00020, .00012)); s.things = []; base = [((0, 0, 0), 0., .35, .105, .030, .25), ((-.045, .012, .015), .75, .2, .085, .024, .35), ((.05, .005, .012), -.8, .5, .09, .026, .2), ((.012, -.035, .045), .25, .15, .06, .017, .3)]
        for i, (at0, yaw, pitch, L, W, bend) in enumerate(base):
            V, F = blade(L, W, .00033, bend, i)
            def pose(t, V=V, at0=at0, yaw=yaw, pitch=pitch, i=i): q = (.10 if i == 3 else .03) * math.sin(2.4 * t + i); return (V @ rot((1, 0, 0), math.pi / 2 - pitch + q)[0].T) @ rot((0, 1, 0), yaw + .5 * q)[0].T + at0
            s.things.append(Thing(f'leaf{i}', pose(0.), F, at=pose, **g))
        s.lamps = lambda t: [Lamp('sun', np.array((1., .93, .80)) * 9, to=(.25, .85, .50), angle=.53), Lamp('rect', np.array((.8, .9, 1.)) * .5, at=(-.3, -.5, .3), look=(0, 0, .05), size=(.3, .3))]; s.sky = ((.30, .42, .62), (.10, .12, .06)); s.bg = (.10, .15, .10); s.ev = -1.1; s.orbit((0, -.34, .075), (0, 0, .052), 16, 25)
    def tissue(s):
        """Folds of a gut's lining as a biology film shows them, a vessel inside each, light from below and a cool panel: a unit is a millimetre here."""
        from skimage.measure import marching_cubes
        p = f'{ROOT}/mesh/tissue.npz'
        if not os.path.exists(p):
            n = (300, 300, 150); X, Y, Z = np.meshgrid(*[np.linspace(a, b, k) for a, b, k in ((-1.6, 1.6, n[0]), (-1.6, 1.6, n[1]), (-.45, 1.15, n[2]))], indexing='ij'); rng = np.random.default_rng(4); f = (Z + .06 * np.sin(3 * X + 1) * np.cos(2.6 * Y)) ; tubes = []; k = 11.
            acc = np.exp(-k * f)
            for i in range(7):  # flat tongues, turned every way
                for j in range(6):
                    c = np.array([-1.35 + .45 * i + rng.uniform(-.09, .09), -1.3 + .52 * j + rng.uniform(-.1, .1) + .2 * (i % 2)]); h = rng.uniform(.35, .75); lean = rng.uniform(-.14, .14, 2); ang = rng.uniform(0, math.pi); wide, thin = rng.uniform(.15, .21), rng.uniform(.045, .07)
                    u = np.clip(Z / h, 0, 1.3); ax, ay = c[0] + lean[0] * u * u, c[1] + lean[1] * u * u; dx, dy = X - ax, Y - ay; p, q = dx * math.cos(ang) + dy * math.sin(ang), -dx * math.sin(ang) + dy * math.cos(ang); q = q + .05 * np.sin(9 * p + 4 * Z + i); rx = wide * (1 - .35 * u**3)
                    hole = np.clip(np.abs(p) - (rx - thin), 0, None); d = np.sqrt(hole**2 + q**2 + np.clip(Z - (h - thin - 1.2 * p * p), 0, None)**2) - thin * (1.25 - .3 * np.clip(u, 0, 1)) - .004 * np.sin(38 * Z + 14 * p); acc += np.exp(-k * 2.2 * d)
                    for e in (-.45, .15, .55): w = np.linspace(-.2, h - thin - 1.2 * (e * wide)**2 - .03, 40); v = np.clip(w / h, 0, 1); pp = e * wide * (1 + .25 * np.sin(5 * w + e * 9)); qq = -.05 * np.sin(9 * pp + 4 * w + i); tubes.append(np.stack([c[0] + lean[0] * v * v + pp * math.cos(ang) - qq * math.sin(ang), c[1] + lean[1] * v * v + pp * math.sin(ang) + qq * math.cos(ang), w], 1))
            g = -np.log(acc) / k; g = np.maximum(g, -(Z + .38)); e = 1.52; g = np.maximum.reduce([g, np.abs(X) - e, np.abs(Y) - e]); V, F, _, _ = marching_cubes(g, 0., spacing=[3.2 / (n[0] - 1), 3.2 / (n[1] - 1), 1.6 / (n[2] - 1)]); V += (-1.6, -1.6, -.45)
            if np.einsum('ij,ij->i', V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0: F = F[:, ::-1]
            np.savez(f'{ROOT}/mesh/tissue.npz', V=V, F=F, T=np.array(tubes)); p = f'{ROOT}/mesh/tissue.npz'
        z = np.load(p); s.things = [Thing('lining', z['V'], z['F'], (.86, .50, .44), rough=.3, spec=.045, mfp=(.060, .026, .020), inner='vessels')]
        T = z['T']; r = np.linspace(.013, .006, T.shape[1])[None].repeat(len(T), 0); r[:, -4:] *= np.linspace(1, .2, 4); w = rods(T, r, 12); s.things.append(Thing('vessels', w[0], w[1], (.45, .02, .03), rough=.4, N=w[2]))
        s.lamps = lambda t: [Lamp('rect', np.array((1., .72, .55)) * 5., at=(1.6, 2.4, .9), look=(0, 0, .3), size=(1.2, 1.2)), Lamp('rect', np.array((.45, .62, 1.)) * 1.6, at=(-2.6, -1.2, 2.2), look=(0, 0, .3), size=(1.4, 1.4)), Lamp('ball', np.array((1., .8, .6)) * 1.1 * (1 + 0 * t), at=(.25 + .25 * math.sin(1.5 * t), -.55, 1.15), radius=.05)]
        s.sky = ((.05, .05, .08), (.05, .02, .02)); s.bg = (.03, .012, .016); s.ev = -.3; s.cam = lambda t: ((.35 - .25 * t, -2.35, 1.35), (.02 - .05 * t, 0, .33), 33)

    def fish(s):
        """A clear-skinned fish that swims: fins a fraction of a millimetre thick, a spine and a gut inside, a strong bend that goes along it. Lit from behind."""
        from skimage.measure import marching_cubes
        p = f'{ROOT}/mesh/fish.npz'
        if not os.path.exists(p):
            n = (360, 72, 200); lo, hi = np.array((-.066, -.011, -.030)), np.array((.066, .011, .030)); X, Y, Z = np.meshgrid(*[np.linspace(a, b, k) for a, b, k in zip(lo, hi, n)], indexing='ij'); u = np.clip((X + .058) / .096, 0, 1)
            hz, wy = .0165 * np.sin(math.pi * u**.75)**.8 * (1 - .25 * u) + .0022, .0074 * np.sin(math.pi * u**.62)**.8 * (1 - .35 * u) + .0009; q = np.sqrt((Y / wy)**2 + (Z / hz)**2 + (np.maximum(np.abs(X + .010) - .048, 0) / .006)**2); body = (q - 1) * np.minimum(wy, hz)
            th = .00028; t = np.clip((X - .034) / .026, 0, 1); tail = np.maximum.reduce([np.abs(Y) - th * (1.6 - .7 * t), np.abs(np.abs(Z) - .0125 * t) - .0035 - .0045 * t, .032 - X, X - .062 + .20 * np.maximum(.010 - np.abs(Z), 0)]); back = np.maximum.reduce([np.abs(Y) - th * 1.2, Z - .0245 - .10 * (X + .012), .004 - Z, -.022 - X + .35 * (Z - .012), X - .020]); belly = np.maximum.reduce([np.abs(Y) - th * 1.2, -Z - .0205, Z + .004, .000 - X - .3 * (Z + .012), X - .020])
            k = 2200.; f = -np.log(np.exp(-k * np.clip(body, -.01, .01)) + np.exp(-k * np.clip(tail, -.01, .01)) + np.exp(-k * np.clip(back, -.01, .01)) + np.exp(-k * np.clip(belly, -.01, .01))) / k; V, F, _, _ = marching_cubes(f, 0., spacing=tuple((hi - lo) / (np.array(n) - 1))); V += lo
            if np.einsum('ij,ij->i', V[F[:, 0]], np.cross(V[F[:, 1]], V[F[:, 2]])).sum() < 0: F = F[:, ::-1]
            np.savez(p, V=V, F=F)
        z = np.load(p); V, F = z['V'], z['F']
        def bend(P, t): a = (.0028 + .0105 * ((P[:, 0] + .058) / .12)**2) * np.sin(2 * math.pi * (1.4 * t - (P[:, 0] + .058) / .115)); Q = P.copy(); Q[:, 1] += a; return Q + (0, 0, .045)
        x = np.linspace(-.046, .040, 60); spine = [np.stack([x, 0 * x, .002 + 0 * x], 1)] + [np.stack([c + np.linspace(0, .006, 60), sg * .0045 * np.sin(np.linspace(0, 1, 60) * math.pi) * 1., np.linspace(.002, .002 - .0095 * math.sin(math.pi * min((c + .056) / .08, 1)), 60)], 1) for c in np.linspace(-.034, .012, 12) for sg in (-1, 1)]; r = np.concatenate([np.full((1, 60), .00075), np.full((24, 60), .00022)]); w = rods(np.array(spine), r, 6); keep = np.abs(w[0][:, 1]) < .0052
        s.things = [Thing('fish', V, F, (.80, .62, .52), rough=.25, mfp=(.0028, .0019, .0014), inner='bones', at=lambda t: bend(V, t)), Thing('bones', w[0], w[1], (.55, .40, .30), rough=.6, N=w[2], at=lambda t: bend(w[0], t))]
        s.lamps = lambda t: [Lamp('rect', np.array((1., .95, .85)) * 14, at=(.05, .30, .16), look=(0, 0, .045), size=(.10, .10)), Lamp('rect', np.array((.5, .75, 1.)) * 2.5, at=(-.25, -.30, .25), look=(0, 0, .045), size=(.2, .2))]; s.sky = ((.03, .06, .09), (.01, .02, .03)); s.bg = (.012, .035, .055); s.ev = -.2; s.orbit((.02, -.26, .075), (.002, 0, .045), 20, 24)
    def grapes(s, n=110):
        """A bunch: one shape, many copies, each turned its own way, sun from behind."""
        b = np.linspace(0, math.pi, 25); V, F = lathe([(0, -.0112)] + [(.0092 * math.sin(q), -.0112 * math.cos(q)) for q in b[1:-1]] + [(0, .0112)], 40); rng = np.random.default_rng(3); C = []; s.things = []; tries = 0
        while len(C) < n and tries < 200000:
            tries += 1; z = rng.uniform(.012, .15); rad = .012 + .034 * math.sin(math.pi * min(z / .15, 1)**.7)**.8; a, r = rng.uniform(0, 2 * math.pi), rad * math.sqrt(rng.uniform(.15, 1)); c = np.array([r * math.cos(a), r * math.sin(a), z])
            if all(np.linalg.norm(c - q) > .0176 for q in C): C.append(c)
        for i, c in enumerate(C): R = rot(rng.normal(size=3), rng.uniform(0, 3))[0]; s.first = (R, c) if i == 0 else s.first; s.things.append(Thing(f'grape{i}', V @ R.T + c, F, (.62, .70, .22), rough=.22, mfp=(.0030, .0032, .0014), same=0 if i else None, pose=(R @ s.first[0].T, c - R @ s.first[0].T @ s.first[1]) if i else None))
        V3, F3 = box((-1, -1, -.02), (1, 1, 0)); s.things.append(Thing('table', *flat(V3, F3)[:2], (.35, .26, .18), rough=.5, N=flat(V3, F3)[2]))
        s.lamps = lambda t: [Lamp('sun', np.array((1., .90, .74)) * 8, to=(.5 + .1 * t, .75, .55), angle=.53), Lamp('rect', np.array((.7, .85, 1.)) * 2., at=(-.4, -.5, .4), look=(0, 0, .07), size=(.3, .3))]; s.sky = ((.16, .20, .28), (.06, .05, .04)); s.bg = (.10, .11, .12); s.ev = -.7; s.orbit((.0, -.42, .16), (0, 0, .073), 14, 27)
    def tip(s):
        """The tip of her finger fills the picture, the flame behind it."""
        s.hand(); t0 = np.array((-.128, -.535, .200)); s.lamps0 = s.lamps; s.cam = lambda t: (t0 + (.02 + .004 * t, -.085, .012), t0, 17)
    def check(s):
        """For pbrt: convex bodies in one grey medium, thick and thin, over a nearly black table, a panel behind and above, black rods between. Nothing here sends light back to another thing, so the walk inside is all that is compared."""
        g = dict(color=(.8,) * 3, mfp=(.0022,) * 3, spec=0, rough=.5); V, F = roundbox((-.02, -.003, 0), (.02, .003, .03), .002); V2, F2 = roundbox((-.05, -.012, 0), (-.025, .012, .024), .004); s.things = [Thing('slab', V, F, **g), Thing('block', V2, F2, **g)]; V3, F3 = box((-1, -1, -.02), (1, 1, 0)); s.things.append(Thing('table', *flat(V3, F3)[:2], (.003,) * 3, spec=0, N=flat(V3, F3)[2]))
        w = rods(np.array([[(-.06 + .012 * j, .02, .0), (-.058 + .012 * j, .022, .05)] for j in range(8)]), np.full((8, 2), .0014), 12); s.things.append(Thing('rods', w[0], w[1], (.003,) * 3, spec=0, N=w[2]))
        s.lamps = lambda t: [Lamp('rect', (10., 10., 10.), at=(.06, .30, .20), look=(0, 0, .01), size=(.06, .06)), Lamp('rect', (3., 3., 3.), at=(-.20, -.25, .15), look=(0, 0, .01), size=(.03, .03))]; s.orbit((.02, -.16, .07), (-.012, 0, .010), 0, 26)
        if s.how: del s.things[1]  # the slab alone, so that no light goes from body to body


SCENES = 'candle face hand jade marble leaf tissue fish grapes tip'.split()
