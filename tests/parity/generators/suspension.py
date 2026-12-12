"""Golden: what an object's updaters do while an animation plays on it, through the pinned
release's own scene loop (C3 V10, for the ruling of 2026-12-11: the composite's `AD7` "Why"
and "How the compile writes it", and `AD13` "Under an animation on its object"). The
runner is `_scene_loop.py`; each case's `line` names the sentence it stands for, and its
predicate, below, is that sentence as a test of the release's reads.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/suspension.py

The namespace adds the updaters a case attaches (each returns None, or the object it makes):

- `FollowArg(m, tr)`: `m` moved to x = the tracker's value, written through the
  updater's argument; `FollowCaptured(m, tr)`: the same, written through the captured name
  `m`; `SetXFollower(m, tr)`: `set_x` through the argument; `BecomeArg(m, tr)`: the whole
  object rewritten through the argument (`become` a dot at x); `Redraw(tr)`:
  `always_redraw` of a dot at x;
- `StepIn(m, v)`: a time step `shift(RIGHT * v * dt)`, its state in the mobject;
  `StepOutArg(m, v)` / `StepOutCaptured(m, v)`: a time step whose state is a number outside
  the mobject, advanced by `v * dt` per call and written as x through the argument or the
  captured name; `StepShared(m1, m2, v)`: one such function (writing its argument) on two
  objects; `StepCapturedShift(m, v)`: `m.shift(RIGHT * v * dt)` through the captured name;
  `StepSince(m)`: a step whose x is the time since it was attached, kept outside the
  mobject; `CarrierWrites(e, lab, inc, tr, v)`: an updater on `e` that writes `lab.set_x(tr)` and
  `inc.shift(RIGHT * v * dt)`, two other objects' captured names. Each counting updater
  bumps the runner's `calls`.

Every follower is attached with `call_updater=True`, so the object stands at its
updater's value before the first play. A driver tracker goes from 0 to 4 linearly over
1 s, first in its play unless a case says otherwise. Rates are linear except `Indicate`'s
own (`there_and_back`) and `Transform`'s (`smooth`).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

import manim  # noqa: E402
from _scene_loop import CALLS, FPS, generate  # noqa: E402

RIGHT = manim.RIGHT
V = 4.0  # a step's speed, units per second
EPS = 1e-9


def FollowArg(m, tr):
    m.add_updater(lambda x: x.move_to(RIGHT * tr.get_value()), call_updater=True)


def FollowCaptured(m, tr):
    m.add_updater(lambda x: m.move_to(RIGHT * tr.get_value()), call_updater=True)


def SetXFollower(m, tr):
    m.add_updater(lambda x: x.set_x(tr.get_value()), call_updater=True)


def BecomeArg(m, tr):
    m.add_updater(lambda x: x.become(manim.Dot().move_to(RIGHT * tr.get_value())), call_updater=True)


def Redraw(tr):
    return manim.always_redraw(lambda: manim.Dot().move_to(RIGHT * tr.get_value()))


def StepIn(m, v):
    m.add_updater(lambda x, dt: x.shift(RIGHT * v * dt))


def _stepper(write):
    state = {"x": 0.0}

    def step(x, dt):
        CALLS["n"] += 1
        state["x"] += V * dt
        write(x).set_x(state["x"])
    return step


def StepOutArg(m, v):
    m.add_updater(_stepper(lambda x: x))


def StepOutCaptured(m, v):
    m.add_updater(_stepper(lambda x: m))


def StepShared(m1, m2, v):
    f = _stepper(lambda x: x)
    m1.add_updater(f)
    m2.add_updater(f)


def StepCapturedShift(m, v):
    def step(x, dt):
        CALLS["n"] += 1
        m.shift(RIGHT * v * dt)
    m.add_updater(step)


def StepSince(m):
    state = {"t": 0.0}

    def step(x, dt):
        CALLS["n"] += 1
        state["t"] += dt
        x.set_x(state["t"])
    m.add_updater(step)


def StepAccum(m, v):
    """An accumulating time step, its state outside the mobject: x = the time it has stepped."""
    state = {"s": 0.0}

    def step(x, dt):
        CALLS["n"] += 1
        state["s"] += v * dt
        x.set_x(state["s"])
    m.add_updater(step)


def CountArg(m):
    """A stateful updater without `dt`: x = a tenth of the times it has run."""
    state = {"n": 0}

    def count(x):
        CALLS["n"] += 1
        state["n"] += 1
        x.set_x(0.1 * state["n"])
    m.add_updater(count)


def CarrierShifts(e, other, v):
    def step(x, dt):
        CALLS["n"] += 1
        other.shift(RIGHT * v * dt)
    e.add_updater(step)


def CarrierWrites(e, lab, inc, tr, v):
    def upd(x, dt):
        CALLS["n"] += 1
        lab.set_x(tr.get_value())
        inc.shift(RIGHT * v * dt)
    e.add_updater(upd)


EXTRA = {f.__name__: f for f in (FollowArg, FollowCaptured, SetXFollower, BecomeArg, Redraw, StepIn, StepOutArg,
                                 StepOutCaptured, StepShared, StepCapturedShift, StepSince, StepAccum, CountArg, CarrierShifts,
                                 CarrierWrites)}

# --- the ruling's sentences (the composite, docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md)
LIVE = "AD7: a top-level animation makes its copies before it suspends: they are live"
FOLLOWS = ("AD7: with live copies and an updater that writes its argument, what the updater writes follows it, "
           "and the animation's own change of that is cancelled; what the updater does not write animates")
CAPTURED = ("AD7: an updater that writes a name it captured (always_redraw) rewrites the suspended object, the "
            "interpolation overwrites that, and the object jumps to the updater's value when the play ends")
FROZEN = "AD7: a member of AnimationGroup, LaggedStart or LaggedStartMap is frozen"
INTRODUCER = "AD7: an introducer is live wherever it stands"
SUCCESSION = "AD7: a member of a Succession is live, since Succession.begin suspends nothing"
GIVEN = "AD7: a target the author gave carries no updater, so the object blends from the following start to the still target"
NAMED_MEMBER = "AD7 (named): a .animate member of a group: its starting copy is frozen and its written target live"
ONE_COMPONENT = "AD7 (named): an updater that writes one component of a property the animation writes: Manim animates the other"
WHOLE = ("AD7: an updater that rewrites the whole object through its argument under FadeOut never fades and "
         "vanishes at the play's end")
ORDER = "AD7: the copies' updaters run inside their animation's update, in the play's order of animations"
STEP_LIVE = "AD13: where the copies are live, each copy steps its own state once a frame: the object steps at its ordinary rate"
STEP_ADDS = "AD13: an animation of the stepped property adds to the step"
STEP_FROZEN = "AD13: where the object is frozen, the step is split around the animation and resumes from its end"
STATE_OUT = "AD13: state kept outside the mobject is advanced once per live copy per frame"
STATE_OUT_CAPTURED = ("AD13: state kept outside, written through the captured name: advanced once per live copy, "
                      "the picture held through the play")


# --- program pieces
def dot(name="d", at=(0.0, 0.0, 0.0)):
    return [["new", name, "Dot", {"point": list(at)}]]


def tracker():
    return [["new", "tr", "ValueTracker", 0.0], ["new", "lin", "rate_linear"],
            ["let", "tb", "tr", "animate", [], {"rate_func": "$lin"}], ["let", "drv", "tb", "set_value", [4.0]]]


def animate(name, obj, method, args):
    """`obj.animate(rate_func=linear).method(*args)` as `name`."""
    return [["let", f"{name}_b", obj, "animate", [], {"rate_func": "$lin"}],
            ["let", name, f"{name}_b", method, {"list": args}]]


def anim(kind, obj="d", name="a"):
    if kind == "FadeOut":
        return [["new", name, "FadeOut", f"${obj}"]]
    if kind == "FadeIn":
        return [["new", name, "FadeIn", f"${obj}"]]
    if kind == "Indicate":
        return [["new", name, "Indicate", f"${obj}"]]
    if kind == "scale":
        return animate(name, obj, "scale", [2.0])
    raise ValueError(kind)


T = np.arange(FPS) / FPS  # the play's frame times, a 1 s play


def close(a, b, tol=1e-6):
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    return a.shape == b.shape and bool(np.all(np.abs(a - b) <= tol))


def check(**conds):
    """True when every condition holds, else the names of those that do not."""
    bad = [k for k, v in conds.items() if not v]
    return True if not bad else "fails: " + ", ".join(bad)


def frames_ok(r, p=0, n=FPS):
    return r.frames(p) == n


def fades(r):
    op = r.opacity()
    return op[0] > 0.99 and op[FPS - 1] < 0.05 and bool(np.all(np.diff(op[:FPS]) <= EPS))


def swells(r):
    w = r.width()
    return w[FPS // 2] > w[0] * 1.1 and abs(w[FPS - 1] - w[0]) < 0.05 * w[0]


def grows(r):
    w = r.width()
    return close(w[:FPS] / w[0], 1 + T, 1e-6)


def follows(r, p=0, name=None):
    return close(r.x(p, name)[:FPS], 4 * T)


def frozen_then_jumps(r, leaves=False):
    """Held at the start through the play; at the read after it, at the updater's value, or, for an
    animation that removes its object, off the scene (`FadeOut`'s clean-up puts it back at its start)."""
    x = r.x()
    end = (not r.present()[FPS]) if leaves else abs(x[FPS] - 4.0) < 1e-6
    return close(x[:FPS], np.zeros(FPS)) and end


INTRODUCERS = {"FadeIn", "Create", "Write", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "GrowArrow"}


def expected_live(cls, where, carries) -> bool:
    """The ruling's live and frozen lines, as the copies' state: a leaf that carries an updater is
    live at top level, in a Succession, or as an introducer anywhere; a member of AnimationGroup
    or LaggedStart that is no introducer is frozen, except a `.animate` member, whose target was
    written before the group suspended its object (the named case)."""
    if not carries:
        return False
    if where in ("top", "Succession") or cls in INTRODUCERS:
        return True
    return cls == "_MethodAnimation"


def live_ok(r) -> bool:
    return all(live == expected_live(cls, where, carries)
               for p in range(len(r.plays)) for cls, where, carries, live in r.live(p))


CASES = []


def case(name, line, steps, plays, expect, watch=("d",), add=("d",)):
    def both(r):
        got = expect(r)
        if not live_ok(r):
            return f"the live copies differ from the ruling's line: {[r.live(p) for p in range(len(r.plays))]}"
        return got
    CASES.append({"name": name, "line": line, "steps": steps, "plays": plays, "watch": list(watch),
                  "add": list(add), "expect": both, "extra": EXTRA})


SHAPE = {"FadeOut": fades, "Indicate": swells, "scale": grows}

# 1-9: top-level FadeOut, Indicate, .animate.scale(2) under the three kinds of writer
for kind in ("FadeOut", "Indicate", "scale"):
    label = ".animate.scale(2)" if kind == "scale" else kind
    case(f"argument writer under a top-level {label}: x follows, the animation shows on what it does not write",
         FOLLOWS, tracker() + dot() + [["new", "u", "FollowArg", "$d", "$tr"]] + anim(kind),
         [["drv", "a"]], lambda r, k=kind: check(frames=frames_ok(r), follows=follows(r), shape=SHAPE[k](r)),
         add=("tr", "d"))
    case(f"captured writer under a top-level {label}: frozen, then a jump at the play's end",
         CAPTURED, tracker() + dot() + [["new", "u", "FollowCaptured", "$d", "$tr"]] + anim(kind),
         [["drv", "a"]], lambda r, k=kind: check(frames=frames_ok(r), frozen=frozen_then_jumps(r, k == "FadeOut"), shape=SHAPE[k](r)),
         add=("tr", "d"))
    case(f"always_redraw under a top-level {label}: frozen, then a jump at the play's end",
         CAPTURED, tracker() + [["new", "d", "Redraw", "$tr"]] + anim(kind),
         [["drv", "a"]], lambda r, k=kind: check(frames=frames_ok(r), frozen=frozen_then_jumps(r, k == "FadeOut"), shape=SHAPE[k](r)),
         add=("tr", "d"))

# 10-13: members
FOLLOW = tracker() + dot() + [["new", "u", "FollowArg", "$d", "$tr"]]
case("argument writer, FadeOut member of an AnimationGroup: frozen", FROZEN,
     FOLLOW + anim("FadeOut", name="m") + [["new", "a", "AnimationGroup", "$m"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), frozen=frozen_then_jumps(r, True), fades=fades(r)), add=("tr", "d"))
case("argument writer, Indicate member of a LaggedStart: frozen", FROZEN,
     FOLLOW + anim("Indicate", name="m") + [["new", "a", "LaggedStart", "$m"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), frozen=frozen_then_jumps(r), swells=swells(r)), add=("tr", "d"))
case("argument writer, FadeIn member of an AnimationGroup, the object not yet on the scene: an introducer, live",
     INTRODUCER, FOLLOW + anim("FadeIn", name="m") + [["new", "a", "AnimationGroup", "$m"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), follows=follows(r)),
     add=("tr",))
case("argument writer, FadeOut member of a Succession: live", SUCCESSION,
     FOLLOW + anim("FadeOut", name="m") + [["new", "a", "Succession", "$m"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), follows=follows(r), fades=fades(r)), add=("tr", "d"))

# 14-15: the two named cases
SMOOTH = np.array([manim.rate_functions.smooth(t) for t in T])
case("argument writer, a top-level Transform to a given square at (0, 2): from the following start to the still target",
     GIVEN, FOLLOW + [["new", "sq", "Square", {"side_length": 0.5}], ["do", "sq", "move_to", [{"point": [0.0, 2.0, 0.0]}]],
                      ["new", "a", "Transform", "$d", "$sq"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), blend=close(r.x()[:FPS], (1 - SMOOTH) * 4 * T, 1e-6)), add=("tr", "d"))
case("argument writer, a .animate.scale(2) member of an AnimationGroup: frozen start, live target", NAMED_MEMBER,
     FOLLOW + anim("scale", name="m") + [["new", "a", "AnimationGroup", "$m"]], [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), blend=close(r.x()[:FPS], T * 4 * T, 1e-6)), add=("tr", "d"))

# 16-17: a step with its state in the mobject
case("time step in the mobject under a top-level FadeOut: the ordinary rate", STEP_LIVE,
     dot() + [["new", "u", "StepIn", "$d", V]] + anim("FadeOut"), [["a"]],
     lambda r: check(frames=frames_ok(r), steps=close(r.x()[:FPS], V * T), fades=fades(r)))
case("time step in the mobject under a top-level .animate.shift(RIGHT): the two add", STEP_ADDS,
     tracker() + dot() + [["new", "u", "StepIn", "$d", V]] + animate("a", "d", "shift", [{"point": [1.0, 0.0, 0.0]}]),
     [["a"]], lambda r: check(frames=frames_ok(r), adds=close(r.x()[:FPS], V * T + T)))

# 18-20: a step with its state outside the mobject
for kind, n, on in (("FadeOut", 3, True), ("FadeIn", 2, False), ("Indicate", 3, True)):
    case(f"time step, state outside, writes its argument, under a top-level {kind}: {n} calls a frame", STATE_OUT,
         dot() + [["new", "u", "StepOutArg", "$d", V]] + anim(kind), [["a"]],
         lambda r, n=n: check(frames=frames_ok(r), calls=bool(np.all(r.calls()[:FPS] == n))),
         add=("d",) if on else ())

# 21-22: one component, and a shift that does not show
case("set_x follower under .animate.shift(UP + RIGHT): x follows, y animates", ONE_COMPONENT,
     tracker() + dot() + [["new", "u", "SetXFollower", "$d", "$tr"]]
     + animate("a", "d", "shift", [{"point": [1.0, 1.0, 0.0]}]), [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), x=follows(r), y=close(r.y()[:FPS], T)), add=("tr", "d"))
case("move_to follower under .animate.shift(UP): the shift does not show", FOLLOWS,
     FOLLOW + animate("a", "d", "shift", [{"point": [0.0, 1.0, 0.0]}]), [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), x=follows(r), y=close(r.y(), np.zeros(FPS + 1))), add=("tr", "d"))

# 23-24: the whole object rewritten through the argument
BECOME = tracker() + dot() + [["new", "u", "BecomeArg", "$d", "$tr"]]
case("whole object rewritten through its argument under FadeOut: never fades, leaves at the play's end", WHOLE,
     BECOME + anim("FadeOut"), [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), opaque=bool(np.all(r.opacity()[:FPS] > 0.99)), follows=follows(r),
                     gone=not r.present()[FPS]), add=("tr", "d"))
case("whole object rewritten through its argument under Indicate: nothing of the Indicate shows", WHOLE,
     BECOME + anim("Indicate"), [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), follows=follows(r), width=close(r.width(), np.full(FPS + 1, r.width()[0]))),
     add=("tr", "d"))

# 25: the driver last
case("argument writer under a top-level FadeOut, the driver LAST in the play: one frame behind", ORDER,
     FOLLOW + anim("FadeOut"), [["a", "drv"]],
     lambda r: check(frames=frames_ok(r), behind=close(r.x()[1:FPS], 4 * T[:FPS - 1]), fades=fades(r)),
     add=("tr", "d"))

# 26-27: state outside, captured; one function on two objects
case("time step, state outside, writes the captured name, under a top-level FadeOut: 3 calls, the picture held",
     STATE_OUT_CAPTURED, dot() + [["new", "u", "StepOutCaptured", "$d", V]] + anim("FadeOut"), [["a"]],
     lambda r: check(frames=frames_ok(r), calls=bool(np.all(r.calls()[:FPS] == 3)), held=close(r.x()[:FPS], np.zeros(FPS))))
case("one state function on two objects, each under a top-level FadeOut: 6 calls a frame", STATE_OUT,
     dot() + dot("e", (0.0, -1.0, 0.0)) + [["new", "u", "StepShared", "$d", "$e", V]] + anim("FadeOut")
     + anim("FadeOut", "e", "b"), [["a", "b"]],
     lambda r: check(frames=frames_ok(r), calls=bool(np.all(r.calls()[:FPS] == 6))), watch=("d", "e"), add=("d", "e"))

# 28: an incremental write of the animated object through its captured name, then a wait
case("incremental write through the captured name under Indicate: held through the play, resumes from where it stood",
     CAPTURED, dot() + [["new", "u", "StepCapturedShift", "$d", V], ["new", "w", "Wait", 0.5]] + anim("Indicate"),
     [["a"], ["w"]],
     lambda r: check(frames=frames_ok(r) and frames_ok(r, 1, 15), held=close(r.x()[:FPS + 1], np.zeros(FPS + 1)),
                     resumes=close(r.x(1)[:15], V * np.arange(15) / FPS)))

# 29: captured writes of other objects from a fading carrier
case("captured writes of two other objects from an updater on a fading carrier: the absolute one follows, the "
     "incremental one lands 3 times a frame", STATE_OUT,
     tracker() + dot("e") + dot("lab", (0.0, 1.0, 0.0)) + dot("inc", (0.0, -1.0, 0.0))
     + [["new", "u", "CarrierWrites", "$e", "$lab", "$inc", "$tr", V]] + anim("FadeOut", "e"), [["drv", "a"]],
     lambda r: check(frames=frames_ok(r), lab=follows(r, 0, "lab"), inc=close(r.x(0, "inc")[:FPS], 3 * V * T)),
     watch=("e", "lab", "inc"), add=("tr", "e", "lab", "inc"))

# 30: a frozen step that resumes in the next play (the member stands beside a FadeIn of an unrelated dot)
case("time step in the mobject on an Indicate member of an AnimationGroup beside a FadeIn, then a wait: frozen for "
     "the group's span, then steps from where it stood", STEP_FROZEN,
     dot() + dot("o", (0.0, -2.0, 0.0)) + [["new", "u", "StepIn", "$d", V], ["new", "w", "Wait", 0.5]]
     + anim("Indicate", name="m") + anim("FadeIn", "o", "f") + [["new", "a", "AnimationGroup", "$m", "$f"]],
     [["a"], ["w"]],
     lambda r: check(frames=frames_ok(r) and frames_ok(r, 1, 15), frozen=close(r.x()[:FPS + 1], np.zeros(FPS + 1)),
                     resumes=close(r.x(1)[:15], V * np.arange(15) / FPS)))

# 31: a step that reads the time since it was attached, frozen across one play and live across the next
case("time step on the time since it was attached (state outside), frozen across a group's play and live across the "
     "wait after it", STEP_FROZEN,
     dot() + dot("o", (0.0, -2.0, 0.0)) + [["new", "u", "StepSince", "$d"], ["new", "w", "Wait", 0.5]]
     + anim("Indicate", name="m") + anim("FadeIn", "o", "f") + [["new", "a", "AnimationGroup", "$m", "$f"]],
     [["a"], ["w"]],
     lambda r: check(frames=frames_ok(r) and frames_ok(r, 1, 15), frozen=close(r.x()[:FPS + 1], np.zeros(FPS + 1)),
                     live=close(r.x(1)[:15], np.arange(15) / FPS), calls=bool(np.all(r.calls(1)[1:15] == 1))))

# 32-33: two animations on one object in one play, one top-level and one a non-introducer member of a group
# (the compile's head asked for Manim's picture; the predicate is read off the release's rows, not the ruling)
case("argument writer under a top-level .animate.scale(2) and an Indicate member of an AnimationGroup in one play",
     "AD7 (read off the release): one object under a live top-level animation and a frozen group member at once",
     FOLLOW + anim("scale") + anim("Indicate", name="m") + [["new", "g", "AnimationGroup", "$m"]], [["drv", "a", "g"]],
     # read off the release: the member interpolates last and rewrites the whole object from its frozen copies, so
     # the object holds still and swells; at the end it jumps to the updater's value and the scale is lost
     lambda r: check(frames=frames_ok(r), frozen=frozen_then_jumps(r), swells=swells(r),
                     scale_lost=abs(r.width()[FPS] - r.width()[0]) < 1e-9), add=("tr", "d"))
case("argument writer under an Indicate member of an AnimationGroup and a top-level .animate.scale(2) in one play, "
     "the group first",
     "AD7 (read off the release): one object under a live top-level animation and a frozen group member at once",
     FOLLOW + anim("scale") + anim("Indicate", name="m") + [["new", "g", "AnimationGroup", "$m"]], [["drv", "g", "a"]],
     # read off the release: the group suspends the object first, so the .animate starts from a frozen copy toward
     # its target written (live) at the line, and, interpolating last, it overwrites the Indicate
     lambda r: check(frames=frames_ok(r), blend=close(r.x()[:FPS], T * 4 * T, 1e-6), grows=grows(r),
                     end=abs(r.x()[FPS] - 4.0) < 1e-6), add=("tr", "d"))

# 34-38: an updater runs only on an object in the scene's list (V5's head 2: a step clip advances only there)
OFF = "AD13 (scene list): an updater runs only on an object in the scene's list; off it, its state holds"
OTHER = dot("o", (0.0, -2.0, 0.0)) + [["new", "lin", "rate_linear"]] + animate("mv", "o", "shift", [{"point": [1.0, 0.0, 0.0]}])
case("first entry by add: an accumulating time step attached off the scene, a play on another object, then the "
     "object added and a wait: its state at entry is its state at attachment", OFF,
     dot() + OTHER + [["new", "u", "StepAccum", "$d", V], ["new", "w", "Wait", 1]],
     [["mv"], {"add": ["d"], "play": ["w"]}],
     lambda r: check(frames=frames_ok(r) and frames_ok(r, 1), off=bool(np.all(r.calls()[:FPS] == 0)),
                     held=abs(r.x(1)[0]) < 1e-9, steps=close(r.x(1)[:FPS], V * T)), add=("o",))
case("first entry by FadeIn: the same, the object entering by a FadeIn", OFF,
     dot() + OTHER + [["new", "u", "StepAccum", "$d", V]] + anim("FadeIn", name="fi"),
     [["mv"], ["fi"]],
     lambda r: check(frames=frames_ok(r) and frames_ok(r, 1), off=bool(np.all(r.calls()[:FPS] == 0)),
                     held=abs(r.x(1)[0]) < 1e-9), add=("o",))
case("return, a time step: stepping on the scene, removed, a play on another object, added again: its state on "
     "return is its state at removal", OFF,
     dot() + OTHER + [["new", "u", "StepAccum", "$d", V], ["new", "w1", "Wait", 1], ["new", "w2", "Wait", 1]],
     [["w1"], {"remove": ["d"], "play": ["mv"]}, {"add": ["d"], "play": ["w2"]}],
     lambda r: check(frames=all(frames_ok(r, p) for p in range(3)), off=bool(np.all(r.calls(1)[:FPS] == 0)),
                     stepped=r.x(0)[-1] > 1.0, held=abs(r.x(2)[0] - r.x(0)[-1]) < 1e-9,
                     resumes=r.x(2)[FPS - 1] > r.x(2)[0] + 1.0), add=("d", "o"))
# a wait with no time-based updater in the scene is static (no frames), so the counter's frames come from
# plays on another object, each built from where the play before it left that object
case("return, a counter without dt: the same shape, its frames from plays on another object; its count on return "
     "is its count at removal", OFF,
     dot() + OTHER + [["new", "u", "CountArg", "$d"]],
     [["mv"], {"steps": animate("mv2", "o", "shift", [{"point": [1.0, 0.0, 0.0]}]), "remove": ["d"], "play": ["mv2"]},
      {"steps": animate("mv3", "o", "shift", [{"point": [1.0, 0.0, 0.0]}]), "add": ["d"], "play": ["mv3"]}],
     lambda r: check(frames=all(frames_ok(r, p) for p in range(3)), counted=r.x(0)[-1] > 1.0,
                     off=bool(np.all(r.calls(1) == 0)), held=close(r.x(1), np.full(FPS + 1, r.x(0)[-1])),
                     resumes=abs(r.x(2)[0] - r.x(0)[-1] - 0.1 * r.calls(2)[0]) < 1e-9,
                     counts=r.x(2)[FPS - 1] > r.x(2)[0]), add=("d", "o"))
case("a captured write while its carrier is off the scene: the other object stands still while the carrier is off "
     "and moves again when it returns", OFF,
     dot("e") + dot("lab", (0.0, 1.0, 0.0)) + OTHER
     + [["new", "u", "CarrierShifts", "$e", "$lab", V], ["new", "w1", "Wait", 1], ["new", "w2", "Wait", 1]],
     [["w1"], {"remove": ["e"], "play": ["mv"]}, {"add": ["e"], "play": ["w2"]}],
     lambda r: check(frames=all(frames_ok(r, p) for p in range(3)),
                     moved=r.x(0, "lab")[-1] > 1.0,
                     still=close(r.x(1, "lab"), np.full(FPS + 1, r.x(0, "lab")[-1])),
                     again=r.x(2, "lab")[FPS - 1] > r.x(1, "lab")[-1] + 1.0),
     watch=("lab", "e"), add=("e", "lab", "o"))


if __name__ == "__main__":
    if "--check" in sys.argv:  # the predicates only, nothing written
        from _scene_loop import record
        for c in CASES:
            record(**c)
        print(f"{len(CASES)} cases agree with their predicates")
    else:
        generate("suspension", CASES, __file__)
