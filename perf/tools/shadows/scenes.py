"""The study's four scenes, moving: meshes, groups that move, lamps, camera, colours. Times are in seconds."""
import gzip, json, math, os
import numpy as np
ROOT = os.path.expanduser(os.environ.get('SHADOWS_ROOT', '~/.local/share/palladion-3d-shadows'))
FPS = 60
nrm = lambda v: np.asarray(v, float) / np.linalg.norm(v)
hexlin = lambda h: tuple(((int(h[i:i + 2], 16) / 255 + .055) / 1.055) ** 2.4 for i in (1, 3, 5))


def normals(V, F, crease=35.):
    """Corners split where faces meet at more than the crease: vertices, triangles, a normal a vertex."""
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); a = np.linalg.norm(n, axis=1); ok = a > 1e-14; F, n, a = F[ok], n[ok], a[ok]; u = n / a[:, None]
    key = np.unique(np.round(V, 5), axis=0, return_inverse=True)[1].reshape(-1); c = key[F].ravel(); f = np.repeat(np.arange(len(F)), 3)
    o = np.argsort(c, kind='stable'); c, f = c[o], f[o]; st = np.flatnonzero(np.r_[True, c[1:] != c[:-1]]); cnt = np.diff(np.r_[st, len(c)]); N = np.zeros((len(o), 3)); cos = math.cos(math.radians(crease))
    for k in np.unique(cnt):
        s = st[cnt == k]; g = f[s[:, None] + np.arange(k)]  # corners that share a place, k faces each
        for part in np.array_split(np.arange(len(g)), max(1, len(g) * k * k // 4000000 + 1)):
            w = (np.einsum('aic,ajc->aij', u[g[part]], u[g[part]]) > cos) * a[g[part]][:, None, :]
            N[(s[part][:, None] + np.arange(k)).ravel()] = np.einsum('aij,ajc->aic', w, u[g[part]]).reshape(-1, 3)
    M = np.empty_like(N); M[o] = N; M /= np.maximum(np.linalg.norm(M, axis=1, keepdims=True), 1e-20)
    W = np.concatenate([V[F].reshape(-1, 3), M], 1); U, I = np.unique(np.round(W, 5), axis=0, return_inverse=True)
    return U[:, :3], I.reshape(-1, 3), U[:, 3:], ok


def parts(V, F):
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    k = np.unique(np.round(V, 5), axis=0, return_inverse=True)[1].reshape(-1); e = k[F]
    return connected_components(coo_matrix((np.ones(len(e) * 2), (e[:, [0, 1]].ravel(), e[:, [1, 2]].ravel())), shape=(k.max() + 1,) * 2), directed=False)[1][e[:, 0]]


def rot(axis, a, c=(0, 0, 0)):
    x, y, z = nrm(axis); K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]]); R = np.eye(3) + math.sin(a) * K + (1 - math.cos(a)) * K @ K; c = np.asarray(c, float); return np.column_stack([R, c - R @ c])
move = lambda d: np.column_stack([np.eye(3), np.asarray(d, float)])
def mul(A, B): return np.column_stack([A[:, :3] @ B[:, :3], A[:, :3] @ B[:, 3] + A[:, 3]])


class Rect:
    """A lamp: a rectangle (centre, axes, half sizes, radiance) or a sun (direction, angle, illuminance)."""
    def __init__(s, at, look, size, watt, color):
        s.sun = False; s.at = np.array(at, float); s.w = nrm(np.asarray(look, float) - s.at); s.u = nrm(np.cross(s.w, (0, 0, 1.))); s.v = np.cross(s.u, s.w)  # Blender's track: x to the side, y up
        s.half = np.array(size, float) / 2; s.E = np.array(color) * watt / (math.pi * size[0] * size[1])
class Sun:
    def __init__(s, d, angle, E, color):
        s.sun = True; s.w = -nrm(d); s.u = nrm(np.cross(s.w, (0, 0, 1.))); s.v = np.cross(s.u, s.w); s.half = np.array([math.tan(math.radians(angle / 2))] * 2); s.E = np.array(color) * E; s.at = np.zeros(3)


def orbit(eye, look, deg, vfov):
    def cam(t):
        a = math.radians(deg) * (t / 5 - .5); d = np.asarray(eye, float) - look; c, s = math.cos(a), math.sin(a); e = np.array([c * d[0] - s * d[1], s * d[0] + c * d[1], d[2]]) + look; b = nrm(e - look); r = nrm(np.cross((0, 0, 1.), b)); return e, r, np.cross(b, r), b, vfov
    return cam


def dolly(t):
    v0 = 2 * math.atan(math.tan(math.radians(30)) * 9 / 16); s = min(max((t * 2 - 1) / 8, 0), 1); u = s * s * (3 - 2 * s); v = 1 - u  # the ten-second shot in 300 frames, as in the study
    e = np.array([-.18 - 1.02 * v**5, -4.8 + 9.65 * u, .77 + .40 * u + 3 * u * v**3]); a = math.radians(-5) / 2; b = (math.pi / 2 - math.radians(11) * u) / 2
    x, y, z, w = math.cos(a) * math.sin(b), math.sin(a) * math.sin(b), math.sin(a) * math.cos(b), math.cos(a) * math.cos(b)
    M = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])
    return e, M[:, 0], M[:, 1], M[:, 2], v0


class Scene:
    def __init__(s, name):
        name, _, how = name.partition('@'); s.name = name; src = json.load(gzip.open(f'{ROOT}/mesh/{name}.json.gz')) if os.path.exists(f'{ROOT}/mesh/{name}.json.gz') else json.load(gzip.open(f'{ROOT}/mesh/s1_classroom.json.gz')) if name == 'classroom_night' else []; s.bg = (0, 0, 0); s.kind = 0; s.lamps = lambda t: s.L; s.groups = [lambda t: move((0, 0, 0))]; s.look = dict(power=1.20, sat=1.18); s.glass = None
        objs = [(m['name'].split('#')[0], np.array(m['positions'], float).reshape(-1, 3), np.array(m['indices'], np.int64).reshape(-1, 3), m['color'], m.get('metal', 0.), m.get('rough', .6), m.get('alpha', 1), m.get('emission', (0, 0, 0)), m.get('domain') == 'display') for m in src]
        if hasattr(s, name): getattr(s, name)(objs)
        else: import night; getattr(night, name)(s, objs, how)  # the scenes of many lamps (many.py)
        if how == 'three':  # the classroom's sun gives way to three lamps a metre and more wide, under the ceiling
            s.L = [Rect((x, y, 2.62), (x * .85, y * .9, 0), (1.6, 1.2), 90, (1., .93, .82)) for x, y in ((-2., -3.), (2., -3.), (.3, 1.))]  # the ceiling is at 2.95
        if how in ('turn', 'side', 'hold'):  # from one place 90 degrees in a second; two and a half metres sideways in a second; the dolly with half a second of standing still before and after
            cam = s.cam; e0, r0, u0, b0, v0 = cam(2.5); smooth = lambda t: (lambda q: q * q * (3 - 2 * q))(min(max(t - .5, 0), 1))
            def turned(t): a = math.radians(-45 + 90 * smooth(t)); c, q = math.cos(a), math.sin(a); R = np.array([[c, -q, 0], [q, c, 0], [0, 0, 1.]]); return e0, R @ r0, R @ u0, R @ b0, v0
            def aside(t): return e0 + np.asarray(r0) * (2.5 * (smooth(t) - .5)), r0, u0, b0, v0
            s.cam = dict(turn=turned, side=aside, hold=lambda t: cam(1.5 + min(max(t - .5, 0), 1)))[how]
        if how in ('slow', 'lamp'):  # a tenth of the camera's pace; or the camera still and the first lamp drifting
            cam = s.cam; s.cam = (lambda t: cam(2 + t * .1)) if how == 'slow' else (lambda t: cam(2.))
            if how == 'lamp':
                import copy
                def drift(t, L=s.L):
                    k = copy.copy(L[0])
                    if k.sun: a = math.radians(.8 * (t - 2.5)); c, q = math.cos(a), math.sin(a); k.w, k.u, k.v = (np.array([c * v[0] - q * v[1], q * v[0] + c * v[1], v[2]]) for v in (k.w, k.u, k.v))
                    else: k.at = k.at + k.u * .12 * (t - 2.5)
                    return [k, *L[1:]]
                s.lamps = drift
        if 'still' in how:  # everything where it is at 1.5 s, and nothing moves
            new = []
            for o, g, cast in s.objs:
                v = np.array(o[1], float); gs = np.unique(g); fg = np.broadcast_to(g, len(o[2]))
                for k in gs[gs > 0]: i = np.unique(o[2][fg == k]); m = s.groups[k](1.5); v[i] = v[i] @ m[:, :3].T + m[:, 3]
                new.append(((o[0], v, *o[2:]), 0, cast))
            s.objs = new
        if 'glass' in how:  # the diorama's water lets light by, as glass: drawn, and cast by a structure of its own
            wet = [o for o, g, c in s.objs if o[6] < 1]; at = np.cumsum([0] + [len(o[1]) for o in wet]); s.glass = ('water', np.concatenate([o[1] for o in wet]), np.concatenate([o[2] + k for o, k in zip(wet, at)]))
            s.objs = [(o, g, c and not o[6] < 1) for o, g, c in s.objs]
        V, F, N, G, M, C, mats = [], [], [], [], [], [], []; n = 0
        for (nm, v, f, col, metal, rough, al, em, disp), g, cast in s.objs:
            if nm.startswith('ripple') and int(os.environ.get('FINE', 1)) > 1:  # each triangle cut in FINE x FINE: what bends, finer
                k = int(os.environ['FINE']); A, B, C_ = (v[f[:, q]] for q in range(3)); at = lambda i, j: A + (B - A) * i / k + (C_ - A) * j / k; T = [np.stack([at(i, j), at(i + 1, j), at(i, j + 1)], 1) for i in range(k) for j in range(k - i)] + [np.stack([at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)], 1) for i in range(k) for j in range(k - 1 - i)]
                q = np.concatenate(T).reshape(-1, 3); _, first, inv = np.unique(np.round(q, 6), axis=0, return_index=True, return_inverse=True); v, f = q[first], inv.reshape(-1, 3)
            crease = 180 if nm.startswith(('ripple', 'desk', 'land')) else 35
            v, f, nn, ok = normals(v, f, crease); g = np.full(len(f), g) if np.ndim(g) == 0 else g[ok]
            V.append(v); N.append(nn); F.append(f + n); vg = np.zeros(len(v), np.uint32); vg[f.ravel()] = np.repeat(g, 3); G.append(vg)
            M.append(np.full(len(f), len(mats), np.uint32)); C.append(np.full(len(f), cast)); mats.append([*[min(c, .9) for c in col], float(metal), *[x if not disp else c for x, c in zip(em, col)], float(rough), 1. if disp else 0., float(nm.startswith('ripple')), float(nm == 'plane'), float(nm.split('!')[1]) + 1 if '!' in nm else 0.]); n += len(v)  # a name that ends in !7 glows with lamp 7
        s.V, s.N, s.F, s.G, s.M, s.C = np.concatenate(V).astype(np.float32), np.concatenate(N).astype(np.float32), np.concatenate(F).astype(np.uint32), np.concatenate(G), np.concatenate(M), np.concatenate(C); s.mats = np.array(mats, np.float32)
        s.moves = s.G[s.F[:, 0]] > 0; o = np.lexsort((s.C, s.moves)); s.F, s.M, s.C, s.moves = s.F[o], s.M[o], s.C[o], s.moves[o]  # order: still and not casting, still and casting, moving
        s.n = [int((~s.moves & ~s.C).sum()), int((~s.moves & s.C).sum()), int(s.moves.sum())]
        # what casts, over the whole shot, as points
        vs = np.unique(s.F[s.C & ~s.moves]); P = [s.V[vs]]
        vm = np.unique(s.F[s.moves]);
        for t in np.linspace(0, 5, 41):
            if len(vm): P.append(s.place(vm, t))
        s.castP = np.concatenate(P); s.moveP = np.concatenate(P[1:]) if len(vm) else None

    def place(s, v, t):
        p = s.V[v].astype(float); g = s.G[v]; o = p.copy()
        for k in np.unique(g):
            i = g == k
            if s.kind == 2 and k == 1: o[i, 2] = ripple(p[i, 0], p[i, 1], t); continue
            m = s.groups[k](t); o[i] = p[i] @ m[:, :3].T + m[:, 3]
        return o

    def s1_classroom(s, O):
        s.kind = 1; s.bg = (.64, .78, 1.); s.cam = dolly; s.L = [Sun((-.8127, -.3894, .4334), .8, 30, (1., .78, .55))]; s.ev = .38; s.sky = np.array((.55, .72, 1.)) * 2.2; s.fill = np.array((1., .84, .68)) * 1.5; s.reach = 1.2
        metal = ('ChairStainless', 'ChairFrame', 'WindowFrame'); o2 = []
        for o in O:
            o = list(o); o[4], o[5] = (.8, .32) if o[0].startswith(metal) else (0., .68); o2.append((tuple(o), 0, not o[0].startswith(('Floor', 'Hallway', 'Black_0001', 'Black_0002'))))
        s.objs = o2

    def s2_math(s, O):
        s.kind = 2; s.bg = None; s.cam = orbit((4.5, -5.6, 3.55), (.10, .12, -.30), 10, math.radians(33)); s.ev = .30; s.sky = np.array((.3, .45, 1.)) * .05 * math.pi; s.fill = np.array((.6, .7, 1.)) * .12; s.reach = 1.2
        s.L = [Rect((-3.0, 1.2, 5.2), (0, 0, -.2), (3.4, 3.4), 330, (1., .94, .86)), Rect((3.4, 4.6, 2.2), (0, 0, 0), (3.6, 1.4), 105, (.50, .70, 1.)), Rect((1.5, -7.5, 5.5), (0, 0, -.4), (5.0, 3.0), 60, (.70, .78, 1.))]
        s.groups += [lambda t: move((0, 0, 0)), lambda t: move((0, 0, ripple(1.18, 0, t) - ripple(1.18, 0, 3.05)))]; s.objs = []
        for o in O:
            if o[0].startswith(('grid', 'shade', 'slice', 'drop', 'axis', 'tip')): continue
            if o[0] == 'plane': G = 7.; o = (o[0], np.array([(-G, -G, -1.15), (G, -G, -1.15), (G, G, -1.15), (-G, G, -1.15)]), o[2], *o[3:])
            s.objs.append((o, dict(ripple=1, point=2).get(o[0], 0), o[0] != 'plane'))

    def s3_diorama(s, O):
        s.kind = 3; s.bg = tuple(int('f3b79a'[i:i + 2], 16) / 255 for i in (0, 2, 4)); s.cam = orbit((10.6, -13.6, 8.6), (.46, -.02, .22), 5, math.radians(34.5)); s.ev = .38; s.sky = np.array((.42, .42, .46)) * .66 * math.pi; s.fill = np.array((1., .8, .7)) * .25; s.reach = 1.2
        d0 = nrm((-.80, .22, .52))
        def lamps(t): a = math.radians(-6 + 2.4 * t); c, k = math.cos(a), math.sin(a); return [Sun((c * d0[0] - k * d0[1], k * d0[0] + c * d0[1], d0[2]), 3.0, 7.8, (1., .76, .50))]
        s.lamps = lamps; s.L = lamps(2.5); s.objs = []
        def tour(t): return mul(move((-.9 * math.sin(.35 * t), .5 * math.sin(.35 * t), .012 * math.sin(2.2 * t))), rot((.55, .83, 0), .06 * math.sin(1.9 * t), (3.55, -3.65, .3)))
        s.groups.append(tour)
        for o in O:
            nm, v, f = o[:3]
            if nm == 'rain': continue
            if nm in ('hull', 'sails', 'mast'): s.objs.append((o, 1, True)); continue
            if nm == 'turbines':
                g = np.zeros(len(f), int); lab = parts(v, f); hubs = []
                for l in np.unique(lab):
                    q = np.unique(f[lab == l]); p = v[q]; hubs.append((l, len(q), p))
                sc = []
                for (x, y, k) in ((4.15, 3.55, 1.0), (3.05, 4.25, .92), (4.45, 2.15, .82)):
                    top = max(p[:, 2].max() for _, n_, p in hubs if n_ == 36 and np.hypot(*(p.mean(0)[:2] - (x, y))) < .1) if any(n_ == 36 for _, n_, _ in hubs) else None
                    sc.append((np.array([x, y, top]) + np.array([.55, -.83, 0]) * .08 * k, k))
                for h, k in sc: s.groups.append(lambda t, h=h, k=k: rot((.55, -.83, 0), 2.6 * t / k, h))
                for l, n_, p in hubs:
                    i = int(np.argmin([np.linalg.norm(p.mean(0) - h) for h, _ in sc]))
                    if n_ <= 16: g[lab == l] = 2 + i
                s.nblades = int(sum(n_ <= 16 for _, n_, _ in hubs)); s.objs.append((o, g, True)); continue
            s.objs.append((o, 0, nm != 'table'))

    def s4_gearbox(s, O):
        s.kind = 4; s.bg = (.6, .57, .54); s.cam = orbit((4.1, -9.1, 1.55), (.12, 0, -.30), 8, math.radians(34.5)); s.ev = .10; s.sky = np.array((.10, .10, .10)) * math.pi; s.fill = np.array((1., .93, .85)) * .45; s.reach = 1.0
        s.L = [Rect((-4.8, -3.0, 4.8), (0, 0, 0), (3.2, 3.2), 820, (1., .90, .78)), Rect((5.2, -2.2, 1.4), (0, 0, -.2), (1.0, 5.0), 240, (.62, .80, 1.)), Rect((-6.4, -8.2, .9), (0, 0, 0), (2.6, 4.2), 230, (1., .95, .88))]
        w = 2.2; Y = (0, 1, 0); CD = .066 * 18; th = math.radians(104)  # sun turns at w, the carrier at w / 4.5
        s.groups += [lambda t: rot(Y, -w * t), lambda t: rot(Y, -w / 4.5 * t)]
        for k in range(3):
            a = th + k * 2 * math.pi / 3; c = (CD * math.cos(a), 0, CD * math.sin(a)); s.groups.append(lambda t, c=c: mul(rot(Y, -w / 4.5 * t), rot(Y, (w - w / 4.5) * 16 / 20 * t, c)))
        s.objs = []
        for o in O:
            nm = o[0]; g = 1 if nm in ('sun', 'shaft', 'collar') else 2 if nm.startswith(('carrier', 'pin', 'hubring')) else 3 + int(nm[6]) if nm.startswith('planet') else 0
            if nm == 'cover': s.glass = o; continue
            s.objs.append((o, g, nm != 'desk'))


    def s5_blinds(s, O):
        """Slats in step before a square lamp, thin rods, a ball and a box on a floor before a wall."""
        s.kind = 5; s.bg = (.1, .1, .12); s.cam = orbit((2.4, -3.6, 1.7), (.35, .4, .55), 6, math.radians(36)); s.ev = .2; s.sky = np.array((.2, .22, .28)); s.fill = np.array((.5, .6, .8)) * .35; s.reach = .6; s.L = [Rect((-4.0, -.2, 2.2), (0, .3, .4), (1.2, 1.2), 420, (1., .86, .66))]; s.objs = []; W = (.72, .70, .66)
        def add(n, V, F, c, g=0, cast=True, metal=0., rough=.7): s.objs.append(((n, np.array(V, float), np.array(F, np.int64), c, metal, rough, 1, (0, 0, 0), False), g, cast))
        def box(c, h, R=np.eye(3)): q = np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)], float) * h @ R.T + c; return q, np.array([(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)])
        add('floor', [(-6, -6, 0), (6, -6, 0), (6, 6, 0), (-6, 6, 0)], [(0, 1, 2), (0, 2, 3)], W, cast=False); add('wall', [(-6, 2, 0), (6, 2, 0), (6, 2, 5), (-6, 2, 5)], [(0, 1, 2), (0, 2, 3)], (.62, .66, .72), cast=False); add('side', [(2.6, -6, 0), (2.6, 2, 0), (2.6, 2, 5), (2.6, -6, 5)], [(0, 1, 2), (0, 2, 3)], W, cast=False)
        V, F = [], []; tilt = math.radians(35); R = np.array([[math.cos(tilt), 0, math.sin(tilt)], [0, 1, 0], [-math.sin(tilt), 0, math.cos(tilt)]]); pitch = .055
        for i in range(34): v, f = box((-1.5, .1, .35 + pitch * i), (.022, 1.1, .001), R); F += (f + 8 * i).tolist(); V += v.tolist()
        add('slats', V, F, (.8, .8, .78), g=1); s.groups.append(lambda t: move((0, 0, pitch * .006 * 60 * t)))
        def ball(c, r, n=48): a = np.linspace(0, math.pi, n + 1); b = np.linspace(0, 2 * math.pi, 2 * n, False); V = np.array([[r * math.sin(i) * math.cos(j), r * math.sin(i) * math.sin(j), r * math.cos(i)] for i in a for j in b]) + c; k = 2 * n; return V, np.array([t for i in range(n) for j in range(k) for t in ((i * k + j, (i + 1) * k + j, (i + 1) * k + (j + 1) % k), (i * k + j, (i + 1) * k + (j + 1) % k, i * k + (j + 1) % k))])
        add('ball', *ball((.1, .3, .34), .34), (.75, .25, .18), rough=.4); v, f = box((1.0, .9, .3), (.28, .28, .3), rot((0, 0, 1), .5)[:, :3]); add('box', v, f, (.2, .42, .6))
        for i, (x, y) in enumerate(((-.7, -.6), (-.55, .9), (1.5, -.1))): add(f'rod{i}', *box((x, y, .8), (.006, .006, .8), rot((0, 1, 0), .12 * i)[:, :3]), (.8, .8, .8), metal=.8, rough=.35)

    def s6_wires(s, O):
        """Wires of 1, 2, 4 and 8 mm at three heights over a floor, one row swinging, in a small sun and a lamp half a metre wide: shadows under a pixel wide or faint."""
        s.kind = 6; s.bg = (.1, .1, .12); s.cam = orbit((1.2, -3.4, 2.3), (0, .1, .1), 6, math.radians(36)); s.ev = .1; s.sky = np.array((.3, .33, .4)); s.fill = np.array((.5, .6, .8)) * .3; s.reach = .6; s.objs = []
        s.L = [Sun((-.45, -.35, .82), .53, 9, (1., .9, .78)), Rect((2.6, .4, 3.0), (0, 0, 0), (.5, .5), 160, (.7, .82, 1.))]
        s.objs.append((('floor', np.array([(-6, -6, 0), (6, -6, 0), (6, 6, 0), (-6, 6, 0)], float), np.array([(0, 1, 2), (0, 2, 3)]), (.72, .70, .66), 0., .7, 1, (0, 0, 0), False), 0, False))
        def wire(a, b, r, n=10):
            a, b = np.array(a, float), np.array(b, float); w = nrm(b - a); u = nrm(np.cross(w, (0.3, .2, 1.))); v = np.cross(w, u); q = np.arange(n) * 2 * math.pi / n; c = (np.cos(q)[:, None] * u + np.sin(q)[:, None] * v) * r; return np.concatenate([a + c, b + c]), np.array([t for k in range(n) for t in ((k, (k + 1) % n, n + k), ((k + 1) % n, n + (k + 1) % n, n + k))])
        for i, h in enumerate((.08, .5, 1.3)):
            for j, r_ in enumerate((.0005, .001, .002, .004)): y = -.9 + .75 * i + .16 * j; v, f = wire((-1.6, y, h), (1.6, y + .25, h + .05), r_); s.objs.append(((f'wire{i}{j}', v, f, (.5, .5, .52), .3, .4, 1, (0, 0, 0), False), 0, True))
        V, F = [], []
        for j in range(9): v, f = wire((-1.2 + .3 * j, 1.1, 0.), (-1.2 + .3 * j, 1.1, 1.2), .001 + .0004 * j); F += (f + 20 * j).tolist(); V += v.tolist()
        s.objs.append((('swing', np.array(V), np.array(F), (.8, .3, .2), 0., .5, 1, (0, 0, 0), False), 1, True)); s.groups.append(lambda t: rot((1, 0, 0), .25 * math.sin(2 * t), (0, 1.1, 1.2)))


def ripple(x, y, t): r = x * x + y * y; return .75 * np.exp(-r / 4) * np.cos(3 * np.sqrt(r + .25) - 2.4 * t)
if __name__ == '__main__':
    for n in ('s1_classroom', 's2_math', 's3_diorama', 's4_gearbox'):
        s = Scene(n); print(n, 'tris still/still casting/moving', s.n, 'verts', len(s.V), 'groups', len(s.groups), getattr(s, 'nblades', ''), s.castP.min(0), s.castP.max(0))
