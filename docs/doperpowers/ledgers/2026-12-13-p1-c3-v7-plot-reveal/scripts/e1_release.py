"""E1: what Manim CE 0.20.1's Create draws of a plotted graph at alpha (CPU only, no render).
Run: ~/.local/share/palladion-spikes/s2/venv/bin/python -I e1_release.py <out.json>
For each case and alpha: the curves kept, the subpath lengths, the last point, its parameter
(p2c x), and the parameter the 'proportion of curves' rule predicts (piecewise linear in alpha
between the sample parameters)."""
import json, sys
import numpy as np
import manim
from manim import Axes, Create, linear, smooth
from manim.utils.bezier import bezier

assert manim.__version__ == "0.20.1"
HALF_PI = float(np.pi / 2)

def foundation_axes():
    ax = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0)
    return ax.shift((-3.6, -0.55, 0.0))

CASES = [
    ("sin default axes", Axes, np.sin, dict(x_range=[-3.0, 3.0])),
    ("x^2 foundation axes (workload arm)", foundation_axes, lambda x: x * x, dict(x_range=[0, 2])),
    ("sin, short last curve", Axes, np.sin, dict(x_range=[-3.0, 2.995])),
    ("tan, no breaks declared", Axes, np.tan, dict(x_range=[-3.0, 3.0])),
    ("tan, breaks declared", Axes, np.tan, dict(x_range=[-3.0, 3.0], discontinuities=[-HALF_PI, HALF_PI])),
    ("tan, breaks declared, dt 0.1", Axes, np.tan, dict(x_range=[-3.0, 3.0], discontinuities=[-HALF_PI, HALF_PI], dt=0.1)),
    ("1/x, break declared", Axes, lambda x: 1 / x, dict(x_range=[-3.0, 3.0], discontinuities=[0.0])),
    ("exp(x) steep", Axes, np.exp, dict(x_range=[-3.0, 1.3])),
]
ALPHAS = sorted(set([0.0, 0.1, 0.25, 0.5, 0.75, 0.9, 1.0] + [k / 97 for k in range(98)] + [k / 240 for k in range(241)]))

def sample_times(g):
    """Manim's sample parameters per piece (generate_points)."""
    if g.discontinuities is not None:
        d = np.array([t for t in g.discontinuities if g.t_min <= t <= g.t_max])
        bt = np.array([g.t_min, g.t_max, *(d - g.dt), *(d + g.dt)]); bt.sort()
    else:
        bt = [g.t_min, g.t_max]
    return [np.array([*np.arange(t1, t2, g.t_step), t2]) for t1, t2 in zip(bt[0::2], bt[1::2])]

out = []
for name, mk, fn, kw in CASES:
    ax = mk()
    g = ax.plot(fn, **kw)
    pieces = sample_times(g)
    starts = np.concatenate([p[:-1] for p in pieces]); stops = np.concatenate([p[1:] for p in pieces])
    N = g.get_num_curves()
    assert N == len(starts), (N, len(starts))
    full = g.points.copy()
    anim = Create(g, rate_func=linear)
    anim.begin()
    rows = []
    for a in ALPHAS:
        anim.interpolate(a)
        P = g.points
        n = len(P) // 4
        if n == 0:
            rows.append(dict(alpha=a, curves=0)); continue
        k = min(int(a * N), N - 1) if a < 1 else N - 1
        r = a * N - k if a < 1 else 1.0
        t_rule = starts[k] + r * (stops[k] - starts[k])          # 'proportion of curves', linear inside a curve
        end = P[-1]
        t_end = float(ax.p2c(end)[0])
        on_curve = np.asarray(ax.c2p(t_rule, fn(t_rule)), dtype=float)
        # the prefix is Manim's own curves untouched: every kept whole curve equals the full plot's
        whole = n - 1 if a < 1 else n
        same_prefix = bool(np.array_equal(P[: 4 * whole], full[: 4 * whole]))
        rows.append(dict(alpha=a, curves=n, k=k, residue=r, t_end=t_end, t_rule=float(t_rule),
                         end=[float(end[0]), float(end[1])], rule_point=[float(on_curve[0]), float(on_curve[1])],
                         subpaths=[len(s) // 4 for s in g.get_subpaths()], same_prefix=same_prefix))
    anim.finish()
    out.append(dict(name=name, N=int(N), t_min=float(g.t_min), t_max=float(g.t_max), t_step=float(g.t_step),
                    piece_curves=[len(p) - 1 for p in pieces], piece_ranges=[[float(p[0]), float(p[-1])] for p in pieces],
                    unit_px=[float(np.linalg.norm(ax.c2p(1, 0) - ax.c2p(0, 0))) * 135, float(np.linalg.norm(ax.c2p(0, 1) - ax.c2p(0, 0))) * 135],
                    full_points=full[:, :2].tolist(), rows=rows))
    PX = 135.0  # px per unit at 1080p (frame height 8)
    live = [r for r in rows if r["curves"]]
    dt = max(abs(r["t_end"] - r["t_rule"]) for r in live)
    dpx = max(np.hypot(r["end"][0] - r["rule_point"][0], r["end"][1] - r["rule_point"][1]) for r in live) * PX
    finite = [r for r in live if np.isfinite(r["rule_point"]).all() and abs(r["end"][1]) < 4]
    dpx_in = max(np.hypot(r["end"][0] - r["rule_point"][0], r["end"][1] - r["rule_point"][1]) for r in finite) * PX
    print(f"{name}: N={N} pieces={[len(p) - 1 for p in pieces]} step={g.t_step:g} "
          f"max|t_end - t_rule|={dt:.3g} ({dt / abs(g.t_max - g.t_min) * 100:.3g}% of range) "
          f"max end-vs-f(t_rule)={dpx:.3g}px (ends inside frame: {dpx_in:.3g}px) "
          f"prefix identical at all alphas={all(r['same_prefix'] for r in live)} "
          f"curves==ceil(alpha N) at all={all(r['curves'] == max(1, int(np.ceil(r['alpha'] * N - 1e-12))) or r['alpha'] in (0.0,) for r in live)}")
json.dump(out, open(sys.argv[1], "w"))
