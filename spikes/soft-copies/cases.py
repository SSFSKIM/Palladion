"""Test pictures of many soft copies: python cases.py OUTDIR WIDTH name...   Each writes NAME-WIDTH.case, which truth.cpp and the GPU's form read.

A copy is a flat picture: the points c + a u + b v, u and v from 0 to 1, in the camera's space (x right, y down, z ahead), at K moments evenly over the shutter,
with a colour and an opacity. Solids are the same without pictures, opaque, chequered in two colours so that a wrong edge shows. The shutter is 180 degrees at 24 pictures a second.
File: 16 words (magic, W, H, K, N, solids, pictures, picture side, f, cx, cy, ground 3, 0, 0), then float32 [K][N][12] (a, b, c, colour), [N][4] (opacity, picture, light alone, 0),
[K][solids][12], [solids][8] (second colour, cells along a, along b, 0 0 0), pictures [n][side][side][4] linear light times alpha, alpha; then two 3 x 4: from the camera at the
opening and at the close to the camera in the middle."""
import sys, struct, os, numpy as np
from pathlib import Path
rng = np.random.default_rng; K = 17; TS = np.linspace(0, 1, K); OPEN = 1 / 48; SIDE = 128; F = np.float32; FRAME = int(os.environ.get("FRAME", 0))      # FRAME=k: the shutter of k pictures later, as NAMEfk
def unit(x): x = np.asarray(x, float); return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1e-12)
def look(eye, at, up=(0, 0, 1)): z = unit(np.asarray(at, float) - eye); x = unit(np.cross(z, up)); return np.stack([x, np.cross(z, x), z])
def spin(axis, a):     # (N,3), (N,) -> (N,3,3)
    x = unit(axis); c, s = np.cos(a)[:, None, None], np.sin(a)[:, None, None]; K_ = np.zeros((len(x), 3, 3)); K_[:, 0, 1], K_[:, 0, 2], K_[:, 1, 0], K_[:, 1, 2], K_[:, 2, 0], K_[:, 2, 1] = -x[:, 2], x[:, 1], x[:, 2], -x[:, 0], -x[:, 1], x[:, 0]
    return c * np.eye(3) + s * K_ + (1 - c) * x[:, :, None] * x[:, None, :]
def noise(side, g, k=5, power=1.):
    """soft noise, 0 mean, about 1 large, periodic"""
    fx = np.fft.fftfreq(side) * side; r = np.hypot(*np.meshgrid(fx, fx)); a = np.where(r > .5, 1 / np.maximum(r, .5) ** (1 + power), 0) * (r < side / 3) * (r >= k * .3); n = np.fft.ifft2(np.fft.fft2(g.normal(size=(side, side))) * a).real; return n / n.std()
def grid(side=SIDE): c = (np.arange(side) + .5) / side * 2 - 1; return np.meshgrid(c, c)
def pic(alpha, rgb=(1, 1, 1)): a = np.clip(alpha, 0, 1)[..., None]; return np.concatenate([np.broadcast_to(np.clip(rgb, 0, 1), a.shape[:2] + (3,)) * a, a], -1).astype(F)
sm = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
def write(out, name, W, f, cam, solids, copies, pics, ground=(0, 0, 0), H=None, keep_all=False):
    """cam(t) -> eye, rows; copies(t) -> centre, along, across, colour (world); solids(t) -> list of (corner, a, b, colour, colour2, cells a, cells b)"""
    H = H or W * 9 // 16; keys, sk = [], []; opacity, which, plus = copies.opacity, copies.which, copies.plus
    if FRAME: name += f"f{FRAME}"
    for t in TS + 2 * FRAME:
        eye, R = cam(t); eye = np.asarray(eye, float); c, a, b, col = copies(t); keys.append(np.concatenate([a @ R.T, b @ R.T, (c - .5 * a - .5 * b - eye) @ R.T, np.broadcast_to(col, a.shape)], 1).astype(F)); s = solids(t); sk.append(np.array([np.concatenate([R @ np.asarray(q[1], float), R @ np.asarray(q[2], float), R @ (np.asarray(q[0], float) - eye), q[3]]) for q in s], F).reshape(-1, 12))
    em, Rm = cam(.5 + 2 * FRAME); back = [np.concatenate([Rm @ cam(t + 2 * FRAME)[1].T, (Rm @ (np.asarray(cam(t + 2 * FRAME)[0], float) - em))[:, None]], 1) for t in (0., 1.)]
    keys, sk = np.array(keys), np.array(sk); k = keys[:, :, None, 6:9] + keys[:, :, None, 0:3] * np.array([0, 1, 0, 1])[:, None] + keys[:, :, None, 3:6] * np.array([0, 0, 1, 1])[:, None]; z = k[..., 2]
    near = z.min((0, 2)) > .06; X, Y = k[..., 0] / np.maximum(z, .01) * f + W / 2, k[..., 1] / np.maximum(z, .01) * f + H / 2; m = 2
    on = near & (X.max((0, 2)) > -m) & (X.min((0, 2)) < W + m) & (Y.max((0, 2)) > -m) & (Y.min((0, 2)) < H + m)
    keys = keys[:, on]; n = int(on.sum()); own = np.stack([opacity[on], which[on], plus[on], 0 * plus[on]], 1).astype(F); s2 = np.array([[*q[4], q[5], q[6], 0, 0, 0] for q in solids(0)], F).reshape(-1, 8)
    P = Path(out); P.mkdir(exist_ok=True, parents=True)
    with open(P / f"{name}-{W}.case", "wb") as o:
        o.write(struct.pack("<8i8f", 0x50F7, W, H, K, n, sk.shape[1], len(pics), pics.shape[1], f, W / 2, H / 2, *ground, 0, 0)); [o.write(np.ascontiguousarray(x, F).tobytes()) for x in (keys, own, sk, s2, pics, np.array(back))]
    X, Y = X[:, on], Y[:, on]; mid = K // 2; area = np.abs((X[mid, :, 1] - X[mid, :, 0]) * (Y[mid, :, 2] - Y[mid, :, 0]) - (X[mid, :, 2] - X[mid, :, 0]) * (Y[mid, :, 1] - Y[mid, :, 0])); go = np.hypot(X[-1].mean(1) - X[0].mean(1), Y[-1].mean(1) - Y[0].mean(1))
    p = lambda x: " ".join(f"{v:.1f}" for v in np.percentile(x, [5, 50, 95, 100])); print(f"{name}-{W}: {n} copies in view of {len(on)} (cut near the eye {int((~near).sum())}), side px {p(np.sqrt(area))}, way px {p(go)}, screens of quads {area.sum() / W / H:.1f}, solids {sk.shape[1]}", flush=True)
class Copies:
    def __init__(s, n, at, opacity=1., which=0, plus=0): s.at = at; s.opacity, s.which, s.plus = (np.broadcast_to(np.asarray(x, F), (n,)).copy() for x in (opacity, which, plus))
    def __call__(s, t): return s.at(t)
def box(c, s, col, col2, n=4):
    """an upright box's four walls and its lid; c is the middle of its foot, s its sides"""
    c, (x, y, z) = np.asarray(c, float), s; C = lambda i, j: c + [i * x / 2, j * y / 2, 0]; up = np.array([0, 0, z]); w = [(C(-1, -1), C(1, -1)), (C(1, -1), C(1, 1)), (C(1, 1), C(-1, 1)), (C(-1, 1), C(-1, -1))]; sh = (1, .7, .5, .8); m = max(1, round(n * z / max(x, y)))
    return [(a, b - a, up, np.multiply(col, k), np.multiply(col2, k), n, m) for (a, b), k in zip(w, sh)] + [(C(-1, -1) + up, [x, 0, 0], [0, y, 0], np.multiply(col, 1.2), np.multiply(col2, 1.2), n, n)]
def ground(size, col, col2, n, z=0): return [((-size, -size, z), (2 * size, 0, 0), (0, 2 * size, 0), col, col2, n, n)]
def facing(R, n, size, roll):     # pictures that look at the camera, turned by `roll`
    c, s = np.cos(roll)[:, None], np.sin(roll)[:, None]; x, y = R[0], R[1]; return (x * c + y * s) * size[:, None], (y * c - x * s) * size[:, None]
# ---- 1. heavy snowfall, the camera walks past trees
def snow(o, W):
    g = rng(1); n = 60000; L = np.array([26., 34., 9.]); p = g.uniform((-13, -2, 0), (13, 32, 9), (n, 3)); size = .034 * np.exp(g.normal(0, .5, n)); wind = np.array([1.6, -.5, -1.5]); v = wind + g.normal(0, .35, (n, 3)); roll = g.uniform(0, 6.28, n); w = g.normal(0, 3, n)
    x, y = grid(); r = np.hypot(x, y); P = np.array([pic(.95 * sm(.95, .25, r * (1 + .12 * noise(SIDE, g, 3)))) for _ in range(6)]); col = np.array([.75, .8, .92]) * g.uniform(.75, 1.1, (n, 1))
    def cam(t): e = np.array([.9 * t * OPEN * 2, 1.4 * t * OPEN, 1.6]); return e, look(e, e + [.12, 1, .06])
    def at(t): R = cam(t)[1]; a, b = facing(R, n, size, roll + w * t * OPEN); return p + v * (t * OPEN), a, b, col
    trees = [b for x_, y_, s_ in ((-2.2, 7, .35), (1.6, 5, .3), (3.8, 11, .5), (-5, 14, .5), (-.6, 18, .6), (7, 20, .7)) for b in box((x_, y_, 0), (s_, s_, 12), (.035, .028, .025), (.055, .045, .04), 2)]; house = box((3, 27, 0), (8, 5, 5), (.16, .05, .035), (.10, .035, .03), 8)
    wall = [((-60, 45, -1), (120, 0, 0), (0, 0, 40), (.10, .12, .17), (.09, .11, .155), 12, 4)]; S = trees + house + wall + ground(60, (.30, .33, .40), (.26, .29, .36), 60); write(o, "snow", W, W * .72, cam, lambda t: S, Copies(n, at, 1, g.integers(0, 6, n)), P, (.1, .12, .17))
# ---- 2. autumn leaves: a crown full of them and some hundreds that fall, tumbling, lit from behind
def leaf_pics(g):
    x, y = grid(); out = []
    for k in range(4):
        th = np.arctan2(x, -y); r = np.hypot(x, y + .05); lob = [.55 + .3 * np.abs(np.cos(2.5 * th)) ** .7 + .05 * np.cos(17 * th), .5 + .12 * np.cos(9 * th) + .22 * np.cos(th) ** 2, .42 + .45 * np.cos(th) ** 4 + .015 * np.cos(31 * th), .4 + .38 * np.abs(np.cos(1.5 * th)) + .03 * np.cos(13 * th)][k]
        d = (lob - r) * SIDE / 2; a = np.clip(d / 1.5 + .5, 0, 1); stem = np.clip(1.6 - np.abs(x + .04 * np.sin(6 * y)) * SIDE / 2, 0, 1) * (y > 0) * (y < .92); a = np.maximum(a, stem); vein = .75 + .25 * np.clip(np.abs(np.sin(6 * th)) * 3, 0, 1) - .25 * np.exp(-(x * 22) ** 2); tone = np.clip(vein + .10 * noise(SIDE, g, 3), .3, 1.3)
        out.append(pic(a, tone[..., None] * np.ones(3)))
    return np.array(out)
def leaves(o, W):
    g = rng(2); m, n2 = 14000, 1600; n = m + n2; P = leaf_pics(g); d = unit(g.normal(size=(m, 3))) * g.uniform(.35, 1, (m, 1)) ** .5; cen = np.array([[-1.2, 6, 4.1], [1.4, 6.8, 4.6], [.1, 5.4, 5.2]])[g.integers(0, 3, m)]; p = cen + d * [1.7, 1.5, 1.2]
    p = np.concatenate([p, g.uniform((-4, 1.6, 0), (4, 11, 5), (n2, 3))]); size = np.concatenate([.11 * np.exp(g.normal(0, .2, m)), .10 * np.exp(g.normal(0, .25, n2))]); ax = unit(g.normal(size=(n, 3))); a0 = g.uniform(0, 6.28, n); w = np.concatenate([g.normal(0, 1.2, m), g.normal(0, 9, n2)]); v = np.concatenate([np.array([.35, 0, .1]) * (1 + g.normal(0, .4, (m, 1))), np.array([.9, -.2, -1.1]) + g.normal(0, .5, (n2, 3))]); tilt = unit(g.normal(size=(n, 3))); T0 = spin(tilt, g.uniform(0, 6.28, n)); hue = g.uniform(0, 1, (n, 1)); base = (1 - hue) * np.array([.62, .10, .015]) + hue * np.array([.75, .42, .04]); sun = unit([.5, .7, .6])
    def cam(t): e = np.array([-.2 + .6 * t * OPEN, -1.2, 1.7]); return e, look(e, (.1, 6, 3.3))
    def at(t):
        M = spin(ax, a0 + w * t * OPEN) @ T0; a, b, nrm = M[:, :, 0], M[:, :, 1], M[:, :, 2]; e = cam(t)[0]; q = p + v * (t * OPEN); s = nrm @ sun; side = np.sign((nrm * (e - q)).sum(1)); lit = np.where(s * side > 0, np.abs(s), .75 * np.abs(s)); return q, a * size[:, None], b * size[:, None], base * (.25 + 2.2 * lit[:, None])
    wood = [b for c, s in (((-.2, 6.3, 0), (.32, .32, 5.2)), ((2.6, 10, 0), (.4, .4, 9)), ((-3.4, 9, 0), (.35, .35, 9))) for b in box(c, s, (.09, .06, .04), (.05, .035, .025), 3)]; S = wood + ground(40, (.30, .19, .07), (.22, .15, .06), 80) + [((-50, 30, -1), (100, 0, 0), (0, 0, 40), (.42, .52, .70), (.38, .47, .66), 10, 4)]
    write(o, "leaves", W, W * .9, cam, lambda t: S, Copies(n, at, 1, g.integers(0, 4, n)), P, (.4, .5, .7))
# ---- 3. sparks: light alone, fast, far brighter than white
def sparks(o, W):
    g = rng(3); n = 50000; age = g.uniform(0, 1, n) ** 1.3 * 1.1; src = np.array([[-.9, 3.2, 1.0], [1.3, 4.2, .8]])[g.integers(0, 2, n)]; dr = unit(np.stack([g.normal(.9, .5, n) * np.where(src[:, 0] < 0, 1, -1), g.normal(0, .45, n), g.normal(.75, .5, n)], 1)); v0 = dr * g.gamma(3, 1.6, (n, 1)); G = np.array([0, 0, -9.8]); drag = 1.4; size = .006 * np.exp(g.normal(0, .5, n)); temp = np.clip(1 - age * g.uniform(.6, 1.1, n), 0, 1)
    pos = lambda s: src + (v0 - G / drag) * ((1 - np.exp(-drag * s)) / drag)[:, None] + G / drag * s[:, None]; x, y = grid(); P = np.array([pic(np.exp(-(x * x + y * y) * 4.5) * sm(1, .8, np.hypot(x, y)))]); glow = np.stack([temp ** .5, .42 * temp ** 1.4, .10 * temp ** 3], 1) * (60 * temp ** 2 + .6)[:, None]
    def cam(t): e = np.array([.1 + .8 * t * OPEN, -.8, 1.25]); return e, look(e, (.15, 4, 1.2))
    def at(t):
        s = age + t * OPEN; q = pos(s); q[:, 2] = np.abs(q[:, 2]); a, b = facing(cam(t)[1], n, size, 0 * age); return q, a, b, glow
    S = box((-.9, 3.4, 0), (.7, .5, .9), (.05, .05, .055), (.03, .03, .035), 4) + box((1.3, 4.4, 0), (.5, .5, .7), (.06, .045, .035), (.03, .025, .02), 4) + box((.3, 2.4, 0), (.12, .12, 1.7), (.02, .02, .022), (.035, .035, .04), 2) + ground(20, (.045, .042, .04), (.03, .03, .032), 40) + [((-30, 9, -1), (60, 0, 0), (0, 0, 20), (.022, .024, .03), (.018, .02, .026), 30, 10)]
    write(o, "sparks", W, W * .85, cam, lambda t: S, Copies(n, at, 1, 0, 1), P, (.02, .02, .03))
# ---- 4. smoke: some hundred large puffs over one another
def puff_pics(g, k=8):
    x, y = grid(); r = np.hypot(x, y); out = []
    for _ in range(k): n = noise(SIDE, g, 3, .6); a = sm(1.0, .15, r * (1 + .22 * noise(SIDE, g, 2, 1.5))) * np.clip(.55 + .22 * n, 0, 1); a *= sm(1, .85, r); shade = np.clip(.62 - .30 * y + .10 * n, .1, 1.2); out.append(pic(a, shade[..., None] * np.array([1., .97, .93])))
    return np.array(out)
def smoke(o, W):
    g = rng(4); n = 420; h = g.uniform(0, 1, n) ** .8; p = np.stack([-.6 + 1.9 * h + g.normal(0, .28 + .55 * h), 6 + g.normal(0, .3 + .6 * h), .9 + 4.2 * h + g.normal(0, .2, n)], 1); size = (.7 + 1.9 * h) * np.exp(g.normal(0, .2, n)); v = np.stack([.8 + 0 * h, 0 * h, 1.3 - .5 * h], 1) + g.normal(0, .25, (n, 3)); roll = g.uniform(0, 6.28, n); w = g.normal(0, .5, n); col = np.array([.55, .5, .47]) * g.uniform(.6, 1.25, (n, 1)) * (.45 + .6 * h[:, None]); al = (.75 - .5 * h) * g.uniform(.5, 1, n)
    def cam(t): e = np.array([1.5 * t * OPEN * 2, -1, 1.7]); return e, look(e, (.3, 6, 2.7))
    def at(t): a, b = facing(cam(t)[1], n, size * (1 + .5 * t * OPEN), roll + w * t * OPEN); return p + v * (t * OPEN), a, b, col
    S = box((-.6, 6, 0), (.8, .8, 1.1), (.28, .10, .06), (.18, .07, .05), 6) + box((1.7, 5.2, 0), (.25, .25, 3.6), (.12, .13, .15), (.2, .2, .22), 3) + box((.6, 7.6, 0), (1.2, .6, 4), (.10, .16, .22), (.07, .11, .16), 5) + ground(40, (.20, .22, .14), (.16, .18, .11), 60) + [((-60, 40, -1), (120, 0, 0), (0, 0, 60), (.45, .55, .72), (.42, .52, .69), 14, 6)]
    write(o, "smoke", W, W * .85, cam, lambda t: S, Copies(n, at, al, g.integers(0, 8, n)), puff_pics(g), (.4, .5, .7))
# ---- 5. confetti: hard edges, whole colours, turning fast, on a pale ground
def confetti(o, W):
    g = rng(5); n = 14000; p = g.uniform((-4, .9, -.5), (4, 8, 5.5), (n, 3)); la, lb = g.uniform(.05, .10, n), g.uniform(.025, .055, n); ax = unit(g.normal(size=(n, 3))); T0 = spin(unit(g.normal(size=(n, 3))), g.uniform(0, 6.28, n)); a0, w = g.uniform(0, 6.28, n), g.normal(0, 14, n); v = np.array([.2, 0, -1.3]) + g.normal(0, .5, (n, 3)); hues = np.array([[.80, .03, .06], [.02, .28, .75], [.95, .62, .02], [.04, .50, .16], [.85, .20, .50], [.9, .88, .82]]); base = hues[g.integers(0, 6, n)]; sun = unit([.3, -.8, .7])
    def cam(t): e = np.array([0, -1.5, 1.8]); return e, look(e, (0, 5, 2.4))
    def at(t):
        M = spin(ax, a0 + w * t * OPEN) @ T0; e = cam(t)[0]; q = p + v * (t * OPEN); s = M[:, :, 2] @ sun; side = np.sign((M[:, :, 2] * (e - q)).sum(1)); lit = np.maximum(s * side, 0); return q, M[:, :, 0] * la[:, None], M[:, :, 1] * lb[:, None], base * (.35 + .9 * lit[:, None])
    S = box((-1.5, 7, 0), (1.2, 1.2, 2.2), (.60, .52, .40), (.50, .43, .33), 4) + ground(40, (.62, .57, .48), (.56, .52, .44), 40) + [((-60, 14, -1), (120, 0, 0), (0, 0, 60), (.80, .74, .63), (.76, .70, .60), 40, 20)]
    write(o, "confetti", W, W * .85, cam, lambda t: S, Copies(n, at, 1, 0), np.ones((1, 8, 8, 4), F), (.8, .74, .63))
# ---- 6. the painted bay's own strokes (shot 5 of the cinematic study), over a plain backdrop: where they are, their pictures, their light and the camera are the shot's
def bay(o, W, frame=84., name="bay", go=0., turn_=0.):
    D = Path(os.environ.get("BAY", Path.home() / "c1/cin3d-s5-eng/s5")); R = np.load(D / "soft-rows.npz"); cams = np.load(D / "soft.npz")["cam"].astype(float); C, U, V, G, B = [], [], [], [], []; i = int(frame)
    def turn(q): x, y, z, w = q.T; return np.stack([np.stack([1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)], 1), np.stack([2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)], 1)])
    def pose(j):
        c, a, b, col = [], [], [], []
        for k in ("land.", "leaf.", "pool."):
            get = lambda n: (lambda x: x[j] if x.ndim == 3 else x)(R[k + n]); A = turn(get("turn").astype(float)); s = R[k + "size"]; c.append(get("place").astype(float)); a.append(A[0] * s[:, :1]); b.append(A[1] * s[:, 2:3]); col.append(get("glow").astype(float) * 1.18)
        return [np.concatenate(x) for x in (c, a, b, col)]
    A, Z = pose(i), pose(i + 1); mix = lambda t: frame - i + .5 * t       # half a frame's way, as 180 degrees at 24 a second
    def cam(t): m = mix(t); q = cams[i] * (1 - m) + cams[i + 1] * m; a = turn_ * (t - .5); M = np.stack([q[3:6], -unit(q[6:9]), unit(q[9:12])]); return q[:3] + M[0] * go * (t - .5), np.array([[np.cos(a), 0, -np.sin(a)], [0, 1, 0], [np.sin(a), 0, np.cos(a)]]) @ M
    def at(t): m = mix(t); return tuple(x * (1 - m) + y * m for x, y in zip(A, Z))
    cards = R["cards"].astype(float) / 255; lin = np.where(cards[..., :3] <= .04045, cards[..., :3] / 12.92, ((cards[..., :3] + .055) / 1.055) ** 2.4); al = cards[..., 3:]; P = np.concatenate([lin * al, al], -1)[:, :, :, :].repeat(2, 1).reshape(24, 128, 256, 4); P = .5 * (P[:, :, 0::2] + P[:, :, 1::2])   # 128 x 128
    which = np.concatenate([R[k + "which"] for k in ("land.", "leaf.", "pool.")]); n = len(which); e0, R0 = cam(.5); far = [(e0 + R0[2] * 4000 - R0[0] * 6000 + R0[1] * 4000, R0[0] * 12000, -R0[1] * 8000, (.34, .30, .36), (.30, .27, .34), 24, 16)]; write(o, name, W, W * cams[i][12], cam, lambda t: far, Copies(n, at, 1, which), P, (.3, .3, .35))
def bayrun(o, W): bay(o, W, name="bayrun", go=.12, turn_=.010)      # the same with a camera that runs aside and turns: 20 to 60 pixels a shutter
# ---- held back: written with the others, first drawn and judged when the form stood (commit of 2026-12-25 "the form settled before the three held-back scenes are looked at")
def cells(o, W):      # a microscope's field: large clear discs with rims, drifting, dark on light
    g = rng(7); n = 900; p = np.concatenate([g.uniform((-4, 0, -2.4), (4, 1.2, 2.4), (n, 3))]) + [0, 5, 0]; size = .34 * np.exp(g.normal(0, .35, n)); v = g.normal(0, 1.2, (n, 3)) * [1, .1, 1] + [1.4, 0, .3]; roll, w = g.uniform(0, 6.28, n), g.normal(0, 3, n); x, y = grid(); P = []
    for k in range(5): q = np.hypot(x, y) * (1 + .05 * noise(SIDE, g, 2)); nuc = sm(.34, .26, np.hypot(x - .15, y + .1 * k / 4)); P.append(pic(.30 * sm(.93, .88, q) + .45 * sm(.93, .88, q) * sm(.72, .86, q) + .45 * nuc, (1 - .45 * nuc[..., None]) * np.ones(3)))
    hues = np.array([[.55, .10, .22], [.10, .32, .45], [.40, .12, .50], [.65, .30, .10]]); col = hues[g.integers(0, 4, n)] * g.uniform(.8, 1.2, (n, 1)); e = np.zeros(3)
    def cam(t): return e, look(e, (0, 1, 0))
    def at(t): a, b = facing(cam(t)[1], n, size, roll + w * t * OPEN); return p + v * (t * OPEN), a, b, col
    write(o, "cells", W, W * .8, cam, lambda t: [((-20, 9, -20), (40, 0, 0), (0, 0, 40), (.86, .86, .80), (.82, .83, .78), 40, 40)], Copies(n, at, .9, g.integers(0, 5, n)), np.array(P), (.86, .86, .8))
def dust(o, W):       # two hundred thousand specks, most under a pixel, in a turning camera
    g = rng(8); n = 200000; p = g.uniform((-6, .5, -3), (6, 14, 4), (n, 3)); size = .0022 * np.exp(g.normal(0, .5, n)); v = g.normal(0, .12, (n, 3)); x, y = grid(); P = np.array([pic(sm(1, .5, np.hypot(x, y)))]); col = np.array([1.6, 1.35, 1.0]) * np.exp(-((p[:, :1] - .35 * p[:, 1:2] + 1) / 1.1) ** 2) * 2 + .05; e = np.array([0, 0, .6])
    def cam(t): a = .55 * t * OPEN; return e, look(e, e + [np.sin(a), np.cos(a), .05])
    def at(t): a, b = facing(cam(t)[1], n, size, 0 * size); return p + v * (t * OPEN), a, b, col
    S = box((-1.5, 6, -3), (1, 1, 5), (.05, .04, .035), (.03, .025, .02), 5) + box((2, 8, -3), (.6, .6, 9), (.06, .05, .04), (.035, .03, .025), 3) + [((-40, 16, -20), (80, 0, 0), (0, 0, 40), (.018, .017, .022), (.012, .012, .017), 40, 20)]; write(o, "dust", W, W * .8, cam, lambda t: S, Copies(n, at, .8, 0), P, (.01, .01, .02))
def grass(o, W):      # blades upright in wind, a low camera that runs through them: near ones cross a tenth of the picture
    g = rng(9); n = 30000; p = np.concatenate([g.uniform((-7, .3, 0), (7, 13, 0), (n, 3))]); h, wd = g.uniform(.25, .6, n), g.uniform(.03, .06, n); yaw = g.uniform(0, 6.28, n); sway = g.uniform(0, 6.28, n); x, y = grid(); yy = (y + 1) / 2; P = np.array([pic(np.clip((yy ** .7 * (.75 + .1 * k) - np.abs(x - .25 * k / 3 * (1 - yy) ** 2)) * SIDE / 5 + .5, 0, 1) * (yy > .02), ((.45 + .65 * (1 - yy)) * (1 - .25 * np.exp(-(x * 14) ** 2)))[..., None] * np.ones(3)) for k in range(4)]); hue = g.uniform(0, 1, (n, 1)); col = (1 - hue) * np.array([.10, .30, .04]) + hue * np.array([.42, .44, .08])
    def cam(t): e = np.array([.1, -.6 + 3.2 * t * OPEN, .55]); return e, look(e, e + [.05, 1, -.08])
    def at(t): lean = .25 * np.sin(sway + 5 * t * OPEN)[:, None]; a = np.stack([np.cos(yaw), np.sin(yaw), 0 * yaw], 1); up = unit(np.concatenate([lean, .3 * lean, 1 + 0 * lean], 1)); return p + up * h[:, None] / 2, a * wd[:, None] * 2, -up * h[:, None], col
    S = ground(40, (.09, .07, .03), (.07, .055, .025), 80) + box((-1.2, 5, 0), (.5, .4, .5), (.3, .29, .27), (.24, .23, .22), 2) + [((-60, 30, -1), (120, 0, 0), (0, 0, 60), (.45, .60, .80), (.42, .57, .78), 14, 6)]; write(o, "grass", W, W * .75, cam, lambda t: S, Copies(n, at, 1, g.integers(0, 4, n)), P, (.45, .6, .8))
ALL = dict(snow=snow, leaves=leaves, sparks=sparks, smoke=smoke, confetti=confetti, bay=bay, bayrun=bayrun); LATER = dict(cells=cells, dust=dust, grass=grass)
if __name__ == "__main__":
    for n in sys.argv[3:] or ALL: {**ALL, **LATER}[n](sys.argv[1], int(sys.argv[2]))
