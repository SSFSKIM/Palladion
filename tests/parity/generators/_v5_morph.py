"""V5's golden runner for morphs of families (C3 V5 M3): a `Transform` of Manim CE 0.20.1
played as `Scene.play` plays one animation, recorded by its aligned members.

`_v5.py` records the members a case names as they are before the play; a `Transform`
of families changes its subject's family when it begins (`align_data`: members pushed
into groups of themselves, repeated as faded copies, points added), so the units here
are the animation's own after `begin()`: `get_all_families_zipped()`'s first column,
the subject's members with points in Manim's order, each the i-th aligned pair. A case:

- `steps`, `play`, `fps`, `frames`, `add` (as `_v5.py`), and `after`: the names whose
  members with points are recorded at frame `frames`, after `finish()` and the clean-up
  (what is on screen in the morph's place: a `ReplacementTransform`'s target);
- `run_time`, `rate_func`, `lag_ratio` as the constructed animation has them;
- `pairs`: how many aligned members (with `group=True`, for an `AnimationGroup` such as
  `TransformMatchingShapes`, its members' in turn, `groups` giving each member's class
  and count); `points`: per member, (frames) x n x 3 (frame k is
  `interpolate(k / frames)`); `style`: frames x pairs x 9 (`_v5.style_of`);
- `after_points`, `after_style`: the `after` names' members at frame `frames`;
- with `cast=True`, `cast`: what the scene draws at each frame, the state before the
  play, then frame k of the play, then the state the clean-up leaves: every member with
  points of the scene's family (`extract_mobject_family_members`, as the camera draws)
  whose paint shows (a fill or a stroke of opacity above 0), as `{"points": [n x 3 per
  member], "style": members x 9}`, in Manim's paint order.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/<generator>.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _v5 import FPS, Namespace, f64, resolve, style_of, write  # noqa: E402
from _v5 import run_program  # noqa: E402


def drawn(scene) -> dict:
    """What the scene draws now: its members with points whose paint shows."""
    from manim.utils.family import extract_mobject_family_members

    shown = [m for m in extract_mobject_family_members(scene.mobjects + scene.foreground_mobjects,
                                                       only_those_with_points=True)
             if (lambda s: s[3] > 0 or (s[7] > 0 and s[8] > 0))(style_of(m))]
    return {"points": [f64(np.array(m.points, dtype=float).reshape(-1, 3)) for m in shown],
            "style": f64(np.array([style_of(m) for m in shown]).reshape(-1, 9))}


def record(name: str, steps: list, play: str, frames: int, *, add=(), after=(), extra=None,
           group: bool = False, cast: bool = False) -> dict:
    objs = run_program(steps, Namespace(**(extra or {})), manim.ManimColor, lambda step, v: None)
    anim = manim.animation.animation.prepare_animation(objs[play])
    scene = manim.Scene()
    for n in add:
        scene.add(objs[n])
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"{name}: Manim steps a run of {anim.run_time} s at {FPS} fps in {len(times)} frames, not {frames}")
    seen = [drawn(scene)] if cast else []
    scene.add_mobjects_from_animations([anim])
    anim._setup_scene(scene)
    anim.begin()
    members = anim.animations if group else [anim]  # a group's members' units in turn (`groups`)
    per = [[z[0] for z in a.get_all_families_zipped()] for a in members]
    units = [u for us in per for u in us]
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
        if cast:
            seen.append(drawn(scene))
    anim.finish()
    anim.clean_up_from_scene(scene)
    scene.update_mobjects(0)
    if cast:
        seen.append(drawn(scene))
    arrived = [m for n in after for m in resolve(objs, n).family_members_with_points()]
    family = {id(x) for x in scene.get_mobject_family_members()}
    if not all(id(m) in family for m in arrived):
        sys.exit(f"{name}: an `after` member is not on the scene after the play")
    out = {"name": name, "steps": steps, "play": play, "fps": FPS, "frames": frames, "add": list(add),
           "after": list(after), "run_time": float(anim.run_time), "rate_func": anim.rate_func.__name__,
           "lag_ratio": float(anim.lag_ratio), "pairs": len(units),
           "groups": [[type(a).__name__, len(us)] for a, us in zip(members, per, strict=True)],
           "points": [f64(np.array(p)) for p in points], "style": f64(np.array(style)),
           "after_points": [f64(np.array(m.points, dtype=float).reshape(-1, 3)) for m in arrived],
           "after_style": f64(np.array([style_of(m) for m in arrived]))}
    if cast:
        out["cast"] = seen
    return out


def generate(stem: str, cases: list, generator: str) -> None:
    out = write(stem, [record(**c) for c in cases], generator)
    print(f"{out.name}: {len(cases)} cases, {out.stat().st_size} bytes")


__all__ = ["generate", "record"]
