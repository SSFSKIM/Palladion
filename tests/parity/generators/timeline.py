"""Golden: Manim CE 0.20.1's composition of animations, frame by frame (C3 V3's acceptance
for the timeline: member progress of whole-frame lagged groups whose members animate
different objects; the state of one object under two members of a Succession).

    <the pinned release's python> -I tests/parity/generators/timeline.py

Each case is a program of `tests/parity/programs.py`, run inside a `manim.Scene`'s
`construct`, that builds the animation named by `play`; the release's own `Scene.play`
then plays it at 30 fps for `frames` frames, a whole number, so nothing of its loop is
stood in for: each frame's `update_to_time` runs every animation's `update_mobjects`
(the copies a play makes, with their updaters), then its `interpolate`, then the scene's
updaters (a suspended mobject's skipped); then the finish, the clean-up and the scene's
last update. A read is taken after each frame's `update_to_time` and once after `play`
returns (frame `frames`, the next leaf's first, shows the end state). The loop is the
shared one's (`_scene_loop.py`, `_settle`: a dry run on a small frame).

- `kind: "members"`: the subjects are `Subject()`s and each member a `Probe` of one,
  which records the progress its group last gave it (`interpolate`'s argument). `results`
  is a (frames + 1) × members array, in the order of `probes`.
- `kind: "object"`: `results` is the control points of the object `record` names at each
  frame, (frames + 1) × points × 3.
- `kind: "updated"`: as "object", for `f`, a square kept above `lead` by an updater
  (`Follow(f, lead)`), with `f` and `lead` on the scene before the play. The frames show
  what the release draws where it suspends and resumes `f`'s updaters, the copies its
  play makes of `f` running theirs included: a copy made before the suspension (the
  target of Manim's own `.animate`) keeps a live updater and follows `lead` each frame;
  one made at a member's begin, after its AnimationGroup suspended the group
  (`ApplyMethod`'s), is suspended with it.

The namespace a program sees is Manim's, plus `Subject` (a `Mobject`), `Probe`,
`ProbeMap(group, **kw)` (a `LaggedStartMap` of probes over `group`), `rate_<name>()`,
which gives the rate function `name` so a program can pass one by reference, and
`Change(mob, method, *args, **kw)`: a relative change of `mob` by its method, computed
from the state at its start. Here that is Manim's `ApplyMethod`, whose target is made at
`begin`; Palladion's is `mob.animate.<method>(...)` (the coverage table: `ApplyMethod(mob.shift,
UP)` is `mob.animate.shift(UP)`). Manim's own `mob.animate` makes its target when it is
written, so two of them on one object in a `Succession` do not chain; that difference is
named in AD7 and is not what these goldens check. `Animate(mob, method, *args, **kw)` is
Manim's own `mob.animate(**kw).<method>(*args)`, for the one case where that difference is
what is drawn: a follower's copy made before its group suspends it.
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
from _scene_loop import _settle  # noqa: E402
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
    ns.Animate = lambda mob, method, *args, **kw: getattr(mob.animate(**kw), method)(*args)  # its target made here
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
    ("an AnimationGroup of a follower's own .animate: its copy follows the lead", "updated",
     square("f") + square("lead", at=(3.0, 0.0, 0.0)) + [
        ["new", "u", "Follow", "$f", "$lead"], ["new", "lin", "rate_linear"],
        ["new", "a0", "Animate", "$f", "set_opacity", 0.5, {"run_time": 0.5}],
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


# The cases the SDK refuses by name, by their code: a fact of the SDK, not of the release, so
# the test asserts the refusal where it is raised and compares nothing. Here the golden's
# `Change` is Manim's ApplyMethod, whose copies are made after the AnimationGroup suspends
# its group, so the release freezes f (this row); the SDK's form, `mob.animate`, is Manim's
# own `.animate`, whose target is made when written, before the suspension, so its updater
# runs and the release keeps f on the lead (0.5 off at the group's middle). The copies
# boundary (`animation/copies.py`) refuses that form: the lead moves while f's play runs.
REFUSES = {"an AnimationGroup freezes a followed object until the group's end": "FOLLOW_ON_PLAY_COPY",
           "an AnimationGroup of a follower's own .animate: its copy follows the lead": "FOLLOW_ON_PLAY_COPY"}


def played(name: str, kind: str, steps: list, target: str, frames: int) -> dict:
    """One case played by the release's own `Scene.play` (the module's docstring)."""
    import tempfile

    out: dict = {}

    class Loop(manim.Scene):
        def construct(self):
            objs = run_program(steps, namespace(), manim.ManimColor, lambda step, v: None)
            anim = manim.animation.animation.prepare_animation(objs[target])
            if abs(anim.run_time * FPS - frames) > 1e-9:
                sys.exit(f"{name}: a run of {anim.run_time} s is {anim.run_time * FPS} frames at {FPS} fps, "
                         f"not {frames}")
            if kind == "members":
                probes = _probes(anim)
                out["probes"] = [next((k for k, v in objs.items() if v is p), f"member{i}")
                                 for i, p in enumerate(probes)]
                self._sample = lambda: [p.last for p in probes]
            else:
                record = "f" if kind == "updated" else "sq"
                self.add(*[objs[n] for n in (("f", "lead") if kind == "updated" else ("sq",))])
                out["record"] = record
                self._sample = lambda: np.array(objs[record].points)
            self._rows = []
            self.play(anim)
            self._rows.append(self._sample())  # after `play` returns: finish, clean-up, the last update
            out["rows"] = self._rows

        def update_to_time(self, t):
            super().update_to_time(t)
            self._rows.append(self._sample())

    with tempfile.TemporaryDirectory() as media:
        _settle(media)
        Loop().render()
    if len(out["rows"]) != frames + 1:
        sys.exit(f"{name}: the release stepped {len(out['rows']) - 1} frames, not {frames}: choose a run time whose "
                 "float stepping is exact (Palladion's counts are exact, so such a case would compare other frames)")
    return out


def main() -> None:
    cases = []
    assert set(REFUSES) <= {c[0] for c in CASES}, "REFUSES names a case that is not one"
    for name, kind, steps, target, frames in CASES:
        got = played(name, kind, steps, target, frames)
        case = {"name": name, "kind": kind, "steps": steps, "play": target, "frames": frames, "fps": FPS}
        if kind == "members":
            case["probes"] = got["probes"]
        else:
            case["record"] = got["record"]
        case["results"] = f64(np.array(got["rows"], dtype=float))
        if name in REFUSES:
            case["refuses"] = REFUSES[name]
        cases.append(case)
    print(write("timeline", cases, __file__, loop="Scene.play"))


def _probes(anim) -> list:
    """The probes a group plays, depth first in listing order."""
    if isinstance(anim, Probe):
        return [anim]
    return [p for a in getattr(anim, "animations", []) for p in _probes(a)]


if __name__ == "__main__":
    main()
