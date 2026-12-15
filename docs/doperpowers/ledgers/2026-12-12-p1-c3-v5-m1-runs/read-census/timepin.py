"""The time pin, release side (V10 for C3, 2026-12-15): what an updater reading `self.time` (Scene.time) and
`self.renderer.time` gets at each phase, under the pinned Manim CE 0.20.1.

Phases, for a clock read (the read table's names, applied to where the call is made):
  B  before the first play: the call `add_updater(..., call_updater=True)` makes, and an opening wait's frames;
  O  the reader's own object is the play's animated mobject (by default Manim suspends that object's updaters for
     the play, so O is recorded once suspended and once with `suspend_mobject_updating=False`);
  C  the reader's object is not animated, while another object's play runs;
  F  the last frame of a play;
  A  after a play: the frames of the wait that follows it.
Every call of every reader is a line: the phase section, whether the original or a copy of it made the call, the play's index, the frame k being made (renders so far),
the play-local time Manim passes (scene.last_t), dt, Scene.time and renderer.time, and the scene's frame rate.
Drawing is stubbed (CairoRenderer.update_frame is a no-op); add_frame runs, since it advances renderer.time.
    <0.20.1 venv>/bin/python -I timepin.py OUT.jsonl"""
import json
import sys

from manim import RIGHT, LEFT, UP, Dot, Indicate, Scene, Square, config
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


class TimePin(Scene):
    def construct(self):
        sec = ["B add"]

        def rec(who, dt, m=None):
            own = {"sq": sq, "dot": dot}.get(who)
            OUT.write(json.dumps({"scene": type(self).__name__, "section": sec[0], "reader": who,
                                  "caller": "scene" if m is None else ("original" if m is own else "copy"),
                                  "play": self.renderer.num_plays, "k": FR[0], "last_t": round(float(self.last_t), 9)
                                  if getattr(self, "last_t", None) is not None else None, "dt": round(float(dt), 9),
                                  "scene_time": round(float(self.time), 9),
                                  "renderer_time": round(float(self.renderer.time), 9),
                                  "fps": config.frame_rate}) + "\n")

        sq, dot = Square().shift(LEFT * 2), Dot(RIGHT * 2)
        dot.add_updater(lambda m, dt: rec("dot", dt, m), call_updater=True)   # B: the add-time call
        sq.add_updater(lambda m, dt: rec("sq", dt, m))
        self.add(sq, dot)
        sec[0] = "B wait"
        self.wait(0.2)
        sec[0] = "play 1: sq.animate (sq suspended: O; dot: C)"
        self.play(sq.animate.shift(RIGHT), run_time=0.5)
        sec[0] = "A wait after play 1"
        self.wait(0.3)
        self.add_updater(lambda dt: rec("scene", dt))
        sec[0] = "play 2: Indicate(dot, suspend_mobject_updating=False) (dot: O unsuspended; sq: C)"
        self.play(Indicate(dot, suspend_mobject_updating=False), run_time=0.3)
        sec[0] = "play 3: Indicate(dot) (dot suspended: O; sq: C)"
        self.play(Indicate(dot), run_time=0.3)
        sec[0] = "A wait after play 3"
        self.wait(0.2)


if __name__ == "__main__":
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    for fps in (30, 10):
        config.frame_rate = fps
        FR[0] = 0
        TimePin().render()
    OUT.close()
