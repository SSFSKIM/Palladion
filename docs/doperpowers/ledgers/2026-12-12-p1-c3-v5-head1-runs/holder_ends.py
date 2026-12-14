"""Manim CE: where the release resumes an object's updaters after a hold that this build ends
elsewhere, beside a longer member of the same play; per drawn frame, the scene time, the
tracked object's centre x ("w", what the updater writes), y's centre x, and whether the
updater was called with its object itself ("u"), only with the play's copies ("c"), or not at
all ("-").

Every case: x = Dot() at the origin, y = Dot((-2, -1, 0)), the updater attached before the
play, the play's other member y.animate(run_time=2).shift(RIGHT), then
self.wait(1, frozen_frame=False) unless stated. w is x unless stated.
  (brief)        f = lambda m, dt: m.shift(RIGHT * dt) on x, a hold that rounds to no frame:
                 self.play(AnimationGroup(Wait(0.01), group=x), <y's move>)
  (brief-ii)     the same, the hold in its own play:
                 self.play(AnimationGroup(Wait(0.01), group=x)); self.play(<y's move>)
  (brief-1f)     the same, the hold in its own play with a run time of one frame (1/10 s):
                 self.play(AnimationGroup(Wait(0.01), group=x, run_time=0.1)); self.play(<y's move>)
  (handoff)      f as in (brief), a group a Succession hands off at 1 s:
                 self.play(Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), <y's move>)
  (handoff-end)  (handoff) with no wait after it: the scene ends with the play
  (live)         a captured stateful write, f = lambda m, dt: x.shift(RIGHT * dt) on x, under
                 live copies shorter than the play: self.play(Indicate(x, run_time=1), <y's move>)
  (live-ii)      (live) with Indicate in its own play:
                 self.play(Indicate(x, run_time=1)); self.play(<y's move>)
  (live-follower) a captured follower, f = lambda m: x.next_to(y, UP) on x, as in (live)
  (dropped)      a write through the argument outside the play's family: x.other = w, a third
                 Dot at (0, -2, 0), f = lambda m, dt: m.other.shift(RIGHT * dt) on x, as in (live);
                 Indicate's copies of x hold clones of w, whose changes the play's end drops
  (dropped-ii)   (dropped) with Indicate in its own play
  (overlap-brief) f as in (brief), the hold that rounds to no frame beside a two-second hold of
                 x, with no move: self.play(AnimationGroup(Wait(0.01), group=x),
                 AnimationGroup(Wait(2), group=x))
  (overlap-dropped) the write of (dropped) under Indicate beside the same two-second hold of x,
                 with no move: self.play(Indicate(x, run_time=1), AnimationGroup(Wait(2), group=x))
  (pinned-dropped) the write of (dropped) under Indicate starting at 0.5 s inside the same
                 two-second hold of x, with no move. This build's form is
                 Parallel(AnimationGroup(Wait(2), group=x), Indicate(x, run_time=1).at(0.5)), a pin
                 that only the solve orders against the hold's end. A play's member starts with its
                 play in Manim, so the release's form puts the late start in a group whose members
                 finish at the group's end, as a play's members finish at the play's end (R3, R4):
                 self.play(AnimationGroup(Wait(2), group=x),
                           AnimationGroup(Wait(0.5), Indicate(x, run_time=1), lag_ratio=1))
  (beside-succession) f as in (brief), a holder of x for the whole play beside a Succession
                 whose first member holds x, with no move:
                 self.play(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1)))
  (beside-succession-dropped) the write of (dropped) in the play of (beside-succession)
  (beside-succession-dropped-ii) the remedy for (beside-succession-dropped), the Succession's
                 member in a play of its own: self.play(Indicate(x, run_time=1));
                 self.play(AnimationGroup(Wait(2), group=x), Succession(Wait(1)))
V3's suspension runs (R3 to R5): every member of a plain play, and every member of a group,
finishes at the play's end; a Succession finishes each member at its own end. Indicate
updates its copies of x every frame of the play, and writes x from them to the play's end.

Tree: none (the pinned release only). Host: the MacBook. Run from this directory in the
pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I holder_ends.py > holder_ends.out
The wait is rendered frame by frame (frozen_frame=False), as in V3's runs.
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

CASES = {
    "brief": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) beside the move",
    "brief-ii": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) in its own play",
    "brief-1f": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x, run_time=0.1) in its own play",
    "handoff": "stateful m.shift(RIGHT * dt), Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1))",
    "handoff-end": "stateful m.shift(RIGHT * dt), Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), "
                   "no wait after",
    "live": "captured stateful x.shift(RIGHT * dt), Indicate(x, run_time=1) beside the move",
    "live-ii": "captured stateful x.shift(RIGHT * dt), Indicate(x, run_time=1) in its own play",
    "live-follower": "captured follower x.next_to(y, UP), Indicate(x, run_time=1) beside the move",
    "dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) beside the move",
    "dropped-ii": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) in its own play",
    "overlap-brief": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(0.01), group=x) beside "
                     "AnimationGroup(Wait(2), group=x)",
    "overlap-dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) beside "
                       "AnimationGroup(Wait(2), group=x)",
    "beside-succession": "stateful m.shift(RIGHT * dt), AnimationGroup(Wait(2), group=x) beside "
                         "Succession(Indicate(x, run_time=1), Wait(1))",
    "beside-succession-dropped": "argument write m.other.shift(RIGHT * dt), AnimationGroup(Wait(2), group=x) "
                                 "beside Succession(Indicate(x, run_time=1), Wait(1))",
    "beside-succession-dropped-ii": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) in its own "
                                    "play, then AnimationGroup(Wait(2), group=x) beside Succession(Wait(1))",
    "pinned-dropped": "argument write m.other.shift(RIGHT * dt), Indicate(x, run_time=1) from 0.5 s inside "
                      "AnimationGroup(Wait(2), group=x)",
}


class S(Scene):
    def construct(self):
        for case, title in CASES.items():
            x, y = Dot(), Dot(np.array([-2.0, -1.0, 0.0]))
            w, extra = x, []
            called = []
            if "dropped" in case:
                w = Dot(np.array([0.0, -2.0, 0.0]))
                x.other = w
                extra = [w]

                def f(m, dt, x=x, called=called):
                    called.append("u" if m is x else "c")
                    m.other.shift(RIGHT * dt)
            elif case == "live-follower":
                def f(m, x=x, y=y, called=called):
                    called.append("u" if m is x else "c")
                    x.next_to(y, UP)
            elif case.startswith("live"):
                def f(m, dt, x=x, called=called):
                    called.append("u" if m is x else "c")
                    x.shift(RIGHT * dt)
            else:
                def f(m, dt, x=x, called=called):
                    called.append("u" if m is x else "c")
                    m.shift(RIGHT * dt)
            x.add_updater(f)
            self.add(x, y, *extra)
            rows, real = [], self.renderer.render
            base = self.renderer.time

            def render(scene, time, moving, real=real, w=w, y=y, rows=rows, base=base, called=called):
                mark = "u" if "u" in called else ("c" if called else "-")
                rows.append((self.renderer.time - base, w.get_x(), y.get_x(), mark))
                called.clear()
                real(scene, time, moving)

            self.renderer.render = render
            move = y.animate(run_time=2).shift(RIGHT)
            if case == "overlap-brief":
                self.play(AnimationGroup(Wait(0.01), group=x), AnimationGroup(Wait(2), group=x))
            elif case == "overlap-dropped":
                self.play(Indicate(x, run_time=1), AnimationGroup(Wait(2), group=x))
            elif case == "beside-succession-dropped-ii":
                self.play(Indicate(x, run_time=1))
                self.play(AnimationGroup(Wait(2), group=x), Succession(Wait(1)))
            elif case.startswith("beside-succession"):
                self.play(AnimationGroup(Wait(2), group=x), Succession(Indicate(x, run_time=1), Wait(1)))
            elif case == "pinned-dropped":
                self.play(AnimationGroup(Wait(2), group=x),
                          AnimationGroup(Wait(0.5), Indicate(x, run_time=1), lag_ratio=1))
            elif case == "brief":
                self.play(AnimationGroup(Wait(0.01), group=x), move)
            elif case == "brief-ii":
                self.play(AnimationGroup(Wait(0.01), group=x))
                self.play(move)
            elif case == "brief-1f":
                self.play(AnimationGroup(Wait(0.01), group=x, run_time=0.1))
                self.play(move)
            elif case.startswith("handoff"):
                self.play(Succession(AnimationGroup(Indicate(x, run_time=1)), Wait(1)), move)
            elif case.endswith("-ii"):
                self.play(Indicate(x, run_time=1))
                self.play(move)
            else:
                self.play(Indicate(x, run_time=1), move)
            if case != "handoff-end":
                self.wait(1, frozen_frame=False)
            self.renderer.render = real
            print(f"({case}) {title}: {len(rows)} frames")
            for t, wx, yx, mark in rows:
                print(f"  t {t:.1f}: w.x {wx:.4f}  y.x {yx:.4f}  {mark}")
            self.remove(*self.mobjects)


S().render()
