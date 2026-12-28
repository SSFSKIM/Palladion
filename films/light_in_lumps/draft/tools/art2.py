"""art/ for the other painted scenes."""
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
HW = "h_room h_i1 h_box h_i2 h_wonder h_write".split(); HC = "hc0 hc_boxin hc_box hc_glassin hc_glass hc_wirein hc_wire".split()
NI = "n_wake n_sit n_b1 n_take n_b2 n_b3 n_look n_b4 n_b5 n_over n_b6 n_dip".split()
PL = "p_room p_snow p_blossom p_summer".split()
for n in "b_wide b_mug b_hand b_hand2 n_end n_dark".split(): write(D/f"art/{n}.png", load(n))
write(D/"art/sheet.png", load("pL"))
left = (X < 500) & (Y > 500); g = group(HW, "h_room", left)
off = load("h_off"); m = N.gaussian_filter(((X > 230) & (X < 480) & (Y > 280) & (Y < 420)).astype(np.float32), 8)[..., None]
k = g[0]; far = N.gaussian_filter(k, (14, 14, 0))
atlas([u8(v*(1-m)+off*m) for v in g], 3, "hertz.png")
g = group(HC, "hc0", (X > 1000) & (Y > 500)); off = load("hc_off"); m = N.gaussian_filter(((X < 330) & (Y < 420)).astype(np.float32), 14)[..., None]
atlas([u8(v*(1-m)+off*m) for v in g], 4, "gap.png")
g = group(NI, "n_wake", (X > 1200)); ref = None
def warm(v): return lin(v[500:, 100:700]).mean()
print("red", [round(float(warm(v))*1000, 2) for v in g])
atlas([u8(v) for v in g], 4, "night.png")
g = group(PL, "p_room", (X < 560) | (X > 1000)); d = np.max([np.abs(N.gaussian_filter(v-g[0], (1.2, 1.2, 0))).max(2) for v in g[1:]], 0)
box = (X > 590) & (X < 975) & (Y < 505); pane = N.binary_closing(N.binary_opening((d > .035) & box, iterations=2), iterations=6) & box
lamp = N.gaussian_filter(((X > 900) & (Y > 270)).astype(np.float32), 3)
pane = N.gaussian_filter(pane.astype(np.float32), 1.)
base = g[0]; g = [base*(1-pane[..., None])+v*pane[..., None] for v in g]
atlas([np.dstack([u8(v), u8(pane)]) for v in g], 2, "study.png")
a = load("p_dip"); p = fit(a, base, (X > 1000)); print("p_dip", p[:2]); write(D/"art/study_dip.png", a)
(OUT/"art/names2.json").write_text(json.dumps(dict(hertz=HW, gap=HC, night=NI)))
wall([small(np.repeat(pane[..., None], 3, 2), 3), small(a, 3), small(np.abs(a-base)*4, 3), small(load("pL"), 3)], 2, "keys2")
