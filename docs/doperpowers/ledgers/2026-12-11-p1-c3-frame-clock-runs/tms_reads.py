"""TransformMatchingShapes: what an updater reads of the source's and the target's members
during the play (matched and unmatched), with the harness of start_reads.py.
Originally: what an updater reads of an animation's subject (and, for a transform, its target) at the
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
        s = VGroup(sq(fill_opacity=1).shift(LEFT * 3), Circle(fill_opacity=1).shift(LEFT * 3 + DOWN * 2))
        t = VGroup(sq(fill_opacity=0.5).shift(RIGHT * 3), Triangle(fill_opacity=0.5).shift(RIGHT * 3 + DOWN * 2))
        case(self, "TransformMatchingShapes", lambda: TransformMatchingShapes(s, t),
             {"source matched (square)": s[0], "source unmatched (circle)": s[1],
              "target matched (square)": t[0], "target unmatched (triangle)": t[1]}, add=[s])


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
