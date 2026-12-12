"""The release's side of `two-branch-hand-offs.py` (C3 V10, for the route head's PR): the same play through a real
Scene of the pinned Manim CE 0.20.1 at 30 fps, the raster stubbed. `a` (a Square) is on the scene; one play of
`Succession(Wait(.52), FadeIn(x, run_time=.48))`, `Succession(Wait(.501), FadeIn(y, run_time=.51))`, `Wait(2)` and
`ReplacementTransform(a, b, run_time=2)`, then the same with the two Successions swapped in the play's argument order.
Per frame of the play: whether x and y are in `scene.mobjects` (and in its family), each one's index in that list
once there, and each one's fill and stroke opacity (a Star is unfilled, so its stroke shows the fade); and the frame each FadeIn's `begin` falls before, in call order.
Run under the pinned venv: python -I -B two-branch-hand-offs-release.py"""
import tempfile

import manim
from manim import Circle, Dot, FadeIn, ReplacementTransform, Scene, Square, Star, Succession, Wait
from manim.renderer.cairo_renderer import CairoRenderer

LOG = {"frame": 0, "rows": [], "begins": []}


def render(self, scene, time, moving_mobjects=None):
    fam = scene.get_mobject_family_members()
    row = {"frame": LOG["frame"]}
    for n, m in (("x", LOG["x"]), ("y", LOG["y"])):
        row[n] = {"listed": m in scene.mobjects, "in_family": m in fam,
                  "index": scene.mobjects.index(m) if m in scene.mobjects else None,
                  "fill_opacity": round(float(m.get_fill_opacity()), 6),
                  "stroke_opacity": round(float(m.get_stroke_opacity()), 6)}
    LOG["rows"].append(row)
    LOG["frame"] += 1


CairoRenderer.render = render
CairoRenderer.update_frame = lambda self, *a, **k: None
CairoRenderer.save_static_frame_data = lambda self, scene, static_mobjects: setattr(self, "static_image", None)
_begin = FadeIn.begin


def begin(self):
    LOG["begins"].append((LOG["frame"], LOG["names"][id(self)]))
    return _begin(self)


FadeIn.begin = begin


def run(order):
    LOG.update(frame=0, rows=[], begins=[], names={})

    class S(Scene):
        def construct(self):
            a, b, x, y = Square(), Circle(), Dot(), Star()
            LOG["x"], LOG["y"] = x, y
            self.add(a)
            fx, fy = FadeIn(x, run_time=.48), FadeIn(y, run_time=.51)
            LOG["names"] = {id(fx): "FadeIn(x)", id(fy): "FadeIn(y)"}
            sx, sy = Succession(Wait(.52), fx), Succession(Wait(.501), fy)
            first = (sx, sy) if order == "x's Succession listed first" else (sy, sx)
            self.play(*first, Wait(2), ReplacementTransform(a, b, run_time=2))
    with tempfile.TemporaryDirectory() as media, manim.tempconfig({
            "frame_rate": 30, "pixel_width": 160, "pixel_height": 90, "dry_run": True, "disable_caching": True,
            "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        S().render()
    print(f"\n### {order}: {len(LOG['rows'])} frames")
    print("FadeIn begin calls, in call order (the frame each falls before):", LOG["begins"])
    for n in ("x", "y"):
        first = next((r["frame"] for r in LOG["rows"] if r[n]["listed"]), None)
        print(f"{n}: first frame listed in scene.mobjects: {first}; index there: "
              f"{LOG['rows'][first][n]['index'] if first is not None else None}")
    for r in LOG["rows"]:
        if 13 <= r["frame"] <= 18 or r["frame"] in (0, len(LOG["rows"]) - 1):
            print(f"  frame {r['frame']:2d}: " + "; ".join(
                f"{n} listed={r[n]['listed']} family={r[n]['in_family']} index={r[n]['index']} "
                f"fill_opacity={r[n]['fill_opacity']} stroke_opacity={r[n]['stroke_opacity']}" for n in ("x", "y")))


print(f"manim.__version__ = {manim.__version__}")
run("x's Succession listed first")
run("y's Succession listed first")
