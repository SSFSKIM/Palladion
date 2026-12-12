import sys, tempfile
from manim import *
PH = (("update_to_time", "frame"), ("resume_updating", "resume"), ("finish", "finish"),
      ("play_internal", "after_loop"), ("compile_animation_data", "wait_entry"), ("begin_animations", "begin"))
log = []
def phase():
    f = sys._getframe(2)
    while f is not None:
        for fn, ph in PH:
            if f.f_code.co_name == fn: return ph
        f = f.f_back
    return "other"
class B(Scene):
    def construct(self):
        st = {"v": 1.0}; self.k = -1
        d = Dot()
        def step(m, dt):
            log.append((self.k, phase(), "on " + ("d" if m is d else "a copy"), st["v"], round(dt, 4)))
            m.shift(RIGHT * st["v"] * dt)
        d.add_updater(step); self.add(d)
        for k, anims in enumerate(([d.animate.shift(UP)], [Wait(0.1)], [FadeIn(Square())])):
            self.k = k
            self.play(*anims, run_time=0.1)
            self.k = f"body after play {k}"
            log.append((self.k, "body", f"st['v'] = {k + 2}", None, None)); st["v"] = k + 2
with tempfile.TemporaryDirectory() as m, tempconfig({"dry_run": True, "media_dir": m, "verbosity": "ERROR", "progress_bar": "none", "frame_rate": 30}):
    B().render()
import collections
order, agg = [], collections.OrderedDict()
for k, ph, on, v, dt in log:
    key = (str(k), ph, on, v)
    if key not in agg: agg[key] = [0, 0.0]
    agg[key][0] += 1; agg[key][1] += dt or 0.0
print("| play | where Manim calls the step | object | state the call reads | calls | dt summed |")
for (k, ph, on, v), (n, dt) in agg.items():
    print(f"| {k} | {ph} | {on} | {v} | {n} | {dt:.4f} |")
