"""The first frame after a body that moves an object and attaches a y-only updater to it, in the pinned release (manim
0.20.1), for M1's page (V10 for C3, 2026-12-12).

    python -I first_call_after_body.py FPS CALL_UPDATER ORDER     (CALL_UPDATER 0|1; ORDER move-then-attach|attach-then-move)

A real Scene, rendered with the Cairo renderer under dry_run (every frame is still made; nothing is written): `m`, a Dot
at the origin, on the scene; play 0 fades in another object `n` (1 s); then the body, `m.move_to([3, 2, 0])` and
`m.add_updater(step, call_updater=...)` in ORDER, where `step(mob, dt)` adds dt to an accumulator and calls
`mob.set_y(-1 + acc)` (y only: the body's y is 2, the step's outputs are -1 + the summed dt); then play 1, `self.wait(1)`.
Prints one line per frame the renderer makes, from play 0's last frame on: the play, the frame's index in its play, the
scene time, m's x and y at the frame, and the dts the updater was called with since the previous frame; and one line for
each updater call made outside a frame (the attach's own call), in order."""
import sys

import manim
from manim import BLUE, Dot, FadeIn, Scene, Square, config
from manim.renderer.cairo_renderer import CairoRenderer

FPS, CALL, ORDER = int(sys.argv[1]), sys.argv[2] == "1", sys.argv[3]
config.frame_rate = FPS
config.dry_run = True
config.disable_caching = True
config.verbosity = "ERROR"
config.progress_bar = "none"
log, calls, state = [], [], {"play": -1, "frame": 0}
_render = CairoRenderer.render


def render(self, scene, time, moving_mobjects):
    m = scene.m
    log.append((state["play"], state["frame"], round(float(scene.time), 6), round(float(m.get_x()), 9), round(float(m.get_y()), 9), list(calls)))
    calls.clear()
    state["frame"] += 1
    return _render(self, scene, time, moving_mobjects)


CairoRenderer.render = render
_play = Scene.play


def play(self, *a, **k):
    state["play"] += 1
    state["frame"] = 0
    if calls:
        log.append(("outside", None, round(float(self.time), 6), round(float(self.m.get_x()), 9), round(float(self.m.get_y()), 9), list(calls)))
        calls.clear()
    return _play(self, *a, **k)


Scene.play = play


class S(Scene):
    def construct(self):
        self.m = m = Dot()
        n = Square(color=BLUE).shift(3 * manim.LEFT)
        self.add(m)
        self.play(FadeIn(n), run_time=1)
        acc = [0.0]

        def step(mob, dt):
            acc[0] += dt
            calls.append(round(float(dt), 9))
            mob.set_y(-1 + acc[0])

        if ORDER == "move-then-attach":
            m.move_to([3, 2, 0])
            m.add_updater(step, call_updater=CALL)
        else:
            m.add_updater(step, call_updater=CALL)
            m.move_to([3, 2, 0])
        self.wait(1)


S().render()
play0 = [r for r in log if r[0] == 0]
print(f"# fps {FPS}, call_updater {CALL}, {ORDER}; manim {manim.__version__}")
for r in [play0[-1]] + [r for r in log if r[0] != 0][:6]:
    print(f"play {r[0]} frame {r[1]} t {r[2]}: x {r[3]} y {r[4]}; updater dts since the previous line {r[5]}")
