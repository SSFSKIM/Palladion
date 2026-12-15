"""The release side of the SDK time pin's phase scenes (V10 for C3, 2026-12-15): each phase scene of timepin_sdk.py,
under the pinned Manim CE 0.20.1, with the same readers (each shifts a sink dot of its own by 0.001 dt), recording
every call: the frame k being made (renders so far), the reader, whether the original or a play's copy made it, dt,
Scene.time and renderer.time. Drawing is stubbed; add_frame runs, as in timepin.py.
    <0.20.1 venv>/bin/python -I timepin_rel_phases.py OUT.jsonl"""
import json
import sys

from manim import DOWN, LEFT, RIGHT, UP, Dot, Indicate, Scene, Square, config
from manim.renderer.cairo_renderer import CairoRenderer

OUT = open(sys.argv[1], "w")
CairoRenderer.update_frame = lambda self, *a, **k: None
FR = [0]
_render = CairoRenderer.render


def render(self, scene, time, moving):
    r = _render(self, scene, time, moving)
    FR[0] += 1
    return r


CairoRenderer.render = render
PHASES = ("B add with call_updater", "O sq.animate", "C dot under sq.animate", "A after sq.animate",
          "O Indicate(dot) unsuspended", "O Indicate(dot) suspended")


def make(which):
    class P(Scene):
        def construct(self):
            sq, dot = Square().shift(LEFT * 2), Dot(RIGHT * 2)
            own = {"sq": sq, "dot": dot}

            def reader(name):
                sink = Dot(UP * 3)
                self.add(sink)

                def f(m, dt):
                    OUT.write(json.dumps({"scene": which, "fps": config.frame_rate, "reader": name,
                                          "caller": "original" if m is own[name] else "copy", "k": FR[0],
                                          "dt": round(float(dt), 9), "scene_time": round(float(self.time), 9),
                                          "renderer_time": round(float(self.renderer.time), 9)}) + "\n")
                    sink.shift(RIGHT * (0.001 * dt))
                return f
            self.add(sq, dot)
            if which in ("O sq.animate", "A after sq.animate"):
                sq.add_updater(reader("sq"))
            else:
                dot.add_updater(reader("dot"), call_updater=(which == "B add with call_updater"))
            self.wait(0.2)
            if which in ("O sq.animate", "A after sq.animate", "C dot under sq.animate"):
                self.play(sq.animate.shift(RIGHT), run_time=0.5)
            elif which == "O Indicate(dot) unsuspended":
                self.play(Indicate(dot, suspend_mobject_updating=False), run_time=0.3)
            elif which == "O Indicate(dot) suspended":
                self.play(Indicate(dot), run_time=0.3)
            else:
                self.wait(0.2)
            self.wait(0.3)
    return P


if __name__ == "__main__":
    import manim
    assert manim.__version__ == "0.20.1", manim.__version__
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    for fps in (30, 10):
        config.frame_rate = fps
        for w in PHASES:
            FR[0] = 0
            make(w)().render()
    OUT.close()
