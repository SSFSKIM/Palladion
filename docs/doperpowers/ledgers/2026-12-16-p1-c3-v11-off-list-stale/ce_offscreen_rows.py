# CE 0.20.1 dry rows: an always_redraw plot whose tracker moves while the plot is off screen
# (never added, or faded out), then brought on by a play. Which function does the plot draw
# during the introducing play, and after it ends?
import numpy as np
from manim import (Arrow, Axes, Create, FadeIn, FadeOut, GrowArrow, Scene, ValueTracker, always_redraw,
                   config)

config.dry_run = True
config.frame_rate = 30
seen = {}


def coef(ax, g):
    """The a in y = a x^2 / 4 the plot's points draw (least squares in axes coordinates)."""
    pts = g.points
    if len(pts) == 0:
        return None
    c = np.array([ax.p2c(p) for p in pts])
    x, y = c[:, 0], c[:, 1]
    m = np.abs(x) > 0.5
    return float(np.median(y[m] * 4 / x[m] ** 2)) if m.any() else None


class Row(Scene):
    kind = "never_added_create"

    def construct(self):
        ax = Axes()
        a = ValueTracker(1.0)
        g = always_redraw(lambda: ax.plot(lambda x: a.get_value() * x ** 2 / 4, color="#ffffff"))
        rows = []
        self.add(ax)
        if self.kind == "never_added_create":
            self.play(a.animate.set_value(2.0))
            intro = Create(g)
        elif self.kind == "never_added_fadein":
            self.play(a.animate.set_value(2.0))
            intro = FadeIn(g)
        else:  # faded out, moved, faded in
            self.add(g)
            self.play(FadeOut(g))
            self.play(a.animate.set_value(2.0))
            intro = FadeIn(g)
        self.add_updater(lambda dt: rows.append(coef(ax, g)))
        self.play(intro)
        mid = rows[len(rows) // 2] if rows else None
        last_in_play = rows[-1] if rows else None
        self.wait(1 / 30)
        seen[self.kind] = {"tracker": a.get_value(), "mid play a": mid, "last play frame a": last_in_play,
                           "a frame after": coef(ax, g)}


class Grow(Scene):
    """ap2-u10c04's shape (scenes.py:345-351): an always_redraw arrow at a tracker's height, the
    tracker moved while the arrow is off screen, then GrowArrow of it."""

    def construct(self):
        y = ValueTracker(1.5)
        force = always_redraw(lambda: Arrow([0, y.get_value() - 0.08, 0], [0, y.get_value() - 1.2, 0], buff=0))
        rows = []
        self.play(y.animate.set_value(0.35), run_time=1.0)
        self.add_updater(lambda dt: rows.append(float(force.get_top()[1])))
        self.play(GrowArrow(force), run_time=0.8)
        top_in_play = rows[-1] if rows else None
        self.wait(1 / 30)
        seen["grow_arrow"] = {"tracker": y.get_value(), "arrow top, mid play": rows[len(rows) // 2] if rows else None,
                              "arrow top, last play frame": top_in_play, "arrow top, a frame after": float(force.get_top()[1]),
                              "arrow top where the tracker is (y - 0.08)": y.get_value() - 0.08,
                              "arrow top where it was built (1.5 - 0.08)": 1.5 - 0.08}


for kind in ("never_added_create", "never_added_fadein", "faded_out_fadein"):
    Row.kind = kind
    Row().render()
Grow().render()
for k, v in seen.items():
    print(k, v)
