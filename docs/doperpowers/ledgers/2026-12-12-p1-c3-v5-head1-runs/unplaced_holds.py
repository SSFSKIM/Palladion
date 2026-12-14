"""Manim CE: test_holds_the_scene_does_not_order_are_refused_listed_and_the_remedy_builds'
[pair] and [three] scenes (test_updater_emit.py); per drawn frame, the scene time and the x
of `e`, which only its updater moves (`m.shift(RIGHT * 4 * dt)`: 0.4 a frame at 10 fps).

The test's scene: e carries the updater; each group holding it is `AnimationGroup(Wait(n),
group=e)`, which suspends e's updating from its begin until its finish; the root is
`Sequential(inner, Wait(0.5))`:
  pair:  inner = Parallel(g(2), Sequential(Wait(0.5), g(1)))
  three: inner = Parallel(g(2), g(2), Sequential(Wait(0.5), g(1)))
The root Parallel is one `self.play(...)`, then `self.wait(0.5)`. The later group starts
0.5 s into the play inside a branch of its own; Manim has two ways to write that:
- "Succession": `Succession(Wait(0.5), g(1))`, the form this build asks for a Sequential
  below a Parallel under frame_clock="manim". It finishes its member at the hand-off (at
  1.5 s), and finish resumes e's updating, though the 2 s group still plays. Printed with
  the Succession suspending nothing and grouping nothing ("structural": what Palladion's
  Sequential does) and as an author writes it ("plain": its group holds e).
- "lagged group": `AnimationGroup(Wait(0.5), g(1), lag_ratio=1)` (structural as above),
  which finishes its members only when the play ends.
"control" is the test's remedy, which builds and matches this build: the groups in one
Sequential (two plays), then the wait.

Run from this directory in the pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I unplaced_holds.py > unplaced_holds.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

STRUCTURAL = dict(group=Group(), suspend_mobject_updating=False)


def holding(e, n):
    return AnimationGroup(Wait(n), group=e)


def later(e, form):
    if form == "Succession, structural":
        return Succession(Wait(0.5), holding(e, 1), **STRUCTURAL)
    if form == "Succession, plain":
        return Succession(Wait(0.5), holding(e, 1))
    return AnimationGroup(Wait(0.5), holding(e, 1), lag_ratio=1, **STRUCTURAL)


class S(Scene):
    def construct(self):
        runs = [(case, form) for case in ("pair", "three")
                for form in ("Succession, structural", "Succession, plain", "lagged group")]
        for case, form in runs + [("pair", "control"), ("three", "control")]:
            e = Dot()
            e.add_updater(lambda m, dt: m.shift(RIGHT * 4 * dt))
            self.add(e)
            rows, real = [], self.renderer.render
            base = self.renderer.time

            def render(scene, time, moving, real=real, e=e, rows=rows, base=base):
                rows.append((self.renderer.time - base, e.get_x()))
                real(scene, time, moving)

            self.renderer.render = render
            firsts = [2] if case == "pair" else [2, 2]
            if form == "control":
                for n in firsts + [1]:
                    self.play(holding(e, n))
            else:
                self.play(*[holding(e, n) for n in firsts], later(e, form))
            self.wait(0.5)
            self.renderer.render = real
            print(f"{case} ({form}): {len(rows)} frames")
            print("  " + "; ".join(f"t {t:.1f}: x {x:.1f}" for t, x in rows))
            self.remove(*self.mobjects)


S().render()
