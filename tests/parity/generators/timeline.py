"""Golden: Manim CE 0.20.1's composition of animations, frame by frame (C3 V3's acceptance
for the timeline: member progress of whole-frame lagged groups whose members animate
different objects; the state of one object under two members of a Succession).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/timeline.py

Each case is a program of `tests/parity/programs.py` that builds the animation named by
`play`, then a run of it as `Scene.play` runs one, at 30 fps for `frames` frames, a whole
number: `begin()`, then `interpolate(k / frames)` for frame k = 0 .. frames - 1, then
`finish()` (frame `frames`, the next leaf's first, shows the end state).

- `kind: "members"`: the subjects are `Subject()`s and each member a `Probe` of one,
  which records the progress its group last gave it (`interpolate`'s argument). `results`
  is a (frames + 1) × members array, in the order of `probes`.
- `kind: "object"`: `results` is the control points of the object `record` names at each
  frame, (frames + 1) × points × 3.
- `kind: "updated"`: as "object", for `f`, a square kept above `lead` by an updater
  (`Follow(f, lead)`); after each `interpolate` the updaters of `f` run, as
  `Scene.update_mobjects` runs them after the animations each frame and once more after
  the finish (a suspended mobject's are skipped), so the frames show when Manim suspends
  and resumes them.

The namespace a program sees is Manim's, plus `Subject` (a `Mobject`), `Probe`,
`ProbeMap(group, **kw)` (a `LaggedStartMap` of probes over `group`), `rate_<name>()`,
which gives the rate function `name` so a program can pass one by reference, and
`Change(mob, method, *args, **kw)`: a relative change of `mob` by its method, computed
from the state at its start. Here that is Manim's `ApplyMethod`, whose target is made at
`begin`; Palladion's is `mob.animate.<method>(...)` (the coverage table: `ApplyMethod(mob.shift,
UP)` is `mob.animate.shift(UP)`). Manim's own `mob.animate` makes its target when it is
written, so two of them on one object in a `Succession` do not chain; that difference is
named in AD7 and is not what these goldens check.
"""

from __future__ import annotations

import sys
import types
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _golden import f64, write  # noqa: E402
from programs import run as run_program  # noqa: E402

FPS = 30
RIGHT, UP, LEFT, DOWN = [1, 0, 0], [0, 1, 0], [-1, 0, 0], [0, -1, 0]


class Probe(manim.Animation):
    """A member that records the progress its group gives it."""

    def __init__(self, mobject, **kwargs):
        super().__init__(mobject, **kwargs)
        self.last = None

    def interpolate(self, alpha: float) -> None:
        self.last = float(alpha)


def namespace():
    ns = types.SimpleNamespace(**{k: getattr(manim, k) for k in dir(manim) if not k.startswith("_")})
    ns.Subject = manim.Mobject
    ns.Probe = Probe
    ns.ProbeMap = lambda group, **kw: manim.LaggedStartMap(Probe, group, **kw)
    for name in ("linear", "smooth", "there_and_back", "rush_into", "double_smooth", "ease_in_quad"):
        setattr(ns, f"rate_{name}", (lambda f: lambda: f)(getattr(manim.rate_functions, name)))
    ns.rate_eight_tenths = lambda: eight_tenths
    ns.Change = lambda mob, method, *args, **kw: manim.ApplyMethod(getattr(mob, method), *args, **kw)
    ns.Follow = lambda f, lead: f.add_updater(lambda m: m.next_to(lead, manim.UP), call_updater=True)
    return ns


def eight_tenths(t):
    """A rate function that stops at 0.8: the group's time never reaches its end."""
    return 0.8 * t


def subjects(n: int) -> list:
    return [["new", f"s{i}", "Subject"] for i in range(n)]


def probes(runs, **kw) -> list:
    return [["new", f"p{i}", "Probe", f"$s{i}", {"run_time": r, **kw}] for i, r in enumerate(runs)]


def square(name="sq", side=1.0, at=(0.0, 0.0, 0.0)):
    """A square from its corners (a polygon of four lines), centred at `at`."""
    h = side / 2
    x, y, z = at
    corners = [[x - h, y - h, z], [x + h, y - h, z], [x + h, y + h, z], [x - h, y + h, z], [x - h, y - h, z]]
    return [["new", name, "VMobject"], ["do", name, "set_points_as_corners", [corners]]]


CASES = [
    # Members of different objects (kind "members").
    ("a LaggedStart of three", "members", subjects(3) + probes([1, 1, 1]) + [
        ["new", "g", "LaggedStart", "$p0", "$p1", "$p2", {"lag_ratio": 0.25}]], "g", 45),
    ("an AnimationGroup of different lengths", "members", subjects(3) + probes([1, 2, 0.5]) + [
        ["new", "g", "AnimationGroup", "$p0", "$p1", "$p2"]], "g", 60),
    ("a group rescaled to its run time", "members", subjects(3) + probes([1, 1, 1]) + [
        ["new", "g", "AnimationGroup", "$p0", "$p1", "$p2", {"lag_ratio": 0.5, "run_time": 3}]], "g", 90),
    ("a lagged group under smooth", "members", subjects(4) + probes([1, 1, 1, 1]) + [
        ["new", "sm", "rate_smooth"],
        ["new", "g", "LaggedStart", "$p0", "$p1", "$p2", "$p3", {"lag_ratio": 0.1, "run_time": 2, "rate_func": "$sm"}]],
     "g", 60),
    ("a member of no length", "members", subjects(3) + probes([1, 0, 1]) + [
        ["new", "g", "AnimationGroup", "$p0", "$p1", "$p2", {"lag_ratio": 0.5}]], "g", 45),
    ("a nested group", "members", subjects(3) + probes([1, 1, 1.4]) + [
        ["new", "inner", "LaggedStart", "$p0", "$p1", {"lag_ratio": 0.5}],
        ["new", "g", "AnimationGroup", "$inner", "$p2", {"lag_ratio": 0.4}]], "g", 60),
    # Manim unpacks each part as the member's arguments (`animation_class(*args)`): a part
    # with points is itself, so the parts are shapes here.
    ("a LaggedStartMap over a group's parts", "members",
     [st for i in range(5) for st in square(f"s{i}", at=(float(i), 0.0, 0.0))] + [
        ["new", "grp", "VGroup", "$s0", "$s1", "$s2", "$s3", "$s4"], ["new", "g", "ProbeMap", "$grp"]], "g", 60),
    ("a lagged group under a rate that turns back", "members", subjects(3) + probes([1, 1, 1]) + [
        ["new", "tb", "rate_there_and_back"],
        ["new", "g", "LaggedStart", "$p0", "$p1", "$p2", {"lag_ratio": 0.5, "rate_func": "$tb"}]], "g", 60),
    ("a probe in a group that turns back, inside a group: progress 1 is not its finish", "members",
     subjects(1) + probes([1]) + [
        ["new", "tb", "rate_there_and_back"],
        ["new", "inner", "AnimationGroup", "$p0", {"rate_func": "$tb"}],
        ["new", "w", "Wait", 2],
        ["new", "g", "AnimationGroup", "$inner", "$w"]], "g", 60),
    # One object under two members of a Succession (kind "object").
    ("a Succession of two shifts of one square", "object", square() + [
        ["new", "a0", "Change", "$sq", "shift", RIGHT], ["new", "a1", "Change", "$sq", "shift", [0.0, 2.0, 0.0]],
        ["new", "g", "Succession", "$a0", "$a1"]], "g", 60),
    ("a Succession of two scales: the second from what the first left", "object", square(at=(1.0, 0.5, 0.0)) + [
        ["new", "a0", "Change", "$sq", "scale", 2.0], ["new", "a1", "Change", "$sq", "scale", 3.0, {"run_time": 0.5}],
        ["new", "g", "Succession", "$a0", "$a1"]], "g", 45),
    ("a Succession of a shift and a scale about the new centre", "object", square(side=2.0) + [
        ["new", "a0", "Change", "$sq", "shift", [1.5, -0.5, 0.0]], ["new", "a1", "Change", "$sq", "scale", 0.5],
        ["new", "g", "Succession", "$a0", "$a1", {"run_time": 3}]], "g", 90),
    ("a Succession under smooth: hand-offs where the rate reaches them", "object", square(at=(-1.0, 0.0, 0.0)) + [
        ["new", "sm", "rate_smooth"],
        ["new", "a0", "Change", "$sq", "shift", [2.0, 0.0, 0.0]], ["new", "a1", "Change", "$sq", "shift", [0.0, 1.0, 0.0]],
        ["new", "g", "Succession", "$a0", "$a1", {"rate_func": "$sm"}]], "g", 60),
    ("a Succession under a rate of p squared: the hand-off is the first frame past the first member", "object",
     square() + [
        ["new", "sq2", "rate_ease_in_quad"],
        ["new", "a0", "Change", "$sq", "shift", [2.0, 0.0, 0.0]], ["new", "a1", "Change", "$sq", "shift", [0.0, 1.0, 0.0]],
        ["new", "g", "Succession", "$a0", "$a1", {"rate_func": "$sq2"}]], "g", 60),
    ("a Succession under a rate that stops at 0.8: it ends on its members' finish", "object", square() + [
        ["new", "r8", "rate_eight_tenths"], ["new", "lin", "rate_linear"],
        ["new", "a0", "Change", "$sq", "shift", [1.0, 0.0, 0.0], {"rate_func": "$lin"}],
        ["new", "a1", "Change", "$sq", "shift", [1.0, 0.0, 0.0], {"rate_func": "$lin"}],
        ["new", "g", "Succession", "$a0", "$a1", {"rate_func": "$r8"}]], "g", 60),
    # When a member's suspension of its mobject's updaters ends (kind "updated").
    ("an AnimationGroup freezes a followed object until the group's end", "updated",
     square("f") + square("lead", at=(3.0, 0.0, 0.0)) + [
        ["new", "u", "Follow", "$f", "$lead"], ["new", "lin", "rate_linear"],
        ["new", "a0", "Change", "$f", "set_opacity", 0.5, {"run_time": 0.5}],
        ["new", "a1", "Change", "$lead", "shift", [1.0, 0.0, 0.0], {"rate_func": "$lin"}],
        ["new", "g", "AnimationGroup", "$a0", "$a1"]], "g", 30),
    ("a Succession member frees a followed object at its hand-off", "updated",
     square("f") + square("lead", at=(3.0, 0.0, 0.0)) + [
        ["new", "u", "Follow", "$f", "$lead"], ["new", "lin", "rate_linear"],
        ["new", "a0", "Change", "$f", "set_opacity", 0.5, {"run_time": 0.5}],
        ["new", "a1", "Change", "$lead", "shift", [1.0, 0.0, 0.0], {"rate_func": "$lin"}],
        ["new", "g", "Succession", "$a0", "$a1"]], "g", 45),
    ("a Succession of seven shifts in one second: one clock, whole frames", "object", square() + [
        st for i in range(7) for st in [["new", f"a{i}", "Change", "$sq", "shift", [0.25, 0.125 * (i % 3), 0.0]]]] + [
        ["new", "g", "Succession", "$a0", "$a1", "$a2", "$a3", "$a4", "$a5", "$a6", {"run_time": 1}]], "g", 30),
]


def play(anim, frames: int, sample, updated=()) -> list:
    """Manim's play of `anim` as `Scene.play` steps it (`get_time_progression`: a frame at
    each t of `np.arange(0, run_time, 1 / fps)`, at progress t / run_time), then its
    finish: `sample()` after each. A run time whose float stepping gives Manim a frame
    count other than run_time · fps is refused: Palladion's counts are exact, so such a
    case would compare different frames."""
    out = []
    stack = [anim]
    while stack:  # no scene: a Succession begins its members against none
        a = stack.pop()
        if isinstance(a, manim.Succession):
            a.scene = None
        stack.extend(getattr(a, "animations", []))
    times = np.arange(0, anim.run_time, 1 / FPS)
    if len(times) != frames:
        sys.exit(f"Manim steps a run of {anim.run_time} s at {FPS} fps in {len(times)} frames, not {frames}: "
                 "choose a run time whose float stepping is exact")
    anim.begin()
    last = 0.0
    for t in times:
        anim.interpolate(t / anim.run_time)
        for m in updated:
            m.update(t - last)
        last = t
        out.append(sample())
    anim.finish()
    for m in updated:  # Scene.play_internal's update_mobjects(0) after the finish
        m.update(0)
    out.append(sample())
    return out


def main() -> None:
    cases = []
    ns = namespace()
    for name, kind, steps, target, frames in CASES:
        objs = run_program(steps, ns, manim.ManimColor, lambda step, v: None)
        anim = objs[target]
        anim = manim.animation.animation.prepare_animation(anim)
        if abs(anim.run_time * FPS - frames) > 1e-9:
            sys.exit(f"{name}: a run of {anim.run_time} s is {anim.run_time * FPS} frames at {FPS} fps, not {frames}")
        case = {"name": name, "kind": kind, "steps": steps, "play": target, "frames": frames, "fps": FPS}
        if kind == "members":
            names = [k for k, v in objs.items() if isinstance(v, Probe)]
            group_probes = _probes(anim)
            case["probes"] = [next(k for k, v in objs.items() if v is p) if any(v is p for v in objs.values())
                              else f"member{i}" for i, p in enumerate(group_probes)]
            rows = play(anim, frames, lambda: [p.last for p in group_probes])
            case["results"] = f64(np.array(rows, dtype=float))
            del names
        elif kind == "updated":
            case["record"] = "f"
            rows = play(anim, frames, lambda: np.array(objs["f"].points), updated=[objs["f"]])
            case["results"] = f64(np.array(rows, dtype=float))
        else:
            case["record"] = "sq"
            rows = play(anim, frames, lambda: np.array(objs["sq"].points))
            case["results"] = f64(np.array(rows, dtype=float))
        cases.append(case)
    print(write("timeline", cases, __file__))


def _probes(anim) -> list:
    """The probes a group plays, depth first in listing order."""
    if isinstance(anim, Probe):
        return [anim]
    return [p for a in getattr(anim, "animations", []) for p in _probes(a)]


if __name__ == "__main__":
    main()
