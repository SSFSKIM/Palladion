# under.py OUT N [long wide paler]: the timed coat of made/rabbit2 with N woolly strands among the others: shorter, finer, paler and curled
import sys
import numpy as np
from scipy.spatial import cKDTree
out_, under = sys.argv[1], int(sys.argv[2])
length, width, paler = (float(v) for v in (sys.argv[3:6] + ["0.45", "0.55", "0.18"][len(sys.argv) - 3:]))
f = np.load("made/rabbit2/strands-as-timed.npz")
z = {k: f[k] for k in f.files}
many, each = z["points"].shape[:2]
rng = np.random.default_rng(5)
root, out = z["points"][:, 0], z["ground"] / np.linalg.norm(z["ground"], axis=1, keepdims=True)
wide = z["radius"].reshape(many, -1).max(1)
whole = np.linalg.norm(np.diff(z["points"], axis=1), axis=2).sum(1)
fur = np.flatnonzero((wide < 3 * np.median(wide)) & (whole < 3.2 * np.median(whole)))  # no whiskers
near = cKDTree(root[fur]).query(root[fur], k=5, workers=4)[1]
a = rng.choice(len(fur), under, replace=under > len(fur))
i, j, k = fur[a], fur[near[a, rng.integers(1, 5, under)]], fur[near[a, rng.integers(1, 5, under)]]
u, v = rng.uniform(0, .5, (2, under, 1))
at = root[i] * (1 - u - v) + root[j] * u + root[k] * v
long = np.linalg.norm(np.diff(z["points"][i], axis=1), axis=2).sum(1)
s = np.linspace(0, 1, each)[None, :, None]
reach = length * rng.uniform(.7, 1.2, (under, 1, 1))
way = (z["points"][i] - root[i][:, None]) * reach + out[i][:, None] * (s * (1 - s) * long[:, None, None] * .12)
x = np.cross(out[i], rng.normal(size=(under, 3)))
x /= np.linalg.norm(x, axis=1, keepdims=True)
y = np.cross(out[i], x)
t = 2 * np.pi * (rng.uniform(1.0, 2.0, (under, 1)) * s[..., 0] + rng.uniform(0, 1, (under, 1)))
curl = .10 * long[:, None, None] * reach * np.minimum(3 * s, 1)
points = at[:, None] + way + curl * (np.cos(t)[..., None] * x[:, None] + np.sin(t)[..., None] * y[:, None])
pale = z["color"][i] + (1 - z["color"][i]) * paler
more = {"points": points, "radius": z["radius"][i] * width, "color": pale, "tip_color": pale, "ground": z["ground"][i]}
z = {k: (np.concatenate([v, more[k].astype(v.dtype)]) if k in more else v) for k, v in z.items() if k in ("points", "radius", "color", "tip_color", "ground")}
order = rng.permutation(len(z["points"]))  # the first of them stand for the others: a mixture of both, whatever is drawn of it
np.savez(out_, **{k: v[order] for k, v in z.items()})
print({k: v.shape for k, v in z.items()}, "mean length", long.mean(), "of the undercoat", (long * reach[:, 0, 0]).mean(), "median radius", np.median(wide))
