"""Light shapes from two pictures of one drawing, the lamp in two places: what stands between them, as mixed distance fields and as a cross-fade."""
import pathlib, sys
import numpy as np
from scipy import ndimage as nd
D = pathlib.Path(__file__).resolve().parent; F = D.parent / "face"
H, W = 864, 1536
rgb = lambda n: np.fromfile(F / f"{n}.rgb", np.uint8).reshape(H, W, 3).astype(float) / 255
hx = lambda s: np.array([int(s[i:i + 2], 16) / 255 for i in (0, 2, 4)])
A, B, M = rgb("lampA"), rgb("lampB"), rgb("model")
PAL = {"skin": ["e08c4c", "a85a2c", "fcc890"], "tunic": ["e86038", "a83c1c"], "hair": ["6a341a", "fcc896"], "ink": ["341202"], "green": ["00c04e"], "white": ["f4e8d8"]}
names, tones = zip(*[(k, hx(c)) for k, cs in PAL.items() for c in cs])
kind = np.array([np.linalg.norm(M - t, axis=2) for t in tones]).argmin(0)
part = np.array([list(PAL).index(n) for n in names])[kind]
SKIN, TUNIC, HAIR, INK, GREEN, WHITE = range(6)
yy, xx = np.mgrid[:H, :W]
part[(part == SKIN) & (nd.uniform_filter((part == HAIR).astype(float), 9) > .6)] = HAIR  # the light on the locks is the skin's light tone
face = (xx > 540) & (yy > 300)
part[(part == SKIN) & ~face] = HAIR
lum = lambda p: p @ [.3, .59, .11]
def near(label, ok):  # what an ink line hides is what lies next to it
    i = nd.distance_transform_edt(~ok, return_distances=False, return_indices=True)
    return label[tuple(i)]
solid = np.isin(part, (SKIN, TUNIC, HAIR))
drawn = near(part, solid)
inside = nd.binary_fill_holes(nd.binary_opening(part != GREEN, iterations=1))
fields, tone = {}, {}
for k in (SKIN, TUNIC, HAIR):
    own = nd.binary_erosion((part == k), iterations=2)
    for n, P in (("A", A), ("B", B)):
        l = lum(P); lo, hi = np.percentile(l[own], [6, 97]); cut = (lo + hi) / 2 if k != HAIR else lo + .42 * (hi - lo)
        lit = near(l > cut, own)
        lit = nd.binary_opening(nd.binary_closing(lit, iterations=2), iterations=2)
        fields[k, n] = nd.gaussian_filter(nd.distance_transform_edt(lit) - nd.distance_transform_edt(~lit), 1.2)
        tone[k, n] = np.median(P[own & (l > cut)], 0), np.median(P[own & (l <= cut)], 0)
smooth = lambda v: np.clip(v, 0, 1) ** 2 * (3 - 2 * np.clip(v, 0, 1))
soft = 1.0 + 16 * np.exp(-(((xx - 720) / 90) ** 2 + ((yy - 520) / 110) ** 2)) + 10 * np.exp(-(((xx - 760) / 60) ** 2 + ((yy - 700) / 60) ** 2))
ink, eye = np.where(part == INK, 1.0, 0.0), part == WHITE
def picture(u, how, w=1.0):
    out = np.zeros((H, W, 3)) + hx("0f0c12")
    for k in (SKIN, TUNIC, HAIR):
        a, b = fields[k, "A"], fields[k, "B"]
        cov = smooth(.5 + ((1 - u) * a + u * b) / (2 * w)) if how == "fields" else (1 - u) * smooth(.5 + a / 2) + u * smooth(.5 + b / 2)
        lit, shade = ((1 - u) * tone[k, "A"][i] + u * tone[k, "B"][i] for i in (0, 1))
        m = inside & (drawn == k)
        out[m] = (shade + cov[..., None] * (lit - shade))[m]
    out = np.where((eye & inside)[..., None], (1 - u) * A + u * B, out)
    return np.where(((part == INK) & inside)[..., None], hx("1a0a06"), out)
if __name__ == "__main__":
    box = (slice(0, 864), slice(300, 1180))
    us = [0, .2, .4, .6, .8, 1]
    rows = [np.concatenate([picture(u, h, w)[box] for u in us], 1) for h, w in (("fade", 1), ("fields", 1.0), ("fields", soft))]
    (np.clip(np.concatenate(rows, 0), 0, 1) * 255).astype(np.uint8).tofile(D / "rows.rgb"); print(rows[0].shape[1], 3 * rows[0].shape[0])
    if "--film" in sys.argv:
        with open(D / "film.rgb", "wb") as f:
            for i in range(96):
                t = i / 24
                u = smooth((t - .4) / 1.1) * (1 - smooth((t - 2.4) / 1.2))
                f.write((np.clip(np.concatenate([picture(u, "fade")[box], picture(u, "fields", soft)[box]], 1), 0, 1) * 255).astype(np.uint8).tobytes())
