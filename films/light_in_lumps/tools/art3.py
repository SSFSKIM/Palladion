"""art/ for the night, for Millikan's laboratory and for the hand in the warmth."""
from keys import *
import json
def fit(a, b, m):
    """How far a lies from b, in pixels, over the places m."""
    a, b = (N.gaussian_filter(v.mean(2), 1.2) for v in (a, b)); gy, gx = np.gradient(b); J = np.stack([gx[m], gy[m], b[m], np.ones(m.sum())], 1); r = a[m]-b[m]; w = np.ones_like(r)
    for _ in range(10):
        p = np.linalg.lstsq(J*w[:, None], r*w, rcond=None)[0]; e = np.abs(r-J@p); w = 1/np.sqrt(1+(e/(np.median(e)*1.5+1e-4))**2)
    return p
def group(names, base, m, steady=False):
    B = load(base); out = []
    for n in names:
        a = load(n); p = fit(a, B, m); print(f"{n:10s} off {p[0]:+.2f} {p[1]:+.2f} gain {1+p[2]:.2f}", flush=True)
        if abs(p[0]) > .15 or abs(p[1]) > .15: a = N.shift(a, (p[1], p[0], 0), order=3, mode="nearest")
        out.append(a)
    return out
def soft(v): return N.gaussian_filter(lin(v), (14, 14, 0)) + 1e-4
def unlin(v): return np.where(v <= .0031308, v*12.92, 1.055*np.maximum(v, 1e-9)**(1/2.4)-.055)
NI = "n_wake n_sit n_b1 n_take n_cloth n_far n_smile n_b4 n_b5 n_over n_b6 n_dip n_tkblink n_smblink n_lk0 n_look_up n_nd0 n_nod2 n_dipf".split()
NE = "n_end n_eg n_e1 n_e1b n_e2coat".split()
MK = "mk_room mk_b0 mk_shake mk_b1 mk_grab mk_b2 mk_slid".split()
MN = "mk_near mk_k1 mk_cut1 mk_k2 mk_cut2 mk_k3 mk_cut3 mk_r1 mk_r2 mk_win".split()
MD = "mk_desk mk_deskb mk_desk2".split()
WH = "w_hand1 w_h12a w_h12b w_hand2 w_hand3".split()
g = group(NI, "n_wake", (X > 1200)); ref = None
def warm(v): return lin(v[500:, 100:700]).mean()
print("red", [round(float(warm(v))*1000, 2) for v in g])
# the girl's night coat: painted once, laid on every drawing of the night in that drawing's own light
wake, coat = g[0], load("n_coat"); p = fit(coat, wake, (X < 1000) & (Y > 500)); coat = N.shift(coat, (p[1], p[0], 0), order=3, mode="nearest"); print("coat off", p[:2])
near = (X > 1035) & (X < 1360) & (Y > 372) & (Y < 672)
d = N.gaussian_filter(np.abs(coat-wake).max(2), 1.5) * near
m = N.binary_opening(N.binary_fill_holes(N.binary_closing(d > .03, iterations=5)), iterations=4)
lab, n = N.label(m); m = lab == (1 + np.argmax(N.sum(m, lab, range(1, n+1)))); m = N.gaussian_filter(m.astype(np.float32), 1.2)[..., None]
def dressed(v): return v*(1-m) + np.clip(unlin(lin(coat)*np.clip(soft(v)/soft(wake), .2, 4)), 0, 1)*m
g = [dressed(v) for v in g]
# the rag he takes up lies on the anvil from the first, and again when he has put it down
rag = load("n_wrag"); p = fit(rag, load("n_wake"), (X > 1200)); rag = N.shift(rag, (p[1], p[0], 0), order=3, mode="nearest")
r = N.gaussian_filter(np.abs(rag-wake).max(2), 1.2)*((X > 60) & (X < 330) & (Y > 560) & (Y < 760)); r = N.binary_closing(r > .045, iterations=4); lab, n = N.label(r); r = lab == (1+np.argmax(N.sum(r, lab, range(1, n+1)))); r = N.gaussian_filter(N.binary_fill_holes(r).astype(np.float32), 1.)[..., None]
def bright(v): return float(lin(v[600:720, 330:520]).mean()/lin(wake[600:720, 330:520]).mean())
for i, n in enumerate(NI):
    if n in "n_wake n_sit n_b1 n_take n_tkblink n_over n_b6 n_dip n_dipf".split(): 
        z = r*(np.where(X < 132, ramp(Y, 627, 634), ramp(Y, 611, 617))[..., None] if n in "n_over n_b6 n_dip n_dipf".split() else 1.)      # his hand has gone from there
        g[i] = g[i]*(1-z)+np.clip(unlin(lin(rag)*np.clip(bright(g[i]), .4, 1.8)), 0, 1)*z
# zinc is no glass: the iron in the water does not shine through the pail
wide = 150-(Y-630)*.17; body = ramp(wide-np.abs(X-888), 0, 5)*ramp(Y-(628+36*np.sqrt(np.clip(1-((X-888)/152)**2, 0, 1))), 6, 14)*(1-ramp(Y, 842, 850)); body = body[..., None]
for i, n in enumerate(NI):
    if n in "n_b6 n_dip n_dipf".split(): g[i] = g[i]*(1-body)+np.clip(unlin(lin(wake)*(.85 if n == "n_b6" else .42)), 0, 1)*body
wall([v[520:864, 40:1080] for i, v in enumerate(g) if NI[i] in "n_wake n_take n_over n_b6 n_dip n_dipf".split()], 2, "rag")
wall([np.repeat(m, 3, 2)[200:840, 960:1440]] + [v[200:840, 960:1440] for v in g], 5, "coat")
atlas([u8(v) for v in g], 5, "night.png")
# after the iron has gone out: she has the same coat on, in the light of the stars
ends = group(NE, "n_end", (X < 250) & (Y > 300)); e, ec = ends[0], load("n_endcoat"); p = fit(ec, e, (X < 1000) & (Y > 500)); print("end coat off", p[:2]); ec = N.shift(ec, (p[1], p[0], 0), order=3, mode="nearest")
k = N.gaussian_filter(N.binary_dilation(m[..., 0] > .5, iterations=3).astype(np.float32), 2.)[..., None]
ends = [v*(1-k)+ec*k if i < 4 else v for i, v in enumerate(ends)]
z = r*np.where(X < 132, ramp(Y, 627, 634), ramp(Y, 611, 617))[..., None]                                # the rag, in the light of the stars
ends = [v*(1-z)+np.clip(unlin(lin(rag).max(2, keepdims=True)*np.array([.10, .12, .16], np.float32)), 0, 1)*z for v in ends]
atlas([u8(v) for v in ends], 3, "ends.png"); wall([small(np.clip(v*2.2, 0, 1), 2) for v in ends], 2, "ends")
# Millikan
g = group(MK, "mk_room", (X > 900) & (Y > 100)); atlas([u8(v) for v in g], 3, "lab.png")
g = group(MN, "mk_near", (X < 1536) & (Y > 640) & (X > 900)); near = g[0]
z = ((1-ramp(X, 172, 190))*ramp(Y, 325, 335)*(1-ramp(Y, 470, 480)))[..., None]              # the knife's shaft reaches the wall in every drawing
g = [v*(1-z)+near*z if n in ("mk_cut1", "mk_k2", "mk_cut2") else v for n, v in zip(MN, g)]
m = N.gaussian_filter(((X > 470) & (X < np.where(Y < 684, 724, 812)) & (Y > 490) & (Y < 830)).astype(np.float32), 8)[..., None]; g[9] = g[9]*(1-m)+g[8]*m      # the shaving stays where it fell
atlas([u8(v) for v in g], 4, "knife.png"); wall([small(v, 2) for v in g[2:5]], 3, "shaft")
g = group(MD, "mk_desk", (X > 1000)); atlas([u8(v) for v in g], 2, "desk.png"); write(D/"art/paper.png", load("mk_sheet2"))
# the hand, with how much of it is there
out = []
for n in WH:
    a = load(n); l = N.gaussian_filter(a.max(2), 1.5); q = N.binary_closing(np.pad(l > .022, 30, mode="edge"), iterations=8)[30:-30, 30:-30]; lab, c = N.label(q); q = lab == (1+np.argmax(N.sum(q, lab, range(1, c+1))))
    out.append(np.dstack([u8(a), u8(N.gaussian_filter(N.binary_fill_holes(q).astype(np.float32), 1.5))]))
atlas(out, 3, "hand.png"); wall([small(np.repeat(o[..., 3:], 3, 2).astype(np.float32)/255, 3) for o in out], 3, "hands")
(OUT/"art/names3.json").write_text(json.dumps(dict(night=NI, ends=NE, lab=MK, knife=MN, desk=MD, hand=WH)))
