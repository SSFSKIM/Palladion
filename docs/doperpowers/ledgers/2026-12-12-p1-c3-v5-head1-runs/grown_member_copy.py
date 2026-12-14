"""Manim CE: a TransformFromCopy whose target has an empty member; what tgt[1]'s centre
reads during the play and after it, and tgt[1]'s point count.

Run from this directory in the pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I grown_member_copy.py > grown_member_copy.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

class S(Scene):
    def construct(self):
        src = VGroup(Square(1.0), VGroup(Square(1.0).shift(RIGHT * 4)))
        tgt = VGroup(Square(1.0), VGroup())
        part = tgt[1]
        seen = []
        e = Dot()
        def look(m, dt):
            seen.append((round(self.renderer.time, 2), part.get_num_points(), tuple(np.round(part.get_center(), 3))))
        e.add_updater(look)
        self.add(src, e)
        self.play(TransformFromCopy(src, tgt), run_time=1)
        self.wait(0.3)
        for s in seen:
            print(s)

S().render()
