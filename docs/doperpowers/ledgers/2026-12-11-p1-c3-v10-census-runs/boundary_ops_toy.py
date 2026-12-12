"""The boundary toy's extension (C3 V10, for V5 head 2's removal order): an updater removed, cleared or added in
the scene's body between two plays, at a static and at a non-static boundary, in the pinned release's full loop.

Play 0 is `d.animate.shift(UP)` (0.1 s, the dot suspended, its updaters run on the play's copies). The body then
runs one operation on the dot's step updater: `remove_updater`, `clear_updaters`, or `add_updater` (the dot starts
without the step). Play 1 is `self.wait(0.1)` or a `FadeIn` of another object (0.1 s). A keeper object `e` with its
own updater is on the scene in the "keeper" variant only. The boundary is static when nothing on the scene holds an
time-based updater at play 1's start: the test of the release's `should_update_mobjects()` (which it applies to a
lone wait only), read in the body after the operation and printed per case; a static wait draws a frozen frame and
calls nothing. So without the keeper, a removal or a
clear makes the boundary static and an addition makes it non-static; with the keeper it is non-static whatever the
operation does. Every call of the step and of the keeper is logged with the place in the release's loop that makes
it, the body's operation where it runs, and each play's `render` calls (a static wait repeats one frozen frame
without calling it). Run under the pinned venv: python -I boundary_ops_toy.py"""
import collections
import sys
import tempfile

from manim import RIGHT, UP, Dot, FadeIn, Scene, Square, tempconfig
from manim.renderer.cairo_renderer import CairoRenderer

PH = (("update_to_time", "frame"), ("resume_updating", "resume"), ("finish", "finish"),
      ("play_internal", "after_loop"), ("compile_animation_data", "wait_entry"), ("begin_animations", "begin"))
log, STATIC = [], [None]
FRAMES = collections.Counter()
_render = CairoRenderer.render


def render(self, scene, *a, **k):
    FRAMES[str(getattr(scene, "k", "?"))] += 1
    return _render(self, scene, *a, **k)


CairoRenderer.render = render


def phase():
    f = sys._getframe(2)
    while f is not None:
        for fn, ph in PH:
            if f.f_code.co_name == fn:
                return ph
        f = f.f_back
    return "other"


def case(op, keeper_on, nxt):
    class B(Scene):
        def construct(self):
            self.k = 0
            d = Dot()

            def step(m, dt):
                log.append((self.k, phase(), "step on " + ("d" if m is d else "a copy"), round(dt, 4)))
                m.shift(RIGHT * dt)

            def keeper(m, dt):
                log.append((self.k, phase(), "keeper on " + ("e" if m is e else "a copy"), round(dt, 4)))

            if op != "add_updater":
                d.add_updater(step)
            self.add(d)
            if keeper_on:
                e = Dot().shift(2 * UP).add_updater(keeper)
                self.add(e)
            self.play(d.animate.shift(UP), run_time=0.1)
            self.k = "body"
            log.append((self.k, "body", f"d.{op}", None))
            {"remove_updater": lambda: d.remove_updater(step), "clear_updaters": d.clear_updaters,
             "add_updater": lambda: d.add_updater(step)}[op]()
            STATIC[0] = not (self.always_update_mobjects or self.updaters or any(  # should_update_mobjects' test
                mob.has_time_based_updater() for mob in self.get_mobject_family_members()))
            self.k = 1
            if nxt == "wait":
                self.wait(0.1)
            else:
                self.play(FadeIn(Square().shift(2 * RIGHT)), run_time=0.1)
            self.k = "end"
    log.clear()
    FRAMES.clear()
    with tempfile.TemporaryDirectory() as m, tempconfig({"dry_run": True, "media_dir": m, "verbosity": "ERROR",
                                                          "progress_bar": "none", "frame_rate": 30}):
        B().render()
    agg = collections.OrderedDict()
    for k, ph, who, dt in log:
        key = (str(k), ph, who)
        agg.setdefault(key, [0, 0.0])
        agg[key][0] += 1
        agg[key][1] += dt or 0.0
    print(f"\n### {op}, {'with' if keeper_on else 'without'} the keeper, play 1 a "
          f"{'wait' if nxt == 'wait' else 'FadeIn of another object'}: the boundary is "
          f"{'static' if STATIC[0] else 'non-static'}; frames rendered: play 0 {FRAMES['0']}, play 1 {FRAMES['1']}\n")
    print("| play | where Manim calls it | call | calls | dt summed |")
    print("|---|---|---|---|---|")
    for (k, ph, who), (n, dt) in agg.items():
        print(f"| {k} | {ph} | {who} | {n} | {dt:.4f} |")


import manim  # noqa: E402

print(f"manim.__version__ = {manim.__version__}")
for op in ("remove_updater", "clear_updaters", "add_updater"):
    for keeper_on in (False, True):
        for nxt in ("wait", "fadein"):
            case(op, keeper_on, nxt)
