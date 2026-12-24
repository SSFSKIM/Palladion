"""The test pictures of lines in space: python cases.py OUTDIR [name...]   Each writes NAME.case (truth.cpp reads it) and NAME.form (what the
GPU's records are made of: every point at the shutter's opening and close, the pieces far to near)."""
import sys, struct, numpy as np
rng = np.random.default_rng
def write(out, name, W, H, pts, col, curves, f=1000., c=None, spheres=(), scol=(), panes=(), haze=0., hcol=(0, 0, 0), wall=0., wcol=(0, 0, 0), dcol=None, split=0., bg=(0, 0, 0), stands=None, to_mid=None):
    """pts (T, N, 4): x, y in pixels, depth, width in pixels; curves: lists of point numbers that follow one another."""
    pts, col = np.asarray(pts, np.float32), np.asarray(col, np.float32); T, N = pts.shape[:2]; cx, cy = c or (W / 2, H / 2)
    lens = np.array([len(k) - 1 for k in curves]); a = np.concatenate([k[:-1] for k in curves]); b = np.concatenate([k[1:] for k in curves]); cv = np.repeat(np.arange(len(curves)), lens); pc = np.stack([a, b, cv, 0 * a], 1).astype(np.int32)
    with open(f"{out}/{name}.case", "wb") as o:
        o.write(struct.pack("<8i18f", 0x4c33, W, H, T, N, len(pc), len(spheres), len(panes), f, cx, cy, haze, *hcol, wall, *wcol, *bg, split, *(dcol or wcol))); [o.write(np.asarray(x, d).tobytes()) for x, d in ((pts, "<f4"), (col, "<f4"), (pc, "<i4"), (np.asarray(spheres), "<f4"), (np.asarray(scol), "<f4"), (np.asarray(panes), "<f4"))]
    # the records: a point holds its places at both ends of the shutter and how far along its curve it lies
    # stands: {curve: (its points where they stand, share of its length at the opening, at the close)}: a curve that is drawn on is cut, and its points don't run
    p0, p1 = pts[0].copy(), pts[-1].copy(); arc = np.zeros((N, 2), np.float32); whole = np.zeros((N, 2), np.float32); prev, nxt = np.arange(N), np.arange(N)
    prev[b], nxt[a] = a, b
    for k, (q, _, _) in (stands or {}).items(): p0[curves[k]] = p1[curves[k]] = q
    for j, p in enumerate((p0, p1)):
        d = np.hypot(*(p[b, :2] - p[a, :2]).T); s = np.concatenate([[0], np.cumsum(d)]); st = np.concatenate([[0], np.cumsum(lens)]); base = np.repeat(s[st[:-1]], lens); arc[a, j] = s[:-1] - base; arc[b, j] = s[1:] - base; tot = np.repeat(s[st[1:]] - s[st[:-1]], lens); whole[a, j] = whole[b, j] = tot
    pm = pts[T // 2].copy() if T % 2 else (pts[T // 2 - 1] + pts[T // 2]) / 2
    for k, (q, _, _) in (stands or {}).items(): pm[curves[k]] = q
    for k, (_, e0, e1) in (stands or {}).items(): whole[curves[k], 0] *= e0; whole[curves[k], 1] *= e1
    ends = np.zeros((N, 2), "<u4"); ends[a, 0] = ends[b, 0] = np.repeat([k[0] for k in curves], lens); ends[a, 1] = ends[b, 1] = np.repeat([k[-1] for k in curves], lens)
    rec = np.concatenate([p0, p1, col, arc, whole, ends.view("<f4"), pm], 1).astype("<f4")  # 22 numbers
    z = (p0[a, 2] + p0[b, 2] + p1[a, 2] + p1[b, 2]); o = np.argsort(-z, kind="stable"); q = np.stack([prev[a], a, b, nxt[b]], 1)[o].astype("<u4")
    m = np.zeros(4, "<f4")  # how the solid things move over the shutter, in pixels
    if len(spheres): s = np.asarray(spheres)[0]; P = lambda v: np.array([v[0] / v[2] * f, v[1] / v[2] * f]); m[:2] = P(s[-1]) - P(s[0])
    with open(f"{out}/{name}.form", "wb") as g: g.write(struct.pack("<4I4f", N, len(q), W, H, f, cx, cy, 0.)); g.write(np.asarray(to_mid if to_mid is not None else [np.eye(3, 4)] * 2, "<f4").tobytes()); g.write(rec.tobytes()); g.write(q.tobytes())
    seg = np.hypot(*(pts[:, b, :2] - pts[:, a, :2]).transpose(2, 0, 1)); mv = np.hypot(*(p1[a, :2] - p0[a, :2]).T); print(f"{name}: {W}x{H}, {len(curves)} curves, {len(q)} pieces, length px {np.percentile(seg, [5, 50, 95]).round(1)}, width {np.percentile(pts[..., 3], [5, 50, 95]).round(2)}, moves {np.percentile(mv, [5, 50, 95]).round(1)}, solids move {m[:2].round(1)}")
def runs(n, k): return [np.arange(i * k, i * k + k) for i in range(n)]
def rest(o, name="rest", move=(0., 0.)):
    """widths from a quarter of a pixel to six, straight at every slope and in a spiral; light on dark, dark on light"""
    W, H = 960, 540; P, C, cv = [], [], []
    for half in (0, 1):
        for i, w in enumerate((.25, .5, .75, 1., 1.5, 2., 3., 4., 6.)):
            cx, cy = 60 + (i % 5) * 95 + 480 * half, 75 + 130 * (i // 5) * 2 // 2
            for j in range(9):
                t = (j + .37) / 9 * np.pi; r0, r1 = 14, 44; base = len(P); d = np.array([np.cos(t), np.sin(t)])
                for r in np.linspace(r0, r1, 4): P.append((*(np.array([cx, cy]) + d * r), 5., w)); C.append((4, 3.2, 2, 1) if not half else (.02, .02, .03, 1))
                cv.append(np.arange(base, base + 4))
            base = len(P); n = 60; cy2 = 330 + 125 * (i // 5)
            for k in range(n): s = k / (n - 1); a = s * 4.4 * np.pi; r = 5 + 40 * s; P.append((cx + r * np.cos(a), cy2 + r * np.sin(a), 5., w)); C.append((4, 3.2, 2, 1) if not half else (.02, .02, .03, 1))
            cv.append(np.arange(base, base + n))
    p = np.array(P); q = np.stack([p + np.array([move[0] * t, move[1] * t, 0, 0]) for t in np.linspace(0, 1, 3)])
    write(o, name, W, H, q, C, cv, wall=10., wcol=(.01, .012, .02), split=480., dcol=(.75, .72, .66))
def field(seed):
    g = rng(seed); k = g.normal(size=(10, 3)) * 1.9; ph = g.uniform(0, 6.3, 10); am = g.normal(size=10) / np.linalg.norm(k, axis=1)
    def v(p): grad = ((np.cos(p @ k.T + ph) * am)[..., None] * k).sum(-2); u = np.cross(p, grad); return u
    return v
def rot(axis, a):
    x = np.asarray(axis, float); x /= np.linalg.norm(x); K = np.array([[0, -x[2], x[1]], [x[2], 0, -x[0]], [-x[1], x[0], 0]]); return np.eye(3) + np.sin(a) * K + (1 - np.cos(a)) * K @ K
def threads(n, k, length, go, seed=1):
    """n threads of k pieces in a flow round the unit ball, each `length` long at the mean speed, which run on by `go` of it: places (n, k+1, 3) as a function of the time"""
    g = rng(seed); p = g.normal(size=(n, 3)); p /= np.linalg.norm(p, axis=1)[:, None]; v = field(seed); path = [p]; steps = 3 * k; h = length / k / 1.0
    for _ in range(steps): q = path[-1]; m = q + .5 * h * v(q); m /= np.linalg.norm(m, axis=1)[:, None]; q = q + h * v(m); path.append(q / np.linalg.norm(q, axis=1)[:, None])
    path = np.array(path)  # (steps+1, n, 3)
    def at(t):
        s = np.arange(k + 1) + (k * .5 + t * go * k); i = np.minimum(s.astype(int), steps - 1); u = (s - i)[:, None, None]; return (path[i] * (1 - u) + path[i + 1] * u).transpose(1, 0, 2)
    return at
def seen(p, R, eye, f, W, H, c=None):
    """world places (…, 3) -> x, y in pixels, depth; R's rows are right, down, forward"""
    q = (p - eye) @ R.T; z = np.maximum(q[..., 2], 1e-3); cx, cy = c or (W / 2, H / 2); return np.stack([q[..., 0] / z * f + cx, q[..., 1] / z * f + cy, q[..., 2]], -1)
def look(eye, at, up=(0, 0, 1)):
    z = np.asarray(at, float) - eye; z /= np.linalg.norm(z); x = np.cross(z, up); x /= np.linalg.norm(x); return np.stack([x, np.cross(z, x), z])
def globe(o, name, W, H, n, k, turn, go, eyes, f, T=9, wide=1.4, arcs=0, seed=1, c=None, length=.22, high=1.012):
    at = threads(n, k, length, go, seed); P, S = [], []; ts = np.linspace(0, 1, T); cam = lambda t: (np.asarray(eyes(t)[0], float), look(*eyes(t))); em, Rm = cam(.5); back = [np.concatenate([Rm @ cam(t)[1].T, (Rm @ (cam(t)[0] - em))[:, None]], 1) for t in (0., 1.)]; g = rng(5); arc = []
    for _ in range(arcs):
        a, b = g.normal(size=(2, 3)); a /= np.linalg.norm(a); b = b - a * (a @ b); b /= np.linalg.norm(b); s = np.linspace(0, 2.2, 61)[:, None]; arc.append((np.cos(s) * a + np.sin(s) * b) * (1.03 + .16 * np.sin(s / 2.2 * np.pi)))
    arc = np.array(arc).reshape(-1, 61, 3)
    for t in ts:
        eye, to = eyes(t); R = look(eye, to); M = rot((.2, .1, 1), turn * t); p = at(t) * high; pt = np.concatenate([(p @ M.T).reshape(-1, 3), arc.reshape(-1, 3) @ M.T]); q = seen(pt, R, eye, f, W, H, c)
        taper = np.concatenate([np.tile(np.linspace(.25, 1, k + 1), n) * wide, np.full(arc.shape[0] * 61, 2.2)]); P.append(np.concatenate([q, taper[:, None]], 1)); S.append((*(R @ (-np.asarray(eye, float))), 1.))
    P = np.array(P); tint = rng(seed).uniform(0, 1, (n, 1)); C = np.concatenate([np.repeat(np.concatenate([3 * (1 - .3 * tint), 2.6 - .4 * tint, 1.5 + 1.6 * tint, 0 * tint + 1], 1), k + 1, 0), np.tile([.9, .35, .05, 1.], (arc.shape[0] * 61, 1))])
    cv = runs(n, k + 1) + [n * (k + 1) + r for r in runs(arc.shape[0], 61)]
    # drop what no picture shows: outside the frame, or behind the ball for the whole shutter
    keep = []
    for r in cv:
        q = P[:, r]; x, y, z = q[..., 0], q[..., 1], q[..., 2]; m = 12
        if z.min() < .05 or x.max() < -m or x.min() > W + m or y.max() < -m or y.min() > H + m: continue
        s = np.array(S)[:, None, :3]; ray = np.stack([(x - (c or (W / 2, H / 2))[0]) / f, (y - (c or (W / 2, H / 2))[1]) / f, 1 + 0 * x], -1); A = (ray * ray).sum(-1); B = (ray * s).sum(-1); D = B * B - A * ((s * s).sum(-1) - 1); hid = (D > 0) & ((B - np.sqrt(np.maximum(D, 0))) / A < z - .005); hid.all() or keep.append(r)
    use = np.concatenate(keep); new = -np.ones(P.shape[1], int); new[use] = np.arange(len(use)); write(o, name, W, H, P[:, use], C[use], [new[r] for r in keep], f=f, c=c, to_mid=back, spheres=[S], scol=[(.035, .09, .2, 1)])
def wind(o): globe(o, "wind", 960, 540, 10000, 8, .014, .12, lambda t: (np.array([3.2, -1.2, 1.1]), np.array([.2, .35, .1])), 1500., wide=1.4)
def rush(o): globe(o, "rush", 640, 360, 4000, 8, .02, .12, lambda t: (np.array([2.3, -1.2, .9]) + np.array([-.05, .045, .015]) * t, np.array([.1, .55, .25])), 1100., T=17, wide=1.6, arcs=26, seed=2)
def glass(o):
    W, H = 640, 360; P = []; n, k = 90, 96; g = rng(3); az = g.uniform(0, 2 * np.pi, n); L = g.uniform(.5, 2.4, n)
    for t in np.linspace(0, 1, 9):
        th = np.linspace(.1, np.pi - .1, k + 1)[None]; r = L[:, None] * np.sin(th) ** 2; p = np.stack([r * np.sin(th) * np.cos(az)[:, None], r * np.sin(th) * np.sin(az)[:, None], r * np.cos(th)], -1).reshape(-1, 3); eye = np.array([5., 0.6 + .35 * t, 1.6]); R = look(eye, (0, 0, 0)); q = seen(p @ rot((0, 0, 1), .02 * t).T, R, eye, 620., W, H); P.append(np.concatenate([q, np.full((len(q), 1), 1.2) * 5 / q[:, 2:3]], 1))
    C = np.repeat(np.stack([.3 + 2 * g.uniform(size=n), .8 + 0 * az, 3. - 2 * g.uniform(size=n), 1 + 0 * az], 1), k + 1, 0)
    write(o, "glass", W, H, P, C, runs(n, k + 1), f=620., wall=9., wcol=(.05, .05, .06), dcol=(.5, .5, .48), split=420., haze=.09, hcol=(.10, .13, .17), panes=[(120, 40, 330, 320, 4.4, .02, .10, .09, .35), (250, 90, 520, 250, 5.4, .20, .06, .03, .45)])
def grow(o):
    W, H = 640, 360; P, Cc, cv = [], [], []; ts = np.linspace(0, 1, 9); g = rng(4); n = 90
    s = np.linspace(0, 1, n); helix = lambda s: np.stack([60 + 500 * s, 110 + 60 * np.sin(s * 25), 5 + np.cos(s * 25), 0 * s + 2.], -1)
    A = np.stack([helix(np.minimum(s, .55 + .028 * t)) for t in ts]); P.append(A); Cc.append(np.tile([3., 1.6, .4, 1], (n, 1))); cv.append(np.arange(n)); base = n
    q = helix(np.minimum(s, .578)); full = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(q[:, :2], axis=0).T))]); l = full[-1]; l0 = np.interp(.55, s, full)
    m = 260; at = g.uniform((0, 190), (W, H), (m, 2)); an = g.uniform(0, 6.28, m); sp = g.uniform(0, 45, m); ln = g.uniform(0, 7, m) * (g.uniform(size=m) > .3); d = np.stack([np.cos(an), np.sin(an)], 1); w = g.uniform(.4, 2.2, m)
    A = np.stack([np.concatenate([np.stack([at + d * (sp * (t - .5))[:, None], at + d * (sp * (t - .5) + ln)[:, None]], 1).reshape(-1, 2), np.full((2 * m, 1), 5.), np.repeat(w, 2)[:, None]], 1) for t in ts]); P.append(A); Cc.append(np.tile([9., 5., 1.5, 1], (2 * m, 1))); cv += [base + r for r in runs(m, 2)]; base += 2 * m
    m = 1500; at = g.uniform((0, 0), (W, 60), (m, 2)); A = np.stack([np.concatenate([np.repeat(at + np.array([2.5, .6]) * t, 2, 0), np.full((2 * m, 1), 8.), np.repeat(g.uniform(.2, 1., m) * 0 + .2 + .8 * ((np.arange(m) * .618) % 1) ** 3, 2)[:, None]], 1) for t in ts]); P.append(A); Cc.append(np.tile([6., 6., 7., 1], (2 * m, 1))); cv += [base + r for r in runs(m, 2)]
    write(o, "grow", W, H, np.concatenate(P, 1), np.concatenate(Cc), cv, wall=10., wcol=(.012, .014, .02), stands={0: (q, l0 / l, 1.)})
def full(o, name="full", turn=.012, eye=0., k=8): globe(o, name, 1920, 1080, 21000, k, turn, .12, lambda t: (np.array([3.2, -1.2, 1.1]) + eye * np.array([-.06, .055, .018]) * t, np.array([0, 0, 0.])), 1750., T=3, wide=1.5, seed=7, length=.16)
def fullrush(o): full(o, "fullrush", .02, 1.)
def full16(o): full(o, "full16", k=16)
def fullstill(o): full(o, "fullstill", 0.)
def slow(o): rest(o, "slow", (1.3, .7))
def pan(o): rest(o, "pan", (22., 6.))
ALL = dict(rest=rest, slow=slow, pan=pan, wind=wind, rush=rush, glass=glass, grow=grow)
TIMED = dict(full=full, fullrush=fullrush, full16=full16)
if __name__ == "__main__":
    for n in sys.argv[2:] or ALL: {**ALL, **TIMED}[n](sys.argv[1])
