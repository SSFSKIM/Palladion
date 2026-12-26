"""Where the light at the wall's foot goes wrong (the cracks' failure): each part of the form replaced by the exact one in turn."""
from compare import *
from glow import *
import sys
# U1 at 1080p, a crop about the wall's foot
s = scenes.SCENES["cracks"]()
l, t, w_, h_ = 0.45, .42, 480 / 1920, 160 / 1080
w = World(s, 480, 160, [l, t, l + w_, t + h_])
w.at(2.9)
e = w.exact(16384)
x = shown(w.picture(e), s.exposure)
foot = (np.abs(w.s["at"][..., 1] - 5.6) < 1e-3) & (w.s["id"] >= 0)
z = w.s["at"][..., 2]
rays = PLACES | dict(settle=0, rays=256, own=0, filter=0, reach=0.)
WAYS.update(b10=PLACES|dict(bend=.1), b10s1=PLACES|dict(bend=.1,sure=1.), b10d12=PLACES|dict(bend=.1, sure=1., dense=12.), b10d20=PLACES|dict(bend=.1, sure=1., dense=20.), b05d20=PLACES|dict(bend=.05, sure=1., dense=20.), b10d20k=PLACES|dict(bend=.1,sure=1., dense=20.,maprays=32))
r = [[("exact", x)]]
for n in ["places"] + [k for k in WAYS if k.startswith(("asked","b10","b20","b05"))] + ["again"]:
    L.weigh(1), L.faces(1), L.kept(16 if n[-1]=='k' else 8)
    m = w.exact(16384, seed=2) if n == 'again' else way(w, n)
    p = shown(w.picture(m), s.exposure)
    d = error(p, x)
    a = [f"{grey_:.3f}" for lo, hi in ((0, .03), (.03, .08), (.08, .2), (.2, .5), (.5, .9)) for on in [foot & (z >= lo) & (z < hi)] for grey_ in [m[on].sum() / max(e[on].sum(), 1e-9)]]
    print(f"{n:14s} foot mean {d[foot].mean():.2f} worst {d[foot].max():.1f}; elsewhere {d[~foot & (w.s['id'] >= 0)].mean():.2f}; light over exact by height 0-3-8-20-50-90 cm:", *a, {k: round(float(v),3) for k,v in w.stats.items()} if n != "again" else "", flush=True)
    r.append([(n, p), ("x4", signed(p, x, 4))])
sheet([[q[0] for q in r[:4]], [q[1] if len(q) > 1 else q[0] for q in r[:4]], [q[0] for q in r[4:8]], [q[1] for q in r[4:8]]], OUT / "foot.png")
