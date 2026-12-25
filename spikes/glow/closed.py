"""How far the closed form with nothing in the way lies from every triangle by its corners, by how finely the body is cut."""
import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
crop = [float(x) for x in sys.argv[3].split(",")] if len(sys.argv) > 3 else (0, 0, 1, 1)
w = World(s, crop=crop)
step = 6
for t in [float(x) for x in sys.argv[2].split(",")]:
    for order in (1, 0):
        w.at(t).hold(order=order)
        x = w.unshadowed_exact(step)
        g = x @ [.34, .46, .2]
        for k in (dict(open=.5), dict(open=.35), dict(open=.25), dict(open=.15), dict(open=.1), dict(open=.25, corners=.35), dict(open=.25, finest=6), dict(open=.35, finest=6, corners=.5)):
            m, n = w.unshadowed(**k)
            m, n = (a[step // 2::step, step // 2::step] for a in (m, n))
            on = g > g.max() * 1e-4
            r = (m @ [.34, .46, .2])[on] / g[on] - 1
            d = error(shown(m * .5), shown(x * .5), 1)[on]
            print(f"t={t} order {order} {k}: ratio mean {r.mean():+.3f} rms {np.sqrt((r**2).mean()):.3f} 1%..99% {np.percentile(r, 1):+.2f} {np.percentile(r, 99):+.2f}; oklab mean {d.mean():.2f} p99 {np.percentile(d, 99):.1f}; pieces {n[..., 1][on].mean():.0f} looked {n[..., 0][on].mean():.0f} most {n[..., 0].max():.0f}")
