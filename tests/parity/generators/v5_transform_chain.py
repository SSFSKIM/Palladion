"""Golden: Manim CE 0.20.1's `Transform` chains, one source morphed by plays one after
another (C3 AD15, the gate before the lanes split; V5).

Each case builds its subjects with a program (`tests/parity/programs.py`), puts `add`
on the scene and plays `plays` in turn, each as `Scene.play` plays one animation
(`_v5_morph.py`'s run of a play: `_setup_scene`, `begin()`, `interpolate(k / frames)`
for k = 0 .. frames - 1, `finish()`, `clean_up_from_scene`). `Transform` changes its
source in place, so each play aligns what the one before left: the first source's
curves, subdivided, not the previous target's own. A case's `chain` holds, per play:

- `play`, `kind` (the animation's class), `frames`, `run_time`, `rate_func`, `lag_ratio`
  (as constructed);
- `pairs`: how many aligned members `begin()` leaves the source with (its
  `get_all_families_zipped()`'s first column, the source's members with points in
  Manim's order, the i-th aligned pair);
- `points`: per pair, frames x n x 3; `style`: frames x pairs x 9 (`_v5.style_of`);
- `after_points`, `after_style`: the source's members with points once the play is
  cleaned up, what stays on screen in its place; `present_after`: whether they are on
  the scene then (a `FadeOut` removes them, and leaves them as its progress 0 shows them);
- `targets_on`, `targets_after`: for each member with points of each `Transform`'s target
  in the chain (in chain order), whether it is among the scene's family members while
  the play runs (after `add_mobjects_from_animations`) and once it is cleaned up.

A case's `targets_before` is the same before the first play (the scene as `add` left it).
A case with a `prelude` (`add`: objects put on the scene, then `call`: `[object, method,
kwargs]` played as `object.animate.method(**kwargs)`) plays it before the chain as `Scene.play`
does, its `frames` at the case's rate, and records its `targets_on` and `targets_after`.

A play after the transforms that is not one (`FadeOut`, `Indicate` of the source) is
recorded the same way: Manim's are `Transform`s of the source too.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_chain.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _v5 import FPS, Namespace, f64, run_program, style_of, write  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))


def _on(scene, members) -> list:
    family = {id(x) for x in scene.get_mobject_family_members()}
    return [id(m) in family for m in members]


def _run_prelude(name: str, scene, objs, prelude: dict, targets: list) -> dict:
    for n in prelude["add"]:
        scene.add(objs[n])
    who, method, kwargs = prelude["call"]
    anim = manim.animation.animation.prepare_animation(getattr(objs[who].animate, method)(**kwargs))
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != prelude["frames"]:
        sys.exit(f"{name}: the prelude steps {len(times)} frames, not {prelude['frames']}")
    scene.add_mobjects_from_animations([anim])
    anim._setup_scene(scene)
    anim.begin()
    on = _on(scene, targets)
    last = 0.0
    for t in times:
        anim.update_mobjects(t - last)
        anim.interpolate(t / anim.run_time)
        scene.update_mobjects(t - last)
        last = t
    anim.finish()
    anim.clean_up_from_scene(scene)
    scene.update_mobjects(0)
    return {**prelude, "targets_on": on, "targets_after": _on(scene, targets)}


def record(name: str, steps: list, plays: list, frames: list, source: str, add=(), prelude=None) -> dict:
    objs = run_program(steps, Namespace(), manim.ManimColor, lambda step, v: None)
    scene = manim.Scene()
    for n in add:
        scene.add(objs[n])
    targets = [m for p in plays if type(objs[p]).__name__ == "Transform"
               for m in objs[p].target_mobject.family_members_with_points()]
    before = _on(scene, targets)
    ran = _run_prelude(name, scene, objs, prelude, targets) if prelude is not None else None
    chain = []
    for play, count in zip(plays, frames, strict=True):
        anim = manim.animation.animation.prepare_animation(objs[play])
        times = np.arange(0, anim.run_time, 1 / FPS)
        if len(times) != count:
            sys.exit(f"{name}: Manim steps a run of {anim.run_time} s at {FPS} fps in {len(times)} frames, not {count}")
        scene.add_mobjects_from_animations([anim])
        targets_on = _on(scene, targets)
        anim._setup_scene(scene)
        anim.begin()
        units = [z[0] for z in anim.get_all_families_zipped()]
        points: list[list] = [[] for _ in units]
        style = []
        last = 0.0
        for t in times:
            anim.update_mobjects(t - last)
            anim.interpolate(t / anim.run_time)
            scene.update_mobjects(t - last)
            last = t
            for i, u in enumerate(units):
                points[i].append(np.array(u.points, dtype=float).reshape(-1, 3))
            style.append([style_of(u) for u in units])
        anim.finish()
        anim.clean_up_from_scene(scene)
        scene.update_mobjects(0)
        held = objs[source].family_members_with_points()
        family = {id(x) for x in scene.get_mobject_family_members()}
        present = [id(m) in family for m in held]
        if len(set(present)) != 1 or present[0] == bool(anim.remover):
            sys.exit(f"{name}: after {play}, the members of {source} on the scene: {present}")
        chain.append({"play": play, "kind": type(anim).__name__, "present_after": present[0], "frames": count,
                      "run_time": float(anim.run_time),
                      "rate_func": anim.rate_func.__name__, "lag_ratio": float(anim.lag_ratio), "pairs": len(units),
                      "points": [f64(np.array(p)) for p in points], "style": f64(np.array(style)),
                      "after_points": [f64(np.array(m.points, dtype=float).reshape(-1, 3)) for m in held],
                      "after_style": f64(np.array([style_of(m) for m in held])),
                      "targets_on": targets_on, "targets_after": _on(scene, targets)})
    out = {"name": name, "steps": steps, "add": list(add), "source": source, "fps": FPS, "chain": chain,
           "targets_before": before}
    if ran is not None:
        out["prelude"] = ran
    return out


def transform(name: str, target: str, kwargs=None) -> list:
    return ["new", name, "Transform", "$a", f"${target}", kwargs or {}]


# The gate's scene: a circle (8 curves) into a triangle (3), then into a square (4). The
# second play aligns the first's 8 subdivided curves with the square's.
CIRCLE_TRIANGLE_SQUARE = [["new", "a", "Circle"], ["new", "b", "Triangle"], ["new", "c", "Square"],
                          transform("t0", "b"), transform("t1", "c")]
# Three links, the targets placed and painted apart, one played linear and longer.
THREE = [["new", "a", "Circle", {"radius": 1.2, "fill_opacity": 0.5}], ["do", "a", "set_fill", [BLUE]],
         ["new", "b", "Triangle", {"fill_opacity": 1.0}], ["do", "b", "set_fill", [YELLOW]],
         ["do", "b", "shift", [[1.0, 0.5, 0.0]]],
         ["new", "c", "Square", {"side_length": 1.5, "stroke_width": 8}], ["do", "c", "set_stroke", [RED]],
         ["do", "c", "shift", [[-1.0, -0.5, 0.0]]],
         ["new", "d", "RegularPolygon", {"n": 5}], ["do", "d", "set_stroke", [GREEN]],
         ["new", "linear", "rate_linear"],
         transform("t0", "b"), transform("t1", "c", {"rate_func": "$linear", "run_time": 2}),
         transform("t2", "d")]
# A circle into a group of three, then into a square: the family grows (the circle is
# pushed into a group of itself and repeated as faded copies), then the three results
# face one square, which is pushed and repeated as faded copies in turn.
GROW_SHRINK = [["new", "a", "Circle"],
               ["new", "p", "Triangle"], ["do", "p", "shift", [[-2.0, 0.0, 0.0]]],
               ["new", "q", "Square", {"side_length": 1.0}],
               ["new", "r", "RegularPolygon", {"n": 6}], ["do", "r", "shift", [[2.0, 0.0, 0.0]]],
               ["new", "b", "VGroup", "$p", "$q", "$r"],
               ["new", "c", "Square"],
               transform("t0", "b"), transform("t1", "c")]

# After a transform, the source faded out: Manim fades the transformed source, which is
# the results here; a padded member (paint at opacity 0) stays invisible through the fade.
FADED = CIRCLE_TRIANGLE_SQUARE[:4] + [["new", "f", "FadeOut", "$a"]]
SHRUNK_FADED = [["new", "p", "Triangle"], ["do", "p", "shift", [[-2.0, 0.0, 0.0]]],
                ["new", "q", "Square", {"side_length": 1.0}],
                ["new", "r", "RegularPolygon", {"n": 6}], ["do", "r", "shift", [[2.0, 0.0, 0.0]]],
                ["new", "a", "VGroup", "$p", "$q", "$r"], ["new", "c", "Circle"],
                transform("t0", "c"), ["new", "f", "FadeOut", "$a"]]
INDICATED = CIRCLE_TRIANGLE_SQUARE[:4] + [["new", "f", "Indicate", "$a"]]
CHAIN_FADED = CIRCLE_TRIANGLE_SQUARE + [["new", "f", "FadeOut", "$a"]]
# The first target filled, the second at half opacity: on Palladion's side the first is
# authored unfilled and filled by an animation before the plays, the second drawn at node
# opacity 0.5 (`test_transform_chain.py`), so the second link's opacity reads the paint
# the first bake held, not the authored one.
PAINTED = [["new", "a", "Circle"], ["new", "b", "Triangle", {"fill_opacity": 1.0}],
           ["new", "c", "Square", {"fill_opacity": 1.0}], ["do", "c", "set_opacity", [0.5]],
           transform("t0", "b"), transform("t1", "c")]
# The same, the first target unfilled and filled by a play before the chain, as Palladion's
# side writes it (`Add(b)` and `b.animate.set_fill(opacity=1.0)`): the play puts it on the
# scene, where it stays through the chain.
PAINTED_ADDED = [["new", "a", "Circle"], ["new", "b", "Triangle"],
                 ["new", "c", "Square", {"fill_opacity": 1.0}], ["do", "c", "set_opacity", [0.5]],
                 transform("t0", "b"), transform("t1", "c")]

CASES = [
    dict(name="a circle into a triangle, then into a square", steps=CIRCLE_TRIANGLE_SQUARE, plays=["t0", "t1"],
         frames=[30, 30], source="a", add=["a"]),
    dict(name="a chain of three, the second linear in two seconds", steps=THREE, plays=["t0", "t1", "t2"],
         frames=[30, 60, 30], source="a", add=["a"]),
    dict(name="a family that grows into three, then shrinks into one", steps=GROW_SHRINK, plays=["t0", "t1"],
         frames=[30, 30], source="a", add=["a"]),
    dict(name="a circle into a triangle, then faded out", steps=FADED, plays=["t0", "f"], frames=[30, 30],
         source="a", add=["a"]),
    dict(name="a group of three shrinks into a circle, then fades out", steps=SHRUNK_FADED, plays=["t0", "f"],
         frames=[30, 30], source="a", add=["a"]),
    dict(name="a circle into a triangle, then into a square, then faded out", steps=CHAIN_FADED,
         plays=["t0", "t1", "f"], frames=[30, 30, 30], source="a", add=["a"]),
    dict(name="a chain whose first target was filled before it, into one at half opacity", steps=PAINTED,
         plays=["t0", "t1"], frames=[30, 30], source="a", add=["a"]),
    dict(name="a circle into a triangle, then indicated", steps=INDICATED, plays=["t0", "f"], frames=[30, 30],
         source="a", add=["a"]),
    dict(name="a chain whose first target was added and filled by a play before it, into one at half opacity",
         steps=PAINTED_ADDED, plays=["t0", "t1"], frames=[30, 30], source="a", add=["a"],
         prelude={"add": ["b"], "call": ["b", "set_fill", {"opacity": 1.0}], "frames": 30}),
]

if __name__ == "__main__":
    out = write("v5_transform_chain", [record(**c) for c in CASES], __file__)
    print(f"{out.name}: {len(CASES)} cases, {out.stat().st_size} bytes")
