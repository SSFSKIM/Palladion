"""Scenes for N2's list of the cuts that no package of the repository has (a throwaway branch).
python3 cuts_scenes.py WHAT [the runner's flags]; WHAT: a name below, or KIND:COUNT of perf/workloads/counts."""
import sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[4]
sys.path[:0] = [str(ROOT / "perf/workloads/counts"), str(ROOT / "python"), str(ROOT)]
import numpy as np
import palladion as P
from palladion import expr as X

T = X.time()


def finish_flat():
    s = P.Scene(background="#0b1026")
    moon = P.Circle(.8, fill_color="#fff6da", fill_opacity=1, stroke_width=0, brightness=4).move_to((3.5, 1.8, 0))
    sea = P.Rectangle(width=16, height=3, fill_color=P.LinearGradient("#1d3a63", "#0a1430"), fill_opacity=1, stroke_width=0).to_edge(P.DOWN, buff=0)
    boat = P.Polygon((-1, 0, 0), (1, 0, 0), (.6, -.45, 0), (-.6, -.45, 0), fill_color="#c9773d", fill_opacity=1, stroke_width=0).move_to((-3, -1, 0))
    s.camera.set(bloom=1, halation=1, grain=1, contrast=1.1, tint_darks=P.TEAL, tint_lights=P.ORANGE)
    s.add(sea, moon, boat, P.Text("Nobody was awake").to_edge(P.DOWN).fix_in_frame())
    s.play(boat.animate(run_time=1).shift(4 * P.RIGHT))
    return s


def solids(glass=False, finish=False, copies=0):
    s = P.Scene()
    s.add(P.Box(20, 20, .1, color=P.GREY_E).shift(.05 * P.IN))
    if copies:
        rng = np.random.default_rng(4)
        flat = rng.uniform(-9, 9, (copies, 2))
        stones = P.Rows(place=lambda r: (r.x, r.y, .2 * X.sin(T + r.x)), x=flat[:, 0], y=flat[:, 1], size=rng.uniform(.04, .16, copies))
        s.add(P.Copies(P.Box(bevel=.1, color=P.TEAL, roughness=.6), stones))
    ball = P.Sphere(radius=1, color=P.BLUE_C).shift(P.OUT + 2 * T * P.RIGHT)
    s.add(ball)
    if glass:
        s.add(P.Sphere(radius=1.4, color=P.RED_C).set_opacity(.3).shift(1.4 * P.OUT + P.LEFT))
    if finish:
        s.camera.set(bloom=1, halation=1, grain=1, contrast=1.1)
    s.camera.set(look_at=(0, 0, .5), distance=9)
    s.play(s.camera.animate.orbit(20 * P.DEGREES), run_time=1)
    return s


SCENES = dict(finish_flat=finish_flat, finish_3d=lambda: solids(finish=True), finish_glass=lambda: solids(glass=True, finish=True),
              copies_6000=lambda: solids(copies=6000), copies_100000=lambda: solids(copies=100000), glass=lambda: solids(glass=True))

if __name__ == "__main__":
    what = sys.argv.pop(1)
    if ":" in what:
        import scenes
        P.run(scenes.scene_of(what, 1))
    else:
        P.run(SCENES[what]())
