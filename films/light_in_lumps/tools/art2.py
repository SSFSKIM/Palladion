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
HW = "h_room h_blink h_turn h_wblink h_wonder h_write1 h_write2".split(); HC = "hc0 hc_boxin hc_box hc_panein2 hc_pane2 hc_wirein hc_wire hc_boxhalf".split()
PL = "p_room p_snow p_blossom p_summer".split()
for n in "b_wide b_wide2 pailnear b_mug b_hand b_hand2 n_dark".split(): write(D/f"art/{n}.png", load(n))
write(D/"art/sheet.png", load("pL"))
left = (X < 500) & (Y > 500); g = group(HW, "h_room", left)
off = load("h_off"); m = N.gaussian_filter(((X > 230) & (X < 480) & (Y > 280) & (Y < 420)).astype(np.float32), 8)[..., None]
k = g[0]; far = N.gaussian_filter(k, (14, 14, 0))
atlas([u8(v*(1-m)+off*m) for v in g], 3, "hertz.png")
g = group(HC, "hc0", (X > 1000) & (Y > 500)); off = load("hc_off"); m = N.gaussian_filter(((X < 330) & (Y < 420)).astype(np.float32), 14)[..., None]
m2 = N.gaussian_filter(((X < 212) & (Y < 420)).astype(np.float32), 7)[..., None]                    # the pane stands before the far spark: nothing of it may go
g = [v*(1-(m2 if 'pane' in n else m))+off*(m2 if 'pane' in n else m) for n, v in zip(HC, g)]; plain = g[0]
def soft(v): return N.gaussian_filter(lin(v), (14, 14, 0)) + 1e-4
def unlin(v): return np.where(v <= .0031308, v*12.92, 1.055*np.maximum(v, 1e-9)**(1/2.4)-.055)
# the bar of ebonite that joins the two plates, in every drawing's own light
join = load("hc_join"); p = fit(join, load("hc0"), (X > 1000) & (Y > 500)); join = N.shift(join, (p[1], p[0], 0), order=3, mode="nearest"); print("join off", p[:2])
j = N.gaussian_filter(((np.abs(N.gaussian_filter(join-load("hc0"), (1, 1, 0))).max(2) > .03) & (X > 530) & (X < 1000) & (Y > 408) & (Y < 505)).astype(np.float32), 1.)[..., None]
g = [v*(1-j) + np.clip(unlin(lin(join)*np.clip(soft(v)/soft(load("hc0")), .15, 6)), 0, 1)*j for v in g]
# nothing is seen in the box before it is over the balls
for k, (x0, y0, x1, y1) in ((1, (588, 60, 928, 246)), (7, (590, 178, 922, 352))):
    z = (ramp(X, x0, x0+10)*(1-ramp(X, x1-10, x1))*ramp(Y, y0, y0+8)*(1-ramp(Y, y1-8, y1)))[..., None]; v = g[k]
    g[k] = v*(1-z) + np.minimum(v, np.array([.030, .027, .040], np.float32))*z
write(D/"art/hc0.png", (lambda v: v*(1-j)+join*j)(load("hc0")))
atlas([u8(v) for v in g], 4, "gap.png")
g = group(PL, "p_room", (X < 560) | (X > 1000)); d = np.max([np.abs(N.gaussian_filter(v-g[0], (1.2, 1.2, 0))).max(2) for v in g[1:]], 0)
box = (X > 590) & (X < 975) & (Y < 505); q = np.pad((d > .035) & box, ((12, 0), (0, 0)), mode="edge"); pane = N.binary_closing(N.binary_opening(q, iterations=2), iterations=6)[12:] & box; pane[:12] = pane[12]
lamp = N.gaussian_filter(((X > 900) & (Y > 270)).astype(np.float32), 3)
pane = N.gaussian_filter(pane.astype(np.float32), 1.)
base = g[0]
leaf = load("p_leaf"); z = N.gaussian_filter(((np.abs(N.gaussian_filter(leaf-base, (1, 1, 0))).max(2) > .02) & (X > 780) & (X < 950) & (Y > 170) & (Y < 480)).astype(np.float32), 3.)[..., None]
g[0] = base*(1-z)+leaf*z
# every season has its own drawing of him; where he is before the window, there is no window
rooms = []
for v, him in zip(g, [None, "p_head", "p_back", "p_bent"]):
    pk = pane
    if him:
        h = load(him); p = fit(h, base, (X > 1250)); print(him, p[:2]); h = N.shift(h, (p[1], p[0], 0), order=3, mode="nearest")
        a = np.abs(N.gaussian_filter(h-base, (1.5, 1.5, 0))).max(2) > .055
        a = N.binary_opening(N.binary_closing(a & (X < 960) & (Y > 200), iterations=5), iterations=4); lab, n = N.label(a); size = N.sum_labels(a, lab, range(n+1))
        a = N.binary_fill_holes(np.isin(lab, [i for i in range(1, n+1) if size[i] > 2500])); pk = pane*(1-N.gaussian_filter(a.astype(np.float32), 1.2))
    else: h = base
    rooms.append(np.dstack([u8(h*(1-pk[..., None])+v*pk[..., None]), u8(pk)]))
atlas(rooms, 2, "study.png"); wall([small(r[..., :3].astype(np.float32)/255, 2) for r in rooms]+[small(np.repeat(r[..., 3:], 3, 2).astype(np.float32)/255, 2) for r in rooms], 4, "rooms")
a = load("p_dip"); p = fit(a, base, (X > 1000)); print("p_dip", p[:2]); write(D/"art/study_dip.png", a)
(OUT/"art/names2.json").write_text(json.dumps(dict(hertz=HW, gap=HC)))
wall([small(np.repeat(pane[..., None], 3, 2), 3), small(a, 3), small(np.abs(a-base)*4, 3), small(load("pL"), 3)], 2, "keys2")
