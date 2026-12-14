"""Q3(c) release side (MacBook, CPU, single process): Manim CE 0.20.1's Scene.play, driven for real (Cairo, dry run,
low resolution), of a dot moved along a plot (a) beside Create of the plot in one play, in both orders, and (b) after a
Create left partial (rate t/2). A scene updater records, after each frame's interpolation, the dot's centre and the
plot's points. For each frame: the dot against (1) the partial curve's point at proportion rate(alpha) (what Manim's
MoveAlongPath reads: path.point_from_proportion), (2) the whole curve's point at that proportion, (3) the drawn end.
    ~/.local/share/palladion-spikes/s2/venv/bin/python -I q3_release.py <out.json>"""
import json, sys
import numpy as np
import manim
from manim import Axes, Create, Dot, MoveAlongPath, Scene, VMobject, config, linear, smooth
assert manim.__version__ == "0.20.1"
config.dry_run = True
config.pixel_width, config.pixel_height, config.frame_rate = 320, 180, 30
config.verbosity = "ERROR"
PX = 135.0

PLOTS = {"x2": (lambda x: x * x, dict(x_range=[-2, 2])), "sin": (np.sin, dict(x_range=[-3, 3]))}

def whole_point(full, prop):
    v = VMobject(); v.points = full.copy(); return v.point_from_proportion(prop)

def run(plot, variant, rate):
    fn, kw = PLOTS[plot]
    rec = {}
    class S(Scene):
        def construct(self):
            ax = Axes(); g = ax.plot(fn, **kw); d = Dot()
            full = g.points.copy()
            rec.update(full=full[:, :2].tolist(), N=int(g.get_num_curves()))
            log = []; clock = [0.0]
            def upd(dt):  # Scene.update_self(dt) runs after every animation's interpolate(t / run_time)
                clock[0] += dt
                log.append(dict(t=clock[0], dot=d.get_center()[:2].tolist(), pts=g.points[:, :2].copy()))
            self.add(d)
            if variant == "create_then_move_one_play":
                self.add_updater(upd)
                self.play(Create(g, rate_func=rate), MoveAlongPath(d, g, rate_func=rate), run_time=1)
            elif variant == "move_then_create_one_play":
                self.add_updater(upd)
                self.play(MoveAlongPath(d, g, rate_func=rate), Create(g, rate_func=rate), run_time=1)
            elif variant == "half_create_then_move":
                self.play(Create(g), run_time=1, rate_func=lambda t: 0.5 * t)
                rec["after_half_create_curves"] = len(g.points) // 4
                rec["after_half_create_end"] = g.points[-1][:2].tolist()
                self.add_updater(upd)
                self.play(MoveAlongPath(d, g, rate_func=rate), run_time=1)
            self.remove_updater(upd)
            log.append(dict(t=1.0, dot=d.get_center()[:2].tolist(), pts=g.points[:, :2].copy(), finish=True))  # after finish()
            rec["final_dot"] = d.get_center()[:2].tolist()
            rec["final_plot_curves"] = len(g.points) // 4
            rows = []
            n = len(log)
            for i, e in enumerate(log):
                alpha = min(e["t"], 1.0)  # run_time 1: alpha = t
                prop = rate(alpha)
                P = e["pts"]
                part = VMobject(); part.points = np.column_stack([P, np.zeros(len(P))])
                try:
                    pp = part.point_from_proportion(min(max(prop, 0), 1))[:2]
                except Exception as ex:
                    pp = None
                wp = whole_point(full, min(max(prop, 0), 1))[:2]
                dot = np.array(e["dot"])
                rows.append(dict(alpha=alpha, prop=prop, curves=len(P) // 4, drawn_end=P[-1].tolist() if len(P) else None,
                                 dot=dot.tolist(), dot_x_param=float(ax.p2c([*dot, 0])[0]),
                                 partial_point=None if pp is None else pp.tolist(), whole_point=wp.tolist(),
                                 px_from_partial=None if pp is None else float(np.hypot(*(dot - pp)) * PX),
                                 px_from_whole=float(np.hypot(*(dot - wp)) * PX),
                                 px_from_drawn_end=None if not len(P) else float(np.hypot(*(dot - P[-1])) * PX)))
            rec["rows"] = rows
    S().render()
    return rec

out = {}
for plot in PLOTS:
    for variant in ("create_then_move_one_play", "move_then_create_one_play", "half_create_then_move"):
        for rname, rate in (("linear", linear), ("smooth", smooth)):
            r = run(plot, variant, rate)
            key = f"{plot}/{variant}/{rname}"; out[key] = r
            rows = r["rows"]
            print(f"\n== {key}: N={r['N']} frames={len(rows)} final dot={np.round(r['final_dot'], 4).tolist()} final curves={r['final_plot_curves']}"
                  + (f" after half create: curves={r['after_half_create_curves']} end={np.round(r['after_half_create_end'], 4).tolist()}" if 'after_half_create_curves' in r else ""))
            for row in rows:
                if any(abs(row["alpha"] - a) < 0.02 for a in (0.0, 0.1, 0.25, 0.5, 0.75, 0.9, 1.0)):
                    f = lambda v: "none" if v is None else f"{v:8.2f}"
                    print(f"  alpha {row['alpha']:.3f} rate {row['prop']:.3f} curves {row['curves']:3d} dot {np.round(row['dot'], 3).tolist()} "
                          f"| px from partial-curve point {f(row['px_from_partial'])} | from whole-curve point {f(row['px_from_whole'])} | from drawn end {f(row['px_from_drawn_end'])}")
            pf = [r_["px_from_partial"] for r_ in rows if r_["px_from_partial"] is not None]
            print(f"  max px from partial-curve point {max(pf):.3g}; max px from whole-curve point {max(r_['px_from_whole'] for r_ in rows):.3g}")
json.dump(out, open(sys.argv[1], "w"))
