"""The pinned Manim's drawn frames for `test_clock_t`'s covered nested co-writes: one play
whose group holds an earlier writer of a dot and a later whole-object writer whose window
covers the earlier's, then a wait (siblings in one group, which the flat co-write test leaves
unwarned where `cowrites._covered` proves the later owns the earlier's keys from an unchanged start).
Per case, per drawn frame after the play's animations interpolate: the dot's fill and
stroke opacity and whether it is in the scene. Run by the pinned Manim's interpreter at
10 fps, outside the tests (which never import Manim); `cover_fades_manim.json` holds what it wrote.
Usage: <pinned python> cover_fades_manim.py cover_fades_manim.json"""
import json
import sys

import manim as M

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.progress_bar = "none"
M.config.frame_rate = 10

CASES = {
    "out_out_same": lambda d: (M.FadeOut(d), M.FadeOut(d)),
    "out_out_covered": lambda d: (M.FadeOut(d, run_time=.5), M.FadeOut(d)),
    "fill_out_same": lambda d: (d.animate.set_fill(opacity=.3), M.FadeOut(d)),
}
out = {}


def run(name, pair):
    frames = []

    class S(M.Scene):
        def construct(self):
            d = M.Dot()
            self.add(d)
            self.add_updater(lambda dt: frames.append(
                [round(float(d.get_fill_opacity()), 6), round(float(d.get_stroke_opacity()), 6),
                 any(m is d for m in self.get_mobject_family_members())]))
            self.play(M.AnimationGroup(*pair(d)))
            self.wait(0.5)

    S().render()
    out[name] = frames


for name, pair in CASES.items():
    run(name, pair)
with open(sys.argv[1], "w") as f:
    json.dump(out, f, indent=1, sort_keys=True)
    f.write("\n")
