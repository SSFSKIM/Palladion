"""Updater calls on an object under a first play that suspends it, and under the author's
suspend_updating() and resume_updating() between plays. Manim CE 0.20.1, dry run, 10 fps.
Each line is one run of consecutive calls: where, on what, how many, and their dt."""
from itertools import groupby

from manim import RIGHT, Circle, Scene, Square, config

config.dry_run = True
config.frame_rate = 10
log = []


class S(Scene):
    def construct(self):
        m, o = Square(), Circle()

        def um(mob, dt):
            log.append(("m itself" if mob is m else "m's copy", self.tag, round(float(dt), 6)))

        def uo(mob, dt):
            log.append(("o", self.tag, round(float(dt), 6)))

        m.add_updater(um)
        o.add_updater(uo)
        self.add(m, o)
        self.tag = "first play, m.animate.shift (suspends m)"
        self.play(m.animate.shift(RIGHT), run_time=0.3)
        m.suspend_updating()
        self.tag = "wait(0.2), m suspended by the author"
        self.wait(0.2)
        self.tag = "m.resume_updating()"
        m.resume_updating()
        self.tag = "wait(0.2) after the resume"
        self.wait(0.2)


S().render()
for (who, tag), g in groupby(log, key=lambda r: (r[0], r[1])):
    dts = [r[2] for r in g]
    print(f"{tag:42s} {who:9s} calls={len(dts)} dt={dts}")
