"""The pinned Manim's frames for the ChangeSpeed truncation cases: per frame, the x of each
square's centre (one square, or a row of three for the lagged cases), before the play, at each
frame of the play and of a 0.5 s wait after it (a scene updater, which runs after the frame's
interpolation), at 10 fps. Run by the pinned Manim's
interpreter, outside the tests (which never import Manim); `change_speed_truncated_manim.json`
holds what it wrote.
Usage: <pinned python> change_speed_truncated_manim.py change_speed_truncated_manim.json [case ...]"""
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
    # an int lag_ratio: get_sub_alpha's full_length stays an int, so finish's interpolate(1) reaches linear as 1
    "linear_int_lag": lambda a: M.ChangeSpeed(a.animate(lag_ratio=0).shift(M.RIGHT), speedinfo={0.5: 2},
                                              rate_func=M.linear),
    "linear_float_lag": lambda a: M.ChangeSpeed(a.animate(lag_ratio=0.0).shift(M.RIGHT), speedinfo={0.5: 2},
                                                rate_func=M.linear),
    # a lag over three members: an early member's value - lower passes 1, where unit_interval gives the int 1
    "lagged_smooth": lambda g: M.ChangeSpeed(g.animate(lag_ratio=0.5).shift(M.RIGHT), speedinfo={0.5: 2}),
    "lagged_linear": lambda g: M.ChangeSpeed(g.animate(lag_ratio=0.5).shift(M.RIGHT), speedinfo={0.5: 2},
                                             rate_func=M.linear),
    "lagged_exact_end": lambda g: M.ChangeSpeed(g.animate(lag_ratio=0.5).shift(M.RIGHT), speedinfo={0.3: 0.5}),
    # a held group: its rate function at the alpha on each frame, and at the finish each member's own
    "group_end": lambda a: M.ChangeSpeed(M.AnimationGroup(a.animate.shift(M.RIGHT)), speedinfo={0.5: 2}),
    "group_there_and_back": lambda a: M.ChangeSpeed(M.AnimationGroup(a.animate.shift(M.RIGHT)), speedinfo={0.5: 2},
                                                    rate_func=M.there_and_back),
    "succession_end": lambda a: M.ChangeSpeed(M.Succession(a.animate.shift(M.RIGHT)), speedinfo={0.5: 2}),
}
LAGGED = ("lagged_smooth", "lagged_linear", "lagged_exact_end")
out = {"manim": M.__version__, "fps": 10, "cases": {}}


def run(name, make):
    xs = []

    class S(M.Scene):
        def construct(self):
            if name in LAGGED:
                members = [M.Square(side_length=0.5).shift(0.3 * M.RIGHT + i * M.UP) for i in range(3)]
                a = M.VGroup(*members)
            else:
                members = [M.Square().shift(0.3 * M.RIGHT)]
                a = members[0]
            self.add(a)
            xs.append([round(float(m.get_center()[0]), 9) for m in members])
            self.add_updater(lambda dt: xs.append([round(float(m.get_center()[0]), 9) for m in members]))
            cs = make(a)
            out["cases"][name] = {"run_time": cs.run_time}
            self.play(cs)
            self.wait(0.5)

    S().render()
    out["cases"][name]["x"] = xs


for name, make in CASES.items():
    if len(sys.argv) <= 2 or name in sys.argv[2:]:
        run(name, make)
with open(sys.argv[1], "w") as f:
    json.dump(out, f, indent=1, sort_keys=True)
    f.write("\n")
