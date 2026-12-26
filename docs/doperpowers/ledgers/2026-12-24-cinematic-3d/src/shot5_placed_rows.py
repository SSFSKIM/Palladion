"""Shot 5's strokes as rows for copies whose material works out its colour itself, lit at the stroke's own place on the bay (shot5_placed.slang): where each card floats, and what its stroke knows. No light, no colour:
s5/placed-rows.npz.   python3 src/shot5_placed_rows.py <s5 folder> <bay folder>"""
import sys, os, math
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import shot5_engine_plan as S
F = np.float32; A = np.asarray; out, bay = sys.argv[1:3]; Z = dict(np.load(os.path.join(out, "soft.npz"))); B = np.load(os.path.join(bay, "s5_brush.npz")); tint = np.load(os.path.join(out, "scene.npz"))["tint"]; c0 = Z["cam"][84].astype(float); R, U = c0[3:6], c0[6:9]
def quat(X_, Y_, Z_):
    m = np.stack([X_, Y_, Z_], -1); t = [1 + m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2], 1 + m[:, 0, 0] - m[:, 1, 1] - m[:, 2, 2], 1 - m[:, 0, 0] + m[:, 1, 1] - m[:, 2, 2], 1 - m[:, 0, 0] - m[:, 1, 1] + m[:, 2, 2]]; i = np.argmax(t, 0); r = np.sqrt(np.maximum(np.choose(i, t), 1e-12)); a, b, c, d, e, f = m[:, 2, 1] - m[:, 1, 2], m[:, 0, 2] - m[:, 2, 0], m[:, 1, 0] - m[:, 0, 1], m[:, 0, 1] + m[:, 1, 0], m[:, 0, 2] + m[:, 2, 0], m[:, 1, 2] + m[:, 2, 1]
    return np.stack([np.choose(i, [a, r * r, d, e]), np.choose(i, [b, d, r * r, f]), np.choose(i, [c, e, f, r * r]), np.choose(i, [r * r, a, b, c])], -1) / (2 * r[:, None])
hand = np.zeros((40, 7)); [hand.__setitem__(a, b) for a, b in S.HAND.items()]; X = {}
def cards(p):
    "of the strokes `p`: centre, axes (x along, y away from who looks, z across and up: the card's front looks at the eye), size"
    ca, sa = np.cos(Z["ang"][p])[:, None], np.sin(Z["ang"][p])[:, None]; ax, aw = ca * R - sa * U, sa * R + ca * U; fl = np.where(Z["l2"][p] > .5, 1, -1)[:, None]; ax, aw = ax * fl, aw * fl      # a half turn
    return Z["centre"][p], ax, np.cross(aw, ax), aw, np.column_stack([Z["ln"][p] * Z["mm"][p], np.ones(p.sum()), Z["wd"][p] * Z["mm"][p]])
def known(p, C, ax, ay, aw, size):
    k = Z["k"][p].astype(int); P, N, att = Z["P"][p], Z["N"][p], Z["att"][p]; J = hand[k][:, 5:6]; own = lambda v: np.stack([(v * a).sum(1) for a in (ax, ay, aw)], 1); dat = att[:, 4:7].copy(); dat[np.isin(k, (12, 14)), 2] %= 1; th, tw = tint.shape[:2]
    ink = tint[np.clip(((1 - att[:, 8] % 1) * th).astype(int), 0, th - 1), np.clip((att[:, 7] % 1 * tw).astype(int), 0, tw - 1)] @ [.3, .6, .1] / 4 > .0975
    # a point goes into the card's space by turn and size, a normal the other way: by the size and not by one over it
    return dict(kind=k, P=P, N=N, on=own(P - C) / size, face=own(N) * size, dat=dat, group=att[:, 2], lot=att[:, 3], open=np.where(k == 14, .85, np.where(k == 11, 1, att[:, 1])), arrives=att[:, 0], ink=(ink & (k == 9)).astype(float), area=.35 * hand[k][:, 1] * S.PX * np.linalg.norm(P - c0[:3], axis=1), clear=np.select([np.isin(k, (14, 3, 15, 16)), np.isin(k, (9, 11, 13))], [.01, .05], .10), relief=hand[k][:, 4], cover=.92 * np.where(Z['fine'][p] > 0, .92, 1),
                jitter=J * Z["jt"][p][:, None] + .5 * J * np.stack([Z["j2"][p], 0 * Z["j2"][p], -Z["j2"][p]], -1), which=Z["brush"][p])
def put(key, d):
    for n, a in d.items(): X[f"{key}.{n}"] = a.astype(np.int32) if n == "which" else a.astype(F)
k = Z["k"].astype(int); on = ~Z["drop"]; leaf = Z["leaf"]; moves = on & ((leaf >= 0) | (k == 16) | Z["ship"]); still = on & ~moves & (k != 0); sky = on & (k == 0)
kept = {}; tight = on & (hand[k][:, 3] == 0) & (k != 0) | on & (k == 3); W_, H_ = 64, 16; cols = 32; ids = np.flatnonzero(tight); nr = -(-len(ids) // cols); cuts = np.zeros((nr * H_, cols * W_), np.uint8); f = c0[12] * 1920; rect = np.zeros((len(k), 4))
C, ax, ay, aw, size = cards(tight); u, v = np.meshgrid((np.arange(W_) + .5) / W_ - .5, .5 - (np.arange(H_) + .5) / H_)
for q, i in enumerate(ids):                                                          # which part of a stroke lies on its own thing, by whose each pixel of frame 84 is; a row of texels round it is empty, for nobody else's to show
    p = C[q] + ax[q] * (u[..., None] * size[q, 0]) + aw[q] * (v[..., None] * size[q, 2]) - c0[:3]; d = p @ c0[9:12]; x, y = (f * (p @ R) / d + 960).astype(int), (540 - f * (p @ U) / d).astype(int); inn = (x >= 0) & (x < 1920) & (y >= 0) & (y < 1080)
    r, c = divmod(q, cols); cuts[r * H_:(r + 1) * H_, c * W_:(c + 1) * W_] = 255 * (~inn | (Z["kmap"][np.clip(y, 0, 1079), np.clip(x, 0, 1919)] == k[i])); rect[i] = ((c + .5 / W_) / cols, 1 - (r + 1 - .5 / H_) / nr, (1 - 1 / W_) / cols, (1 - 1 / H_) / nr)
X["cuts"] = np.dstack([cuts] * 3 + [np.full_like(cuts, 255)]); print("kept to their own thing", len(ids), cuts.shape, "of it", round(float(cuts.mean() / 255), 3))
C, ax, ay, aw, size = cards(still); put("land", dict(place=C, turn=quat(ax, ay, aw), size=size, kept=rect[still], **known(still, C, ax, ay, aw, size)))
C, ax, ay, aw, size = cards(moves); d = known(moves, C, ax, ay, aw, size); km, lm, sm = k[moves], leaf[moves], Z["ship"][moves]; put("moves", dict(kept=rect[moves], size=size * np.where(km == 16, S.NEARER, 1)[:, None] ** [1, 0, 1], **{n: a for n, a in d.items() if n not in ("P", "N", "on")})); X["moves.face"][km == 16] *= [S.NEARER, 1, S.NEARER]
M84 = np.vstack([Z["shipM"][84], [0, 0, 0, 1]]); l = {n: [] for n in ("place", "turn", "P", "N", "on")}
# the light is asked where the leaf and the sail are at that moment: a leaf bends, so a stroke keeps its triangle; a sail breathes, so it keeps its (u, v)
W_ = np.load(os.path.join(bay, "poses.npz")); fP, fT = W_["front.P"].astype(float), W_["front.T"]; tr = fP[42][fT]; ga, gb = tr[:, 1] - tr[:, 0], tr[:, 2] - tr[:, 0]; aa, ab, bb = (ga * ga).sum(1), (ga * gb).sum(1), (gb * gb).sum(1); hold = {}
for i in np.flatnonzero(lm >= 0):
    w = d["P"][i] - tr[:, 0]; pa, pb = (w * ga).sum(1), (w * gb).sum(1); den = aa * bb - ab * ab + 1e-18; s_, t_ = np.clip((bb * pa - ab * pb) / den, 0, 1), np.clip((aa * pb - ab * pa) / den, 0, 1); over = np.maximum(s_ + t_, 1); s_, t_ = s_ / over, t_ / over; far = np.linalg.norm(w - ga * s_[:, None] - gb * t_[:, None], axis=1); far[W_["front.part"][fT[:, 0]] != lm[i]] = 1e9; j = int(far.argmin()); hold[i] = (fT[j], np.array([1 - s_[j] - t_[j], s_[j], t_[j]]), far[j])
print("strokes on leaves, metres from their leaf", np.percentile([h[2] for h in hold.values()], [50, 90, 100]).round(4)); sails = np.flatnonzero(km == 11)
for f_ in range(168):                                                                # leaves in front on twos, the ship by her own way, flowers a little nearer along the eye's lines
    c, a, b_, w, P, N = C.copy(), ax.copy(), ay.copy(), aw.copy(), d["P"].copy(), d["N"].copy(); cam = Z["cam"][f_].astype(float)
    def go(s, M): c[s] = c[s] @ M[:, :3].T + M[:, 3]; P[s] = P[s] @ M[:, :3].T + M[:, 3]; [v.__setitem__(s, v[s] @ M[:, :3].T) for v in (a, b_, w, N)]
    for j in np.unique(lm[lm >= 0]): go(lm == j, Z["leaves"][j, f_ // 2].astype(float))
    go(sm, (np.vstack([Z["shipM"][f_], [0, 0, 0, 1]]) @ np.linalg.inv(M84))[:3]); M_ = Z["shipM"][f_]
    for i, (v3, w3, _) in hold.items(): P[i] = w3 @ fP[f_ // 2][v3]
    for i in sails: u_, v_, n_ = d["dat"][i]; P[i] = M_[:, :3] @ np.array(S.cloth(S.NAMES[int(n_ * 6)], u_, v_, f_ // 2 / 12, np), float) + M_[:, 3]
    fw = km == 16; Q = P.copy(); Q[fw] = cam[:3] + S.NEARER * (P[fw] - cam[:3]); c[fw] = cam[:3] + S.NEARER * (c[fw] - cam[:3]); q = quat(a, b_, w)
    on_ = np.stack([((Q - c) * v).sum(1) for v in (a, b_, w)], 1) / X["moves.size"]
    if l["turn"]: q *= np.where((q * l["turn"][-1]).sum(1) < 0, -1, 1)[:, None]
    [l[n].append(v.astype(F)) for n, v in (("place", c), ("turn", q), ("P", P), ("N", N), ("on", on_))]
X.update({f"moves.{n}": A(v) for n, v in l.items()})
C, ax, ay, aw, size = cards(sky); P = Z["P"][sky]; ph, pw = [int(q) for q in B["size"]]; SK = .95; det = B["detail"].astype(float); az, el = np.arctan2(P[:, 0] - c0[0], P[:, 1] - c0[1]), np.arctan2(P[:, 2] - c0[2], np.hypot(P[:, 0] - c0[0], P[:, 1] - c0[1])); uu, vv = np.abs(.34 + .118 * SK + (az - .0056) * SK), np.clip(.60 + .185 * SK * pw / ph - el * SK * pw / ph, 0, 1); d_ = det[np.clip(vv * det.shape[0], 0, det.shape[0] - 1).astype(int), np.clip(uu * det.shape[1], 0, det.shape[1] - 1).astype(int)]
x_ = np.clip((d_ - .25) / .35, 0, 1); fine = Z["fine"][sky] > 0; cov = np.where(fine, .85 * .92, np.maximum(.85 - x_ * x_ * (3 - 2 * x_), 0)); print("sky strokes, how much they cover", np.percentile(cov, [0, 25, 50, 75, 100]).round(2))      # the target's own rule: thin where the sky's picture has much in it
J = S.HAND[0][5]; put("sky", dict(place=C, turn=quat(ax, ay, aw), size=size, which=Z["brush"][sky], where=np.column_stack([np.arctan2(P[:, 0] - c0[0], P[:, 1] - c0[1]), np.arctan2(P[:, 2] - c0[2], np.hypot(P[:, 0] - c0[0], P[:, 1] - c0[1]))]), relief=np.full(len(P), S.HAND[0][4]), cover=.92 * cov, jitter=J * Z["jt"][sky][:, None] + .5 * J * np.stack([Z["j2"][sky], 0 * Z["j2"][sky], -Z["j2"][sky]], -1)))
m = Z["pool"].astype(float); n = len(m); lot, jt, l2 = m[:, 12], m[:, 14], m[:, 19]; fl = np.where(l2 > .5, 1, -1)[:, None]; ah = np.array([c0[9], c0[10], 0]); ah /= np.linalg.norm(ah); sd = np.array([ah[1], -ah[0], 0]); ax, aw = np.tile(sd, (n, 1)) * fl, np.tile(ah, (n, 1)) * fl; mm = Z["pool_d"] * S.PX; tall = Z["pool_d"] / c0[2]
put("pool", dict(at=np.column_stack([m[:, :2], .002 + .02 * (m[:, 13] + lot) / 2]), turn=quat(ax, np.cross(aw, ax), aw), size=np.column_stack([m[:, 10] * mm, np.ones(n), m[:, 11] * mm * tall]), which=Z["pool_brush"], lot=lot, l2=l2, chance=jt, relief=np.full(n, S.HAND[30][4]), cover=np.full(n, .92)))
br = B["brush"].astype(float) / 255; X["cards"] = np.stack([br[..., 1] * 255 + .5] * 3 + [br[..., 0] * 255 + .5], -1).astype(np.uint8)      # how thick the paint lies, and how much of it there is
np.savez(os.path.join(out, "placed-rows.npz"), **X); print({a: x.shape for a, x in X.items()})
