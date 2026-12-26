"""Shot 5 for the engine, second half: bakes what the painter's sun and the open sky see, gives every vertex the four numbers a material can read, and cuts the painter's marks into strokes of plain
triangles. Runs with the engine's own python (numpy) and g++:   python3 src/shot5_engine_data.py <bay folder> <marks.npz> <out folder> [threads]

A surface's material reads (u, v) and a second (u, v) of the mesh and nothing else of it, so by kind (`pack`): numbers that are the same over a plant lie together in one, exact to 24 bits."""
import sys, os, math, ctypes, subprocess, time, hashlib
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import shot5_engine_plan as S
F = np.float32; A = np.asarray; bay, marks, out = sys.argv[1:4]; TH = int(sys.argv[4]) if len(sys.argv) > 4 else 16; os.makedirs(out, exist_ok=True); K = S.K; T0 = time.time()
def say(*a): print(f"{time.time() - T0:6.1f}s", *a, flush=True)
src = os.path.join(HERE, "shot5_engine_bake.cpp"); so = os.path.join(out, "bake-" + hashlib.sha1(open(src, "rb").read()).hexdigest()[:10] + ".so")
if not os.path.exists(so): subprocess.run(["g++", "-O3", "-march=native", "-ffast-math", "-fopenmp", "-shared", "-fPIC", "-std=c++17", src, "-o", so], check=True)
L = ctypes.CDLL(so); ptr = lambda a: a.ctypes.data_as(ctypes.c_void_p); c_ = lambda a, t=F: np.ascontiguousarray(a, t); fl = ctypes.c_float
B, W = dict(np.load(os.path.join(bay, "bay.npz"))), dict(np.load(os.path.join(bay, "poses.npz"))); B84 = W["ship"][84].astype(float)

# -- everything as one heap of vertices: P N, kind, group (what the big form gets), lit (the same, nothing in the way), lot, data (3), uv -------------------------------------------------------
heap, tris, off = [], [], 0; names = []
def add(name, P, N, T, k, da, uv=None, group=0., lit=0., lot=0., fl_=None):
    global off
    n = len(P); f = lambda x: np.broadcast_to(A(x, F), (n,)); vk = np.zeros(n, np.int32); vk[T.reshape(-1)] = np.repeat(k, 3); heap.append(np.column_stack([P, N, vk, f(group), f(lit), f(lot), da, np.zeros((n, 2)) if uv is None else uv, np.zeros((n, 3)) if fl_ is None else fl_]).astype(F)); tris.append(T + off); names.append((name, off, off + n, sum(map(len, tris[:-1])), sum(map(len, tris)))); off += n
def cutwater(d):
    "a mesh cut off at the water, z = 0"
    P, T, k = d["P"], d["T"], d["k"]; C = np.column_stack([P, d["N"], d["da"], d["uv"], d["fl"], d["lit"]]).astype(float); up = P[:, 2] > 0; n = up[T].sum(1); keep = [T[n == 3]]; kk = [k[n == 3]]; new = []; m = len(C)
    for want in (1, 2):
        q = T[n == want]; one = up[q] if want == 1 else ~up[q]; s = one.argmax(1); r = np.arange(len(q)); a, b, c = q[r, s], q[r, (s + 1) % 3], q[r, (s + 2) % 3]
        def meet(i, j): w = (C[i, 2] / (C[i, 2] - C[j, 2]))[:, None]; return C[i] + (C[j] - C[i]) * w
        ab, ac = meet(a, b), meet(a, c); i0 = m + np.arange(len(q)); i1 = i0 + len(q); m += 2 * len(q); new += [ab, ac]
        if want == 1: keep.append(np.stack([a, i0, i1], 1)); kk.append(k[n == 1])
        else: keep += [np.stack([i0, b, c], 1), np.stack([i0, c, i1], 1)]; kk += [k[n == 2]] * 2
    C = np.concatenate([C] + new); T = np.concatenate(keep); use, inv = np.unique(T, return_inverse=True); C = C[use]; C[:, 2] = np.maximum(C[:, 2], 0); return dict(P=C[:, :3], N=C[:, 3:6], da=C[:, 6:9], uv=C[:, 9:11], fl=C[:, 11:14], lit=C[:, 14], T=inv.reshape(-1, 3), k=np.concatenate(kk))
q = {k[6:]: x for k, x in B.items() if k.startswith("still.") and k != "still.names"}; uncut = q; q = cutwater(q); add("still", q["P"], q["N"], q["T"], q["k"], q["da"], q["uv"], q["da"][:, 0], q["lit"], 0., q["fl"])
I, im = B["inst"], B["imesh"]; far = I[:, 7] > 480; nplant = len(I); pn = []
g0 = np.where(far, I[:, 12], np.clip(I[:, 12] - B["inst.group"] + B["inst.lit"], 0, 1))                  # tone of the plant with nothing in the way
sp = {i: {k: B[f"plant{i}.{k}"] for k in ("P", "N", "T", "k", "da", "fl")} for i in range(16)}
for i in range(16):
    j = np.flatnonzero(im == i); M = I[j, :12].reshape(-1, 3, 4).astype(float); s = sp[i]; P = np.einsum("nab,vb->nva", M[:, :, :3], s["P"]) + M[:, None, :, 3]; Nn = np.einsum("nab,vb->nva", np.linalg.inv(M[:, :, :3]).transpose(0, 2, 1), s["N"]); Nn /= np.linalg.norm(Nn, axis=2, keepdims=True) + 1e-12; fl_ = np.einsum("nab,vb->nva", M[:, :, :3], s["fl"]); n, nv = len(j), len(s["P"]); T = (s["T"][None] + nv * np.arange(n)[:, None, None]).reshape(-1, 3); rep = lambda x: np.repeat(x, nv)
    add(f"plant{i}", P.reshape(-1, 3), Nn.reshape(-1, 3), T, np.tile(s["k"], n), np.tile(s["da"], (n, 1)), None, rep(I[j, 12]), rep(g0[j]), rep(I[j, 13]), fl_.reshape(-1, 3)); pn.append((i, j, nv, len(s["T"])))
b = {k[6:]: x for k, x in B.items() if k.startswith("boats.")}; Mb = W["boats"][84].astype(float); which = b["da"][:, 2].astype(int); add("boats", np.einsum("vab,vb->va", Mb[which][:, :, :3], b["P"]) + Mb[which][:, :, 3], np.einsum("vab,vb->va", Mb[which][:, :, :3], b["N"]), b["T"], b["k"], b["da"], b["uv"])
s = {k[5:]: x for k, x in B.items() if k.startswith("ship.")}; toworld = lambda P: P @ B84[:, :3].T + B84[:, 3]; add("ship", toworld(s["P"]), s["N"] @ B84[:, :3].T, s["T"], s["k"], s["da"], s["uv"], 0, 0, 0, s["fl"] @ B84[:, :3].T)
U, V = np.meshgrid(np.linspace(-1, 1, 25), np.linspace(0, 1, 21)); g = np.arange(U.size).reshape(U.shape); quads = np.stack([g[:-1, :-1], g[:-1, 1:], g[1:, 1:], g[1:, :-1]], -1).reshape(-1, 4); qt = np.concatenate([quads[:, [0, 1, 2]], quads[:, [0, 2, 3]]])
for i, k in enumerate(S.NAMES):
    P = np.stack([np.broadcast_to(x, U.shape) for x in S.cloth(k, U, V, 3.5, np)], -1); N = np.cross(np.gradient(P, axis=1), np.gradient(P, axis=0)).reshape(-1, 3); N /= np.linalg.norm(N, axis=1, keepdims=True) + 1e-9; add("sail-" + k, toworld(P.reshape(-1, 3)), N @ B84[:, :3].T, qt, np.full(len(qt), 11), np.stack([U, V, U * 0 + (i + .5) / 6], -1).reshape(-1, 3), fl_=np.gradient(P, axis=0).reshape(-1, 3) @ B84[:, :3].T)
fP, fN = W["front.P"], W["front.N"]; add("front", fP[42], fN[42], W["front.T"], W["front.k"], W["front.da"], None, .55, .55, (W["front.part"] * .37) % 1, W["front.fl"])
H = np.concatenate(heap); T = np.concatenate(tris); say("heap", H.shape, T.shape); where = {n: (a, b, c, d) for n, a, b, c, d in names}
L.build(len(T), ptr(c_(H[:, :3])), ptr(c_(T, np.int32))); say("tree")
arr, opn = np.empty(len(H), F), np.empty(len(H), F); thin = np.isin(H[:, 6], (3, 11, 12, 14, 16)); sun = A(S.SUN, F)
for two in (0, 1):
    j = np.flatnonzero(thin == bool(two)); a, o = np.empty(len(j), F), np.empty(len(j), F); L.light(len(j), ptr(c_(H[j, :3])), ptr(c_(H[j, 3:6])), ptr(sun), fl(7.), two, 24, fl(5.), ptr(a), ptr(o), TH); arr[j], opn[j] = a, o
say("light: mean arrives", {k: round(float(arr[H[:, 6] == v].mean()), 3) for k, v in K.items() if (H[:, 6] == v).any()}, "open", round(float(opn.mean()), 3))
# plants that neither the camera nor its image under the water ever sees are left out
see = np.zeros(len(H), np.uint8)
for t in (0., 3.5, 7.):
    e = A([float(x) for x in S.cam_at(t, np)[0]], F)
    for z in (1, -1): L.seen(len(H), ptr(c_(H[:, :3])), ptr(c_(e * [1, 1, z])), fl(3.), ptr(see), TH)
say("seen", float(see.mean()))

# -- the meshes, a kind each: P N T and the two pairs of numbers ------------------------------------------------------------------------------------------------------------------------------------
def pack(*parts):
    "numbers of 0 to 1 beside each other in one: (value, bits)"
    r, m = 0, 1
    for x, b in parts: r = r + np.clip(np.floor(A(x, float) * (2 ** b - 1) + .5), 0, 2 ** b - 1) * m; m *= 2 ** b
    assert m <= 2 ** 24; return r
def channels(k, h, a, o):
    grp, lit, lot, da, uv = h[:, 7], h[:, 8], h[:, 9], h[:, 10:13], h[:, 13:15]; c = lambda *q: np.column_stack(q).astype(F)
    if k in (1, 18): return c(lit, grp, a, o)
    if k == 2: return c(pack((grp, 8), (lot, 6)), lit, a, o)
    if k == 3: return c(pack((grp, 8), (lot, 6), (da[:, 2], 6)), da[:, 0], a, lit)
    if k in (7,): return c(da[:, 2], 0 * a, da[:, 0], da[:, 1])
    if k == 9: return c(uv, a, o)
    if k in (12, 14, 16): return c(pack((da[:, 2] % 1, 8), (o, 0)) if k != 16 else o, da[:, 0], a, da[:, 1])
    if k == 15: return c(da[:, 2], 0 * a, a, o)
    return c(0 * a, 0 * a, a, o)
X = {}
def mesh(name, k, vs, ts, place=None):
    "the triangles `ts` (of the heap) as one mesh of kind k"
    use, inv = np.unique(ts, return_inverse=True); h = H[use]; P, N = (h[:, :3], h[:, 3:6]) if place is None else place(use); X[f"{name}.P"], X[f"{name}.N"], X[f"{name}.T"], q = P.astype(F), N.astype(F), inv.reshape(-1, 3).astype(np.int32), channels(k, h, arr[use], opn[use]); X[f"{name}.uv"], X[f"{name}.uv2"] = q[:, :2], q[:, 2:]
hk = H[:, 6].astype(int); a0, b0, c0, d0 = where["still"]; st = T[c0:d0]
for k in np.unique(hk[st[:, 0]]): mesh(f"still{k}", k, None, st[hk[st[:, 0]] == k])
kept = 0
for k in (2, 3, 4):
    l = []
    for i, j, nv, nt in pn:
        a, b, c, d = where[f"plant{i}"]; ok = see[a:b].reshape(len(j), nv).any(1); kept += int(ok.sum()) if k == 2 or i > 3 and k == 3 else 0; t = T[c:d].reshape(len(j), nt, 3)[ok].reshape(-1, 3); l.append(t[hk[t[:, 0]] == k])
    mesh(f"plants{k}", k, None, np.concatenate(l))
say("plants kept", kept, "of", nplant)
a, b, c, d = where["ship"]; t = T[c:d]; own = lambda use: (s["P"][use - a], s["N"][use - a])
for k in np.unique(hk[t[:, 0]]): mesh(f"ship{k}", k, None, t[hk[t[:, 0]] == k], own)
a, b, c, d = where["boats"]; t = T[c:d]; bown = lambda use: (B["boats.P"][use - a], B["boats.N"][use - a])
for i in range(5):
    for k in np.unique(hk[t[:, 0]]):
        q = t[(hk[t[:, 0]] == k) & (which[t[:, 0] - a] == i)]
        if len(q): mesh(f"boat{i}.{k}", k, None, q, bown)
for i, k in enumerate(S.NAMES): a = where["sail-" + k][0]; X[f"arrives.{k}"] = arr[a:a + U.size].reshape(U.shape).astype(F)
a, b, c, d = where["front"]; t = T[c:d]; X["front.pose"] = A(84)
for k in np.unique(hk[t[:, 0]]):
    use, inv = np.unique(t[hk[t[:, 0]] == k], return_inverse=True); q = channels(k, H[use], arr[use], opn[use]); X.update({f"front{k}.P": fP[:, use - a], f"front{k}.N": fN[:, use - a], f"front{k}.T": inv.reshape(-1, 3).astype(np.int32), f"front{k}.uv": q[:, :2], f"front{k}.uv2": q[:, 2:]})
X["ship"], X["boats"], X["lines"] = W["ship"], W["boats"], W["lines"]; X["tint"] = np.clip(W["hull.tint"].astype(float) * 4, 0, 1).astype(F)

# -- the marks ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
Z = np.load(os.path.join(os.path.dirname(marks) or ".", "s5_brush.npz")); br, th, det = Z["brush"] / 255., Z["th"].astype(float), Z["detail"].astype(float); m = np.load(marks)["m"].astype(float); cam = W["cam"][84].astype(float); f = cam[12] * 1920; pool = m[m[:, 9] == 30]; m = m[(m[:, 9] != 30) & (m[:, 17] < .5)]
# the target's marks on the ship lie up to 15 m off her (made by a process in which she stood elsewhere): the same rule once more, on what the eye sees at frame 84
rg = np.random.default_rng(5); gy, gx = np.mgrid[0:540, 0:960]; gx, gy = gx.ravel(), gy.ravel(); w = cam[9:12] + ((gx + .5) / 960 - .5)[:, None] / cam[12] * cam[3:6] - ((gy + .5 - 270) / 960)[:, None] / cam[12] * cam[6:9]; w /= np.linalg.norm(w, axis=1, keepdims=True); t, idt, sh = np.empty(len(w), F), np.empty(len(w), np.int32), np.empty((len(w), 2), F); L.hits(len(w), ptr(c_(np.tile(cam[:3], (len(w), 1)))), ptr(c_(w)), ptr(t), ptr(idt), ptr(sh), TH); kk = np.where(idt >= 0, hk[T[idt, 0]], 0); more = []
for k_ in (9, 11):
    j = np.flatnonzero(kk == k_); l_, w_, cov = S.HAND[k_][:3]; u, fi = rg.uniform(size=len(j)), rg.uniform(size=len(j)) < .62; sz = np.where(fi, .66, 1.45); on = u < 4 * cov * .5 / (l_ * w_ * sz * sz * .7) / np.where(fi, .62, .38); j, sz, fi = j[on], sz[on], fi[on]; q = len(j); tr = T[idt[j]]; wt = np.column_stack([1 - sh[j].sum(1), sh[j]])[..., None]; o = np.zeros((q, 21)); o[:, :3] = cam[:3] + w[j] * t[j][:, None]; o[:, 3:6] = (H[tr][:, :, 3:6] * wt).sum(1); o[:, 6:9] = (H[tr][:, :, 15:18] * wt).sum(1); o[:, 9] = k_; o[:, 10] = l_ * sz * rg.uniform(.75, 1.3, q); o[:, 11] = w_ * sz * rg.uniform(.8, 1.25, q); o[:, 12] = rg.uniform(size=q); o[:, 13] = fi; o[:, 14] = rg.normal(size=q); o[:, 15] = rg.uniform(-1, 1, q); o[:, 16] = t[j]; o[:, 17] = 1; o[:, 18] = rg.normal(size=q); o[:, 19] = rg.uniform(size=q); more.append(o)
m = np.concatenate([m] + more); k = m[:, 9].astype(int); n = len(m); onship = m[:, 17] > 0; P, N, fw = m[:, :3].copy(), m[:, 3:6].copy(), m[:, 6:9].copy(); 
def scr(p): q = p - cam[:3]; d = q @ cam[9:12]; return f * (q @ cam[3:6]) / d, -f * (q @ cam[6:9]) / d, d
x, y, d = scr(P); lot, fine, jt, tilt, j2, l2 = m[:, 12], m[:, 13], m[:, 14], m[:, 15], m[:, 18], m[:, 19]; sstep = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
# what the anchor has: a short ray along the eye's line, from the moment it was made at, asks the bay
eyes = W["cam"][[84, 0, 167]][:, :3].astype(float); att = np.zeros((n, 9)); att[:, 0], att[:, 1], att[:, 2], att[:, 3] = .8, .9, .5, lot; done = k == 0; leaf = np.full(n, -1); spread = np.clip(m[:, 11] * .35, 1, 14) * d / f; Nm = N.copy(); a_, b_c, c_t, d_t = where["front"]
for e in eyes:
    w = P - e; w /= np.linalg.norm(w, axis=1, keepdims=True); j = np.flatnonzero(~done); sx = np.cross(w[j], (0, 0, 1.)); sx /= np.linalg.norm(sx, axis=1, keepdims=True); sy = np.cross(sx, w[j]); acc, cnt, NN = np.zeros((len(j), 9)), np.zeros(len(j)), np.zeros((len(j), 3)); mid = np.zeros(len(j), bool)
    for gx, gy in [(0, 0)] + [(x_, y_) for x_ in (-1, 0, 1) for y_ in (-1, 0, 1) if x_ or y_]:
        t, idt, sh = np.empty(len(j), F), np.empty(len(j), np.int32), np.empty((len(j), 2), F); o = P[j] - w[j] + (sx * gx + sy * gy) * (spread[j] * .8)[:, None]; L.hits(len(j), ptr(c_(o)), ptr(c_(w[j])), ptr(t), ptr(idt), ptr(sh), TH); ok = (t > .3) & (t < 2.) & (hk[T[idt, 0]] == k[j]) & (idt >= 0); mid = ok if gx == gy == 0 else mid; ok = ok & mid; tr = T[idt[ok]]; wt = np.column_stack([1 - sh[ok].sum(1), sh[ok]]); mix = lambda a: (a[tr] * wt.reshape(len(tr), 3, *[1] * (a.ndim - 1))).sum(1)
        if gx == gy == 0: acc0 = np.zeros((len(j), 9)); acc0[ok] = np.column_stack([mix(arr), mix(opn), mix(H[:, 7]), H[tr[:, 0], 9], mix(H[:, 10:15])]); fr = (tr[:, 0] >= a_) & (tr[:, 0] < b_c); leaf[j[ok]] = np.where(fr, W["front.part"][np.clip(tr[:, 0] - a_, 0, b_c - a_ - 1)], -1)
        nn = mix(H[:, 3:6]); nn *= np.sign((nn * -w[j][ok]).sum(1, keepdims=True)) if True else 1; acc[ok, 0] += mix(arr); acc[ok, 1] += mix(opn); NN[ok] += nn; cnt[ok] += 1
    j_, c_n = j[mid], cnt[mid][:, None]; att[j_] = acc0[mid]; att[j_, :2] = acc[mid, :2] / c_n; Nm[j_] = NN[mid] / (np.linalg.norm(NN[mid], axis=1, keepdims=True) + 1e-9); done[j_] = True
say("marks", n, "found their place", {int(q): f"{int(done[k == q].sum())}/{int((k == q).sum())}" for q in np.unique(k)})
x1, y1, _ = scr(P + fw * (d * .01)[:, None]); dx, dy = x1 - x, y1 - y; far_ = np.hypot(dx, dy); no = far_ < .19; ang = np.where(no, .3, np.arctan2(dy, dx)); short = np.clip(far_ / (np.linalg.norm(fw, axis=1) * .01 * f + 1e-9), .38, 1) ** .8; short[no | (k == 0)] = 1; vd = (P - cam[:3]); vd /= np.linalg.norm(vd, axis=1, keepdims=True); fc = np.abs((N * vd).sum(1)); ca = np.arctan2(N @ cam[3:6], N @ cam[6:9]); dA = (ca - ang + math.pi / 2) % math.pi - math.pi / 2; ang = ang + dA * sstep(.62, .25, fc) * np.isin(k, (1, 17, 18, 15, 9)) + tilt * np.where(k == 2, .75, np.where(np.isin(k, (1, 17, 18)), .42, .10))
sk = k == 0; az, el = np.arctan2(P[:, 0] - cam[0], P[:, 1] - cam[1]), np.arctan2(P[:, 2] - cam[2], np.hypot(P[:, 0] - cam[0], P[:, 1] - cam[1])); SK = .95; ph, pw = [int(q) for q in Z["size"]]; uu, vv = np.abs(.34 + .118 * SK + (az - .0056) * SK), np.clip(.60 + .185 * SK * pw / ph - el * SK * pw / ph, 0, 1); ti, tj = np.clip(vv * th.shape[0], 0, th.shape[0] - 1).astype(int), np.clip(uu * th.shape[1], 0, th.shape[1] - 1).astype(int); ang = np.where(sk, th[ti, tj] + tilt * .22, ang); drop = sk & (fine == 0) & (det[ti, tj] > .42) | ~done
ln, wd = m[:, 10] * short, m[:, 11] * np.where(np.isin(k, (3, 14)), np.clip(1.5 * np.sin(np.pi * np.clip(m[:, 20], .03, .97)) ** .7, .30, 1), 1); hand = np.zeros((40, 7)); [hand.__setitem__(a, b) for a, b in S.HAND.items()]; h = hand[k]; tight = h[:, 3] == 0; ln, wd = np.where(tight, ln * .8, ln), np.where(tight, wd * .85, wd); bend = h[:, 6] * np.where(k == 15, 1.3, tilt) * np.where(np.isin(k, (0, 2)), 1, .6)
pick = lambda s: A(s)[(lot * 997 % 1 * len(s)).astype(int)]; b_ = np.where(fine > 0, np.where(lot < .55, pick(S.DRY), pick(S.FULL)), pick(S.FULL)); b_ = np.where((k == 2) | (k == 16), np.where(lot < .5, pick(S.SHORT), pick(S.FULL)), b_)
# a stroke = lanes along it, each from where its bristles touch to where they leave, with gaps where the paint ran out
CUT = .42; runs = {}
def lanes(b, nl):
    if (b, nl) not in runs:
        o = []; c, r = br[b, ..., 0], br[b, ..., 1]; e = np.linspace(0, 64, nl + 1).astype(int)
        for i in range(nl):
            p = c[e[i]:max(e[i + 1], e[i] + 1)].mean(0); on = np.concatenate([[0], (p > CUT).astype(int), [0]]); a, z = np.flatnonzero(np.diff(on) > 0), np.flatnonzero(np.diff(on) < 0); rr = r[e[i]:max(e[i + 1], e[i] + 1)].mean(0); [o.append((q / 256 - .5, w / 256 - .5, i / nl - .5, (i + 1) / nl - .5, rr[q:w].mean())) for q, w in zip(a, z) if w - q > 5]
        runs[b, nl] = A(o)
    return runs[b, nl]
rank = (fine + lot) / 2; pull = np.where(onship, d - .5 - .3 * rank, d * .985 - .25 - d * .006 * rank); pull = np.where(sk, 5000 - 200 * rank, pull); centre = cam[:3] + (P - cam[:3]) * (pull / d)[:, None]; q = {}
g8 = lambda x, b: np.clip(np.floor(x * (2 ** b - 1) + .5), 0, 2 ** b - 1)
grp, lt, op = att[:, 2].copy(), att[:, 3].copy(), att[:, 1].copy(); sl = k == 11; grp[sl], lt[sl], op[sl] = att[sl, 4] * .5 + .5, att[sl, 5], att[sl, 6]; lf = np.isin(k, (14, 3, 16)); grp[lf] = att[lf, 4]; fw_ = k == 16; lt[fw_] = att[fw_, 5] * .5 + .5; hu = k == 9; th_, tw_ = X["tint"].shape[:2]; tone_ = X["tint"][np.clip(((1 - att[:, 8] % 1) * th_).astype(int), 0, th_ - 1), np.clip((att[:, 7] % 1 * tw_).astype(int), 0, tw_ - 1)] @ [.3, .6, .1] / 4; lt[hu] = tone_[hu] > .0975; say("hull marks in light work", float(lt[hu].mean()))
Rr, Uu = cam[3:6], cam[6:9]; code = g8(att[:, 0], 5) + 32 * g8(op, 4) + 512 * g8(grp, 5) + 16384 * g8(lt, 4) + 2 ** 18 * g8(np.clip(jt / 5 + .5, 0, 1), 4); Lr = {}
for i in np.flatnonzero(~drop):
    nl = int(np.clip(wd[i] / 1.15, 3, 20)); o = lanes(int(b_[i]), nl)
    if not len(o): continue
    key = "ship" if onship[i] else "sky" if sk[i] else f"leaf{leaf[i]}" if leaf[i] >= 0 else "land"; Lr.setdefault(key, []).append((i, o))
def quads(i, o, centre, ang, ln, wd, bend, flip, mm, keep=None):
    "strokes i with their lanes o as quads that face the camera of frame 84 (n, 4, 3); ln, wd in pixels, mm metres a pixel at each"
    seg = np.where(np.abs(bend[i]) * ln[i] > 2.5, 3, 1); seg = seg if keep is None else np.where(keep[i], np.maximum(np.ceil(ln[i] * (o[:, 1] - o[:, 0]) / 2.5).astype(int), 1), seg); r = np.repeat(np.arange(len(i)), seg); c = np.arange(len(r)) - np.repeat(np.cumsum(seg) - seg, seg); s0, s1 = c / seg[r], (c + 1) / seg[r]; i, o = i[r], o[r]; a0, a1 = o[:, 0] + (o[:, 1] - o[:, 0]) * s0, o[:, 0] + (o[:, 1] - o[:, 0]) * s1; v0, v1 = o[:, 2] - .012, o[:, 3] + .012; ca_, sa_ = np.cos(ang[i]), np.sin(ang[i]); ax = ca_[:, None] * Rr - sa_[:, None] * Uu; aw = -sa_[:, None] * Rr - ca_[:, None] * Uu; pt = []
    for a_, v_ in ((a0, v0), (a1, v0), (a1, v1), (a0, v1)): e = v_ * flip[i] * wd[i] + bend[i] * ln[i] * (4 * a_ * a_ - .5) * .5; pt.append(centre[i] + ax * (a_ * ln[i] * mm[i])[:, None] + aw * (e * mm[i])[:, None])
    V_ = np.stack(pt, 1)
    if keep is None: return V_, i, o
    x_, y_, _ = scr(V_.mean(1)); x_, y_ = (x_ + 960).astype(int), (y_ + 540).astype(int); inn = (x_ >= 0) & (x_ < 1920) & (y_ >= 0) & (y_ < 1080); on = ~keep[i] | ~inn | (kmap[np.clip(y_, 0, 1079), np.clip(x_, 0, 1919)] == k[i]); return V_[on], i[on], o[on]
def faces(V_):
    t = 4 * np.arange(len(V_))[:, None]; T_ = np.concatenate([t + [0, 1, 2], t + [0, 2, 3]]); bad = np.einsum("ij,ij->i", np.cross(V_[:, 1] - V_[:, 0], V_[:, 2] - V_[:, 0]), V_[:, 0] - cam[:3]) > 0; bad = np.concatenate([bad, bad]); T_[bad] = T_[bad][:, ::-1]; return T_.astype(np.int32)
SOFT = dict(P=P, N=Nm, k=k, att=att, lot=lot, jt=jt, j2=j2, l2=l2, fine=fine, centre=centre, ang=ang, ln=ln, wd=wd, brush=b_, leaf=leaf, ship=onship, drop=drop, mm=pull / f)
rp = lambda a_: np.repeat(a_, 4, 0); gx, gy = np.meshgrid((np.arange(1920) + .5) / 1920 - .5, ((np.arange(1080) + .5) - 540) / 1920); w = (cam[9:12] + gx[..., None] / cam[12] * cam[3:6] - gy[..., None] / cam[12] * cam[6:9]).reshape(-1, 3); t, idt, sh = np.empty(len(w), F), np.empty(len(w), np.int32), np.empty((len(w), 2), F); L.hits(len(w), ptr(c_(np.tile(cam[:3], (len(w), 1)))), ptr(c_(w)), ptr(t), ptr(idt), ptr(sh), TH); kmap = np.where(idt >= 0, hk[T[idt, 0]], 0).reshape(1080, 1920)
SOFT['kmap'] = kmap.astype(np.int8)      # kmap=kmap: whose each pixel of frame 84 is
for key, l in Lr.items():
    i = np.concatenate([np.full(len(o), i) for i, o in l]); o = np.concatenate([o for _, o in l]); V_, i, o = quads(i, o, centre, ang, ln, wd, bend, np.where(l2 > .5, 1, -1), pull / f, tight | (k == 3)); T_ = faces(V_); an, nn = P[i], Nm[i]; V_ = V_.reshape(-1, 3)
    if key == "ship": inv = lambda p: (p - B84[:, 3]) @ B84[:, :3]; V_, an, nn = inv(V_), inv(an), nn @ B84[:, :3]
    if key == "sky": an = np.column_stack([az[i], el[i], 0 * i])
    cc = code[i] + 2 ** 22 * g8(np.clip(o[:, 4], 0, 1), 2); X.update({f"marks.{key}.P": V_.astype(F), f"marks.{key}.T": T_, f"marks.{key}.uv": rp(an[:, :2]).astype(F), f"marks.{key}.uv2": rp(np.column_stack([an[:, 2], cc])).astype(F), f"marks.{key}.N": rp(nn).astype(F), f"marks.{key}.k": np.repeat(k[i], 4).astype(np.int8)}); say("marks", key, len(l), "strokes", len(T_), "triangles")

G_ = []
for q in range(W["front.part"].max() + 1):                                           # how each leaf turns and goes, pose by pose, as a stiff thing
    A0 = fP[42][W["front.part"] == q].astype(float); c0 = A0.mean(0); r_ = []
    for p_ in range(84): B_ = fP[p_][W["front.part"] == q].astype(float); c1 = B_.mean(0); u_, _, v_ = np.linalg.svd((A0 - c0).T @ (B_ - c1)); R_ = v_.T @ np.diag([1, 1, np.sign(np.linalg.det(v_.T @ u_.T))]) @ u_.T; r_.append(np.column_stack([R_, c1 - R_ @ c0]))
    G_.append(r_)
X["leaves"] = A(G_, F)
# -- what the target draws afresh every second frame: birds, glints, the wake; a book of 84 poses. And the rigging, as thin strips ---------------------------------------------------------------------
import types, shot5_paint as PT
def inked(rows, cam_, least):
    "the target's rows (x, y, depth, angle, length, width, colour, alpha, brush, flip ...) as quads with a colour each; what was see-through is narrower"
    global Rr, Uu
    rows = rows[(rows[:, 9] > .22)]; Rr, Uu = cam_[3:6], cam_[6:9]; z = rows[:, 2]; w = cam_[9:12] + ((rows[:, 0] / 1920 - .5) / cam_[12])[:, None] * Rr - ((rows[:, 1] - 540) / 1920 / cam_[12])[:, None] * Uu; c = cam_[:3] + w * z[:, None]; wd_ = np.maximum(rows[:, 5] * np.sqrt(np.clip(rows[:, 9] / .85, 0, 1)), least); l = [(j, lanes(int(abs(b)) % 24, int(np.clip(q / 1.5, 2, 8)))) for j, (b, q) in enumerate(zip(rows[:, 10], wd_))]; l = [(j, o) for j, o in l if len(o)]
    if not l: return np.zeros((0, 4, 3)), np.zeros((0, 3))
    i = np.concatenate([np.full(len(o), j) for j, o in l]); o = np.concatenate([o for _, o in l]); V_, i, o = quads(i, o, c, rows[:, 3], rows[:, 4], wd_, rows[:, 12] * 0, np.where(rows[:, 11] > 0, 1, -1), z / (cam_[12] * 1920)); return V_, rows[i, 6:9]
def faint(r): r[:, 9] *= .6; return r
for p_ in range(84):
    tt = p_ / 12; q = types.SimpleNamespace(tw=float(sstep(.3, 5.6, tt)), dawn=0.); c_f = W["cam"][2 * p_].astype(float); parts = [inked(PT.glints(c_f, tt, 1920, 1080, 1., q), c_f, 1.2), inked(faint(PT.wake(c_f, W["ship"][2 * p_].astype(float), tt, 1920, 1080, 1., q)), c_f, .6)]
    b_r = PT.birds(c_f, tt, tt, 1920, 1080, 1., q); parts += [inked(b_r, c_f, 1.3)] if len(b_r) else []; V_ = np.concatenate([a for a, _ in parts]); col = np.concatenate([a for _, a in parts]); X.update({f"life{p_}.P": V_.reshape(-1, 3).astype(F), f"life{p_}.T": faces(V_), f"life{p_}.uv": rp(col[:, :2]).astype(F), f"life{p_}.uv2": rp(np.column_stack([col[:, 2], col[:, 2] * 0])).astype(F)})
Rr, Uu = cam[3:6], cam[6:9]; sg = W["lines"].astype(float); a, b = toworld(sg[:, :3]), toworld(sg[:, 3:6]); V_ = []
for i in range(6):
    s0, s1 = i / 6, (i + 1) / 6; sag = lambda s: np.array([0, 0, -.4 * s * (1 - s)]); p0, p1 = a + (b - a) * s0 + sag(s0), a + (b - a) * s1 + sag(s1); wy = np.cross(p1 - p0, p0 - cam[:3]); wy /= np.linalg.norm(wy, axis=1, keepdims=True); hw = (np.maximum(sg[:, 6], 1.0 * np.linalg.norm(p0 - cam[:3], axis=1) / f) * (.75 + .5 * math.sin(math.pi * (s0 + .1))) / 2)[:, None] * wy; V_.append(np.stack([p0 - hw, p1 - hw, p1 + hw, p0 + hw], 1))
V_ = np.concatenate(V_); T_ = faces(V_); X.update({"lines.P": ((V_.reshape(-1, 3) - B84[:, 3]) @ B84[:, :3]).astype(F), "lines.T": T_, "lines.uv": np.tile(A([[.44, .33]], F), (4 * len(V_), 1)), "lines.uv2": np.tile(A([[.43, 0]], F), (4 * len(V_), 1))}); say("life and lines")

POOL = pool.copy()
# -- the water: strokes that lie on it, and the depth of the bay as its image under the water sees it at 3.5 s (the engine draws the colours itself: BAKE=) --------------------------------------------
x, y, d = scr(pool[:, :3]); n = len(pool); lot, fine, jt, tilt, l2 = pool[:, 12], pool[:, 13], pool[:, 14], pool[:, 15], pool[:, 19]; pick = lambda s: A(s)[(lot * 997 % 1 * len(s)).astype(int)]; b_ = np.where(fine > 0, np.where(lot < .55, pick(S.DRY), pick(S.FULL)), pick(S.FULL)); l = [(i, lanes(int(b_[i]), int(np.clip(pool[i, 11] / 1.15, 3, 20)))) for i in range(n)]; l = [(i, o) for i, o in l if len(o)]; i = np.concatenate([np.full(len(o), i) for i, o in l]); o = np.concatenate([o for _, o in l]); Rr, Uu = cam[3:6], cam[6:9]
V_, i, o = quads(i, o, pool[:, :3], tilt * .018, pool[:, 10], pool[:, 11], tilt * .01, np.where(l2 > .5, 1, -1), d / f); w = V_ - cam[:3]; w[..., 2] = np.minimum(w[..., 2], -.004 * np.linalg.norm(w[..., :2], axis=2)); h_ = .002 + .02 * (fine[i] + lot[i])[:, None] / 2; V_ = cam[:3] + w * ((h_ - cam[2]) / w[..., 2])[..., None]
X.update({"pool.P": V_.reshape(-1, 3).astype(F), "pool.T": faces(V_), "pool.uv": rp(pool[i, :2]).astype(F), "pool.uv2": rp(np.column_stack([jt[i], g8(lot[i], 8) + 256 * g8(l2[i], 8) + 65536 * g8(np.clip(o[:, 4], 0, 1), 2)])).astype(F)}); say("water marks", n, len(V_) * 2, "triangles")
BW, BH, LENS = 1536, 864, .85 * 35 / 36; e = cam[:3] * [1, 1, -1]; a = cam[9:12] * [1, 1, -1]; r = np.cross(a, (0, 0, 1)); r /= np.linalg.norm(r); u = np.cross(r, a); gx, gy = np.meshgrid((np.arange(BW) + .5) / BW - .5, ((np.arange(BH) + .5) - BH / 2) / BW); w = (a + gx[..., None] / LENS * r - gy[..., None] / LENS * u).reshape(-1, 3)
def deep(tris):
    L.build(len(tris), ptr(c_(H[:, :3])), ptr(c_(tris, np.int32))); t, idt, sh = np.empty(len(w), F), np.empty(len(w), np.int32), np.empty((len(w), 2), F); L.hits(len(w), ptr(c_(np.tile(e, (len(w), 1)))), ptr(c_(w)), ptr(t), ptr(idt), ptr(sh), TH); q = np.clip((np.log2(np.maximum(t, 16.)) - 4) / 8, 0, 1) * 65535 + .5; q = q.astype(int); on = idt >= 0; return np.stack([q >> 8, q & 255, on * 255, q * 0 + 255], -1).reshape(BH, BW, 4).astype(np.uint8)
part = np.concatenate([np.full(d - c, 1 if n.startswith(("ship", "sail")) else 2 if n == "front" else 0) for n, _, _, c, d in names]); fore = H[T, 1].max(1) < 45; X["deep.land"], X["deep.ship"] = deep(T[(part == 0) & ~fore]), deep(T[part == 1]); X["bake"] = np.concatenate([e, a, [LENS]]); say("depth of the mirrored bay", float((X["deep.land"][..., 2] > 0).mean()), float((X["deep.ship"][..., 2] > 0).mean()))
# what stands close to the eye, for the strokes on the water to look at, pose by pose. The stones and the trunk go on under the water here, as in the target: their dark sides lie before the mirror
q, k_ = uncut, np.isin(uncut["k"], (15, 16, 17)) & (uncut["P"][uncut["T"], 1].max(1) < 45); use, inv = np.unique(uncut["T"][k_], return_inverse=True); vk = np.zeros(len(q["P"])); vk[q["T"].reshape(-1)] = np.repeat(q["k"], 3); a, b, c, d_ = where["front"]; one = np.ones(len(use)); G = np.column_stack([q["P"], q["N"], vk, q["da"][:, 0], q["lit"], vk * 0, q["da"], q["uv"]])[use]
SOFT.update(near=np.concatenate([np.column_stack([G, 0 * one, .6 * one]), np.column_stack([H[a:b, :15], arr[a:b], opn[a:b]])]).astype(F), near_T=np.concatenate([inv.reshape(-1, 3), T[c:d_] - a + len(use)]).astype(np.int32), near_front=np.concatenate([-one, np.arange(b - a)]).astype(int))
SOFT.update(pool=POOL, pool_brush=b_, pool_d=d, cam=W['cam'], leaves=X['leaves'], shipM=W['ship'], land=X['deep.land'], shipd=X['deep.ship'], bake=X['bake']); np.savez(os.path.join(out, 'soft.npz'), **SOFT)
np.savez(os.path.join(out, "scene.npz"), **X); say("written", os.path.getsize(os.path.join(out, "scene.npz")) // 2 ** 20, "MB", {k_: x_.shape for k_, x_ in X.items() if k_.endswith(".T")})
