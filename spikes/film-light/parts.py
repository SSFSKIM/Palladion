# parts.py STAGE W H OUT NAME...: by which kinds of thing a picture differs from AGAINST: codes of 255 over blocks of 8 x 8 of one thing alone. Whose the pixels are: OUT/exact's view.
import os, sys
import numpy as np
stage, w, h, out, *names = sys.argv[1:]; w, h = int(w), int(h)
meta = open(f"{stage}/meta.txt").read().split("\n")
kind = {int(l.split()[1]): l.split("/")[-1] for l in meta if l.startswith("body ")}
of = lambda n: {int(f[:-4]) for f in os.listdir(f"{out}/{n}") if f.endswith(".f32") and "." not in f[:-4]}
frames = sorted(set.intersection(of(os.environ.get("AGAINST") or "ref"), *(of(n) for n in names)))
read = lambda n, f: np.fromfile(f"{out}/{n}/{f}.f32", np.float32).reshape(h, w, 3).clip(0, 1) * 255
rows = {}
for f in frames:
    own = np.fromfile(f"{out}/exact/{f}.view.own.f32", np.float32).reshape(-1, w + 128, 4); H = own.shape[0]; m = (H - h) // 2
    body = own[m:m + h, 64:64 + w, 0].astype(int) - 1
    b = body[: h // 8 * 8, : w // 8 * 8].reshape(h // 8, 8, w // 8, 8).transpose(0, 2, 1, 3).reshape(h // 8, w // 8, 64)
    ref = read(os.environ.get("AGAINST") or "ref", f)
    for n in names:
        d = (read(n, f) - ref) @ np.array([.2126, .7152, .0722])
        e = d[: h // 8 * 8, : w // 8 * 8].reshape(h // 8, 8, w // 8, 8).transpose(0, 2, 1, 3).reshape(h // 8, w // 8, 64)
        for y in range(h // 8):
            for x in range(w // 8):
                ids, c = np.unique(b[y, x], return_counts=True); k = kind.get(ids[c.argmax()], "none") if c.max() == 64 else "edges"
                v = e[y, x]; rows.setdefault((k, n), []).append((v.mean(), v.std(), (v ** 2).mean()))
kinds = sorted({k for k, _ in rows}, key=lambda k: -len(rows[k, names[0]]))
print(f"{'':10}{'blocks':>7} " + " ".join(f"{n[:22]:>24}" for n in names)); print(f"{'':18}" + " ".join(f"{'mean  rms8  within':>24}" for n in names))
for k in kinds:
    r = [np.array(rows[k, n]) for n in names]
    print(f"{k:10}{len(r[0]) // len(frames):7} " + " ".join(f"{a[:, 0].mean():10.2f}{np.sqrt((a[:, 0] ** 2).mean()):6.2f}{np.sqrt((a[:, 1] ** 2).mean()):8.2f}" for a in r))
