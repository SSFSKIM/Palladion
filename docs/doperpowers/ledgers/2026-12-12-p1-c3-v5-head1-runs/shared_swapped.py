"""Manim CE: a ReplacementTransform whose pair shares a member, in the same slot and in
swapped slots; the shared member's centre during and after the play.

Run from this directory in the pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I shared_swapped.py > shared_swapped.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

class S(Scene):
    def construct(self):
        for swapped in (False, True):
            common = Square(1.0)
            src = VGroup(common, Square(0.5).shift(LEFT * 2))
            right = Square(0.5).shift(RIGHT * 2)
            tgt = VGroup(right, common) if swapped else VGroup(common, right)
            seen = []
            e = Dot()
            e.add_updater(lambda m, dt: seen.append(round(common.get_center()[0], 3)))
            self.add(src, e)
            self.play(ReplacementTransform(src, tgt), run_time=1)
            self.wait(0.2)
            print("swapped" if swapped else "same", seen)
            self.remove(*self.mobjects)

S().render()
