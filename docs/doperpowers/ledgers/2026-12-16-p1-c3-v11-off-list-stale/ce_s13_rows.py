# CE 0.20.1 dry row: S13_TwoKindsOfForce's shape (ap1-u2c05, patch t195 scenes.py:2820-2835):
# Dots made at the origin, each given an updater that moves it onto an axes point read from
# trackers, never added, then FadeIn(scale=0.4). Where each dot is mid play, at the play's
# last frame and a frame after.
import numpy as np
from manim import Axes, Dot, FadeIn, Scene, ValueTracker, config

config.dry_run = True
config.frame_rate = 30
seen = {}


class S13(Scene):
    def construct(self):
        ax1 = Axes(x_range=[0, 140, 20], y_range=[0, 120, 30], x_length=4.6, y_length=2.8)
        ax1.shift(np.array([-6.30, 0.55, 0.0]) - ax1.c2p(0, 0))
        ax2 = Axes(x_range=[0, 0.20, 0.05], y_range=[0, 40, 10], x_length=4.6, y_length=2.8)
        ax2.shift(np.array([0.90, 0.55, 0.0]) - ax2.c2p(0, 0))
        self.add(ax1, ax2)
        drive, fv = ValueTracker(0.0), ValueTracker(0.0)
        mL = Dot(radius=0.075)
        mL.add_updater(lambda m: m.move_to(ax1.c2p(drive.get_value(), fv.get_value())))
        mR = Dot(radius=0.075)
        mR.add_updater(lambda m: m.move_to(ax2.c2p(0.20 * drive.get_value() / 140.0,
                                                   150 * 0.20 * drive.get_value() / 140.0)))
        rows = []
        self.add_updater(lambda dt: rows.append((mL.get_center()[:2].round(3).tolist(),
                                                 mR.get_center()[:2].round(3).tolist())))
        self.play(FadeIn(mL, scale=0.4), FadeIn(mR, scale=0.4), run_time=0.6)
        last = rows[-1]
        self.wait(1 / 30)
        seen["s13"] = {"mL, mR mid play": rows[len(rows) // 2], "at the play's last frame": last,
                       "a frame after": (mL.get_center()[:2].round(3).tolist(), mR.get_center()[:2].round(3).tolist()),
                       "where the updaters put them": (ax1.c2p(0, 0)[:2].round(3).tolist(),
                                                       ax2.c2p(0, 0)[:2].round(3).tolist())}


S13().render()
for k, v in seen.items():
    print(k, v)
