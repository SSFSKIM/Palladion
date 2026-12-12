"""Golden: Manim's frame clock where a play or a leaf is not whole frames (C3 V10, for the frame-clock plan,
`docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md`, section 8, part 1; compared by V3's tests under
`Scene(frame_clock="manim")`). Runs under the pinned release's venv, never in a test:

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/frame_clock.py [--check]

Each case is played through the release's own scene loop by `_scene_loop.py` at 30 fps, recorded with
`clock`: per play, the frames the renderer writes (`written`) and its clock after the play (`time`), beside
`_scene_loop`'s reads at every frame and once after the play (the read after a play is the state the next
play's first frame starts from). The scenes and the values they must show are those of the plan's run scripts
(`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/snap.py`, `succession.py`), and, for the three
cases with no script, of Manim's own arithmetic:

- `snap`: a dot's `.animate(run_time=0.2)` with an undecorated rate function (f(t) = t, f(t) = t*t) beside a
  square's 0.25 s `.animate`, then a 0.1 s play of another square. The play is 7.5 frames, 8 by
  `np.arange`; the leaf's alpha is t / 0.2 unclipped, so it overshoots past 1 at the play's last frame (1.1667,
  1.3611), and its value after the play, f(1) = 1, is what the next play's frames show.
- `succession`: a `Succession` of a 0.11 s and a 0.14 s linear member in a 0.25 s play, under a linear and a
  smooth group rate function: tau = rate(alpha_group) * 0.25 with alpha_group = k/30/0.25, the active member
  the first whose end tau has not reached, its alpha (tau - start) / run_time.
- `subframe`: a 0.02 s play, a 0.02 s static wait and a 0.02 s wait made non-static by a time-step updater,
  each raised to one frame (`Scene.validate_run_time` at `get_run_time`); then a group with a zero-length
  member, which shows its end from the group's first frame (`AnimationGroup.interpolate`'s zero run time).
- `lagged`: a `LaggedStart` of three linear 1 s shifts at lag 0.3 (ends 1.0, 1.3, 1.6) given run_time 0.55 s,
  16.5 frames, 17 by `np.arange`: each member's alpha clip(0.55 * alpha_group / 0.55 * 1.6 - start, 0, 1).
- `succession_one_object`, in three forms, two members on one dot in a 0.25 s play (0.13 s, then 0.12 s).
  Part 1's acceptance case is the absolute one: `move_to` (1, 0) then `move_to` (0, 1), each wrapped where it
  is written in a one-member `AnimationGroup`, which builds it there. Its values do not depend on the builder,
  so only the frame windows are under test, and its steps hold no Manim-only call (`.build()`), so they replay
  through `programs.run` on Palladion's side as well. The other two
  are evidence for the builder question, with `.shift(RIGHT)` then `.shift(UP)`:
  - builders share a target: as a script writes it, both builders exist before the Succession builds them,
    and each builder's `generate_target` replaced the dot's one `target`, so both members hold the second's
    target; the dot goes to (0, 1) in the first member and stays;
  - builder snapshots: built where each is written, each keeps its own target, a snapshot of the dot at the
    origin; the second member begins at the hand-off from where the first left the dot and travels from
    (1, 0) to its snapshot's (0, 1), undoing the first's shift.

The golden is `goldens/frame_clock.json`, `_golden.write`'s document of `_scene_loop.record`'s cases.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402

from _scene_loop import generate, record  # noqa: E402

FPS = 30
T = 1 / FPS
LINE = "frame-clock plan, section 8, part 1"


def n_frames(run_time: float) -> int:
    """The frames a play of `run_time` steps (`Scene.play_internal`: np.arange)."""
    return len(np.arange(0, run_time, T))


def close(a, b, tol=1e-9):
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    return a.shape == b.shape and bool(np.all(np.abs(a - b) <= tol))


def check(**conds):
    bad = [k for k, v in conds.items() if not v]
    return True if not bad else "fails: " + ", ".join(bad)


def smooth(t: float) -> float:
    """Manim's `smooth` (inflection 10), for the stated values."""
    from math import exp

    def sig(x):
        return 1 / (1 + exp(-x))
    err = sig(-10 / 2)
    return min(max((sig(10 * (t - 0.5)) - err) / (1 - 2 * err), 0), 1)


EXTRA = {"rf_identity": lambda: (lambda t: t), "rf_square": lambda: (lambda t: t * t),
         "fn_step": lambda: (lambda m, dt: m.increment_value(dt))}


def dot(name, at=(0.0, 0.0, 0.0)):
    return [["new", name, "Dot", {"point": list(at)}]]


def square(name, at=(0.0, 0.0, 0.0)):
    return [["new", name, "Square", {"side_length": 0.5}], ["do", name, "move_to", [{"point": list(at)}]]]


def shift(name, obj, by, **anim_kw):
    """`obj.animate(**anim_kw).shift(by)` as `name`."""
    return [["let", f"{name}_b", obj, "animate", [], anim_kw],
            ["let", name, f"{name}_b", "shift", {"list": [{"point": list(by)}]}]]


RIGHT, UP = (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)
CASES = []


def case(name, steps, plays, watch, expect, add):
    CASES.append(dict(name=name, line=LINE, steps=steps, plays=plays, watch=watch, expect=expect, add=add,
                      extra=EXTRA, fps=FPS, clock=True))


# --- snap: an undecorated rate function under a shorter leaf
for label, rf, f in (("t", "rf_identity", lambda t: t), ("t*t", "rf_square", lambda t: t * t)):
    def expect(r, f=f):
        n = n_frames(0.25)
        want = [f((k * T) / 0.2) for k in range(n)]
        return check(frames=r.frames(0) == n and r.written(0) == n and r.written(1) == n_frames(0.1),
                     in_play=close(r.x(0, "a")[:n], want), overshoots=r.x(0, "a")[n - 1] > 1.0,
                     after=abs(r.x(0, "a")[n] - 1.0) < 1e-12, next_play=close(r.x(1, "a"), np.ones(r.frames(1) + 1)))
    case(f"snap: an undecorated f(t) = {label} under a 0.2 s leaf in a 0.25 s play, then a 0.1 s play",
         dot("a") + square("b", (0.0, -1.0, 0.0)) + square("c", (0.0, -2.0, 0.0)) + [["new", "rf", rf]]
         + shift("ma", "a", RIGHT, run_time=0.2, rate_func="$rf") + shift("mb", "b", UP, run_time=0.25)
         + shift("mc", "c", UP, run_time=0.1),
         [["ma", "mb"], ["mc"]], ["a", "c"], expect, ("a", "b", "c"))


# --- succession: a Succession in a play that is not whole frames
def composed(grf, R, members, k_alphas):
    """(x of each member's dot) per alpha, Manim's Succession arithmetic, members linear shifts of 1."""
    starts = np.cumsum([0.0] + [m for m in members[:-1]])
    ends = starts + np.array(members)
    out = []
    for ag in k_alphas:
        tau = grf(ag) * R
        active = 0
        while active < len(members) and tau >= ends[active]:
            active += 1
        out.append([1.0 if m < active else (min(max((tau - starts[m]) / members[m], 0.0), 1.0) if m == active
                                             else 0.0) for m in range(len(members))])
    return np.array(out)


for label, grf, gname in (("linear", lambda t: t, "rate_linear"), ("smooth", smooth, "rate_smooth")):
    def expect(r, grf=grf):
        R = 0.25
        n = n_frames(R)
        want = composed(grf, R, [0.11, 0.14], [k * T / R for k in range(n)] + [1.0])
        return check(frames=r.frames(0) == n and r.written(0) == n,
                     a=close(r.x(0, "a"), want[:, 0]), b=close(r.x(0, "b"), want[:, 1]))
    case(f"succession: a 0.11 s and a 0.14 s linear member in a 0.25 s play, group rate {label}",
         dot("a") + dot("b", UP) + square("c", (0.0, -2.0, 0.0)) + [["new", "lin", "rate_linear"], ["new", "g", gname]]
         + shift("m1", "a", RIGHT, run_time=0.11, rate_func="$lin") + shift("m2", "b", RIGHT, run_time=0.14, rate_func="$lin")
         + [["new", "s", "Succession", "$m1", "$m2", {"rate_func": "$g"}]] + shift("mc", "c", UP, run_time=0.1),
         [["s"], ["mc"]], ["a", "b"], expect, ("a", "b", "c"))


# --- subframe: a play and two waits shorter than a frame, and a zero-length member
def expect_subframe(r):
    n = n_frames(0.25)
    return check(play=r.written(0) == 1 and r.frames(0) == 1 and abs(r.x(0, "a")[0]) < 1e-12
                 and abs(r.x(0, "a")[1] - 1.0) < 1e-12,
                 static_wait=r.written(1) == 1 and r.frames(1) == 0,
                 live_wait=r.written(2) == 1 and r.frames(2) == 1,
                 zero_member=r.written(3) == n and close(r.y(3, "a"), np.ones(n + 1))
                 and close(r.x(3, "b")[:n], [k * T / 0.25 for k in range(n)]) and abs(r.x(3, "b")[n] - 1.0) < 1e-12)


case("subframe: a 0.02 s play, a 0.02 s static wait and a 0.02 s wait with a time step, each one frame; then a "
     "group whose zero-length member shows its end from the first frame",
     dot("a") + dot("b", (0.0, -1.0, 0.0)) + [["new", "lin", "rate_linear"], ["new", "tk", "ValueTracker", 0.0]]
     + shift("m1", "a", RIGHT, run_time=0.02, rate_func="$lin")
     + [["new", "w1", "Wait", {"run_time": 0.02}], ["new", "w2", "Wait", {"run_time": 0.02}]],
     [["m1"], ["w1"],
      {"steps": [["new", "fs", "fn_step"], ["do", "tk", "add_updater", ["$fs"]]], "add": ["tk"], "play": ["w2"]},
                 {"steps": [["do", "tk", "clear_updaters"]] + shift("z", "a", UP, run_time=0.0, rate_func="$lin")
                  + shift("mb", "b", RIGHT, run_time=0.25, rate_func="$lin")
                  + [["new", "g", "AnimationGroup", "$z", "$mb"]], "play": ["g"]}],
     ["a", "b"], expect_subframe, ("a", "b"))


# --- lagged: a LaggedStart given a run time that is not whole frames
def expect_lagged(r):
    R, n = 0.55, n_frames(0.55)
    starts = np.array([0.0, 0.3, 0.6])
    ag = np.array([k * T / R for k in range(n)] + [1.0])
    want = np.clip(ag[:, None] * 1.6 - starts[None, :], 0.0, 1.0)
    return check(frames=r.frames(0) == n == 17 and r.written(0) == n,
                 a=close(r.x(0, "a"), want[:, 0]), b=close(r.x(0, "b"), want[:, 1]), c=close(r.x(0, "c"), want[:, 2]))


case("lagged: a LaggedStart of three linear 1 s shifts at lag 0.3 given run_time 0.55 s (17 frames)",
     dot("a") + dot("b", (0.0, -1.0, 0.0)) + dot("c", (0.0, -2.0, 0.0)) + [["new", "lin", "rate_linear"]]
     + shift("m1", "a", RIGHT, rate_func="$lin") + shift("m2", "b", RIGHT, rate_func="$lin")
     + shift("m3", "c", RIGHT, rate_func="$lin")
     + [["new", "g", "LaggedStart", "$m1", "$m2", "$m3", {"lag_ratio": 0.3, "run_time": 0.55}]],
     [["g"]], ["a", "b", "c"], expect_lagged, ("a", "b", "c"))


# --- two Succession members on one object
def one_object(path):
    """Expected (x, y) per read of a 0.25 s play whose Succession runs 0.13 s then 0.12 s on one dot,
    the first member from the origin to `path[0]`, the second from where the first left it to `path[1]`."""
    R, n = 0.25, n_frames(0.25)
    want = []
    for ag in [k * T / R for k in range(n)] + [1.0]:
        tau = ag * R
        if tau < 0.13:
            want.append(np.array(path[0]) * (tau / 0.13))
        else:
            s = min((tau - 0.13) / 0.12, 1.0)
            want.append(np.array(path[0]) * (1 - s) + np.array(path[1]) * s)
    return np.array(want)


def expect_shared(r):
    n, want = n_frames(0.25), one_object([(0.0, 1.0), (0.0, 1.0)])
    return check(frames=r.frames(0) == n and r.written(0) == n, x=close(r.x(0, "a"), want[:, 0]),
                 y=close(r.y(0, "a"), want[:, 1]))


case("succession_one_object (builders share a target; evidence for the builder question, not part 1's "
     "acceptance): Succession(a.animate.shift(RIGHT), a.animate.shift(UP)), "
     "0.13 s then 0.12 s, in a 0.25 s play. Each builder makes the dot's `target` when it is written "
     "(`generate_target`), and both are built into animations only when the Succession is, so both hold the "
     "second's target: the first member takes the dot to (0, 1), the second holds it there",
     dot("a") + [["new", "lin", "rate_linear"]]
     + shift("m1", "a", RIGHT, run_time=0.13, rate_func="$lin") + shift("m2", "a", UP, run_time=0.12, rate_func="$lin")
     + [["new", "s", "Succession", "$m1", "$m2"]],
     [["s"]], ["a"], expect_shared, ("a",))


def expect_built(r):
    n, want = n_frames(0.25), one_object([(1.0, 0.0), (0.0, 1.0)])
    return check(frames=r.frames(0) == n and r.written(0) == n, x=close(r.x(0, "a"), want[:, 0]),
                 y=close(r.y(0, "a"), want[:, 1]), undone=abs(r.x(0, "a")[n]) < 1e-12)


case("succession_one_object (builder snapshots; evidence for the builder question, not part 1's acceptance): "
     "the same two members, each `.build()` before the "
     "next is written, so each keeps its own target, a snapshot of the dot at the origin; the second begins at the "
     "hand-off from where the first left the dot and travels from (1, 0) to (0, 1), undoing the first's shift",
     dot("a") + [["new", "lin", "rate_linear"]]
     + shift("m1", "a", RIGHT, run_time=0.13, rate_func="$lin") + [["let", "m1a", "m1", "build", []]]
     + shift("m2", "a", UP, run_time=0.12, rate_func="$lin") + [["let", "m2a", "m2", "build", []]]
     + [["new", "s", "Succession", "$m1a", "$m2a"]],
     [["s"]], ["a"], expect_built, ("a",))


def move_to(name, obj, to, **anim_kw):
    """`obj.animate(**anim_kw).move_to(to)` as `name`, wrapped at once in a one-member `AnimationGroup` (`g_<name>`):
    the group builds the builder where it is written, so it keeps its own target (a later builder's
    `generate_target` replaces only the object's next one), with no Manim-only `.build()` in the steps."""
    return [["let", f"{name}_b", obj, "animate", [], anim_kw],
            ["let", name, f"{name}_b", "move_to", {"list": [{"point": list(to)}]}],
            ["new", f"g_{name}", "AnimationGroup", f"${name}"]]


case("succession_one_object (absolute; part 1's acceptance case): a Succession of two members on one dot, "
     "move_to (1, 0) in 0.13 s then move_to (0, 1) in 0.12 s, each a one-member AnimationGroup made where it is "
     "written, in a 0.25 s play. Each target is a place, not a step from a snapshot, so the values do not depend "
     "on the builder: the dot goes from the origin to (1, 0), then from there to (0, 1); only the frame windows are "
     "under test. The steps use no Manim-only call, so they replay through `programs.run` on Palladion's side",
     dot("a") + [["new", "lin", "rate_linear"]]
     + move_to("m1", "a", RIGHT, run_time=0.13, rate_func="$lin") + move_to("m2", "a", UP, run_time=0.12, rate_func="$lin")
     + [["new", "s", "Succession", "$g_m1", "$g_m2"]],
     [["s"]], ["a"], expect_built, ("a",))


if __name__ == "__main__":
    if "--check" in sys.argv:
        for c in CASES:
            record(**c)
        print(f"{len(CASES)} cases agree with their predicates")
    else:
        generate("frame_clock", CASES, __file__)
