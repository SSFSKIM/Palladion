"""The wall's foot behind the cracks, at 1080p: which part of the form went wrong there. Rows: before the cure; the same with 256 rays a pixel and no filter; that with rays to the near cells' own faces; that with maps for cells of 4 cm; the form."""
from compare import *

s = scenes.SCENES["cracks"]()
l, t = 864 / 1920, 454 / 1080
w = World(s, 480, 160, [l, t, l + 480 / 1920, t + 160 / 1080]).at(2.9)
e = w.exact(16384)
x = shown(w.picture(e), s.exposure)
foot = (np.abs(w.s["at"][..., 1] - 5.6) < 1e-3) & (w.s["id"] >= 0)
rays = WAYS["was"] | dict(settle=0, rays=256, own=0, filter=0, reach=0., apart=0)
r = [[("exact", x)], [("", x * 0 + .5)]]
for name, k in dict(before="was", unfiltered=rays, near_faces=rays | dict(close=99.), small_maps=rays | dict(maps=1), form="places", again=None).items():
    p = shown(w.picture(w.exact(16384, seed=2) if k is None else way(w, k)), s.exposure)
    d = error(p, x)
    print(f"{name:12s} foot: mean {d[foot].mean():.2f} worst {d[foot].max():.1f}; elsewhere mean {d[~foot & (w.s['id'] >= 0)].mean():.2f}", flush=True)
    r[0].append((name, p)), r[1].append(("x 4", signed(p, x, 4)))
sheet(r, OUT / "foot.png")
