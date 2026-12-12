"""A leaf of zero run time in a play, the release's side (C3's question on V3's owner read of part 1, PR #332).
Scenes at 30 fps, each one play and then a 0.1 s play of a marker (a triangle, not printed); red square a at
(0, 0) and blue square b at (0, -1), side 0.5, filled, no stroke. a's leaf is `a.animate(run_time=0,
rate_func=linear).shift(UP)`, b's `b.animate(run_time=1, rate_func=linear).shift(RIGHT)`:
- "beside another leaf": play(a's leaf, b's leaf);
- "in an AnimationGroup": play(AnimationGroup(a's leaf, b's leaf));
- "a non-last member of a Succession": play(Succession(a's leaf, b's leaf)).
Per scene: what the release raises, or its marker start and root end (frames before the marker's play, and in
all), then per frame of the play (after the frame's update) a's and b's centres to 1e-10 as `  values frame k:`,
and what is drawn in admitted_shapes.py's form as `  frame k:` or `  frames a-b:` (everything drawn but the
marker: the centre of each member's points' box and its fill opacity, to 1e-6, sorted).
Run in the pinned release's venv (tests/parity/README.md): python -I -B zero_run_time.py (its first line names the
release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Triangle, AnimationGroup, Succession, RED, BLUE, UP, RIGHT, rate_functions,
                   tempconfig)

r10 = lambda v: repr(round(float(v), 10) + 0.0)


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


def sq(x, y, c):
    return Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0).move_to([x, y, 0])


def run(name, form):
    rows, counts = [], []

    class S(Scene):
        def construct(self):
            z = self.marker = Triangle().shift(3 * UP)
            a, b = sq(0, 0, RED), sq(0, -1, BLUE)
            self.add(z, a, b)
            self.read = lambda sc: (f"a at {r10(a.get_center()[0])},{r10(a.get_center()[1])}; "
                                    f"b at {r10(b.get_center()[0])},{r10(b.get_center()[1])}")
            la = a.animate(run_time=0, rate_func=rate_functions.linear).shift(UP)
            lb = b.animate(run_time=1, rate_func=rate_functions.linear).shift(RIGHT)
            self.play(*form(la, lb))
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
            print(f"{name}: raised {type(e).__name__}: {str(e).splitlines()[0] if str(e) else ''}")
            return
    print(f"{name}: marker start {counts[0]}, root end {counts[1]}")
    for k, (row, _) in enumerate(rows[:counts[0]]):
        print(f"  values frame {k}: {row}")
    k, play = 0, [d for _, d in rows[:counts[0]]]
    while k < len(play):
        j = k
        while j + 1 < len(play) and play[j + 1] == play[k]:
            j += 1
        print(f"  frame {k}: {play[k]}" if j == k else f"  frames {k}-{j}: {play[k]}")
        k = j + 1


run("beside another leaf", lambda la, lb: [la, lb])
run("in an AnimationGroup", lambda la, lb: [AnimationGroup(la, lb)])
run("a non-last member of a Succession", lambda la, lb: [Succession(la, lb)])
