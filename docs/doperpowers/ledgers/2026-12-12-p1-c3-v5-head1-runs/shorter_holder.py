"""Manim CE: one play whose members have different lengths, with an updater on the shorter
member's object attached before the play; per drawn frame, the scene time, x's centre x,
y's centre x, and whether x's updater was called on x itself that frame ("u") or only on
the play's copies of x ("c"), or not at all ("-").

The scene (x = Dot() at the origin, y = Dot((-2, -1, 0))):
    x.add_updater(f)
    self.play(H, y.animate(run_time=2).shift(RIGHT))
    self.wait(1, frozen_frame=False)
  (a) stateful:  f = lambda m, dt: m.shift(RIGHT * dt),  H = Indicate(x, run_time=1)
  (b) follower:  f = lambda m: m.next_to(y, UP),         H = Indicate(x, run_time=1)
  (c), (d): (a), (b) with H = AnimationGroup(Indicate(x, run_time=1)).
The two remedies the build's refusal of (c) may offer, each as worded, on (c)'s updater:
  (c-i)  the holder given its play's length (run_time equal to the play's):
         H = AnimationGroup(Indicate(x, run_time=1), run_time=2), the play as above;
  (c-ii) the holder in its own play:
         self.play(AnimationGroup(Indicate(x, run_time=1)))
         self.play(y.animate(run_time=2).shift(RIGHT))
         self.wait(1, frozen_frame=False)
V3's release runs (suspension-runs, cases 5 and 5b, R3) say every member of a plain play
finishes at the play's end, so x's own updating stays suspended to 2.0 s; Indicate is a
Transform, whose starting and target copies carry x's updater and are updated each frame
of the play (`Animation.update_mobjects`), so what the copies do shows in x as well; a
member of an AnimationGroup is not (its group updates no member's copies), which (c) and (d)
show. In (c-i) the group ends with the play; in (c-ii) the group's play ends at 1.0 s.

Tree: none (the pinned release only). Host: the MacBook. Run from this directory in the
pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I shorter_holder.py > shorter_holder.out
The wait is rendered frame by frame (frozen_frame=False), as in V3's runs, so (b) shows it too.
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

CASES = {
    "a": "stateful m.shift(RIGHT * dt), Indicate(x, run_time=1)",
    "b": "follower m.next_to(y, UP), Indicate(x, run_time=1)",
    "c": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1))",
    "d": "follower m.next_to(y, UP), AnimationGroup(Indicate(x, run_time=1))",
    "c-i": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1), run_time=2)",
    "c-ii": "stateful m.shift(RIGHT * dt), AnimationGroup(Indicate(x, run_time=1)) in its own play",
}


class S(Scene):
    def construct(self):
        for case, title in CASES.items():
            x, y = Dot(), Dot(np.array([-2.0, -1.0, 0.0]))
            called = []
            if case[0] in "ac":
                def f(m, dt, x=x, called=called):
                    called.append("u" if m is x else "c")
                    m.shift(RIGHT * dt)
            else:
                def f(m, x=x, y=y, called=called):
                    called.append("u" if m is x else "c")
                    m.next_to(y, UP)
            x.add_updater(f)
            self.add(x, y)
            rows, real = [], self.renderer.render
            base = self.renderer.time

            def render(scene, time, moving, real=real, x=x, y=y, rows=rows, base=base, called=called):
                mark = "u" if "u" in called else ("c" if called else "-")
                rows.append((self.renderer.time - base, x.get_x(), y.get_x(), mark))
                called.clear()
                real(scene, time, moving)

            self.renderer.render = render
            if case in "ab":
                self.play(Indicate(x, run_time=1), y.animate(run_time=2).shift(RIGHT))
            elif case in ("c", "d"):
                self.play(AnimationGroup(Indicate(x, run_time=1)), y.animate(run_time=2).shift(RIGHT))
            elif case == "c-i":
                self.play(AnimationGroup(Indicate(x, run_time=1), run_time=2), y.animate(run_time=2).shift(RIGHT))
            else:
                self.play(AnimationGroup(Indicate(x, run_time=1)))
                self.play(y.animate(run_time=2).shift(RIGHT))
            self.wait(1, frozen_frame=False)
            self.renderer.render = real
            print(f"({case}) {title}: {len(rows)} frames")
            for t, xx, yx, mark in rows:
                print(f"  t {t:.1f}: x.x {xx:.4f}  y.x {yx:.4f}  {mark}")
            self.remove(*self.mobjects)


S().render()
