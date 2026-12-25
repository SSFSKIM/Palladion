# linear.py STAGE W H(with margin) OUT REF NAME...: a view's light beside a converged one's, by kind of thing, in linear light over the frames both have: the share that arrives (1 is right) of what is mirrored and of the rest; and the root of
# the mean square of 8 x 8 blocks' error over their light, which chance hardly touches
import os, sys
import numpy as np
stage, w, h, out, ref, *names = sys.argv[1:]; w, h = int(w), int(h)
kind = {int(l.split()[1]): l.split("/")[-1] for l in open(f"{stage}/meta.txt").read().split("\n") if l.startswith("body ")}
of = lambda n: {int(f.split(".")[0]) for f in os.listdir(f"{out}/{n}") if f.endswith(".view.near.f32")}
frames = sorted(set.intersection(of(ref), *(of(n) for n in names)))[: int(os.environ.get("FRAMES", 4))]
read = lambda n, f, k: np.fromfile(f"{out}/{n}/{f}.view.{k}.f32", np.float32).reshape(h, w, 4)
Y = np.array([.2126, .7152, .0722]); kinds = sorted(set(kind.values())); acc = {}
def blocks(x): return x[: h // 8 * 8, : w // 8 * 8].reshape(h // 8, 8, w // 8, 8).mean((1, 3))
for f in frames:
    own = read(ref, f, "own")[..., 0].astype(int) - 1; label = np.array([kinds.index(kind[i]) if i in kind else -1 for i in range(-1, max(kind) + 1)])[own + 1]
    light = {}
    for n in [ref] + names: a, m = read(n, f, "near"), read(n, f, "mirror"); c = np.maximum(a[..., 3], 1e-6); mm = np.minimum(m[..., :3] @ Y / c, 1e3); light[n] = mm, np.minimum(a[..., :3] @ Y / c, 1e3) - mm
    for k, name in enumerate(kinds):
        s = label == k; b = blocks(s.astype(float)) == 1
        for n in names:
            q = acc.setdefault((name, n), np.zeros(7)); q[:4] += [light[n][0][s].sum(), light[ref][0][s].sum(), light[n][1][s].sum(), light[ref][1][s].sum()]
            t, r = blocks(sum(light[n]))[b], blocks(sum(light[ref]))[b]; q[4:] += [(((t - r) / np.maximum(r, .02)) ** 2).sum(), b.sum(), s.sum()]
print(f"frames {frames}; for each: mirrored, rest, blocks' error"); print(f"{'':10}" + " ".join(f"{n:>20}" for n in names))
for name in sorted(kinds, key=lambda k: -acc[k, names[0]][6]):
    print(f"{name:10}" + " ".join(f"{q[0]/max(q[1],1e-9):8.3f}{q[2]/q[3] if q[3] > 1e-6*q[6] else float('nan'):6.3f}{np.sqrt(q[4]/max(q[5],1)):6.3f}" for q in (acc[name, n] for n in names)))
