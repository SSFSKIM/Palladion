"""A made-up gap, small: that held.py runs, that a kept step is the ideal, and that a moving square stays a square between two steps."""
import os; os.environ["DEV"] = "cpu"
import held; from held import *
torch.set_num_threads(1); H, W, n = 192, 256, 6
Y, X = torch.meshgrid(torch.arange(H) + .5, torch.arange(W) + .5, indexing="ij"); G = torch.stack([X, Y]); ground = torch.stack([.3 + .1 * torch.sin(X / 9), .3 + .1 * torch.sin(Y / 7), .35 + 0 * X])
def frame(j):
    x0 = 40 + 20. * j; m = ((X > x0) & (X < x0 + 50.) & (Y > 60) & (Y < 120)).float(); p = torch.stack([.9 + 0 * X, .5 + .2 * torch.sin((X - x0) / 4), .2 + 0 * X]); return ground * (1 - m) + p * m, m
F_ = [frame(j) for j in range(n + 1)]; g = torch.stack([f[0] for f in F_]); m = torch.stack([f[1] for f in F_])
Ma = torch.stack([G - torch.stack([m[j] * 20 * j, 0 * X]) for j in range(n + 1)]); Mb = torch.stack([G + torch.stack([m[j] * 20 * (n - j), 0 * X]) for j in range(n + 1)])
wa = torch.stack([torch.where(m[j] > 0, 1., 1 - m[0]) for j in range(n + 1)]); wb = torch.stack([torch.where(m[j] > 0, 1., 1 - m[n]) for j in range(n + 1)])
fw = torch.stack([torch.stack([m[j] * 20, 0 * X]) for j in range(n + 1)]); bw = torch.stack([torch.stack([-m[j] * 20, 0 * X]) for j in range(n + 1)]); C = [(3, g[3], (blur(((X > 40) & (X < 100)).float()[None], 2.)[0]), G[None].repeat(n + 1, 1, 1, 1), torch.ones(n + 1, H, W) * .5)]
r = dict(A=g[0], B=g[n], g=g, own=g, Ma=Ma, wa=wa, Mb=Mb, wb=wb, fw=fw, bw=bw, C=C); w = Way(r, 4, 45); w.zoom = 1.0; t, ix = w.pack(); print("steps", w.keep, w.s, "tiles", len(t), "of", ix.size, "patches", w.P.shape)
for s in (0., .1, 1 / 6, .25, .5, .6, 2 / 3, .9, 1.):
    got = w.at(s, G); true = frame(s * n)[0]; v = (got - true).abs().amax(0); print(round(s, 3), "mean", round(float(v.mean() * 255), 2), "over .1:", int((v > .1).sum()), "pixels")
for s in (0., .1, .25, .9):
    got = w.at(s, G); true = frame(s * n)[0]; v = (got - true).abs().amax(0) > .1; ys, xs = torch.where(v); print(s, "columns", {int(a): int(b) for a, b in zip(*np.unique(xs.numpy(), return_counts=True)) if b > 5}, "rows", {int(a): int(b) for a, b in zip(*np.unique(ys.numpy(), return_counts=True)) if b > 5})
