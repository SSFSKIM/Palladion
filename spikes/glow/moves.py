"""How steady a way is: 24 frames beside one another. The error's change from a frame to the next, beside that of a second exact film.
moves.py scene time [--ways ..] [--big x,y] [--frames 24]"""
import argparse
from glow import *
from compare import WAYS, way

a = argparse.ArgumentParser()
a.add_argument("scene"), a.add_argument("time", type=float), a.add_argument("--ways", default="glow,tree"), a.add_argument("--big"), a.add_argument("--frames", type=int, default=24), a.add_argument("--exact", type=int, default=8192), a.add_argument("--out", default=""), a.add_argument("--hold", action="store_true", help="the camera stands still"), a.add_argument("--world", action="store_true", help="the grid of cells rests in the world whatever moves")
o = a.parse_args()
s = scenes.SCENES[o.scene]()
x, y, k = (*map(float, o.big.split(",")), .25) if o.big else (0, 0, 1)
w = World(s, crop=(x, y, x + k, y + k), framed=not o.world)
if o.hold:
    look = s.look
    s.look = lambda t, W, H: look(o.time, W, H)
names = ["again"] + o.ways.split(",")
kept, films = {n: None for n in names}, {n: [] for n in names + ["exact"]}
rows_ = {n: [] for n in names}
where = {n: np.zeros((w.H, w.W)) for n in names}
for f in range(o.frames):
    w.at(o.time + f * s.dt)
    light = w.exact(o.exact)
    e = oklab(shown(w.picture(light), s.exposure))
    films["exact"].append(shown(w.picture(light), s.exposure))
    ids = w.s["id"]
    for n in names:
        p = shown(w.picture(w.exact(o.exact, seed=2) if n == "again" else way(w, n)), s.exposure)
        d = oklab(p) - e
        films[n].append(p)
        if kept[n] is not None:
            on = (ids == kept_ids) & (np.abs(w.s["at"] - kept_at).max(-1) < 1e-3) & (ids >= 0) & (light.max(-1) > .002)
            c = d - kept[n]
            c[~on] = 0
            if on.sum() < 1000:
                kept[n] = d
                continue
            by = lambda k: np.linalg.norm(np.stack([uniform_filter(c[..., j], k) for j in range(3)], -1), axis=-1)
            q, b = by(1), by(15)
            where[n] += b
            rows_[n].append([q[on].mean(), (q[on] > 2).mean() * 100, np.percentile(b[on], 99), b[on].max()])
        kept[n] = d
    kept_ids, kept_at = ids, w.s["at"].copy()
print(f"{o.scene} from {o.time}, {o.frames} frames: change of the error from frame to frame, OKLab x 100: by pixel, % of pixels over 2; over 15 px: 99 %, worst")
for n in names:
    v = np.array(rows_[n])
    print(f"{n:9s} {v[:, 0].mean():.3f} {v[:, 1].mean():.2f}% {v[:, 2].mean():.2f} {v[:, 3].mean():.2f} (worst frame {v[:, 3].max():.2f})")
np.savez_compressed(OUT / f"film-{o.scene}{o.out}.npz", **{n: (np.clip(np.array(v), 0, 1) * 255 + .5).astype(np.uint8) for n, v in films.items()})
# where: the mean change over 15 px, 1 as white
sheet([[(n, np.repeat((where[n] / (o.frames - 1))[..., None], 3, -1)) for n in names]], OUT / f"moves-{o.scene}{o.out}.png")
