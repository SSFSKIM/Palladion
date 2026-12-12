"""Whether the pinned Manim moves a FadeTransform's target itself during the play (it does not: it
animates a copy and adds the target at the end). Run: python -I fade_transform_target.py, in the
pinned environment (Manim CE 0.20.1), dry run. Each line: class, renderer time, dt, the source's
centre and fill and stroke opacity, the target's centre and opacities, whether the target is in the
scene's family."""
from manim import *
import manim

config.dry_run = True
config.frame_rate = 10
out = []


def row(m):
    c = tuple(round(float(x), 4) for x in m.get_center())
    leaf = m.family_members_with_points()[0]
    return c, round(float(leaf.get_fill_opacity()), 3), round(float(leaf.get_stroke_opacity()), 3)


def case(scene, name, a, b, anim):
    scene.add(a)
    probe = Mobject()

    def upd(m, dt):
        fam = scene.get_mobject_family_members()
        out.append((name, round(scene.renderer.time, 3), round(float(dt), 3), row(a), row(b), b in fam))

    probe.add_updater(upd)
    scene.add(probe)
    scene.play(anim(a, b), run_time=0.3)
    out.append((name, "after", row(a), row(b), b in scene.get_mobject_family_members()))
    probe.clear_updaters()
    scene.clear()


class S(Scene):
    def construct(self):
        case(self, "FadeTransform", Square(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=0.5).shift(RIGHT * 3),
             FadeTransform)
        case(self, "FadeTransformPieces", VGroup(Square(fill_opacity=1), Dot()).shift(LEFT * 3),
             VGroup(Circle(fill_opacity=0.5), Dot()).shift(RIGHT * 3), FadeTransformPieces)
        case(self, "TransformMatchingShapes", VGroup(Square(fill_opacity=1), Circle()).shift(LEFT * 3),
             VGroup(Square(fill_opacity=1), Triangle(fill_opacity=0.5)).shift(RIGHT * 3), TransformMatchingShapes)


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
