"""What an updater reads of a ReplacementTransform's (and TransformFromCopy's) source and
target after the play, during a wait: the pinned Manim CE 0.20.1, a real Scene, dry run,
10 fps, run_time 0.3, then wait(0.2). Each line: case, object, then (time, dt, centre,
fill opacity, fill colour) per updater call from the play's start. Run: python -I, in the
pinned environment."""
from manim import *
import manim

config.dry_run = True
config.frame_rate = 10
out = []


def read(m):
    return (tuple(round(float(x), 3) for x in m.get_center()), round(float(m.get_fill_opacity()), 3),
            m.get_fill_color().to_hex())


class S(Scene):
    def construct(self):
        for name, cls in (("ReplacementTransform", ReplacementTransform), ("TransformFromCopy", TransformFromCopy)):
            a = Square(side_length=2, fill_opacity=1).shift(LEFT * 3)
            b = Circle(fill_opacity=0.5).shift(RIGHT * 3)
            self.add(a)
            calls = {"source": [], "target": []}
            probe = Mobject()

            def upd(p, dt, a=a, b=b, calls=calls):
                calls["source"].append((round(self.renderer.time, 3), round(float(dt), 3), read(a)))
                calls["target"].append((round(self.renderer.time, 3), round(float(dt), 3), read(b)))

            probe.add_updater(upd)
            self.add(probe)
            self.play(cls(a, b), run_time=0.3)
            self.wait(0.2)
            for k in calls:
                out.append((name, k, "on scene after:", [m is (a if k == "source" else b) for m in self.mobjects].count(True),
                            calls[k]))
            probe.clear_updaters()
            self.clear()


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
