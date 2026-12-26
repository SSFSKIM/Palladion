"""One cloth, some bodies, small steps: the study's first method, and the frame that the others share."""
import os, sys, time
import numpy as np, scipy.sparse as sp
from card import Card, push
import mesh
from mesh import Tiles, x2
#          kg/m2, N/m warp weft shear, N m warp weft (the laboratories' B), what is lost
FABRIC = dict(silk=(.055, 1200, 1200, 30, 3e-6, 3e-6), chiffon=(.035, 800, 800, 15, 1.2e-6, 1.2e-6), nylon=(.065, 2500, 2500, 120, 5e-6, 5e-6), cotton=(.12, 1500, 1200, 60, 8e-6, 6e-6), linen=(.17, 2000, 1800, 90, 2.2e-5, 1.8e-5), wool=(.25, 1200, 1000, 60, 1.6e-5, 1.2e-5), denim=(.4, 3000, 2500, 250, 9e-5, 6e-5), canvas=(.42, 4000, 3500, 400, 2.5e-4, 2e-4), leather=(.7, 5000, 5000, 1500, 6e-4, 6e-4))
G9 = 9.81


def lengths(F, Q, E):
    """Each edge's length in the pattern, from one of its faces."""
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); l = np.concatenate([np.linalg.norm(Q[:, i] - Q[:, j], axis=1) for i, j in ((0, 1), (1, 2), (2, 0))]); n = F.max() + 1; k = e[:, 0] * n + e[:, 1]; o = np.argsort(k, kind='stable'); return l[o[np.searchsorted(k[o], E[:, 0] * n + E[:, 1])]]
def folds(F, Q, H, Dw, Df):
    """The weights of each hinge, so that the energy is 1/2 |c . x|^2: a bend of curvature k costs 1/2 D k^2 a square metre (checked on cylinders in test.py). By lengths and angles inside each face, so a seam does no harm."""
    n = F.max() + 1; keys = np.concatenate([F[:, i] * n + F[:, j] for i, j in ((0, 1), (1, 2), (2, 0))]); o = np.argsort(keys, kind='stable'); m = len(F); at = lambda a, b: o[np.minimum(np.searchsorted(keys[o], a * n + b), 3 * m - 1)]; ok = lambda i, a, b: keys[i] == a * n + b
    i1, i2 = at(H[:, 0], H[:, 1]), at(H[:, 1], H[:, 0]); j1, j2 = at(H[:, 0], H[:, 1]), at(H[:, 1], H[:, 0]); C = np.zeros((len(H), 4)); A = np.zeros(len(H)); D = np.zeros(len(H)); cot = lambda o_, p, q: ((p - o_) * (q - o_)).sum(1) / np.abs(x2(p - o_, q - o_)); c = {}
    for i, a, b in ((i1, H[:, 0], H[:, 1]), (i2, H[:, 1], H[:, 0])):
        if not ok(i, a, b).all(): raise SystemExit('faces that do not all turn one way')
        f, k = i % m, i // m; pa, pb, pc = Q[f, k], Q[f, (k + 1) % 3], Q[f, (k + 2) % 3]; third = F[f, (k + 2) % 3]; A += np.abs(x2(pb - pa, pc - pa)) / 2; ca, cb = cot(pa, pb, pc), cot(pb, pa, pc); s = third == H[:, 2]; e = (pb - pa) / np.linalg.norm(pb - pa, axis=1, keepdims=True); D += (Dw * e[:, 1]**2 + Df * e[:, 0]**2) / 2; fa = a is H[:, 0]
        first = (a == H[:, 0]); ka, kb = np.where(first, ca, cb), np.where(first, cb, ca); r = np.arange(len(H)); C[:, 0] += kb; C[:, 1] += ka; C[r, np.where(s, 2, 3)] -= ka + kb
    # how much a hinge shows of a bend hangs on the mesh, so it is asked: a sheet bent evenly along warp, then along weft
    q = np.zeros((n, 2)); q[F.ravel()] = Q.reshape(-1, 2); flat = np.abs(q[H][:, :, None] - q[H][:, None]).max((1, 2, 3)) < 6 * np.sqrt(A); e = C[flat]; h = H[flat]
    ed = q[h[:, 1]] - q[h[:, 0]]; ed /= np.linalg.norm(ed, axis=1, keepdims=True); sh = np.stack([ed[:, 1]**2, ed[:, 0]**2], 1); K = np.array([[((e * (q[h][:, :, ax]**2 / 2)).sum(1)**2 / A[flat] * sh[:, k]).sum() for k in (0, 1)] for ax in (0, 1)]); area = np.abs(x2(Q[:, 1] - Q[:, 0], Q[:, 2] - Q[:, 0])).sum() / 2 * flat.mean()
    d0, d1 = np.maximum(np.linalg.solve(K, np.array([Dw, Df]) * area), .15 * min(Dw, Df)); ends = np.concatenate([Q[:, j] - Q[:, i] for i, j in ((0, 1), (1, 2), (2, 0))])[i1]; ends /= np.linalg.norm(ends, axis=1, keepdims=True)
    return C * np.sqrt((d0 * ends[:, 1]**2 + d1 * ends[:, 0]**2) / A)[:, None]
def fastest(Q, F, H, C, M, fab, squeeze):
    """The fastest wobble of the flat sheet, radians a second."""
    n = len(M); a, b, c = Q[:, 0], Q[:, 1], Q[:, 2]; Dm = np.stack([b - a, c - a], 2); I = np.linalg.inv(Dm); A = np.abs(np.linalg.det(Dm)) / 2; g = np.stack([-(I[:, 0] + I[:, 1]), I[:, 0], I[:, 1]], 1); w = 1 / np.sqrt(M); rows = []
    r = lambda idx, val, col: sp.csr_matrix((val.ravel(), (np.repeat(np.arange(len(idx)), idx.shape[1]), col.ravel())), shape=(len(idx), 2 * n))
    B = [r(F, g[:, :, 0] * np.sqrt(fab[1] * A)[:, None], F * 2), r(F, g[:, :, 1] * np.sqrt(fab[2] * A)[:, None], F * 2 + 1), sp.csr_matrix((np.concatenate([(g[:, :, 1] * np.sqrt(fab[3] * A)[:, None]).ravel(), (g[:, :, 0] * np.sqrt(fab[3] * A)[:, None]).ravel()]), (np.tile(np.repeat(np.arange(len(F)), 3), 2), np.concatenate([(F * 2).ravel(), (F * 2 + 1).ravel()]))), shape=(len(F), 2 * n))]
    B = sp.vstack(B) @ sp.diags(np.repeat(w, 2)); x = np.random.default_rng(0).normal(size=2 * n)
    for _ in range(60): x = B.T @ (B @ x); l = np.linalg.norm(x); x /= l
    Q = sp.csr_matrix((C.ravel(), (np.repeat(np.arange(len(H)), 4), H.ravel())), shape=(len(H), n)) @ sp.diags(w); y = np.random.default_rng(0).normal(size=n)
    for _ in range(60): y = Q.T @ (Q @ y); m = np.linalg.norm(y); y /= m
    return l**.5, m**.5


def widths():
    """How many bytes one of each of the record's pointers points at, as scene.slang says: what a buffer holds less of, a kernel would write past its end."""
    import re, os
    text = re.sub(r'//.*', '', open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'scene.slang')).read()); size = dict(uint=4, int=4, float=4, uint16_t=2, uint64_t=8, **{f'{t}{n}': 4 * n for t in ('uint', 'int', 'float') for n in (2, 3, 4)})
    for name, body in re.findall(r'struct (\w+) \{([^}]*)\}', text):
        if name == 'Scene': return {k: size[t] for t, k in re.findall(r'(\w+)\* (\w+);', body)}
        size[name] = sum(size[t] * len(v.split(',')) for t, v in re.findall(r'(\w+) ([^;]+);', body))
def layers(P, E, hem):
    """How many layers lie at each element of E (its middle in the pattern), and how much stiffer they bend. hem: (where the edge is, from the pattern's points: True on it; its width, metres; layers; times as stiff)."""
    if hem is None: return np.ones(len(E)), np.ones(len(E))
    from scipy.spatial import cKDTree
    d = cKDTree(P[hem[0](P)]).query(P[E].mean(1))[0] < hem[1]; return np.where(d, hem[2], 1.), np.where(d, hem[3], 1.)
def along(s, P, F, carried):
    """Of each point's mass and that of the air which it takes along across its face, the air's share. `carried`, kg/m2, is what a wave of length pi carried / 1.2 takes along on both sides; near a free edge the air gets round it."""
    if not carried: return 0.
    from scipy.spatial import cKDTree
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); u, k = np.unique(e, axis=0, return_counts=True); m = carried * np.sqrt(1 - np.exp(-2 * (2 * 1.2 / carried) * cKDTree(P[np.unique(u[k == 1])]).query(P)[0])); return m / (m + s.fab[0])
def size(n): return 1 << int(np.ceil(np.log2(2 * n)))      # of the table that finds a pair again


class Run:
    """pattern: points (metres, warp along x) and faces; start: their places; fabric; held: numbers of points that stay, or (points, body points) that go along; bodies: list of (points at rest, faces, pose(t) or None)."""
    def __init__(s, pattern, F, start, fabric='cotton', held=None, bodies=(), wind=(0, 0, 0), gust=0., gust_size=1.5, fps=60, gap=None, mu=.35, squeeze=1., contact=True, safety=.55, card=None, pull=None, loss=.001, t0=0., verbose=True, period=1e-3, fold=(), calm=0., corners=None, pattern_of=None, air=False, still=.05, soft=1., hem=None, calmer=.3, damp=.3):
        s.fps, s.fab, s.t, s.pull = fps, FABRIC[fabric] if isinstance(fabric, str) else fabric, t0, pull; s.fab = fab = (s.fab[0], *(k * soft for k in s.fab[1:4]), *s.fab[4:]); s.seam = corners is not None; pattern = np.asarray(pattern if pattern_of is None else pattern[pattern_of], float); o = mesh.order(pattern); inv = np.empty(len(o), int); inv[o] = np.arange(len(o)); s.numbers = o; P = pattern[o]; Q = P[inv[F]] if corners is None else corners[0][corners[1]]; F = inv[F]; s.P, s.F, s.n = P, F, len(P); X = np.asarray(start, float)[o]
        s.c = c = card or Card(); H = mesh.edges(F)[1]; T = Tiles(s.n, F, H); s.T = T; H = T.H; s.rest = lengths(F, Q, T.E); s.h = float(np.median(s.rest)); gap = gap or min(.0025, .33 * s.h); s.gap = gap
        A = np.abs(x2(Q[:, 1] - Q[:, 0], Q[:, 2] - Q[:, 0])) / 2; A_ = A * layers(P, F, hem)[0]; M = np.zeros(s.n); [np.add.at(M, F[:, k], fab[0] * A_ / 3) for k in range(3)]; s.M = M; C = folds(F, Q, H, fab[4], fab[5]) * layers(P, H, hem)[1][:, None]**.5; w1, w2 = fastest(Q, F, H, C, M, fab, squeeze); s.omega = (w1, w2)
        held_c, held_b = (held if isinstance(held, tuple) else (held, None)) if held is not None else (np.zeros(0, int), None); held_c = inv[np.asarray(held_c, int)]; w = 1 / M; w[held_c] = 0
        dt = safety * 2 / w1; step = 1 / fps; per = max(1, int(np.ceil(step / period))); subs = int(np.ceil(step / per / dt)); s.per, s.subs, s.dt = per, subs, step / per / subs; s.contact = contact; s.air = air
        s.bodies = list(bodies); bn = [len(b[0]) for b in s.bodies]; s.bn = sum(bn); BF = [b[1] + s.n64(s.n) for b in s.bodies]
        # bodies' points stand behind the cloth's, from the next whole tile on
        base = s.n64(s.n); s.base = base; tiles = [T]; at = base; s.bodyOrder = []; bp = []; faces = [F]
        for b in s.bodies: q = mesh.order(b[0]); i = np.empty(len(q), int); i[q] = np.arange(len(q)); s.bodyOrder.append((q, at - base)); tiles.append(Tiles(len(q), i[b[1]], base=at, elastic=False) if len(b[1]) else mesh.NoTiles(len(q), at)); faces.append(i[b[1]] + at); bp.append((q, b[2])); at = s.n64(at + len(q))
        s.bp = bp; s.fold = [(f,) if isinstance(f, int) else tuple(f) for f in fold]; N = max(at, base + 1); s.N = N      # fold: bodies, or several that close one another, whose skin may fold into itself
        for g, f in enumerate(s.fold):
            for i in f: tiles[1 + i].rec[:, 14] = g + 1
        s.bodyN = N - base
        cat = lambda k: np.concatenate([getattr(t, k) for t in tiles]); rec = []; no = np.zeros(6, int)
        for t in tiles: r = t.rec.astype(np.int64); r[:, 2] += no[0]; r[:, 4] += no[1]; r[:, 6] += no[2]; r[:, 10] += no[3]; r[:, 12] += no[4]; rec.append(r); no[:5] += [len(t.rim), len(t.tri), len(t.hin), len(t.otri), len(t.oedge)]
        rec = np.concatenate(rec).astype(np.uint32); s.tileN = len(rec); q_ = Q[T.triid]; Dm = np.stack([q_[:, 1] - q_[:, 0], q_[:, 2] - q_[:, 0]], 2); I = np.linalg.inv(Dm); face = np.concatenate([I[:, 0], I[:, 1]], 1); face = np.concatenate([face[:, [0, 1, 2, 3]], np.abs(np.linalg.det(Dm))[:, None] / 2 * layers(P, F[T.triid], hem)[0][:, None]], 1).astype(np.float32); s.face_ = face
        FF = np.concatenate(faces); k = np.argsort(FF.T.ravel(), kind='stable'); fgat = np.tile(np.arange(len(FF)), 3)[k]; foff = np.searchsorted(FF.T.ravel()[k], np.arange(N + 1)); x0 = np.zeros((N, 3), np.float32); x0[:s.n] = X; W = np.zeros(N, np.float32); W[:s.n] = w; thick = .04 * float(A.sum())**.5 if s.air else 0.; share = np.zeros(N, np.float32); s.run = 1 << max(0, int(np.log2(max(1., s.n * (thick / 1.5)**2 / A.sum())))); s.stirN = -(-s.n // s.run); share[:s.n] = along(s, P, F, 1.2 * thick); B = c.buffer; z = lambda n, d='f4', w=(): B(None, n, d, w)
        s.b = b = dict(X=B(x0), S0=z(N, 'f4', (6,)), S1=z(N, 'f4', (6,)), F=z(N, 'i4', (4,)), w=B(W), air=B(share), push=z(N, 'f4', (3,)), tiles=B(rec), rim=B(cat('rim')), tri=B(cat('tri')), hin=B(T.hin), off=B(T.off), gat=B(T.gat), otri=B(cat('otri')), oedge=B(cat('oedge')), near=B(cat('near')), face=B(face), fold=B(C[T.hinid].astype(np.float32)), faces=B(FF.astype(np.uint32)), lumps=z(s.tileN, 'f4', (7,)), way=z(s.n, 'f4', (3,)), face1=z(s.n, 'f4', (3,)), turn=z(s.n, 'f4'), **{'from': z(s.n, 'f4', (3,))}, stirs=z(s.n, 'f4', (3,)), slip=z(s.n, 'f4', (3,)), flow=z(s.n, 'f4', (3,)), stir=z(s.stirN, 'f4', (6,)), loose=z(s.n, 'f4', (2,)), fgat=B(fgat.astype(np.uint32)), foff=B(foff.astype(np.uint32)), boxes=z(s.tileN, 'f4', (17,)))
        s.maxPairs, s.maxHits = max(4096, s.tileN * 24), max(65536, s.n * 8); b.update(pairs=z(s.maxPairs, 'u4', (2,)), hits=z(s.maxHits, 'u4', (7,)), before=z(s.maxHits, 'u4', (7,)), table=z(size(s.maxHits), 'u4'), count=z(16, 'u4'), bodyP=z(s.bodyN, 'f4', (3,)), bodyV=z(s.bodyN, 'f4', (3,)), bodyP1=z(s.bodyN, 'f4', (3,)), bodyV1=z(s.bodyN, 'f4', (3,)), many=B(np.full(N, 16, np.uint32)), away=z(s.bodyN, 'u4'), room=B(np.full(N, 0xffffffff, np.uint32)))
        s.quantum = float(np.median(M)) * gap / s.dt**2 * 2e-9          # contact's smallest push: 2e-8 of the gap deep. Finer than `still`, or what lies would toggle between two of them for ever
        s.num = dict(points=N, cloth=s.n, tileN=s.tileN, clothTiles=len(T.rec), faceN=len(F), edgeN=len(T.E), bodies=s.bodyN if s.bodies else 0, maxPairs=s.maxPairs, maxHits=s.maxHits, base=s.base, kWarp=fab[1], kWeft=fab[2], kShear=fab[3], squeeze=squeeze, damp=damp * s.dt, foldDamp=min(loss, .4 / (s.dt * w2 * w2)), dt=s.dt, subs=subs, run=s.run, stirN=s.stirN, gap=gap, slack=gap, mu=mu, hard=.12, soak=.1, gx=0., gy=0., gz=-G9, airN=.5 * 1.2 * 1.6, airT=.5 * 1.2 * .05, thick=thick, calmer=calmer, wx=wind[0], wy=wind[1], wz=wind[2], gust=gust, gustSize=gust_size, quantum=s.quantum, still=still, calm=0.); s.scene = B(None, 1024, 'u1'); s.write()
        d = dict(MOST_POINTS=int(T.most[0]), MOST_FACES=int(T.most[1]), MOST_HINGES=int(T.most[2])); s.k = {n: c.kernel(f, n, **(d if f == 'step' else {})) for f, n in (('step', 'move'), ('slow', 'rebase'), ('slow', 'bodies'), ('slow', 'pins'), ('slow', 'feel'), ('slow', 'gather'), ('slow', 'press'), ('touch', 'boxes'), ('touch', 'pairs'), ('touch', 'args'), ('touch', 'find'), ('touch', 'touch'), ('touch', 'lumps'), ('touch', 'remember'), ('touch', 'recall'), ('touch', 'folded'))}
        s.pinbuf = None
        if held_b is not None:
            q, a = s.bodyOrder[0]; i = np.empty(len(q), int); i[q] = np.arange(len(q)); held_b = i[np.asarray(held_b)] + a      # of the first body
            s.pinbuf = B(np.stack([held_c, np.asarray(held_b)], 1).astype(np.uint32))
        s.again = 0; s.turn = 0; s.fewest = per; s.steps = per * subs; s.calls = 0; s.wait = 4; s.tried = False; s.calm = t0 + calm; s.shortest = 1 / fps / per; s.flip = 0; s.v0 = np.zeros((s.n, 3), np.float32); s.pose(s.t); s.setbodies(s.t); s.lastcount = None
        if verbose: print(f'{c.name}: {s.n} points {s.h * 1e3:.1f} mm apart, {s.bn} of bodies; wobble {w1:.0f} and {w2:.0f} rad/s; {per} x {subs} steps of {s.dt * 1e6:.1f} us a frame of 1/{fps}; tiles read {T.most}', flush=True)
    @staticmethod
    def n64(n): return (n + 63) // 64 * 64
    def write(s):
        for k, w in widths().items(): b = s.b[k]; assert w <= 4 or w == b.size // b.shape[0], f'{k}: {b.shape} of {b.dtype} where the kernels take {w} bytes each'
        order = 'away X S0 S1 F w air push tiles rim tri hin off gat otri oedge near face fold faces fgat foff boxes pairs hits count bodyP bodyV bodyP1 bodyV1 many room loose lumps before table way stirs slip flow stir from turn face1'.split(); s.scene.put(np.frombuffer(np.array([s.b[k].at for k in order], np.uint64).tobytes() + push('11I', size(s.maxHits), *list(s.num.values())[:10]) + push('7f3I20f', *list(s.num.values())[10:]), np.uint8))
    def touching(s):
        """The pairs that rub, with how far each was dragged."""
        n = min(int(s.b['count'].get()[7]), s.maxHits); h = s.b['before' if s.turn else 'hits'].get(n); return h[(h[:, 4:].view(np.float32) != 0).any(1)]
    def touch(s, h): s.b['before' if s.turn else 'hits'].put(h) if len(h) else None; k = s.b['count'].get(); k[7] = len(h); k[8] = (len(h) + 63) // 64; k[9] = k[10] = 1; s.b['count'].put(k)
    def state(s):
        """All that the next frame hangs on."""
        return (s.t, s.per, s.calls, s.wait, s.tried), s.b['S1' if s.flip else 'S0'].get(), *(s.b[k].get() for k in ('X', 'many', 'way')), s.touching(), s.b['loose'].get(), s.b['face1'].get(), s.b['flow'].get()
    def resume(s, q): s.t, per, s.calls, s.wait, s.tried = q[0]; s.periods(per, s.steps); s.b['S1' if s.flip else 'S0'].put(q[1]); [s.b[k].put(a) for k, a in zip(('X', 'many', 'way'), q[2:5])]; s.touch(q[5]); s.b['loose'].put(q[6]); s.b['face1'].put(q[7]); s.b['flow'].put(q[8]); s.setbodies(s.t); return s
    def periods(s, per, steps):
        """A frame in so many periods, of not fewer steps in all."""
        if per == s.per: return
        s.per = per; s.subs = -(-steps // per); s.dt = 1 / s.fps / per / s.subs; s.num.update(dt=s.dt, subs=s.subs); s.write()
    def pose(s, t):
        p = np.zeros((s.bodyN, 3), np.float32)
        for (q, f), (o, a) in zip(s.bp, s.bodyOrder): p[a:a + len(q)] = np.asarray(f(t))[q]
        return p
    def setbodies(s, t): e = 1e-3; s.now = (s.pose(t), (s.pose(t + e) - s.pose(t - e)) / (2 * e)) if s.bodies else None
    def p(s, sub=0, t=0., a=(0, 0, 0, 0), b=(0, 0, 0, 0), c=(0, 0, 0, 0), i=(0, 0, 0, 0)): return push('QIIf4f4f4f4I', s.scene.at, s.flip, sub, t, *a, *b, *c, *i)
    def step(s):
        """One frame of film. A list that ran over is made longer and the frame done again, so no pair is ever left out."""
        b, c = s.b, s.c; old = s.t, s.now, s.flip, b['S1' if s.flip else 'S0'].get(), b['X'].get(), b['many'].get(), b['way'].get(), s.touching(), b['loose'].get(), b['face1'].get(), b['flow'].get(); spent = 0.
        steps = s.steps; slow = .4 * (s.gap * 2) * s.fewest * s.fps if s.t < s.calm - 1e-9 else 0.      # a start under strain comes loose slowly: no further in a period than what is looked for
        if slow != s.num['calm']: s.num['calm'] = slow; s.write()
        began = s.per
        while True:
            spent += s.once(); k = b['count'].get(); p, h, astray = int(k[1]), int(k[2]), int(k[3]) if s.contact else 0; s.lastcount = k.copy(); assert not k[11], 'a pair found no place in the table'; k[1] = k[2] = k[3] = 0; b['count'].put(k)
            if p <= s.maxPairs and h <= s.maxHits and (not astray or s.subs == 1): 
                s.shortest = min(s.shortest, 1 / s.fps / s.per); s.calls = 0 if astray or s.per != began else s.calls + 1      # periods stay as short as the last frame needed, and are tried longer after four that went well, or after twice as many as the last time if that failed
                if s.per > began and s.tried: s.wait = min(2 * s.wait, 64)
                elif s.calls == 1 and s.tried: s.wait = 4
                s.tried = False
                if s.calls >= s.wait and s.per > s.fewest: s.periods(s.per // 2, steps); s.calls = 0; s.tried = True
                return spent
            s.again += 1
            if astray and s.subs > 1: s.periods(2 * s.per, steps)
            if p > s.maxPairs: s.maxPairs = int(p * 1.5); b['pairs'].free(); b['pairs'] = c.buffer(None, s.maxPairs, 'u4', (2,)); s.num['maxPairs'] = s.maxPairs
            if h > s.maxHits:
                s.maxHits = int(h * 1.5); s.num['maxHits'] = s.maxHits
                for q in ('hits', 'before', 'table'): b[q].free()
                b['hits'], b['before'], b['table'] = c.buffer(None, s.maxHits, 'u4', (7,)), c.buffer(None, s.maxHits, 'u4', (7,)), c.buffer(None, size(s.maxHits), 'u4')
            s.write(); s.t, s.now, s.flip = old[:3]; b['S1' if s.flip else 'S0'].put(old[3]); b['X'].put(old[4]); b['many'].put(old[5]); b['way'].put(old[6]); s.touch(old[7]); b['loose'].put(old[8]); b['face1'].put(old[9]); b['flow'].put(old[10]); c.fill(b['F']); c.fill(b['room'], 0xffffffff)
    def once(s):
        c, k, g = s.c, s.k, lambda n: ((n + 63) // 64,); h = 1 / s.fps
        if s.bodies:
            a = s.now; s.setbodies(s.t + h); b = s.now
            for q, d in (('bodyP', a[0]), ('bodyV', a[1]), ('bodyP1', b[0]), ('bodyV1', b[1])): s.b[q].put(d)
        if s.fold:          # told before the step, from the body at both of its ends
            q = s.b['X'].get(s.n); far = .05 + 2 * h * float(np.abs(s.b['way'].get()).max()); lo, hi = q.min(0) - far, q.max(0) + far
            for e in (0, 1): c.run(k['lumps'], (s.tileN - len(s.T.rec),), s.p(i=(e, 0, 0, 0))); c.run(k['folded'], g(s.bodyN), s.p(a=(2 * s.gap, 0, 0, 0), b=(*lo, 0), c=(*hi, 0), i=(e, 0, 0, 0)))
        T = s.dt * s.subs
        for j in range(s.per):
            t = s.t + j * T; ad = dict(a=(h, j / s.per, (j + 1) / s.per, T))
            c.run(k['rebase'], g(s.n), s.p())
            if s.bodies: c.run(k['bodies'], g(s.bodyN), s.p(**ad))
            if s.pinbuf is not None: x = s.pinbuf.at; c.run(k['pins'], g(s.pinbuf.shape[0]), s.p(i=(s.pinbuf.shape[0], x & 0xffffffff, x >> 32, 0), **ad))
            f = s.pull(t) if s.pull else None; c.run(k['feel'], g(s.n), s.p(t=t, a=(0, 0, 0, 1 if f else 0), b=(*f[0], f[1]) if f else (0, 0, 0, 0), c=(*f[2], 0) if f else (0, 0, 0, 0)))
            if s.air: c.run(k['gather'], (s.stirN,), s.p()); c.run(k['press'], g(s.n), s.p())
            if s.contact:
                c.fill(s.b['table']); s.turn ^= 1; w = (0, 0, 0, s.turn); c.run(k['remember'], (1,), s.p(i=w), indirect=(s.b['count'], 32))
                c.run(k['boxes'], (s.tileN,), s.p()); c.run(k['pairs'], (len(s.T.rec),), s.p()); c.run(k['args'], (1,), s.p()); c.run(k['find'], (1,), s.p(i=w), indirect=(s.b['count'], 16)); c.run(k['args'], (1,), s.p(i=(1, 0, 0, 0))); c.run(k['recall'], (1,), s.p(i=w), indirect=(s.b['count'], 32))
            for q in range(s.subs):
                if s.contact: c.run(k['touch'], (1,), s.p(sub=q, i=w), indirect=(s.b['count'], 32))
                c.run(k['move'], (len(s.T.rec),), s.p(sub=q)); s.flip ^= 1
        r = c.go(); s.t += h; v = s.b['S1' if s.flip else 'S0'].get(s.n)[:, 3:]
        if not np.isfinite(v).all() or np.abs(v).max() > 300: raise SystemExit(f'BLOWN UP at {s.t:.3f} s: {int((~np.isfinite(v)).any(1).sum())} points not finite, fastest {np.nanmax(np.abs(v)):.0f} m/s')
        return r
    def left_out(s):
        """Of each body the points that are no obstacle in this frame, by the author's numbers."""
        a = s.b['away'].get(); return [np.sort(q[a[o:o + len(q)] != 0]) for q, o in s.bodyOrder]
    def read(s):
        """Places in the author's own order, and speeds: the mean over the last period, for the momentary one quivers."""
        S = s.b['S1' if s.flip else 'S0'].get(s.n); X = s.b['X'].get(s.n); x = np.empty_like(X); v = np.empty_like(X); x[s.numbers] = X + S[:, :3]; v[s.numbers] = s.b['way'].get()
        return x, v
