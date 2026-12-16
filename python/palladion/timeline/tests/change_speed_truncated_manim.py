"""The pinned Manim's frames for `test_change_speed_truncated`'s cases: the x of the square's
centre before the play, at each frame of the play and of a 0.5 s wait after it (a scene
updater, which runs after the frame's interpolation), at 10 fps. Run by the pinned Manim's
interpreter, outside the tests (which never import Manim); `change_speed_truncated_manim.json`
holds what it wrote.
Usage: <pinned python> change_speed_truncated_manim.py change_speed_truncated_manim.json"""
import json
import sys

import manim as M

M.config.dry_run = True
M.config.disable_caching = True
M.config.verbosity = "ERROR"
M.config.progress_bar = "none"
M.config.frame_rate = 10

CASES = {
    "smooth": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2}),
    "remedy_linear": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2}, rate_func=M.linear),
    "held_linear": lambda a: M.ChangeSpeed(a.animate(rate_func=M.linear).shift(M.RIGHT), speedinfo={0.5: 2}),
    "set_after_linear": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2}).set_rate_func(M.linear),
    "there_and_back": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2},
                                              rate_func=M.there_and_back),
    "exact_end": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.3: 0.5}),
    "pause": lambda a: M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2},
                                     rate_func=M.there_and_back_with_pause),
    "nested_smooth": lambda a: M.ChangeSpeed(M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2},
                                                           affects_speed_updaters=False), speedinfo={0.3: 0.5}),
    "nested_outer_linear": lambda a: M.ChangeSpeed(M.ChangeSpeed(a.animate.shift(M.RIGHT), speedinfo={0.5: 2},
                                                                 affects_speed_updaters=False),
                                                   speedinfo={0.3: 0.5}, rate_func=M.linear),
}
out = {"manim": M.__version__, "fps": 10, "cases": {}}


def run(name, make):
    xs = []

    class S(M.Scene):
        def construct(self):
            a = M.Square().shift(0.3 * M.RIGHT)
            self.add(a)
            xs.append(round(float(a.get_center()[0]), 9))
            self.add_updater(lambda dt: xs.append(round(float(a.get_center()[0]), 9)))
            cs = make(a)
            out["cases"][name] = {"run_time": cs.run_time}
            self.play(cs)
            self.wait(0.5)

    S().render()
    out["cases"][name]["x"] = xs


for name, make in CASES.items():
    run(name, make)
with open(sys.argv[1], "w") as f:
    json.dump(out, f, indent=1, sort_keys=True)
    f.write("\n")
