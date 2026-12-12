"""The admitted shapes of a play under frame_clock="manim" (C3's rulings of 2026-12-12; the frame-clock plan's
section 10, page v8), each over a grid of run times, rates, lags and frame rates in the pinned release: a Wait
alone, a leaf alone, a Parallel (Manim's play(a, b, ...)) of leaves, an AnimationGroup, LaggedStart or
LaggedStartMap of leaves alone or beside leaves, a Succession of leaves alone or beside leaves, a group beside a
Succession, and the library's composites (Flash, ShowPassingFlashWithThinningStrokeWidth, Circumscribe, Broadcast,
Blink) and TransformMatchingShapes (a group in the release, a leaf here) at their own default parameters. Each block is one play, then a 0.1 s play of a marker (a triangle, not
printed).

Leaves, each on squares of its own (side 0.5, red, filled, no stroke, on a grid 1.5 apart): "shift"
(sq.animate(run_time, rate_func).shift(RIGHT)), "fade" (FadeOut(sq, run_time, rate_func)), "lagfade"
(FadeOut(VGroup(p, q), lag_ratio 0.5, run_time, rate_func), q 0.6 above p), "fadein" (FadeIn(sq, run_time,
rate_func) of a square not yet on the scene) and "wait" (Wait(run_time)). Rates: linear, smooth, rush_from,
double_smooth, rush_into and "lambda" (`lambda t: t`, which Manim does not clip; on shifts and on groups only).
Member run times from 0.1, 0.2, 0.5, 23/30, 1, 1.1 and 1.7 s, drawn for each member, so a group's members are
mostly of unequal length. Blocks, in order: random ones of each shape; Successions whose members remove nothing;
Successions whose last member alone removes (a FadeOut or a lagged FadeOut), alone and beside leaves; each group
kind (run time 1 s) beside both a longer leaf (1.7 s) and a shorter one (0.2 or 0.5 s); each composite alone at 30
and 15 fps and beside a longer shift (its run time + 0.7 s) and a shorter one (0.2 s); then each of the four
composites at 30 fps beside a shorter shift (0.2 s) alone, and beside a shift as long as it; then every unordered
pair of the four group kinds side by side at 30 fps, an AnimationGroup and a LaggedStartMap, and two Successions,
also at 15 and 60 fps (the same pair), a Succession's members removing at most in its last. A composite's subject: a
square (Flash, Circumscribe, Blink) or a blue circle of radius 0.5, stroke 4, no fill
(ShowPassingFlashWithThinningStrokeWidth, Broadcast), on the scene; TransformMatchingShapes' two squares, on the
scene, to a square (matched) and a red disc of radius 0.25 (faded in), not on it.

Per block, a header line `<name>: marker start <n>, root end <m>; spec <json>` (the spec builds the scene again,
here and in test_frame_clock.py), then the play's frames, each the sorted `x,y,opacity` of everything drawn but
the marker (every family member with points of some extent: the centre of its points' box, and its fill opacity,
and its stroke opacity where it has a stroke width), to 1e-6, separated by spaces; a run of equal frames is one
line, `  frames a-b: ...` (a frozen frame counts its frames).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B admitted_shapes.py
(its first line names the release and the interpreter it ran)."""
import json
import os
import random
import sys
import tempfile

import manim
from manim import (Scene, Square, Circle, Triangle, VGroup, AnimationGroup, LaggedStart, LaggedStartMap, Succession,
                   FadeIn, FadeOut, Flash, ShowPassingFlashWithThinningStrokeWidth, Circumscribe, Broadcast, Blink,
                   TransformMatchingShapes, Wait,
                   RED, BLUE, UP, RIGHT, rate_functions, tempconfig)

def num(v):
    t = f"{round(float(v), 6):.6f}".rstrip("0").rstrip(".")
    return "0" if t == "-0" else t
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
RATES = {"linear": rate_functions.linear, "smooth": rate_functions.smooth, "rush_from": rate_functions.rush_from,
         "double_smooth": rate_functions.double_smooth, "rush_into": rate_functions.rush_into,
         "lambda": lambda t: t}
RT = [0.1, 0.2, 0.5, 23 / 30, 1.0, 1.1, 1.7]
rng = random.Random(20261212)


def leaf_spec(kinds=("shift", "fade", "lagfade", "fadein", "wait")):
    k = rng.choice(kinds)
    rate = rng.choice(["linear", "smooth", "rush_from", "lambda"] if k == "shift" else
                      ["linear", "smooth", "rush_from", "double_smooth"])
    return {"k": k, "rt": rng.choice(RT), "rate": rate}


def group_spec(kind, kinds=("shift", "fade", "lagfade", "fadein", "wait")):
    if kind == "LaggedStartMap":
        return {"g": kind, "n": rng.choice([2, 3]), "rt": rng.choice([None, 1.0, 1.7, 0.5]),
                "lag": rng.choice([0.05, 0.2, 0.5]), "rate": rng.choice(["linear", "smooth", "rush_from"])}
    lag = {"AnimationGroup": [0, 0.2, 0.5, 1], "LaggedStart": [0.05, 0.2, 0.5], "Succession": [1, 1, 0.5]}[kind]
    return {"g": kind, "lag": rng.choice(lag), "rt": rng.choice([None, None, 0.5, 1.0, 1.7]),
            "rate": rng.choice(["linear", "smooth", "rush_into", "lambda"]),
            "members": [leaf_spec(kinds) for _ in range(rng.choice([2, 3]))]}


def specs():
    out = []
    for i in range(6):
        out.append(("wait", [{"k": "wait", "rt": rng.choice(RT), "rate": "linear"}]))
    for i in range(24):
        out.append(("leaf", [leaf_spec(("shift", "fade", "lagfade", "fadein"))]))
    for i in range(24):
        out.append(("parallel", [leaf_spec() for _ in range(rng.choice([2, 3]))]))
    for i in range(30):
        out.append(("group", [group_spec(rng.choice(["AnimationGroup", "LaggedStart", "LaggedStartMap"]))]))
    for i in range(24):
        out.append(("group in parallel", [group_spec(rng.choice(["AnimationGroup", "LaggedStart", "LaggedStartMap"])),
                                          *[leaf_spec() for _ in range(rng.choice([1, 2]))]]))
    for i in range(30):
        out.append(("succession", [group_spec("Succession")]))
    for i in range(24):
        out.append(("succession in parallel", [group_spec("Succession"),
                                               *[leaf_spec() for _ in range(rng.choice([1, 2]))]]))
    for i in range(12):
        out.append(("group and succession in parallel", [group_spec(rng.choice(["AnimationGroup", "LaggedStart"])),
                                                         group_spec("Succession")]))
    keep = ("shift", "fadein", "wait")
    for i in range(30):
        out.append(("succession, no remover", [group_spec("Succession", keep)]))
    for i in range(24):
        out.append(("succession, no remover, in parallel", [group_spec("Succession", keep),
                                                             *[leaf_spec() for _ in range(rng.choice([1, 2]))]]))
    for i in range(12):
        out.append(("group and succession, no remover, in parallel",
                    [group_spec(rng.choice(["AnimationGroup", "LaggedStart"])), group_spec("Succession", keep)]))
    for i in range(20):  # the last member alone removes
        members = [leaf_spec(keep) for _ in range(rng.choice([1, 2]))] + [leaf_spec(("fade", "lagfade"))]
        succ = {"g": "Succession", "lag": rng.choice([1, 1, 0.5]), "rt": rng.choice([None, None, 0.5, 1.0, 1.7]),
                "rate": rng.choice(["linear", "smooth", "rush_into", "lambda"]), "members": members}
        out.append(("succession, last member removes" + (", in parallel" if i % 2 else ""),
                    [succ, *([leaf_spec()] if i % 2 else [])]))
    for kind in ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession"):  # beside a longer and a shorter
        for i in range(6):
            g = group_spec(kind, keep if kind == "Succession" else ("shift", "fade", "lagfade", "fadein", "wait"))
            g["rt"] = 1.0
            longer = dict(leaf_spec(("shift", "fade")), rt=1.7)
            shorter = dict(leaf_spec(("shift", "fade", "lagfade", "fadein", "wait")), rt=rng.choice([0.2, 0.5]))
            out.append((f"{kind} beside a longer and a shorter leaf", [g, longer, shorter]))
    blocks = [(f"{shape} {i}", {"fps": rng.choice([15, 30, 30, 60]), "items": items})
              for i, (shape, items) in enumerate(out)]
    n = len(blocks)
    for c, rt in (("Flash", 1.0), ("ShowPassingFlashWithThinningStrokeWidth", 1.0), ("Circumscribe", 1.0),
                  ("Broadcast", 3.0), ("Blink", 1.5), ("TransformMatchingShapes", 1.0)):
        for form, fps in (("alone", 30), ("alone", 15), ("beside a longer and a shorter shift", 30)):
            items = [{"c": c}]
            if form != "alone":
                items += [{"k": "shift", "rt": rt + 0.7, "rate": "smooth"}, {"k": "shift", "rt": 0.2, "rate": "linear"}]
            blocks.append((f"{c} {form} {n}", {"fps": fps, "items": items}))
            n += 1
    for c, rt in (("Flash", 1.0), ("ShowPassingFlashWithThinningStrokeWidth", 1.0), ("Circumscribe", 1.0),
                  ("Broadcast", 3.0)):  # the longest of its play, or as long as the other
        for form, other in (("beside a shorter shift", 0.2), ("beside a shift as long", rt)):
            blocks.append((f"{c} {form} {n}", {"fps": 30, "items": [{"c": c}, {"k": "shift", "rt": other,
                                                                                "rate": "linear"}]}))
            n += 1
    kinds = ("AnimationGroup", "LaggedStart", "LaggedStartMap", "Succession")

    def pair_group(kind):  # a Succession's members remove at most in the last (row 5)
        if kind != "Succession":
            return group_spec(kind)
        return {"g": kind, "lag": rng.choice([1, 1, 0.5]), "rt": rng.choice([None, None, 0.5, 1.0, 1.7]),
                "rate": rng.choice(["linear", "smooth", "rush_into", "lambda"]),
                "members": [leaf_spec(keep) for _ in range(rng.choice([1, 2]))] + [leaf_spec()]}
    for i, a in enumerate(kinds):  # every unordered pair of the four kinds, two of them at each frame rate
        for b in kinds[i:]:
            items = [pair_group(a), pair_group(b)]
            for fps in (30, 15, 60) if (a, b) in (("AnimationGroup", "LaggedStartMap"),
                                                  ("Succession", "Succession")) else (30,):
                blocks.append((f"{a} and {b} in parallel at {fps} fps {n}", {"fps": fps, "items": items}))
                n += 1
    return blocks
    return [(f"{shape} {i}", {"fps": rng.choice([15, 30, 30, 60]), "items": items})
            for i, (shape, items) in enumerate(out)]


SPOTS = [(x, y) for y in (-3.0, -1.5, 0.0, 1.5) for x in (-6.0, -4.5, -3.0, -1.5, 0.0, 1.5, 3.0, 4.5)]


def make(sc, items, squares):
    def sq():
        x, y = SPOTS[len(squares)]
        s = Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
        squares.append(s)
        sc.add(s)
        return s

    def leaf(spec):
        rate = RATES[spec["rate"]]
        if spec["k"] == "shift":
            return sq().animate(run_time=spec["rt"], rate_func=rate).shift(RIGHT)
        if spec["k"] == "fade":
            return FadeOut(sq(), run_time=spec["rt"], rate_func=rate)
        if spec["k"] == "lagfade":
            p = sq()
            q = Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0).move_to(p.get_center() + 0.6 * UP)
            squares.append(q)
            sc.add(q)
            return FadeOut(VGroup(p, q), lag_ratio=0.5, run_time=spec["rt"], rate_func=rate)
        if spec["k"] == "fadein":
            q = sq()
            sc.remove(q)
            return FadeIn(q, run_time=spec["rt"], rate_func=rate)
        return Wait(spec["rt"])

    def item(spec):
        if "k" in spec:
            return leaf(spec)
        if "c" in spec:
            if spec["c"] in ("ShowPassingFlashWithThinningStrokeWidth", "Broadcast"):
                x, y = SPOTS[len(squares)]
                c = Circle(radius=0.5, color=BLUE, stroke_width=4, fill_opacity=0).move_to([x, y, 0])
                squares.append(c)
                sc.add(c)
                return {"ShowPassingFlashWithThinningStrokeWidth": ShowPassingFlashWithThinningStrokeWidth,
                        "Broadcast": Broadcast}[spec["c"]](c)
            if spec["c"] == "TransformMatchingShapes":
                src = VGroup(sq(), sq())
                x, y = SPOTS[len(squares)]
                t1 = Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
                x, y = SPOTS[len(squares) + 1]
                t2 = Circle(radius=0.25, color=RED, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
                squares.extend([t1, t2])
                return TransformMatchingShapes(src, VGroup(t1, t2))
            return {"Flash": Flash, "Circumscribe": Circumscribe, "Blink": Blink}[spec["c"]](sq())
        kw = {} if spec["rt"] is None else {"run_time": spec["rt"]}
        if spec["g"] == "LaggedStartMap":
            mob = VGroup(*[sq() for _ in range(spec["n"])])
            return LaggedStartMap(FadeOut, mob, arg_creator=lambda m: (m,), lag_ratio=spec["lag"],
                                  rate_func=RATES[spec["rate"]], **({"run_time": spec["rt"]} if spec["rt"] else {}))
        cls = {"AnimationGroup": AnimationGroup, "LaggedStart": LaggedStart, "Succession": Succession}[spec["g"]]
        return cls(*[leaf(m) for m in spec["members"]], lag_ratio=spec["lag"], rate_func=RATES[spec["rate"]], **kw)
    return [item(s) for s in items]


for name, spec in specs():
    rows, counts, squares = [], [], []

    class S(Scene):
        def construct(self):
            z = self.marker = Triangle().shift(3 * UP)
            self.add(z)
            self.play(*make(self, spec["items"], squares))
            counts.append(len(rows))
            self.play(z.animate.shift(UP), run_time=0.1)
            counts.append(len(rows))

    def read(sc):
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
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": spec["fps"], "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.extend([read(sc)] * num_frames)
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: marker start {counts[0]}, root end {counts[1]}; spec {json.dumps(spec, separators=(',', ':'))}")
    k, play = 0, rows[:counts[0]]
    while k < len(play):
        j = k
        while j + 1 < len(play) and play[j + 1] == play[k]:
            j += 1
        print(f"  frame {k}: {play[k]}" if j == k else f"  frames {k}-{j}: {play[k]}")
        k = j + 1
