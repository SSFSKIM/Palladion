"""What an updater reads of an animation's subject (and, for a transform, its target) at the
first frame of a play, against the value in force just before the play: the pinned Manim CE
0.20.1, a real Scene, dry run, 10 fps. The updater sits on a separate probe mobject (the
subject's own updaters are suspended by the play). Each line: case, which object, "before"
(read just before play), then one read per updater call during the play: renderer time, dt,
centre, width, fill opacity, stroke opacity, fill colour, and how far the points have moved
from where they stood just before the play (max abs). Run: python -I start_reads.py, in the pinned
environment."""
from manim import *
import manim

config.dry_run = True
config.frame_rate = 10
out = []


SNAP = {}


def read(m):
    leaf = (m.family_members_with_points() or [m])[0]
    c = tuple(round(float(x), 3) for x in m.get_center())
    pts = m.get_all_points()
    was = SNAP.get(id(m))
    moved = None if was is None or was.shape != pts.shape else round(float(abs(pts - was).max()), 3)
    return (c, round(float(m.width), 3), round(float(leaf.get_fill_opacity()), 3),
            round(float(leaf.get_stroke_opacity()), 3), leaf.get_fill_color().to_hex(), moved)


def case(scene, name, anim_of, watch, add=(), run_time=0.3):
    for m in add:
        scene.add(m)
    for m in watch.values():
        SNAP[id(m)] = m.get_all_points().copy()
    before = {k: read(m) for k, m in watch.items()}
    calls = {k: [] for k in watch}
    probe = Mobject()

    def upd(p, dt):
        for k, m in watch.items():
            calls[k].append((round(scene.renderer.time, 3), round(float(dt), 3), read(m)))

    probe.add_updater(upd)
    scene.add(probe)
    scene.play(anim_of(), run_time=run_time)
    for k in watch:
        out.append((name, k, "before", before[k], "calls", calls[k]))
    probe.clear_updaters()
    scene.clear()


def sq(**kw):
    return Square(side_length=2, **kw)


class S(Scene):
    def construct(self):
        a = sq(fill_opacity=1); case(self, "FadeIn", lambda: FadeIn(a), {"subject": a})
        a = sq(fill_opacity=1); case(self, "FadeIn(shift=RIGHT)", lambda: FadeIn(a, shift=RIGHT), {"subject": a})
        a = sq(fill_opacity=1); case(self, "FadeOut", lambda: FadeOut(a), {"subject": a}, add=[a])
        a = sq(); case(self, "Create", lambda: Create(a), {"subject": a})
        a = sq(); case(self, "Uncreate", lambda: Uncreate(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "DrawBorderThenFill", lambda: DrawBorderThenFill(a), {"subject": a})
        a = sq(fill_opacity=1); case(self, "Write", lambda: Write(a), {"subject": a})
        g = VGroup(sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3))
        case(self, "SpiralIn", lambda: SpiralIn(g), {"member0": g[0]})
        g = VGroup(sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3))
        case(self, "ShowIncreasingSubsets", lambda: ShowIncreasingSubsets(g), {"member1": g[1]})
        a = sq(fill_opacity=1); case(self, "GrowFromCenter", lambda: GrowFromCenter(a), {"subject": a})
        a = sq(fill_opacity=1); case(self, "GrowFromPoint", lambda: GrowFromPoint(a, LEFT * 3), {"subject": a})
        a = sq(fill_opacity=1); case(self, "GrowFromEdge", lambda: GrowFromEdge(a, DOWN), {"subject": a})
        a = Arrow(LEFT, RIGHT); case(self, "GrowArrow", lambda: GrowArrow(a), {"subject": a})
        a = sq(fill_opacity=1); case(self, "SpinInFromNothing", lambda: SpinInFromNothing(a), {"subject": a})
        a = Dot(); path = Line(LEFT * 3, RIGHT * 3)
        case(self, "MoveAlongPath", lambda: MoveAlongPath(a, path), {"subject": a}, add=[a])
        a = sq(); case(self, "ShowPassingFlash", lambda: ShowPassingFlash(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=0.3, stroke_opacity=0.3)
        case(self, "Blink", lambda: Blink(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, ".animate.shift", lambda: a.animate.shift(RIGHT), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "Rotate", lambda: Rotate(a, PI / 3, about_point=RIGHT), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "Indicate", lambda: Indicate(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "Wiggle", lambda: Wiggle(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "FadeToColor", lambda: FadeToColor(a, RED), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "ScaleInPlace", lambda: ScaleInPlace(a, 2), {"subject": a}, add=[a])
        a = sq(fill_opacity=1); case(self, "ShrinkToCenter", lambda: ShrinkToCenter(a), {"subject": a}, add=[a])
        a, b = sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3)
        case(self, "Swap", lambda: Swap(a, b), {"a": a}, add=[a, b])
        a = sq(fill_opacity=1)
        case(self, "ApplyPointwiseFunction", lambda: ApplyPointwiseFunction(lambda p: 2 * p + RIGHT, a),
             {"subject": a}, add=[a])
        a = sq(fill_opacity=1)
        case(self, "ApplyMatrix", lambda: ApplyMatrix([[2, 0], [0, 1]], a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1)
        case(self, "ApplyWave", lambda: ApplyWave(a), {"subject": a}, add=[a])
        a = sq(fill_opacity=1)
        case(self, "Homotopy (not identity at t=0)", lambda: Homotopy(lambda x, y, z, t: (x + 1 - t, y, z), a),
             {"subject": a}, add=[a])
        a, b = sq(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=0.5).shift(RIGHT * 3)
        case(self, "ReplacementTransform", lambda: ReplacementTransform(a, b), {"source": a, "target": b}, add=[a])
        a, b = sq(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=0.5).shift(RIGHT * 3)
        case(self, "TransformFromCopy", lambda: TransformFromCopy(a, b), {"source": a, "target": b}, add=[a])
        a, b = sq(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=0.5).shift(RIGHT * 3)
        case(self, "ClockwiseTransform", lambda: ClockwiseTransform(a, b), {"source": a, "target": b}, add=[a])
        x, y = sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3)
        case(self, "LaggedStart(FadeIn, FadeIn, lag 0.5)", lambda: LaggedStart(FadeIn(x), FadeIn(y), lag_ratio=0.5),
             {"member1": y})
        x, y = sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3)
        case(self, "Succession(FadeIn, FadeIn)", lambda: Succession(FadeIn(x), FadeIn(y)), {"member1": y}, run_time=0.4)

        a = sq(fill_opacity=1); case(self, "Unwrite", lambda: Unwrite(a), {"subject": a}, add=[a])
        g = VGroup(sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3))
        case(self, "ShowSubmobjectsOneByOne", lambda: ShowSubmobjectsOneByOne(g), {"member1": g[1]})
        a = sq(fill_opacity=1); case(self, "Rotating", lambda: Rotating(a, angle=PI / 3, about_point=RIGHT),
                                     {"subject": a}, add=[a])
        a, b, c = sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3), sq(fill_opacity=1).shift(UP * 3)
        case(self, "CyclicReplace", lambda: CyclicReplace(a, b, c), {"a": a}, add=[a, b, c])
        a = sq(fill_opacity=1)
        case(self, "ApplyComplexFunction", lambda: ApplyComplexFunction(lambda z: 2 * z + 1, a), {"subject": a},
             add=[a])
        a = sq(fill_opacity=1)
        case(self, "PhaseFlow", lambda: PhaseFlow(lambda p: np.array([p[1], -p[0], 0]), a), {"subject": a},
             add=[a])
        a = sq(fill_opacity=1)
        case(self, "ComplexHomotopy (not identity at t=0)", lambda: ComplexHomotopy(lambda z, t: z + 1 - t, a),
             {"subject": a}, add=[a])
        a, b = sq(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=0.5).shift(RIGHT * 3)
        case(self, "CounterclockwiseTransform", lambda: CounterclockwiseTransform(a, b), {"source": a, "target": b},
             add=[a])
        a = sq(fill_opacity=1)
        case(self, "ChangeSpeed(FadeIn)", lambda: ChangeSpeed(FadeIn(a), {0: 1, 0.5: 2}), {"subject": a})
        x, y = sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3)
        case(self, "AnimationGroup(FadeIn, FadeIn)", lambda: AnimationGroup(FadeIn(x), FadeIn(y)), {"member1": y})
        g = VGroup(sq(fill_opacity=1), sq(fill_opacity=1).shift(RIGHT * 3))
        case(self, "LaggedStartMap(FadeIn, lag 0.5)", lambda: LaggedStartMap(FadeIn, g, lag_ratio=0.5),
             {"member1": g[1]})


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
