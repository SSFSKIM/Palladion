"""The seventh read's items, the release's side (the frame-clock plan's section 10, page v8). Scenes at 30 fps,
each one play and then a 0.1 s play of a marker (a triangle, not printed); red squares of side 0.5, filled, no
stroke. Per scene its marker start and root end (frames before the marker's play, and in all), then per frame
of the play (after the frame's update) the values named, to 1e-10, as `  values frame k: ...`, and what is drawn
in admitted_shapes.py's form, as `  frame k: ...` or `  frames a-b: ...` (everything drawn but the marker, every
family member with points of some extent: the centre of its points' box and its fill opacity, and its stroke
opacity where it has a stroke width, to 1e-6, sorted), which seventh_read_items_build.py compares with the build:
- "Wait(23/30) alone": `play(Wait(23/30))`, the play Manim makes of a Parallel of one Wait (its play of one
  animation); no values.
- "empty <group>": `play` of an AnimationGroup, LaggedStart or Succession with no animation and run_time 1, and of
  LaggedStartMap(FadeOut, VGroup(), run_time=1): what the release raises, or its counts.
- "sibling reader": a at (-1, 0) on the scene, path = Line(LEFT, RIGHT) on it; play(AnimationGroup(
  MoveAlongPath(a, path, run_time=0.5, rate_func=linear), path.animate(run_time=0.5, rate_func=linear).shift(UP)),
  Wait(1)): a's centre.
- "group at 0.5 t": a at (0, 0) on the scene; play(AnimationGroup(FadeOut(a, run_time=0.5, rate_func=linear),
  rate_func=lambda t: 0.5 * t), Wait(1)): a on or off and its fill opacity.
- "lagged FadeOut under ease_out_expo": p at (0, 0) and q at (0, 0.6) on the scene; play(FadeOut(VGroup(p, q),
  lag_ratio=0.4, run_time=0.5, rate_func=ease_out_expo), Wait(1)): p's and q's on or off and fill opacity.
- "empty play": `self.play()`, a play of no animations (what a Parallel of no item would be): what the release
  raises, or its counts.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B seventh_read_items.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Triangle, Line, VGroup, AnimationGroup, LaggedStart, LaggedStartMap, Succession,
                   FadeOut, MoveAlongPath, Wait, RED, UP, LEFT, RIGHT, rate_functions, tempconfig)

r6 = lambda v: repr(round(float(v), 10) + 0.0)  # to 1e-10, -0.0 as 0.0


def num(v):
    t = f"{round(float(v), 6):.6f}".rstrip("0").rstrip(".")
    return "0" if t == "-0" else t


def drawn(sc):  # admitted_shapes.py's read
    out = []
    for m in sc.get_mobject_family_members():
        if any(m is x for x in sc.marker.get_family()) or not m.has_points():
            continue
        lo, hi = m.points.min(axis=0), m.points.max(axis=0)
        if hi[0] - lo[0] <= 1e-6 and hi[1] - lo[1] <= 1e-6:
            continue
        cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
        if m.get_fill_opacity() > 1e-6:
            out.append((cx, cy, m.get_fill_opacity()))
        if m.get_stroke_width() > 0 and m.get_stroke_opacity() > 1e-6:
            out.append((cx, cy, m.get_stroke_opacity()))
    return " ".join(",".join(num(v) for v in e) for e in sorted(out))
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")


def sq(x, y):
    return Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0).move_to([x, y, 0])


def run(name, build):
    rows, counts = [], []

    class S(Scene):
        def construct(self):
            z = self.marker = Triangle().shift(3 * UP)
            self.add(z)
            play, self.read = build(self)
            self.play(*play)
            counts.append(len(rows))
            self.play(z.animate.shift(UP), run_time=0.1)
            counts.append(len(rows))

    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.extend([(sc.read(sc), drawn(sc))] * num_frames)
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        try:
            sc.render()
        except Exception as e:
            print(f"{name}: raised {type(e).__name__}: {str(e).splitlines()[0]}")
            return
    print(f"{name}: marker start {counts[0]}, root end {counts[1]}")
    for k, (row, _) in enumerate(rows[:counts[0]]):
        if row:
            print(f"  values frame {k}: {row}")
    k, play = 0, [d for _, d in rows[:counts[0]]]
    while k < len(play):
        j = k
        while j + 1 < len(play) and play[j + 1] == play[k]:
            j += 1
        print(f"  frame {k}: {play[k]}" if j == k else f"  frames {k}-{j}: {play[k]}")
        k = j + 1


def on(sc, m):
    return "on" if m in sc.get_mobject_family_members() else "off"


run("Wait(23/30) alone", lambda sc: ([Wait(23 / 30)], lambda sc: ""))
for cls in (AnimationGroup, LaggedStart, Succession):
    run(f"empty {cls.__name__}", lambda sc, cls=cls: ([cls(run_time=1)], lambda sc: ""))
run("empty LaggedStartMap", lambda sc: ([LaggedStartMap(FadeOut, VGroup(), run_time=1)], lambda sc: ""))


def sibling(sc):
    a, path = sq(-1, 0), Line(LEFT, RIGHT)
    sc.add(a, path)
    return ([AnimationGroup(MoveAlongPath(a, path, run_time=0.5, rate_func=rate_functions.linear),
                            path.animate(run_time=0.5, rate_func=rate_functions.linear).shift(UP)), Wait(1)],
            lambda sc: f"a at {r6(a.get_center()[0])},{r6(a.get_center()[1])}")


def half(sc):
    a = sq(0, 0)
    sc.add(a)
    return ([AnimationGroup(FadeOut(a, run_time=0.5, rate_func=rate_functions.linear), rate_func=lambda t: 0.5 * t),
             Wait(1)], lambda sc: f"a {on(sc, a)} opacity {r6(a.get_fill_opacity())}")


def expo(sc):
    p, q = sq(0, 0), sq(0, 0.6)
    sc.add(p, q)
    return ([FadeOut(VGroup(p, q), lag_ratio=0.4, run_time=0.5, rate_func=rate_functions.ease_out_expo), Wait(1)],
            lambda sc: f"p {on(sc, p)} opacity {r6(p.get_fill_opacity())}, "
                       f"q {on(sc, q)} opacity {r6(q.get_fill_opacity())}")


run("sibling reader", sibling)
run("group at 0.5 t", half)
run("lagged FadeOut under ease_out_expo", expo)
run("empty play", lambda sc: ([], lambda sc: ""))
