"""V5's two shapes under the pinned release (S4 for V5 and V10, 2026-12-16): what Manim CE 0.20.1 draws.

B1  PhaseFlow on an object that follows c (x.next_to(c, UP) each frame):
      direct-still   PhaseFlow(field, x), c still
      direct-moving  PhaseFlow(field, x) with c.animate.shift(3 RIGHT) in the same play
      group          PhaseFlow(field, VGroup(x, y)), y without a follow, c still
    field(p) = (-p_y, p_x, 0) + 0.5 RIGHT: a rotation about the origin plus a drift. Per drawn frame: x's box,
    center and orientation (the angle of its first point about its center), and x's center just after the flow's
    step of that frame (before the scene's updaters run), c's center, and y's box in the group case.
B2  a morph whose operand follows c, while c.animate.shift(4 RIGHT) runs in the same play (run_time 1), then 0.3 s
    of wait:
      target-first     b follows c (b.next_to(c, UP)); play(Transform(a, b), c.animate...)
      target-second    the same with the play's two animations in the other order
      target-replace   ReplacementTransform(a, b), Transform listed first
      source           a follows c (a.next_to(c, DOWN)); b still; play(Transform(a, b), c.animate...)
    Per drawn frame: the drawn mobject a's box and center, the animation's starting copy, target_mobject (b) and
    target copy centers, c's center, and the follow's ideal point for each (where next_to(c) would put it).
Each case twice, by how the follow is attached: `x.always.next_to(c, UP)` (follow "always") or
`x.add_updater(lambda m: m.next_to(c, UP))` (follow "add_updater"); the object is placed by next_to first, so
`.always`'s immediate first call changes nothing. The wait is frozen_frame=False, so its frames are drawn. 10 fps, dry run, a renderer.render hook (frame k = renders so far).
    <0.20.1 venv>/bin/python -I shapes.py B1.jsonl B2.jsonl"""
import json
import math
import sys

import numpy as np
from manim import (DL, DOWN, LEFT, RIGHT, UP, UR, Circle, Dot, PhaseFlow, ReplacementTransform, Scene, Square,
                   Transform, VGroup, config)

R = lambda v: round(float(v), 5)  # noqa: E731
P = lambda a: [R(a[0]), R(a[1])]  # noqa: E731


def box(m):
    return P(m.get_corner(DL)) + P(m.get_corner(UR))


def angle(m):
    v = np.asarray(m.points[0]) - m.get_center()
    return R(math.degrees(math.atan2(v[1], v[0])))


def follow(m, c, d, how):
    if how == "always":
        m.always.next_to(c, d)
    else:
        m.add_updater(lambda mm: mm.next_to(c, d))


def ideal(m, c, d):
    """Where m's center would be after m.next_to(c, d), m unchanged."""
    return P(m.copy().next_to(c, d).get_center())


def field(p):
    return np.array([-p[1], p[0], 0.0]) + 0.5 * RIGHT


def b1(case, how, out):
    class S(Scene):
        def construct(self):
            c = Dot(LEFT * 2)
            x = Square(0.8).next_to(c, UP)
            follow(x, c, UP, how)
            y = Square(0.8).move_to(RIGHT * 2 + DOWN)
            g = VGroup(x, y) if case == "group" else None
            self.add(c, g if g is not None else x)
            k, sec, flowed = [0], [""], {}
            orig = self.renderer.render

            def rec(scene, tt, moving):
                r = {"shape": "B1", "case": case, "follow": how, "section": sec[0], "frame": k[0],
                     "x_box": box(x), "x_center": P(x.get_center()), "x_angle": angle(x),
                     "x_center_after_flow": flowed.get(k[0]), "c": P(c.get_center()), "x_ideal": ideal(x, c, UP)}
                if g is not None:
                    r["y_box"] = box(y)
                out.write(json.dumps(r) + "\n")
                k[0] += 1
                return orig(scene, tt, moving)
            self.renderer.render = rec
            pf = PhaseFlow(field, g if g is not None else x, run_time=1, virtual_time=1)
            step = pf.interpolate_mobject

            def stepped(alpha):
                step(alpha)
                flowed[k[0]] = P(x.get_center())
            pf.interpolate_mobject = stepped
            anims = [pf] + ([c.animate(run_time=1).shift(3 * RIGHT)] if case == "direct-moving" else [])
            sec[0] = "play"
            self.play(*anims)
            sec[0] = "wait 0.3 s"
            self.wait(0.3, frozen_frame=False)  # a static wait (no dt updater) would draw one frozen frame and call no render
    S.__name__ = f"B1_{case}_{how}".replace("-", "_")
    return S


def b2(case, how, out):
    class S(Scene):
        def construct(self):
            c = Dot(LEFT * 2)
            if case == "source":
                a = Square(0.8).next_to(c, DOWN)
                follow(a, c, DOWN, how)
                b = Circle(0.4).move_to(RIGHT * 3 + UP * 2)
                fd = DOWN
            else:
                a = Square(0.8).move_to(LEFT * 3 + DOWN * 2)
                b = Circle(0.4).next_to(c, UP)
                follow(b, c, UP, how)
                fd = UP
            self.add(c, a)
            T = ReplacementTransform if case == "target-replace" else Transform
            anim = T(a, b, run_time=1)
            k, sec = [0], [""]
            orig = self.renderer.render
            fol = a if case == "source" else b

            def cen(m):
                return P(m.get_center()) if m is not None else None

            def rec(scene, tt, moving):
                st = getattr(anim, "starting_mobject", None)
                tc = getattr(anim, "target_copy", None)
                out.write(json.dumps({
                    "shape": "B2", "case": case, "follow": how, "anim": T.__name__, "section": sec[0], "frame": k[0],
                    "a_box": box(a), "a_center": cen(a), "start_center": cen(st) if sec[0] == "play" else None,
                    "target_center": cen(b), "target_copy_center": cen(tc) if sec[0] == "play" else None,
                    "c": cen(c), "follow_ideal": ideal(fol, c, fd),
                    "copy_ideal": ideal(tc if case != "source" else st, c, fd) if sec[0] == "play" and tc is not None else None,
                    "on_screen": [n for n, m in (("a", a), ("b", b), ("c", c)) if m in scene.mobjects]}) + "\n")
                k[0] += 1
                return orig(scene, tt, moving)
            self.renderer.render = rec
            mv = c.animate(run_time=1).shift(4 * RIGHT)
            sec[0] = "play"
            self.play(*([mv, anim] if case == "target-second" else [anim, mv]))
            sec[0] = "wait 0.3 s"
            self.wait(0.3, frozen_frame=False)  # a static wait (no dt updater) would draw one frozen frame and call no render
    S.__name__ = f"B2_{case}_{how}".replace("-", "_")
    return S


if __name__ == "__main__":
    import manim
    assert manim.__version__ == "0.20.1", manim.__version__
    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = 10
    for path, make, cases in ((sys.argv[1], b1, ("direct-still", "direct-moving", "group")),
                              (sys.argv[2], b2, ("target-first", "target-second", "target-replace", "source"))):
        with open(path, "w") as out:
            for case in cases:
                for how in ("always", "add_updater"):
                    try:
                        make(case, how, out)().render()
                    except Exception as e:  # noqa: BLE001
                        out.write(json.dumps({"case": case, "follow": how,
                                              "error": f"{type(e).__name__}: {e}"[:400]}) + "\n")
