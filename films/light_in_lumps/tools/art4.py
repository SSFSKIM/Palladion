"""The night once more, on the atlases of v8 (keep/v8_source/art): the leftovers beside his hand and at her neck are painted over. tools/py tools/art4.py"""
from px import *
from scipy import ndimage as N
from PIL import Image
import json
names = json.loads((D/"art/names3.json").read_text()); V8 = D/"keep/v8_source/art"
def cells(f, cols, n): a = np.asarray(Image.open(V8/f).convert("RGB")); return [a[i//cols*864:i//cols*864+864, i % cols*1536:i % cols*1536+1536].astype(np.float32)/255 for i in range(n)]
def zone(x0, y0, x1, y1, s=8): return N.gaussian_filter(((X > x0) & (X < x1) & (Y > y0) & (Y < y1)).astype(np.float32), s)[..., None]
def fitted(a, b, m):
    A, B = (N.gaussian_filter(v.mean(2), 1.2) for v in (a, b)); gy, gx = np.gradient(B); J = np.stack([gx[m], gy[m], B[m], np.ones(m.sum())], 1); r = A[m]-B[m]; w = np.ones_like(r)
    for _ in range(8): p = np.linalg.lstsq(J*w[:, None], r*w, rcond=None)[0]; e = np.abs(r-J@p); w = 1/np.sqrt(1+(e/(np.median(e)*1.5+1e-4))**2)
    print("off", p[:2].round(2)); return N.shift(a, (p[1], p[0], 0), order=1, mode="nearest") if np.abs(p[:2]).max() > .15 else a
def put(base, new, z, ref=None):
    g = 1. if ref is None else np.clip(lin(base[ref]).mean((0, 1))/lin(new[ref]).mean((0, 1)), .1, 2.5); return base*(1-z)+np.clip(enc(lin(new)*g), 0, 1)*z
NI, NE = names["night"], names["ends"]; g = dict(zip(NI, cells("night.png", 5, len(NI)))); e = dict(zip(NE, cells("ends.png", 3, len(NE))))
right, anvil = (X > 1420), (slice(600, 760), slice(400, 600))
rag = fitted(load("n_over_c"), g["n_over"], (X > 400) & (X < 700) & (Y > 560)); z = np.maximum(zone(62, 535, 392, 620, 5), zone(62, 600, 318, 770, 8)); anvil = (slice(630, 760), slice(300, 420))
for n in "n_over n_b6 n_dip n_dipf".split(): g[n] = put(g[n], rag, z, anvil)
her = zone(1020, 225, 1385, 690, 9)
for n in "n_smile n_lk0 n_look_up n_dipf".split(): g[n] = put(g[n], fitted(load(n+"_c"), g[n], right), her)
for n in ("n_nd0", "n_nod2"): g[n] = put(g[n], fitted(load("n_look_up_c"), g["n_look_up"], right), her)
e["n_eg"] = put(e["n_eg"], fitted(load("n_eg_c"), e["n_eg"], right), her)
coat = (slice(480, 560), slice(1120, 1220)); eg = e["n_eg"]
e["n_e1"] = put(e["n_e1"], eg, her, coat); e["n_e1b"] = put(e["n_e1b"], eg, zone(1078, 225, 1385, 690, 7), coat)
last = fitted(load("n_e2_c"), e["n_e2coat"], right)
for n in ("n_e1", "n_e1b", "n_e2coat"): e[n] = put(e[n], last, zone(62, 585, 392, 770, 5))
for n in ("n_e1b", "n_e2coat"): e[n] = put(e[n], last, np.maximum(zone(728, 613, 1052, 855, 3), zone(936, 520, 1040, 640, 5)))
for n in ("n_end", "n_eg"): e[n] = put(e[n], last, np.maximum(zone(62, 585, 246, 770, 4), zone(62, 612, 345, 770, 3)))
v = e["n_e1b"]; k = np.linspace(0, 1, 56)[None, :, None]; w = zone(782, 560, 834, 613, 3)      # the loop of the other tongs, over the rim
f = v.copy(); f[556:616, 780:836] = N.gaussian_filter(v[556:616, 776:780].mean(1, keepdims=True)*(1-k)+v[556:616, 836:840].mean(1, keepdims=True)*k, (3, 0, 0)); e["n_e1b"] = v*(1-w)+f*w
# between the stars there is sky, and not strokes of a brush
sky = N.gaussian_filter(((X > 1182) & (X < 1452) & (Y < 262)).astype(np.float32), 3)
for n in NE:
    v = e[n]; low = np.stack([N.gaussian_filter(N.median_filter(v[:330, 1100:, c], 11), 7) for c in range(3)], 2); s = v.copy(); q = v[:330, 1100:]
    over = np.clip((q.max(2)-low.max(2)-.05)/.10, 0, 1)[..., None]; dark = lum = q.max(2) < .035
    s[:330, 1100:] = low+(q-low)*over; m = (sky*(N.gaussian_filter(v.max(2), 10) > .03))[..., None]; e[n] = v*(1-m)+s*m
atlas([u8(g[n]) for n in NI], 5, "night.png"); atlas([u8(e[n]) for n in NE], 3, "ends.png")
d = cells("desk.png", 2, 3); atlas([u8(v) for v in d]+[u8(fitted(load("mk_desk0"), d[0], (X > 1000) & (Y < 500)))], 2, "desk.png")
names["desk"] = names["desk"][:3]+["mk_desk0"]; (D/"art/names3.json").write_text(json.dumps(names))
def sheet(ims, box, k, cols, out): x0, y0, x1, y1 = box; t = [np.clip(v[y0:y1, x0:x1]*k, 0, 1) for v in ims]; t += [t[0]*0]*(-len(t) % cols); Image.fromarray(u8(np.vstack([np.hstack(t[i:i+cols]) for i in range(0, len(t), cols)]))).save(out)
sheet([g[n] for n in "n_over n_b6 n_dip n_dipf".split()], (0, 480, 700, 820), 1.6, 2, "/tmp/lil/s1.png")
sheet([g[n] for n in "n_smile n_lk0 n_look_up n_nd0 n_nod2 n_dipf".split()], (930, 220, 1430, 700), 1.6, 3, "/tmp/lil/s2.png")
sheet([e[n] for n in NE], (0, 100, 1536, 864), 3.6, 2, "/tmp/lil/s3.png")
