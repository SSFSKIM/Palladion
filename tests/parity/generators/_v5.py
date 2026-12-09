"""V5's golden runner (C3 V5; contract Z5): one Manim animation played on a composed
subject, recorded frame by frame. Runs under the pinned release's venv, never in a test.

A case is a program of `tests/parity/programs.py` that builds the subjects and the
animation named by `play`, then a run of it as `Scene.play` runs one, at `fps` for
`frames` frames (a whole number): `add_mobjects_from_animations` (a play adds what it
animates and is not on the scene, unless the animation introduces it itself),
`_setup_scene`, `begin()`, then for frame k = 0 .. frames - 1 what `Scene.update_to_time`
runs: the animation's `update_mobjects(dt)` (a target that follows a mobject by an
updater, `FocusOn`'s) and `interpolate(k / frames)`, then the scene's updaters
(`update_mobjects(dt)`); then `finish()`, `clean_up_from_scene` and the updaters once
more (frame `frames`, the next play's first, shows the end state). The golden holds:

- `steps`, `play` (a name, or a list of names played together, of one run time, the
  first the one whose run time, rate function and lag ratio are recorded), `fps`, `frames`, and `add`: the
  names put on the scene before the play; `add_after`, where a case has it: the names
  put on the scene again after the play's clean-up, before frame `frames` is recorded
  (`Add` at the play's end on Palladion's side);
- `run_time`, `rate_func` (the function's name) and `lag_ratio`, as the constructed
  animation has them (Manim's defaults as executed, AD5), with `introducer` and `remover`;
- `watch`: the names recorded, and `members`, how many family members with points each
  has (`family_members_with_points()`, in order): the members are the units recorded.
  A name may be a path into an object, `f.animations.0.mobject`: an attribute, or an
  index where the part is a number (the mobjects an animation makes itself);
- `points`: per member, its control points at each frame, as one array of
  (frames + 1) x n x 3 where n does not change, else a list of frames + 1 arrays
  (a reveal's partial path holds fewer points);
- `style`: (frames + 1) x members x 9: fill RGBA, stroke RGBA, stroke width, the first
  of each as Manim holds them;
- `present`: whether each member is in the scene's family: `before` the play and
  `after` it, per member, and `during` it, read after each frame of the play is drawn,
  as its transitions: `[frame, per member]` pairs, the first at frame 0, each holding
  until the next (a `Succession`'s member introduces its own when it starts, part way
  through the play).

The namespace a program sees is Manim's, plus `rate_<name>()`, which gives the rate
function `name`, and `class_<Name>()`, which gives the class `Name`, so a program can
pass one by reference (`Circumscribe(m, shape=Circle)`), `numpy_<name>()`, numpy's
function `name` (an `int_func`), and `Owned`, Manim's `VGroup` here and a rigid owner of
its members on Palladion's side (`golden.py`): a member under an owner placed, scaled
and turned has Manim's own points.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402

FPS = 30
RATES = ("linear", "smooth", "there_and_back", "rush_into", "rush_from", "double_smooth", "wiggle",
         "there_and_back_with_pause", "ease_in_quad", "ease_out_bounce")


class Namespace:
    """Manim's classes, `rate_<name>()`, `numpy_<name>()` and whatever a generator adds."""

    def __init__(self, **extra):
        self.extra = extra

    def __getattr__(self, name):
        if name in self.extra:
            return self.extra[name]
        if name == "Owned":
            return manim.VGroup
        if name.startswith("rate_") and name[5:] in RATES:
            f = getattr(manim.rate_functions, name[5:])
            return lambda: f
        if name.startswith("numpy_"):
            f = getattr(np, name[6:])
            return lambda: f
        if name.startswith("class_"):
            cls = getattr(manim, name[6:])
            return lambda: cls
        return getattr(manim, name)


def resolve(objs: dict, name: str):
    """The object `name` names: a program's name, then attributes and indices (`f.lines.3`)."""
    first, *rest = name.split(".")
    obj = objs[first]
    for part in rest:
        obj = obj[int(part)] if part.isdigit() else getattr(obj, part)
    return obj


def members_of(mob) -> list:
    return mob.family_members_with_points()


def style_of(m) -> list:
    fill = np.asarray(m.fill_rgbas, dtype=float).reshape(-1, 4)[0] if hasattr(m, "fill_rgbas") else np.zeros(4)
    stroke = np.asarray(m.stroke_rgbas, dtype=float).reshape(-1, 4)[0] if hasattr(m, "stroke_rgbas") else np.zeros(4)
    return [*fill, *stroke, float(getattr(m, "stroke_width", 0.0))]


def record(name: str, steps: list, play: str, watch: list, frames: int, *, add=(), add_after=(),
           extra=None) -> dict:
    """Runs one case (the module's docstring) and returns its golden."""
    objs = run_program(steps, Namespace(**(extra or {})), manim.ManimColor, lambda step, v: None)
    # `play` names one animation, or several played together as `Scene.play(a, b)` plays
    # them (the first is the one recorded as the case's); a `.animate` chain is built, as
    # `play` builds it
    anims = [manim.animation.animation.prepare_animation(objs[n]) for n in ([play] if isinstance(play, str) else play)]
    anim = anims[0]
    if any(a.run_time != anim.run_time for a in anims):
        sys.exit(f"{name}: the animations played together run {[a.run_time for a in anims]} s: the runner steps one "
                 "run time, so give them the same")
    scene = manim.Scene()
    for n in add:
        scene.add(objs[n])
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"{name}: Manim steps a run of {anim.run_time} s at {FPS} fps in {len(times)} frames, not {frames}: "
                 "choose a run time whose float stepping is exact")
    watched = [resolve(objs, n) for n in watch]
    counts = [len(members_of(m)) for m in watched]
    units = [u for m in watched for u in members_of(m)]

    def present() -> list:
        family = {id(x) for x in scene.get_mobject_family_members()}
        return [id(u) in family for u in units]

    before = present()
    scene.add_mobjects_from_animations(anims)
    for a in anims:
        a._setup_scene(scene)
        a.begin()
    points: list[list] = [[] for _ in units]
    style, during = [], []

    def sample() -> None:
        for i, u in enumerate(units):
            points[i].append(np.array(u.points, dtype=float).reshape(-1, 3))
        style.append([style_of(u) for u in units])

    last = 0.0
    for t in times:  # Scene.update_to_time: each animation's updaters and frame, then the scene's updaters
        for a in anims:
            a.update_mobjects(t - last)
            a.interpolate(t / a.run_time)
        scene.update_mobjects(t - last)
        last = t
        sample()
        during.append(present())  # per frame: a group's member introduces its own when it starts
    for a in anims:
        a.finish()
        a.clean_up_from_scene(scene)
    for n in add_after:
        scene.add(objs[n])
    scene.update_mobjects(0)
    sample()
    after = present()

    def stored(frames_of_points: list):
        if len({p.shape for p in frames_of_points}) == 1:
            return f64(np.array(frames_of_points))
        return [f64(p) for p in frames_of_points]

    out = {"name": name, "steps": steps, "play": play, "fps": FPS, "frames": frames, "add": list(add),
            "run_time": float(anim.run_time), "rate_func": anim.rate_func.__name__, "lag_ratio": float(anim.lag_ratio),
            "introducer": bool(anim.is_introducer()), "remover": bool(anim.is_remover()),
            "watch": list(watch), "members": counts, "points": [stored(p) for p in points], "style": f64(np.array(style)),
            "present": {"before": before, "during": transitions(during), "after": after}}
    if add_after:
        out["add_after"] = list(add_after)
    return out


def transitions(per_frame: list) -> list:
    """`[frame, value]` where the value differs from the frame before's (frame 0 always)."""
    return [[k, v] for k, v in enumerate(per_frame) if k == 0 or v != per_frame[k - 1]]


def generate(stem: str, cases: list, generator: str) -> None:
    """Writes `goldens/<stem>.json` from `cases`, each the keywords of `record`."""
    out = write(stem, [record(**c) for c in cases], generator)
    print(f"{out.name}: {len(cases)} cases, {out.stat().st_size} bytes")


__all__ = ["FPS", "Namespace", "f64", "generate", "record", "resolve", "write"]
