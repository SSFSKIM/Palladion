"""The label-box row (M1 for V10, C3, 2026-12-17; the redraw floor page's third revision): for typical owner labels
redrawn with a changing string, after each become() CE's box of the redrawn object against the box of the new string
built fresh (unaligned): get_center, width, height, and where a follower's next_to places it. Differences in px at
1080p (frame width 14.222 units = 1920 px). Runs the release (Manim CE 0.20.1) at 30 fps with the raster replaced.

    <manim python> -I label_box.py OUT.jsonl [text]   (`text`: the Text cases only, for an env with no TeX)"""
import json
import sys
import tempfile

import numpy as np
import manim as M
from manim import config
from manim.renderer.cairo_renderer import CairoRenderer

OUT = open(sys.argv[1], "w")
TEXT_ONLY = len(sys.argv) > 2 and sys.argv[2] == "text"
config.frame_rate = 30
config.disable_caching = True
config.dry_run = True
config.write_to_movie = False
config.media_dir = tempfile.mkdtemp(prefix="label-box-")
config.verbosity = "ERROR"
PX = 1920 / config.frame_width
CairoRenderer.render = lambda self, scene, time, moving_mobjects=None: None
CairoRenderer.freeze_current_frame = lambda self, duration: None

NAMES = ["x", "theta", "v_max", "speed", "y", "acceleration", "t"]
CASES = {  # name: (needs TeX, builder of the label from the tracker's value)
    "decimal_mathtex": (True, lambda v: M.MathTex(f"{v:.2f}")),
    "decimal_text": (False, lambda v: M.Text(f"{v:.2f}")),
    "name_text": (False, lambda v: M.Text(NAMES[int(v) % len(NAMES)])),
    "subscript_mathtex": (True, lambda v: M.MathTex(f"x_{{{int(v)}}}")),
}
PLACE = {"next_to_dot": lambda lab, anchor: lab.next_to(anchor, M.UP),
         "move_to": lambda lab, anchor: lab.move_to(anchor.get_center() + M.UP)}
_become = M.Mobject.become
WATCH = {}


def become(self, *a, **k):
    r = _become(self, *a, **k)
    w = WATCH.get(id(self))
    if w is not None:
        w(self)
    return r


M.Mobject.become = become


def scene_for(case, place):
    tex, build = CASES[case]

    class S_(M.Scene):
        def construct(self):
            t = M.ValueTracker(0)
            dot = M.Dot().shift(M.LEFT * 2)
            worst = {"center": 0.0, "width": 0.0, "height": 0.0, "follower": 0.0}
            seen = {"calls": 0, "at": None}

            def make():
                return PLACE[place](build(t.get_value()), dot)

            def check(lab):
                fresh = make()
                d = {"center": float(np.linalg.norm(lab.get_center() - fresh.get_center())) * PX,
                     "width": abs(lab.width - fresh.width) * PX, "height": abs(lab.height - fresh.height) * PX,
                     "follower": float(np.linalg.norm(M.Dot().next_to(lab, M.RIGHT).get_center()
                                                      - M.Dot().next_to(fresh, M.RIGHT).get_center())) * PX}
                seen["calls"] += 1
                for k_, v_ in d.items():
                    if v_ > worst[k_]:
                        worst[k_] = v_
                        if k_ == "center":
                            seen["at"] = round(float(t.get_value()), 3)
            lab = M.always_redraw(make)
            WATCH.clear()
            WATCH[id(lab)] = check
            fol = M.Dot(color=M.RED).add_updater(lambda d: d.next_to(lab, M.RIGHT))
            self.add(dot, lab, fol)
            self.play(t.animate.set_value(12), dot.animate.shift(M.RIGHT * 4), run_time=2)
            OUT.write(json.dumps({"case": case, "place": place, "tex": tex, "becomes": seen["calls"],
                                  "max_px": {k: round(v, 3) for k, v in worst.items()},
                                  "worst_center_at_value": seen["at"]}) + "\n")
            OUT.flush()
    S_.__name__ = f"{case}_{place}"
    return S_


for case, (tex, _) in CASES.items():
    if tex and TEXT_ONLY:
        continue
    for place in PLACE:
        try:
            scene_for(case, place)().render()
        except Exception as e:  # noqa: BLE001
            OUT.write(json.dumps({"case": case, "place": place, "error": type(e).__name__ + ": " + str(e)[:200]}) + "\n")
OUT.close()
